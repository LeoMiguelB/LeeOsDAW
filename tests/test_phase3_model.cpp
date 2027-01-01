#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
#include "engine/TestPluginNode.h"
#include "model/CommandParser.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectSerializer.h"
#include "model/ProjectState.h"
#include "TestHelpers.h"

#include <cmath>
#include <filesystem>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

using namespace leeos;

namespace
{

std::shared_ptr<IPluginNode> makeP3PluginFactory(const std::string& query, bool isInstrument, std::string& outError)
{
    if (isInstrument || query.find("Synth") != std::string::npos)
        return std::make_shared<TestPluginNode>(TestPluginMode::Synth, "LeadSynth", 0);
    if (query.find("512") != std::string::npos || query.find("Delay") != std::string::npos)
        return std::make_shared<TestPluginNode>(TestPluginMode::Effect, "DelayFX512", 512);
    outError = "Not found: " + query;
    return nullptr;
}

std::vector<float> renderBlocks(AudioEngine& engine, int frames)
{
    std::vector<float> outL(static_cast<std::size_t>(frames), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(frames), 0.0f);
    for (int off = 0; off < frames; off += 128)
    {
        const int n = std::min(128, frames - off);
        engine.processBlock(outL.data() + off, outR.data() + off, n);
    }
    return outL;
}

} // namespace

