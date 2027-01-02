#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
#include "model/AutoSaveController.h"
#include "model/CommandParser.h"
#include "model/ProjectSerializer.h"
#include "model/ProjectState.h"

#include <chrono>
#include <filesystem>
#include <fstream>

using namespace leeos;

namespace
{

struct AutoSaveTempDir
{
    std::filesystem::path dir;
    explicit AutoSaveTempDir(const std::string& name)
        : dir(std::filesystem::temp_directory_path() / ("leeos_test_autosave_" + name))
    {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
    }
    ~AutoSaveTempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

struct HeadlessRig
{
    AudioEngine engine;
    SampleLoader loader;
    ProjectState state;

    HeadlessRig()
        : loader(std::make_unique<ManualSampleExecutor>())
        , state(engine, loader, true)
    {
        engine.prepareToPlay(48000.0, 512);
    }
};

} // namespace

TEST_CASE("AutoSaveController defaults, persistence, and corrupt JSON fallback", "[autosave][model]")
{
    AutoSaveTempDir tmp("config");
    const auto cfgPath = tmp.dir / "autosave.json";
    const auto snapsDir = tmp.dir / "autosaves";

    AutoSaveController ctrl(cfgPath, snapsDir);
    REQUIRE(ctrl.config().enabled == true);
    REQUIRE(ctrl.config().intervalSeconds == 60);
    REQUIRE(ctrl.config().maxSnapshots == 10);

    REQUIRE(ctrl.setEnabled(false, true));
    REQUIRE(ctrl.setIntervalSeconds(25, true));
    REQUIRE(ctrl.setMaxSnapshots(7, true));

    // Reload in a fresh controller instance
    AutoSaveController reloaded(cfgPath, snapsDir);
    REQUIRE(reloaded.config().enabled == false);
    REQUIRE(reloaded.config().intervalSeconds == 25);
    REQUIRE(reloaded.config().maxSnapshots == 7);

    // Clamp bounds defensively
    REQUIRE(reloaded.setIntervalSeconds(1, true));
    REQUIRE(reloaded.config().intervalSeconds == AutoSaveController::kMinIntervalSeconds);
    REQUIRE(reloaded.setIntervalSeconds(99999, true));
    REQUIRE(reloaded.config().intervalSeconds == AutoSaveController::kMaxIntervalSeconds);

    // Corrupt JSON falls back safely to defaults
    {
        std::ofstream ofs(cfgPath);
        ofs << "{ not valid json !!!";
    }
    REQUIRE(reloaded.loadConfigFromDisk() == false);
    REQUIRE(reloaded.config().enabled == true);
    REQUIRE(reloaded.config().intervalSeconds == 60);
    REQUIRE(reloaded.config().maxSnapshots == 10);
}

TEST_CASE("AutoSaveController clock seam gates disabled, clean, busy, and interval ticks", "[autosave][model]")
{
    int64_t fakeNow = 100;
    AutoSaveController ctrl({}, {}, [&fakeNow]() { return fakeNow; });

    REQUIRE(ctrl.evaluateTick(/*isDirty=*/false, /*isBusy=*/false) == AutoSaveTickResult::Clean);

    // Becomes dirty at t=100; not due until t=160
    REQUIRE(ctrl.evaluateTick(/*isDirty=*/true, /*isBusy=*/false) == AutoSaveTickResult::NotDue);
    fakeNow = 159;
    REQUIRE(ctrl.evaluateTick(/*isDirty=*/true, /*isBusy=*/false) == AutoSaveTickResult::NotDue);

    // Busy defers write even after interval elapsed
    fakeNow = 165;
    REQUIRE(ctrl.evaluateTick(/*isDirty=*/true, /*isBusy=*/true) == AutoSaveTickResult::DeferredBusy);

    // Clearing busy allows write immediately since interval already elapsed
    REQUIRE(ctrl.evaluateTick(/*isDirty=*/true, /*isBusy=*/false) == AutoSaveTickResult::Due);

    ctrl.markSnapshotWritten();
    REQUIRE(ctrl.evaluateTick(/*isDirty=*/true, /*isBusy=*/false) == AutoSaveTickResult::NotDue);

    // Disabled always returns Disabled
    ctrl.setEnabled(false, false);
    fakeNow = 500;
    REQUIRE(ctrl.evaluateTick(/*isDirty=*/true, /*isBusy=*/false) == AutoSaveTickResult::Disabled);
}

TEST_CASE("AutoSaveController snapshot naming, collision suffix, and pruning", "[autosave][model]")
{
    AutoSaveTempDir tmp("naming");
    const auto snapsDir = tmp.dir / "autosaves";
    std::filesystem::create_directories(snapsDir);

    REQUIRE(AutoSaveController::sanitizeProjectStem("") == "untitled");
    REQUIRE(AutoSaveController::sanitizeProjectStem("/tmp/my song.leeos") == "my_song");
    // Schema v3 folder-based project uses parent folder name instead of generic "project"
    REQUIRE(AutoSaveController::sanitizeProjectStem("/tmp/beats/trap_140/project.leeos") == "trap_140");

    AutoSaveController ctrl(tmp.dir / "autosave.json", snapsDir);
    ctrl.setMaxSnapshots(3, false);

    const int64_t fixedEpoch = 1700000000;
    const auto p1 = ctrl.makeSnapshotPath("", fixedEpoch);
    {
        std::ofstream(p1) << "{}";
    }
    const auto p2 = ctrl.makeSnapshotPath("", fixedEpoch);
    REQUIRE(p2 != p1);
    REQUIRE(p2.filename().string().find("-2.leeos") != std::string::npos);

    // Ignore non-.leeos files during listing and pruning
    const auto noteFile = snapsDir / "keep_me.txt";
    {
        std::ofstream(noteFile) << "do not prune";
    }

    auto baseTime = std::filesystem::file_time_type::clock::now() - std::chrono::seconds(60);
    std::filesystem::remove(p1);
    for (int i = 0; i < 5; ++i)
    {
        const auto f = snapsDir / ("untitled-20270101-00000" + std::to_string(i) + ".leeos");
        std::ofstream(f) << "{}";
        std::filesystem::last_write_time(f, baseTime + std::chrono::seconds(i * 5));
    }

    const int removed = ctrl.pruneOldSnapshots();
    REQUIRE(removed == 2);
    const auto remaining = ctrl.listSnapshots();
    REQUIRE(remaining.size() == 3);
    REQUIRE(std::filesystem::exists(noteFile));
    // Newest first
    REQUIRE(remaining.front().filename == "untitled-20270101-000004.leeos");
    REQUIRE(remaining.back().filename == "untitled-20270101-000002.leeos");
}

TEST_CASE("CommandParser parses :autosave commands and rejects invalid args", "[autosave][parser]")
{
    REQUIRE(std::holds_alternative<cmd::ShowAutoSaveStatus>(*CommandParser::parse("autosave").command));
    REQUIRE(std::holds_alternative<cmd::ShowAutoSaveStatus>(*CommandParser::parse("autosave status").command));

    {
        auto r = CommandParser::parse("autosave on");
        REQUIRE(r.ok());
        REQUIRE(std::get<cmd::SetAutoSaveEnabled>(*r.command).enabled == true);
    }
    {
        auto r = CommandParser::parse("autosave off");
        REQUIRE(r.ok());
        REQUIRE(std::get<cmd::SetAutoSaveEnabled>(*r.command).enabled == false);
    }
    {
        auto r = CommandParser::parse("autosave interval 30");
        REQUIRE(r.ok());
        REQUIRE(std::get<cmd::SetAutoSaveInterval>(*r.command).seconds == 30);
    }
    REQUIRE(std::holds_alternative<cmd::ListAutoSaves>(*CommandParser::parse("autosave list").command));
    {
        auto r = CommandParser::parse("autosave recover");
        REQUIRE(r.ok());
        REQUIRE(std::get<cmd::RecoverAutoSave>(*r.command).index == 1);
    }
    {
        auto r = CommandParser::parse("autosave recover 3");
        REQUIRE(r.ok());
        REQUIRE(std::get<cmd::RecoverAutoSave>(*r.command).index == 3);
    }

    REQUIRE_FALSE(CommandParser::parse("autosave interval 4").ok());
    REQUIRE_FALSE(CommandParser::parse("autosave interval 3601").ok());
    REQUIRE_FALSE(CommandParser::parse("autosave interval abc").ok());
    REQUIRE_FALSE(CommandParser::parse("autosave recover 0").ok());
    REQUIRE_FALSE(CommandParser::parse("autosave bogus").ok());
}

TEST_CASE("ProjectState phantom autosave writes valid snapshots without touching currentProjectPath_", "[autosave][integration]")
{
    AutoSaveTempDir tmp("integration");
    const auto cfgPath = tmp.dir / "autosave.json";
    const auto snapsDir = tmp.dir / "autosaves";

    int64_t fakeNow = 1000;
    HeadlessRig rig;
    rig.state.configureAutoSave(cfgPath, snapsDir);
    rig.state.autoSaveController().setClockForTest([&fakeNow]() { return fakeNow; });

    // Clean initial state should not write
    fakeNow = 1200;
    REQUIRE_FALSE(rig.state.pollAutoSave());
    REQUIRE(rig.state.autoSaveController().listSnapshots().empty());

    // Untitled project mutation -> writes untitled-*.leeos after interval
    rig.state.applyCommand(cmd::SetBpm{138.0});
    REQUIRE(rig.state.isDirtySinceAutoSave());
    REQUIRE(rig.state.currentProjectPath().empty());
    REQUIRE_FALSE(rig.state.pollAutoSave());

    fakeNow = 1260;
    REQUIRE(rig.state.pollAutoSave());
    REQUIRE_FALSE(rig.state.isDirtySinceAutoSave());
    REQUIRE(rig.state.currentProjectPath().empty());

    // Verify no schema v3 subfolders were created inside autosaves/
    REQUIRE_FALSE(std::filesystem::exists(snapsDir / "samples"));
    REQUIRE_FALSE(std::filesystem::exists(snapsDir / "recordings"));
    REQUIRE_FALSE(std::filesystem::exists(snapsDir / "exports"));
    REQUIRE_FALSE(std::filesystem::exists(snapsDir / "backups"));

    const auto snapsAfterUntitled = rig.state.autoSaveController().listSnapshots();
    REQUIRE(snapsAfterUntitled.size() == 1);
    REQUIRE(snapsAfterUntitled.front().filename.rfind("untitled-", 0) == 0);
    const auto loadedUntitled = ProjectSerializer::loadFromFile(snapsAfterUntitled.front().path.string());
    REQUIRE(loadedUntitled.ok());
    REQUIRE(loadedUntitled.snapshot->bpm == Catch::Approx(138.0));

    // Unchanged state skips redundant write
    fakeNow = 1400;
    REQUIRE_FALSE(rig.state.pollAutoSave());
    REQUIRE(rig.state.autoSaveController().listSnapshots().size() == 1);

    // Save project explicitly -> resets dirty gate and sets currentProjectPath_
    const auto projectFolder = tmp.dir / "my_track";
    const auto savedRes = rig.state.saveToFile(projectFolder.string());
    REQUIRE(savedRes.ok);
    const std::string savedPath = rig.state.currentProjectPath();
    REQUIRE_FALSE(rig.state.isDirtySinceAutoSave());
    fakeNow = 1500;
    REQUIRE_FALSE(rig.state.pollAutoSave());

    // Shift earlier untitled snapshot mtime back so coarse-grained filesystems
    // deterministically order the subsequent saved-project snapshot as newest.
    std::filesystem::last_write_time(
        snapsAfterUntitled.front().path,
        std::filesystem::last_write_time(snapsAfterUntitled.front().path) - std::chrono::seconds(5));

    // Modify saved project -> phantom autosave leaves currentProjectPath_ untouched
    rig.state.applyCommand(cmd::SetBpm{152.0});
    fakeNow = 1560;
    REQUIRE(rig.state.pollAutoSave());
    REQUIRE(rig.state.currentProjectPath() == savedPath);

    const auto savedFromDisk = ProjectSerializer::loadFromFile(savedPath);
    REQUIRE(savedFromDisk.ok());
    REQUIRE(savedFromDisk.snapshot->bpm == Catch::Approx(138.0));

    const auto snapsAfterSaved = rig.state.autoSaveController().listSnapshots();
    REQUIRE(snapsAfterSaved.size() == 2);
    REQUIRE(snapsAfterSaved.front().filename.rfind("my_track-", 0) == 0);
    const auto latestSnap = ProjectSerializer::loadFromFile(snapsAfterSaved.front().path.string());
    REQUIRE(latestSnap.ok());
    REQUIRE(latestSnap.snapshot->bpm == Catch::Approx(152.0));
}

TEST_CASE("ProjectState autosave obeys :autosave commands, persistence, deferral, retention, and recovery", "[autosave][integration]")
{
    AutoSaveTempDir tmp("commands");
    const auto cfgPath = tmp.dir / "autosave.json";
    const auto snapsDir = tmp.dir / "autosaves";

    int64_t fakeNow = 0;
    HeadlessRig rig;
    rig.state.configureAutoSave(cfgPath, snapsDir);
    rig.state.autoSaveController().setClockForTest([&fakeNow]() { return fakeNow; });

    // Disable -> no write even when dirty and past interval
    rig.state.applyCommand(cmd::SetAutoSaveEnabled{false});
    rig.state.applyCommand(cmd::SetBpm{144.0});
    fakeNow = 120;
    REQUIRE_FALSE(rig.state.pollAutoSave());

    // Re-enable and change interval to 15s
    rig.state.applyCommand(cmd::SetAutoSaveEnabled{true});
    rig.state.applyCommand(cmd::SetAutoSaveInterval{15});

    // Defer during active export
    rig.state.setExportingForTest(true);
    fakeNow = 150;
    REQUIRE_FALSE(rig.state.pollAutoSave());
    REQUIRE(rig.state.isDirtySinceAutoSave());
    rig.state.setExportingForTest(false);

    // Defer during active recording
    const auto recPath = (tmp.dir / "rec_test.wav").string();
    REQUIRE(rig.state.startRecording(recPath, /*spawnWriterThread=*/false));
    fakeNow = 155;
    REQUIRE_FALSE(rig.state.pollAutoSave());
    REQUIRE(rig.state.isDirtySinceAutoSave());
    rig.state.stopRecordingAndImportClip();

    // Now not busy -> writes snapshot
    fakeNow = 160;
    REQUIRE(rig.state.pollAutoSave());
    REQUIRE(rig.state.autoSaveController().listSnapshots().size() == 1);

    // Verify persistence across a fresh ProjectState instance and no startup popup
    {
        HeadlessRig restarted;
        restarted.state.configureAutoSave(cfgPath, snapsDir);
        REQUIRE(restarted.state.autoSaveController().config().enabled == true);
        REQUIRE(restarted.state.autoSaveController().config().intervalSeconds == 15);
        REQUIRE_FALSE(restarted.state.consumeFileDialogRequest().has_value());

        restarted.state.applyCommand(cmd::ListAutoSaves{});
        REQUIRE(restarted.state.lastStatusMessage().find("Autosaves (1):") != std::string::npos);

        restarted.state.applyCommand(cmd::RecoverAutoSave{1});
        REQUIRE(restarted.state.bpm() == Catch::Approx(144.0));
        REQUIRE(restarted.state.currentProjectPath().empty());
        REQUIRE(restarted.state.lastError().empty());
    }

    // Verify bounded retention enforces default cap of 10 snapshots
    for (int i = 0; i < 13; ++i)
    {
        rig.state.applyCommand(cmd::SetBpm{100.0 + i});
        fakeNow += 20;
        REQUIRE(rig.state.pollAutoSave());
    }
    REQUIRE(rig.state.autoSaveController().listSnapshots().size() == 10);
}
