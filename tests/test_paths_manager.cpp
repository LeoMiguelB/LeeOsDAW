#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
#include "model/CommandParser.h"
#include "model/ModalInputRouter.h"
#include "model/PathsManagerModel.h"
#include "model/PluginCatalog.h"
#include "model/ProjectState.h"
#include "model/SamplePickerModel.h"

#include <juce_core/juce_core.h>

#include <filesystem>
#include <fstream>

using namespace leeos;

namespace
{

struct TempDirGuard
{
    std::filesystem::path dir;
    explicit TempDirGuard(const std::string& name)
        : dir(std::filesystem::temp_directory_path() / ("leeos_test_paths_" + name))
    {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
    }
    ~TempDirGuard()
    {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

TEST_CASE("PathsManagerModel persists paths.json, merges defaults, and rejects default deletion", "[paths][model]")
{
    TempDirGuard tmp("roundtrip");
    const auto pathsJson = tmp.dir / "paths.json";

    {
        PathsManagerModel model(pathsJson, {}, {"/def/clap", "/def/vst3"});
        REQUIRE(model.pluginPaths().size() == 2);
        CHECK(model.pluginPaths()[0].isDefault);
        CHECK(model.pluginPaths()[0].enabled);

        // Cannot delete default
        const auto delDef = model.removePluginPath(0);
        CHECK_FALSE(delDef.ok);
        CHECK(delDef.message.find("Space") != std::string::npos);

        // Toggle default off
        const auto tog = model.togglePluginPath(0);
        CHECK(tog.ok);
        CHECK_FALSE(model.pluginPaths()[0].enabled);

        // Add custom (deduplicated)
        CHECK(model.addPluginPath("/custom/plugins").ok);
        CHECK(model.addPluginPath("/custom/plugins/").ok);
        CHECK(model.pluginPaths().size() == 3);

        CHECK(model.addSampleRoot("/samples/drums").ok);
        CHECK(model.setRecordingsDir("/rec/dir").ok);
        CHECK(model.setExportDir("/exp/dir").ok);
    }

    // Reload from disk
    PathsManagerModel reloaded(pathsJson, {}, {"/def/clap", "/def/vst3"});
    REQUIRE(reloaded.pluginPaths().size() == 3);
    CHECK(reloaded.pluginPaths()[0].path == "/def/clap");
    CHECK_FALSE(reloaded.pluginPaths()[0].enabled);
    CHECK(reloaded.pluginPaths()[1].enabled);
    CHECK(reloaded.pluginPaths()[2].path == "/custom/plugins");
    CHECK_FALSE(reloaded.pluginPaths()[2].isDefault);

    auto enabled = reloaded.enabledPluginPaths();
    REQUIRE(enabled.size() == 2);
    CHECK(enabled[0] == "/def/vst3");
    CHECK(enabled[1] == "/custom/plugins");

    REQUIRE(reloaded.sampleRoots().size() == 1);
    CHECK(reloaded.sampleRoots()[0] == "/samples/drums");
    CHECK(reloaded.recordingsDir() == "/rec/dir");
    CHECK(reloaded.exportDir() == "/exp/dir");

    // Delete custom succeeds
    CHECK(reloaded.removePluginPath(2).ok);
    CHECK(reloaded.pluginPaths().size() == 2);
}

TEST_CASE("PathsManagerModel migrates legacy browser_roots.json non-destructively", "[paths][migration]")
{
    TempDirGuard tmp("migration");
    const auto legacy = tmp.dir / "browser_roots.json";
    const auto pathsJson = tmp.dir / "paths.json";

    {
        std::ofstream ofs(legacy);
        ofs << R"({"roots":["/legacy/kicks","/legacy/snares"]})";
    }

    PathsManagerModel model(pathsJson, legacy, {"/def/clap"});
    REQUIRE(model.sampleRoots().size() == 2);
    CHECK(model.sampleRoots()[0] == "/legacy/kicks");
    CHECK(model.sampleRoots()[1] == "/legacy/snares");
    CHECK(std::filesystem::exists(legacy));
    CHECK(std::filesystem::exists(pathsJson));
}

TEST_CASE("PluginCatalog clearBlacklist empties quarantine and re-probes", "[plugins][blacklist]")
{
    TempDirGuard tmp("blacklist");
    const auto cacheFile = tmp.dir / "cache.json";
    const auto blFile = tmp.dir / "blacklist.json";
    const auto fakePlugin = tmp.dir / "flaky.clap";
    { std::ofstream ofs(fakePlugin); ofs << "fake"; }

    auto scanner = std::make_unique<MockPluginScanner>();
    auto* scannerPtr = scanner.get();
    ScanProbeResult crashRes;
    crashRes.crashed = true;
    crashRes.error = "simulated crash";
    scannerPtr->setProbeResult(fakePlugin.string(), crashRes);

    PluginCatalog catalog(cacheFile, blFile, std::move(scanner));
    auto res1 = catalog.probeSingle(fakePlugin.string(), PluginFormat::Clap);
    CHECK(res1.crashed);
    CHECK(catalog.isBlacklisted(fakePlugin.string()));

    catalog.clearBlacklist();
    CHECK_FALSE(catalog.isBlacklisted(fakePlugin.string()));

    ScanProbeResult okRes;
    okRes.ok = true;
    PluginDescriptor d;
    d.id = "flaky.id";
    d.name = "Flaky";
    d.path = fakePlugin.string();
    d.format = PluginFormat::Clap;
    okRes.plugins.push_back(d);
    scannerPtr->setProbeResult(fakePlugin.string(), okRes);

    auto res2 = catalog.probeSingle(fakePlugin.string(), PluginFormat::Clap);
    CHECK(res2.ok);
    CHECK_FALSE(catalog.isBlacklisted(fakePlugin.string()));
}

TEST_CASE("SamplePickerModel DirectorySelect mode navigates and confirms directories", "[picker][dir]")
{
    TempDirGuard tmp("dirpicker");
    const auto subA = tmp.dir / "alpha";
    const auto subB = tmp.dir / "beta";
    std::filesystem::create_directories(subA);
    std::filesystem::create_directories(subB);
    { std::ofstream ofs(tmp.dir / "ignore_me.wav"); ofs << "wav"; }

    SamplePickerModel picker;
    picker.openForDirectory(DirectoryPickPurpose::AddPluginPath, {}, tmp.dir.string());
    REQUIRE(picker.isDirectorySelectMode());
    REQUIRE(picker.mode() == SamplePickerMode::Tree);

    // Expect ../, ./, alpha/, beta/ (no .wav file)
    REQUIRE(picker.rows().size() == 4);
    CHECK(picker.rows()[0].isParentDir);
    CHECK(picker.rows()[1].isCurrentDir);
    CHECK(picker.rows()[2].displayName == "alpha/");
    CHECK(picker.rows()[3].displayName == "beta/");

    // Enter on ./ confirms current dir
    picker.selectRow(1);
    KeyInput ent;
    ent.isEnter = true;
    auto resCur = picker.handleKey(ent);
    CHECK(resCur.closeModal);
    CHECK(resCur.confirmedDirectory == tmp.dir.string());

    // Space on alpha/ confirms alpha directly
    picker.openForDirectory(DirectoryPickPurpose::AddPluginPath, {}, tmp.dir.string());
    picker.selectRow(2);
    KeyInput sp;
    sp.isSpace = true;
    auto resSub = picker.handleKey(sp);
    CHECK(resSub.closeModal);
    CHECK(resSub.confirmedDirectory == subA.string());

    // Ctrl-o requests OS folder dialog
    picker.openForDirectory(DirectoryPickPurpose::AddPluginPath, {}, tmp.dir.string());
    KeyInput ctrlO;
    ctrlO.ctrl = true;
    ctrlO.ch = 'o';
    auto resOs = picker.handleKey(ctrlO);
    CHECK(resOs.openOsFolderDialog);
}

TEST_CASE("CommandParser and ModalInputRouter handle :paths, :pluginpaths, :scan!, :browser!", "[parser][router]")
{
    auto p1 = CommandParser::parse(":paths");
    REQUIRE(p1.command.has_value());
    CHECK(std::holds_alternative<cmd::OpenPathsManager>(*p1.command));

    auto p2 = CommandParser::parse(":pluginpaths add /opt/my-plugins");
    REQUIRE(p2.command.has_value());
    CHECK(std::get<cmd::AddPluginPath>(*p2.command).directory == "/opt/my-plugins");

    auto p3 = CommandParser::parse(":pluginpaths toggle 1");
    REQUIRE(p3.command.has_value());
    CHECK(std::get<cmd::TogglePluginPath>(*p3.command).index == 0);

    auto p4 = CommandParser::parse(":pluginpaths rm 2");
    REQUIRE(p4.command.has_value());
    CHECK(std::get<cmd::RemovePluginPath>(*p4.command).index == 1);

    auto p5 = CommandParser::parse(":scan!");
    REQUIRE(p5.command.has_value());
    CHECK(std::get<cmd::OpenDirectoryPicker>(*p5.command).purpose
          == static_cast<int>(DirectoryPickPurpose::ScanPluginDir));

    auto p6 = CommandParser::parse(":browser!");
    REQUIRE(p6.command.has_value());
    CHECK(std::get<cmd::OpenDirectoryPicker>(*p6.command).purpose
          == static_cast<int>(DirectoryPickPurpose::OpenBrowserDir));

    auto p7 = CommandParser::parse(":roots add");
    REQUIRE(p7.command.has_value());
    CHECK(std::holds_alternative<cmd::OpenDirectoryPicker>(*p7.command));

    ModalInputRouter router;
    router.openPathsManager();
    CHECK(router.mode() == InputMode::PathsManager);
    CHECK(std::string(inputModeName(router.mode())) == "PATHS");

    GridContext ctx;
    KeyInput jKey;
    jKey.ch = 'j';
    auto leaked = router.handleKey(jKey, ctx);
    CHECK(leaked.empty());

    KeyInput esc;
    esc.isEscape = true;
    router.handleKey(esc, ctx);
    CHECK(router.mode() == InputMode::Normal);
}

TEST_CASE("ProjectState :scan <dir> auto-saves and :scan scans only enabled paths", "[paths][state]")
{
    TempDirGuard tmp("state_scan");
    AudioEngine engine;
    engine.prepareToPlay(44100.0, 256);
    SampleLoader loader;
    ProjectState state(engine, loader);

    state.setPathsFilePath(tmp.dir / "paths.json", {}, {"/def/a", "/def/b"});
    state.pathsManager().togglePluginPath(0); // disable /def/a

    std::vector<std::string> scanned;
    state.setPluginScanCallback([&](const std::string& dir) -> std::string {
        scanned.push_back(dir);
        return "ok";
    });

    state.applyCommand(cmd::ScanPlugins{"/custom/clap"});
    REQUIRE(scanned.size() == 1);
    CHECK(scanned[0] == "/custom/clap");

    scanned.clear();
    state.applyCommand(cmd::ScanPlugins{});
    REQUIRE(scanned.size() == 2);
    CHECK(scanned[0] == "/def/b");
    CHECK(scanned[1] == "/custom/clap");
}