TEST_CASE("Schema v2 save/reload preserves multi-pattern Song, Stretch, parallel sends, and nulls < -120 dBFS", "[phase3][serializer][state]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase3_model_test";
    std::filesystem::create_directories(tempDir);
    const auto projPath = (tempDir / "song_v2.leeos").string();
    const auto expPath = (tempDir / "bounce32f.wav").string();

    std::vector<float> audioBefore;
    {
        AudioEngine engine;
        engine.prepareToPlay(48000.0, 512);
        SampleLoader loader(std::make_unique<ManualSampleExecutor>());
        ProjectState state(engine, loader, true);
        state.setPluginFactory(makeP3PluginFactory);

        state.applyCommand(cmd::SetBpm{128.0});
        state.applyCommand(cmd::LoadInstrumentPlugin{0, "LeadSynth"});
        state.applyCommand(cmd::AppendFxPlugin{CommandTarget{TargetKind::MixerInsert, 5}, "DelayFX512"});
        state.applyCommand(cmd::AddMixerSend{1, 5, -6.0f, SendTapPoint::PostFader});

        // Pattern 1: C4 note; Pattern 2: G4 note
        state.applyCommand(cmd::TogglePianoRollNote{0, 0, 60, 480, 0.9f});
        state.applyCommand(cmd::SelectPattern{1, "Chorus"});
        state.applyCommand(cmd::TogglePianoRollNote{0, 0, 67, 480, 0.9f});

        // Arrange Pattern 1 at bar 1, Pattern 2 at bar 2, switch to Song mode
        state.applyCommand(cmd::TogglePlaylistClip{0, 0, kTicksPerBar, 0});
        state.applyCommand(cmd::TogglePlaylistClip{0, kTicksPerBar, kTicksPerBar, 1});
        state.applyCommand(cmd::SetTransportMode{TransportMode::Song, false});

        REQUIRE(state.saveToFile(projPath).ok);

        // Also test :export 32f directly from ProjectState!
        const auto expRes = state.exportToWav(expPath, ExportFormat::Wav32Float);
        REQUIRE(expRes.ok);
        REQUIRE(std::filesystem::exists(expPath));

        state.applyCommand(cmd::TogglePlay{});
        audioBefore = renderBlocks(engine, 24000);
    }

    // Reload into fresh engine & ProjectState -> bit-identical audio
    std::vector<float> audioAfter;
    {
        AudioEngine engine;
        engine.prepareToPlay(48000.0, 512);
        SampleLoader loader(std::make_unique<ManualSampleExecutor>());
        ProjectState state(engine, loader, true);
        state.setPluginFactory(makeP3PluginFactory);

        REQUIRE(state.loadFromFile(projPath).ok());
        REQUIRE(state.transportMode() == TransportMode::Song);
        REQUIRE(state.patterns().size() == 2);
        REQUIRE(state.playlist().clips().size() == 2);

        state.applyCommand(cmd::TogglePlay{});
        audioAfter = renderBlocks(engine, 24000);
    }

    float maxDiff = 0.0f;
    float peak = 0.0f;
    for (std::size_t i = 0; i < audioBefore.size(); ++i)
    {
        maxDiff = std::max(maxDiff, std::abs(audioBefore[i] - audioAfter[i]));
        peak = std::max(peak, std::abs(audioBefore[i]));
    }
    REQUIRE(peak > 0.01f);
    REQUIRE(maxDiff < 1e-6f);

    // Schema v1 backward-compatibility check
    const std::string v1Json = R"({"schemaVersion":1,"bpm":130,"patternLength":16,"channels":[{"name":"Kick","samplePath":"","stepMask":"17","gainDb":0,"pan":0,"pitchSemitones":0,"mute":false,"solo":false,"cutSelf":false,"targetInsert":1,"notes":[]}],"mixerNodes":[],"mixerEdges":[{"fromNode":1,"toNode":0}]})";
    const auto v1Res = ProjectSerializer::fromJsonString(v1Json);
    REQUIRE(v1Res.ok());
    REQUIRE(v1Res.snapshot->patterns.size() == 1);
    REQUIRE(v1Res.snapshot->patterns[0].channelSteps[0] == 17ULL);
    REQUIRE(v1Res.snapshot->mixerEdges[0].sendGainLinear == Catch::Approx(1.0f));
    REQUIRE(v1Res.snapshot->mixerEdges[0].tapPoint == SendTapPoint::PostFader);

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("CommandParser and ModalInputRouter Phase 3 grammar and 100,000-keystroke fuzz across 5 panes", "[phase3][vim][fuzz]")
{
    REQUIRE(std::holds_alternative<cmd::SelectPattern>(*CommandParser::parse(":pat 2 Verse").command));
    REQUIRE(std::holds_alternative<cmd::SetTransportMode>(*CommandParser::parse(":mode song").command));
    REQUIRE(std::holds_alternative<cmd::TogglePlaylist>(*CommandParser::parse(":playlist").command));
    REQUIRE(std::holds_alternative<cmd::TogglePlaylistClip>(*CommandParser::parse(":clip pat 1 1 2 4").command));
    const auto audioDefault = CommandParser::parse(":clip audio 2 1 /tmp/a.wav");
    REQUIRE(audioDefault.ok());
    REQUIRE(std::get<cmd::AddAudioClip>(*audioDefault.command).targetInsert == kMasterNodeId);
    const auto audioExplicit = CommandParser::parse(":clip audio 2 1 /tmp/a.wav ins3");
    REQUIRE(audioExplicit.ok());
    REQUIRE(std::get<cmd::AddAudioClip>(*audioExplicit.command).targetInsert == 3);
    REQUIRE(std::holds_alternative<cmd::AddAutomationClip>(*CommandParser::parse(":auto 3 1 4 ins1 0.0 1.0").command));
    REQUIRE(std::holds_alternative<cmd::SetClipStretch>(*CommandParser::parse(":stretch 1 on 1.5 7 120").command));
    REQUIRE(std::holds_alternative<cmd::AddMixerSend>(*CommandParser::parse(":send ins1 ins5 -6 pre").command));
    REQUIRE(std::holds_alternative<cmd::AddMixerSend>(*CommandParser::parse(":sidechain ins1 ins4").command));
    REQUIRE(std::holds_alternative<cmd::ArmMixerInsert>(*CommandParser::parse(":arm ins1").command));
    REQUIRE(std::holds_alternative<cmd::ToggleRecording>(*CommandParser::parse(":rec /tmp/take.wav").command));
    REQUIRE(std::holds_alternative<cmd::ExportAudio>(*CommandParser::parse(":export /tmp/mix.wav 16b").command));
    REQUIRE(std::holds_alternative<cmd::SetSandboxMode>(*CommandParser::parse(":sandbox per-plugin").command));
    REQUIRE(std::holds_alternative<cmd::ReloadPlugin>(*CommandParser::parse(":reload").command));

    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;
    ctx.pianoRollVisible = true;
    ctx.browserVisible = true;
    ctx.playlistVisible = true;
    ctx.browserItemCount = 8;

    // Test ga and Ctrl-t (FL Studio-style QWERTY Piano toggle)
    router.handleKey(KeyInput{'g'}, ctx);
    auto gaCmds = router.handleKey(KeyInput{'a'}, ctx);
    REQUIRE(std::holds_alternative<cmd::TogglePlaylist>(gaCmds[0]));

    router.handleKey(KeyInput{'t', false, false, false, false, false, true}, ctx);
    REQUIRE(router.mode() == InputMode::PlayQwerty);
    auto ctOffCmds = router.handleKey(KeyInput{'t', false, false, false, false, false, true}, ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(ctOffCmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::AllNotesOff>(ctOffCmds[0]));

    // 100,000-keystroke deterministic fuzz across all 5 panes & 6 modes
    std::mt19937 rng(2026);
    const char chars[] = "hjklvydxpuiP:gbao/S<>-=[]QK0123456789wrtm";
    for (int i = 0; i < 100000; ++i)
    {
        KeyInput k;
        const int r = static_cast<int>(rng() % 100);
        if (r < 6) k.isEscape = true;
        else if (r < 12) k.isEnter = true;
        else if (r < 16) k.isBackspace = true;
        else if (r < 22) k.isSpace = true;
        else
        {
            k.ch = chars[rng() % (sizeof(chars) - 1)];
            k.ctrl = (rng() % 8 == 0);
            k.shift = (rng() % 8 == 0);
        }

        (void)router.handleKey(k, ctx);
        const auto cur = router.cursor();
        REQUIRE(cur.playlistTrack >= 0);
        REQUIRE(cur.playlistTrack < kMaxPlaylistTracks);
        REQUIRE(cur.playlistTick >= 0);
        REQUIRE(cur.channel >= 0);
        REQUIRE(cur.channel < ctx.numChannels);
    }
}

TEST_CASE(":fit <bars> parses cleanly and rejects out-of-range values", "[phase3][parser][stretch]")
{
    auto ok = CommandParser::parse(":fit 2.5");
    REQUIRE(ok.command.has_value());
    REQUIRE(std::holds_alternative<cmd::FitAudioClipBars>(*ok.command));
    REQUIRE(std::get<cmd::FitAudioClipBars>(*ok.command).targetBars == Catch::Approx(2.5));

    auto okMin = CommandParser::parse(":fit 0.125");
    REQUIRE(okMin.command.has_value());
    auto okMax = CommandParser::parse(":fit 256");
    REQUIRE(okMax.command.has_value());

    REQUIRE_FALSE(CommandParser::parse(":fit").command.has_value());
    REQUIRE_FALSE(CommandParser::parse(":fit 0").command.has_value());
    REQUIRE_FALSE(CommandParser::parse(":fit 300").command.has_value());
    REQUIRE_FALSE(CommandParser::parse(":fit abc").command.has_value());
}

TEST_CASE("ProjectState Playlist Stretch Toggle, direct stretch, :fit, and BPM-lock undo", "[phase3][state][stretch]")
{
    AudioEngine engine;
    SampleLoader loader;
    ProjectState state(engine, loader);

    PlaylistClip audio;
    audio.kind = PlaylistClipKind::Audio;
    audio.trackIndex = 0;
    audio.startTick = 0;
    audio.durationTicks = kTicksPerBar * 2;
    audio.pitchSemitones = -2.0f;
    audio.originalBpm = 0.0;
    const uint32_t id = state.playlistMutable().addClip(audio);

    CursorPos cur;
    cur.playlistTrack = 0;
    cur.playlistTick = 0;
    state.setFocusedCursorForReload(cur);

    // Default stretch mode is OFF: ResizePlaylistClip trims without enabling stretch
    REQUIRE_FALSE(state.playlistStretchMode());
    state.applyCommand(cmd::ResizePlaylistClip{0, 0, kTicksPerBar});
    {
        const auto* c = state.playlist().findClipById(id);
        REQUIRE(c != nullptr);
        REQUIRE(c->durationTicks == kTicksPerBar * 3);
        REQUIRE_FALSE(c->stretchEnabled);
    }

    // Toggle stretch mode ON: ResizePlaylistClip stretches Audio clip
    state.applyCommand(cmd::TogglePlaylistStretchMode{});
    REQUIRE(state.playlistStretchMode());
    state.applyCommand(cmd::ResizePlaylistClip{0, 0, kTicksPerBar * 3});
    {
        const auto* c = state.playlist().findClipById(id);
        REQUIRE(c != nullptr);
        REQUIRE(c->stretchEnabled);
        REQUIRE(c->stretchRatio == Catch::Approx(2.0f));
        REQUIRE(c->pitchSemitones == Catch::Approx(-2.0f));
        REQUIRE(c->originalBpm == Catch::Approx(120.0));
    }

    // Undo restores pre-stretch duration & state
    state.undo();
    {
        const auto* c = state.playlist().findClipById(id);
        REQUIRE(c != nullptr);
        REQUIRE(c->durationTicks == kTicksPerBar * 3);
        REQUIRE_FALSE(c->stretchEnabled);
    }

    // :fit 4 works even when stretch mode is OFF
    state.applyCommand(cmd::TogglePlaylistStretchMode{});
    REQUIRE_FALSE(state.playlistStretchMode());
    state.applyCommand(cmd::FitAudioClipBars{4.0});
    {
        const auto* c = state.playlist().findClipById(id);
        REQUIRE(c != nullptr);
        REQUIRE(c->stretchEnabled);
        REQUIRE(c->durationTicks == kTicksPerBar * 4);
        REQUIRE(c->originalBpm == Catch::Approx(120.0));
    }

    // Subsequent :bpm change preserves stamped originalBpm
    state.applyCommand(cmd::SetBpm{140.0});
    REQUIRE(state.playlist().findClipById(id)->originalBpm == Catch::Approx(120.0));
}

TEST_CASE("ProjectSerializer persists isStepOneShot and migrates legacy v1/v2 stepMask without duplicates",
          "[serializer][unified]")
{
    using namespace leeos;

    // 1. Legacy v1 JSON with stepMask=5 (steps 0 and 2) and an existing note at (0, 60) ->
    //    must migrate step 2 into isStepOneShot without duplicating (0, 60).
    const std::string legacyV1 =
        R"({"schemaVersion":1,"bpm":128,"patternLength":16,"channels":[)"
        R"({"name":"Kick","samplePath":"","stepMask":"5","gainDb":0,"pan":0,"pitchSemitones":0,)"
        R"("mute":false,"solo":false,"cutSelf":false,"targetInsert":1,)"
        R"("notes":[{"id":1,"startTick":0,"durationTicks":480,"midiNote":60,"velocity":0.9,"isSlide":false}]}],)"
        R"("mixerNodes":[],"mixerEdges":[{"fromNode":1,"toNode":0}]})";

    const auto res = ProjectSerializer::fromJsonString(legacyV1);
    REQUIRE(res.ok());
    REQUIRE(res.snapshot->channels.size() == 1u);
    const auto& ch = res.snapshot->channels[0];
    REQUIRE(ch.notes.size() == 2u);
    // Existing note at tick 0 preserved (not duplicated)
    bool foundExisting = false;
    bool foundMigrated = false;
    for (const auto& n : ch.notes)
    {
        if (n.startTick == 0 && n.midiNote == 60 && n.durationTicks == 480 && !n.isStepOneShot)
            foundExisting = true;
        if (n.startTick == 480 && n.midiNote == 60 && n.durationTicks == 240 && n.isStepOneShot)
            foundMigrated = true;
    }
    REQUIRE(foundExisting);
    REQUIRE(foundMigrated);
    REQUIRE(ch.stepMask == 5ULL);

    // 2. Round-trip preserves isStepOneShot on both channel and pattern notes
    const std::string jsonOut = ProjectSerializer::toJsonString(*res.snapshot);
    REQUIRE(jsonOut.find("isStepOneShot") != std::string::npos);
    const auto rt = ProjectSerializer::fromJsonString(jsonOut);
    REQUIRE(rt.ok());
    REQUIRE(rt.snapshot->channels[0].notes.size() == 2u);
    REQUIRE(rt.snapshot->patterns.size() == 1u);
    REQUIRE(rt.snapshot->patterns[0].channelPianoRolls[0].notes().size() == 2u);
    int oneShotCount = 0;
    for (const auto& n : rt.snapshot->patterns[0].channelPianoRolls[0].notes())
        if (n.isStepOneShot)
            ++oneShotCount;
    REQUIRE(oneShotCount == 1);
}

TEST_CASE("ProjectState SetBpm updates unstretched audio clip durationTicks and FitAudioClipBars computes true stretchRatio",
          "[phase3][state][stretch][bpm]")
{
    constexpr double kSr = 48000.0;
    constexpr int kLoopSeconds = 8;
    constexpr int kFrames = static_cast<int>(kSr) * kLoopSeconds;

    SampleData sample;
    sample.sampleRate = kSr;
    sample.numFrames = kFrames;
    sample.left.resize(static_cast<std::size_t>(kFrames));
    sample.right.resize(static_cast<std::size_t>(kFrames));
    for (int i = 0; i < kFrames; ++i)
    {
        const float v = 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 220.0 * static_cast<double>(i) / kSr));
        sample.left[static_cast<std::size_t>(i)] = v;
        sample.right[static_cast<std::size_t>(i)] = v;
    }

    AudioEngine engine;
    engine.prepareToPlay(kSr, 512);
    SampleLoader loader;
    ProjectState state(engine, loader);
    state.applyCommand(cmd::SetBpm{120.0});

    // Drop 8.0 s loop at 120 BPM -> 15360 ticks (4 bars)
    PlaylistClip audio;
    audio.kind = PlaylistClipKind::Audio;
    audio.trackIndex = 0;
    audio.startTick = 0;
    audio.durationTicks = kTicksPerBar * 4;
    audio.sample = &sample;
    audio.targetInsert = 1;
    audio.stretchEnabled = false;
    audio.stretchRatio = 1.0f;
    audio.originalBpm = 0.0;
    audio.durationManuallyEdited = false;
    const uint32_t id = state.playlistMutable().addClip(audio);

    CursorPos cur;
    cur.playlistTrack = 0;
    cur.playlistTick = 0;
    state.setFocusedCursorForReload(cur);

    // Lower BPM from 120 -> 80: 8.0 s is now 10240 ticks (2.67 bars)
    state.applyCommand(cmd::SetBpm{80.0});
    {
        const auto* c = state.playlist().findClipById(id);
        REQUIRE(c != nullptr);
        REQUIRE_FALSE(c->stretchEnabled);
        REQUIRE(c->durationTicks == 10240);
    }

    // Fit to 4 bars (15360 ticks) at 80 BPM -> stretchRatio must be 1.5x (not 1.0x), originalBpm = 80
    state.applyCommand(cmd::FitAudioClipBars{4.0});
    {
        const auto* c = state.playlist().findClipById(id);
        REQUIRE(c != nullptr);
        REQUIRE(c->stretchEnabled);
        REQUIRE(c->stretchRatio == Catch::Approx(1.5f).margin(1e-3f));
        REQUIRE(c->originalBpm == Catch::Approx(80.0));
        REQUIRE(c->durationTicks == kTicksPerBar * 4);
    }

    // Render Song mode audio through 4 bars at 80 BPM (12.0 s = 576000 frames) and verify bar 3.75..3.95 is non-silent
    state.applyCommand(cmd::SetTransportMode{TransportMode::Song});
    state.applyCommand(cmd::TogglePlay{});

    constexpr int kTotalFrames = 576000;
    constexpr int kCheckStart = static_cast<int>(kTotalFrames * 0.9375); // bar 3.75
    constexpr int kCheckEnd = static_cast<int>(kTotalFrames * 0.9875);   // bar 3.95
    std::vector<float> bufL(512, 0.0f);
    std::vector<float> bufR(512, 0.0f);
    double sumSq = 0.0;
    int count = 0;
    for (int off = 0; off < kTotalFrames; off += 512)
    {
        const int n = std::min(512, kTotalFrames - off);
        engine.processBlock(bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i)
        {
            const int absIdx = off + i;
            if (absIdx >= kCheckStart && absIdx < kCheckEnd)
            {
                const double v = static_cast<double>(bufL[static_cast<std::size_t>(i)]);
                sumSq += v * v;
                ++count;
            }
        }
    }
    REQUIRE(count > 0);
    const double tailRms = std::sqrt(sumSq / static_cast<double>(count));
    REQUIRE(tailRms > 0.1);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("OfflineExporter reports monotonic progress and respects cancellation", "[phase3][export]")
{
    using namespace leeos;

    const auto tmpDir = std::filesystem::temp_directory_path() / "leeos_export_progress_test";
    std::filesystem::remove_all(tmpDir);
    std::filesystem::create_directories(tmpDir);

    const std::string okPath = (tmpDir / "ok.wav").string();
    const std::string cancelPath = (tmpDir / "cancelled.wav").string();

    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);
    state.setPluginFactory(makeP3PluginFactory);
    state.applyCommand(cmd::SetBpm{120.0});
    state.applyCommand(cmd::LoadInstrumentPlugin{0, "LeadSynth"});
    state.applyCommand(cmd::TogglePianoRollNote{0, 0, 60, 480, 0.9f});

    std::vector<ExportProgress> events;
    const auto resOk = state.exportToWav(okPath, ExportFormat::Wav32Float, [&](const ExportProgress& p) {
        events.push_back(p);
    });
    REQUIRE(resOk.ok);
    REQUIRE(!resOk.cancelled);
    REQUIRE(std::filesystem::exists(okPath));
    REQUIRE(events.size() >= 3);
    REQUIRE(events.front().framesDone == 0);
    REQUIRE(events.back().phase == ExportPhase::WritingWav);
    REQUIRE(events.back().fraction() == Catch::Approx(1.0f));
    for (std::size_t i = 1; i < events.size(); ++i)
        REQUIRE(events[i].framesDone >= events[i - 1].framesDone);

    std::atomic<bool> cancelFlag{false};
    int seenBlocks = 0;
    const auto resCancel = state.exportToWav(
        cancelPath,
        ExportFormat::Wav32Float,
        [&](const ExportProgress& p) {
            if (p.phase == ExportPhase::Rendering && ++seenBlocks >= 2)
                cancelFlag.store(true);
        },
        &cancelFlag);
    REQUIRE(!resCancel.ok);
    REQUIRE(resCancel.cancelled);
    REQUIRE(!std::filesystem::exists(cancelPath));

    std::filesystem::remove_all(tmpDir);
}



