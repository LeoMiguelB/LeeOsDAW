#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
#include "engine/TestPluginNode.h"
#include "model/CommandParser.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectSerializer.h"
#include "model/ProjectState.h"
#include "model/UndoStack.h"
#include "TestHelpers.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <vector>

using namespace leeos;

namespace
{

std::shared_ptr<IPluginNode> makeTestPluginFactory(const std::string& query, bool isInstrument, std::string& outError)
{
    if (query.find("synth") != std::string::npos || query.find("Lead") != std::string::npos || isInstrument)
    {
        if (query.find("missing") != std::string::npos)
        {
            outError = "Plugin not found: " + query;
            return nullptr;
        }
        return std::make_shared<TestPluginNode>(TestPluginMode::Synth, "LeadSynth", 0);
    }
    if (query.find("512") != std::string::npos || query.find("Delay") != std::string::npos || query.find("fx") != std::string::npos)
    {
        return std::make_shared<TestPluginNode>(TestPluginMode::Effect, "DelayFX512", 512);
    }
    outError = "Unknown test plugin: " + query;
    return nullptr;
}

std::vector<float> renderDeterministic(AudioEngine& engine, int frames)
{
    std::vector<float> outL(static_cast<std::size_t>(frames), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(frames), 0.0f);
    int offset = 0;
    while (offset < frames)
    {
        const int chunk = std::min(128, frames - offset);
        engine.processBlock(outL.data() + offset, outR.data() + offset, chunk);
        offset += chunk;
    }
    return outL;
}

} // namespace

TEST_CASE("ProjectState manages plugins, FX bypass/remove, headless params, Piano Roll, and TrashQ retirement", "[phase2][state]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);
    state.setPluginFactory(makeTestPluginFactory);

    std::vector<float> outL(128, 0.0f);
    std::vector<float> outR(128, 0.0f);

    // Process initial plan
    engine.processBlock(outL.data(), outR.data(), 128);
    state.reapTrashQueue();

    // Load instrument plugin on channel 0
    state.applyCommand(cmd::LoadInstrumentPlugin{0, "LeadSynth"});
    REQUIRE(state.channels()[0].instrumentPlugin != nullptr);
    REQUIRE(state.livePluginCount() == 1);

    // Append 512-sample FX plugin on Insert 1
    state.applyCommand(cmd::AppendFxPlugin{CommandTarget{TargetKind::MixerInsert, 1}, "DelayFX512"});
    REQUIRE(state.mixerFxSlots()[1].size() == 1);
    REQUIRE(state.livePluginCount() == 2);

    // Headless parameter update by name and index
    state.applyCommand(cmd::SetPluginParam{CommandTarget{TargetKind::Channel, 0}, 0, "Gain", 0.9f});
    REQUIRE(state.channels()[0].instrumentPlugin->paramInfo(0).currentNormalized == Catch::Approx(0.9f));

    // Toggle Piano Roll note + Slide
    state.applyCommand(cmd::TogglePianoRollNote{0, 0, 60, 480, 0.9f});
    state.applyCommand(cmd::TogglePianoRollNote{0, 240, 72, 240, 0.9f});
    state.applyCommand(cmd::ToggleNoteSlide{0, 240, 72});
    REQUIRE(state.channels()[0].pianoRoll.notes().size() == 2);
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(240, 72)->isSlide == true);

    // Pump audio under RtAllocGuard so engine adopts plan + schedule
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 128);
        REQUIRE(guard.allocations() == 0);
    }

    // Bypass and then remove FX slot
    state.applyCommand(cmd::ToggleFxBypass{CommandTarget{TargetKind::MixerInsert, 1}, 0});
    REQUIRE(state.mixerFxSlots()[1][0].bypassed == true);
    state.applyCommand(cmd::RemoveFxPlugin{CommandTarget{TargetKind::MixerInsert, 1}, 0});
    REQUIRE(state.mixerFxSlots()[1].empty());

    // Pump audio and reap TrashQ: removed FX plugin + old plans + old schedules must be reclaimed!
    engine.processBlock(outL.data(), outR.data(), 128);
    const size_t reaped = state.reapTrashQueue();
    REQUIRE(reaped >= 2);
    REQUIRE(state.livePluginCount() == 1); // Only channel 0's instrument remains
    REQUIRE(state.livePlanCount() == 1);
    REQUIRE(state.liveScheduleCount() == 1);
}

TEST_CASE("UndoStack multi-step undo/redo and bounded 128-entry history", "[phase2][undo]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);

    REQUIRE_FALSE(state.canUndo());
    REQUIRE_FALSE(state.canRedo());

    state.applyCommand(cmd::SetBpm{135.0});
    state.applyCommand(cmd::ToggleStep{0, 0});
    state.applyCommand(cmd::TogglePianoRollNote{0, 0, 64, 240, 0.8f});

    REQUIRE(state.bpm() == Catch::Approx(135.0));
    REQUIRE(state.stepAt(0, 0));
    REQUIRE(state.channels()[0].pianoRoll.notes().size() == 2);

    // Undo note (leaves the unified step one-shot note intact)
    state.applyCommand(cmd::Undo{});
    REQUIRE(state.channels()[0].pianoRoll.notes().size() == 1);
    REQUIRE(state.channels()[0].pianoRoll.notes()[0].isStepOneShot);
    REQUIRE(state.stepAt(0, 0));

    // Undo step
    state.applyCommand(cmd::Undo{});
    REQUIRE(state.channels()[0].pianoRoll.notes().empty());
    REQUIRE_FALSE(state.stepAt(0, 0));
    REQUIRE(state.bpm() == Catch::Approx(135.0));

    // Undo BPM
    state.applyCommand(cmd::Undo{});
    REQUIRE(state.bpm() == Catch::Approx(120.0));
    REQUIRE_FALSE(state.canUndo());

    // Redo all 3
    state.applyCommand(cmd::Redo{});
    REQUIRE(state.bpm() == Catch::Approx(135.0));
    state.applyCommand(cmd::Redo{});
    REQUIRE(state.stepAt(0, 0));
    state.applyCommand(cmd::Redo{});
    REQUIRE(state.channels()[0].pianoRoll.notes().size() == 2);

    // Bounded history check (150 edits -> capped at 128)
    for (int i = 0; i < 150; ++i)
        state.applyCommand(cmd::SetBpm{100.0 + static_cast<double>(i % 50)});

    int undoCount = 0;
    while (state.undo())
        ++undoCount;
    REQUIRE(undoCount == static_cast<int>(UndoStack::kMaxHistory));
}

TEST_CASE("ProjectSerializer save/reload produces bit-exact audio (< -120 dBFS) and preserves state on corrupt file", "[phase2][serializer]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase2_serializer_test";
    std::filesystem::create_directories(tempDir);
    const auto projPath = (tempDir / "test_project.leeos").string();
    const auto badPath = (tempDir / "corrupt.leeos").string();

    std::vector<float> audioBefore;
    {
        AudioEngine engine;
        engine.prepareToPlay(48000.0, 512);
        SampleLoader loader(std::make_unique<ManualSampleExecutor>());
        ProjectState state(engine, loader, true);
        state.setPluginFactory(makeTestPluginFactory);

        state.applyCommand(cmd::SetBpm{128.0});
        state.applyCommand(cmd::LoadInstrumentPlugin{0, "LeadSynth"});
        state.applyCommand(cmd::SetPluginParam{CommandTarget{TargetKind::Channel, 0}, 0, "Gain", 0.85f});
        state.applyCommand(cmd::AppendFxPlugin{CommandTarget{TargetKind::MixerInsert, 1}, "DelayFX512"});
        state.applyCommand(cmd::TogglePianoRollNote{0, 0, 60, 480, 0.9f});
        state.applyCommand(cmd::TogglePianoRollNote{0, 240, 67, 240, 0.9f});
        state.applyCommand(cmd::ToggleNoteSlide{0, 240, 67});
        state.applyCommand(cmd::TogglePlay{});

        const auto saveRes = state.saveToFile(projPath);
        REQUIRE(saveRes.ok);

        audioBefore = renderDeterministic(engine, 24000);
        leeos::test::assertBufferFinite(audioBefore.data(), audioBefore.data(), 24000);
    }

    // Reload into a brand-new engine + ProjectState and compare audio null residual
    std::vector<float> audioAfter;
    {
        AudioEngine engine;
        engine.prepareToPlay(48000.0, 512);
        SampleLoader loader(std::make_unique<ManualSampleExecutor>());
        ProjectState state(engine, loader, true);
        state.setPluginFactory(makeTestPluginFactory);

        const auto loadRes = state.loadFromFile(projPath);
        REQUIRE(loadRes.ok());
        REQUIRE(state.bpm() == Catch::Approx(128.0));
        REQUIRE(state.channels()[0].instrumentPlugin != nullptr);
        REQUIRE(state.mixerFxSlots()[1].size() == 1);
        REQUIRE(state.channels()[0].pianoRoll.notes().size() == 2);

        state.applyCommand(cmd::TogglePlay{});
        audioAfter = renderDeterministic(engine, 24000);

        // Corrupt file must fail cleanly without mutating live project
        {
            std::ofstream out(badPath);
            out << "{ this is not valid json !!!";
        }
        const auto badRes = state.loadFromFile(badPath);
        REQUIRE_FALSE(badRes.ok());
        REQUIRE(state.bpm() == Catch::Approx(128.0));

        // Missing file must fail cleanly without mutating live project
        const auto missRes = state.loadFromFile((tempDir / "does_not_exist.leeos").string());
        REQUIRE_FALSE(missRes.ok());
        REQUIRE(state.bpm() == Catch::Approx(128.0));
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

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("CommandParser parses all Phase 2 Ex-commands and rejects malformed input", "[phase2][vim][parser]")
{
    REQUIRE(std::holds_alternative<cmd::SaveProject>(*CommandParser::parse(":w /tmp/beat.leeos").command));
    REQUIRE(std::holds_alternative<cmd::SaveProject>(*CommandParser::parse(":w").command));
    REQUIRE(std::holds_alternative<cmd::LoadProject>(*CommandParser::parse(":e /tmp/beat.leeos").command));
    REQUIRE(std::get<cmd::LoadProject>(*CommandParser::parse(":e").command).forceDialog);
    REQUIRE_FALSE(CommandParser::parse(":e a b").ok());

    REQUIRE(std::holds_alternative<cmd::ScanPlugins>(*CommandParser::parse(":scan").command));
    REQUIRE(std::holds_alternative<cmd::ScanPlugins>(*CommandParser::parse(":scan /usr/lib/clap").command));

    auto p = CommandParser::parse(":plugin 1 Lead Synth");
    REQUIRE(p.ok());
    REQUIRE(std::get<cmd::LoadInstrumentPlugin>(*p.command).channel == 0);
    REQUIRE(std::get<cmd::LoadInstrumentPlugin>(*p.command).query == "Lead Synth");

    auto fx = CommandParser::parse(":fx ins2 DelayFX");
    REQUIRE(fx.ok());
    REQUIRE(std::get<cmd::AppendFxPlugin>(*fx.command).target.kind == TargetKind::MixerInsert);
    REQUIRE(std::get<cmd::AppendFxPlugin>(*fx.command).target.index == 2);

    auto byp = CommandParser::parse(":bypass master 1");
    REQUIRE(byp.ok());
    REQUIRE(std::get<cmd::ToggleFxBypass>(*byp.command).target.kind == TargetKind::Master);
    REQUIRE(std::get<cmd::ToggleFxBypass>(*byp.command).slot == 0);

    auto rm = CommandParser::parse(":rmfx ins1 2");
    REQUIRE(rm.ok());
    REQUIRE(std::get<cmd::RemoveFxPlugin>(*rm.command).slot == 1);

    auto par = CommandParser::parse(":param ins1 1 Gain 0.75");
    REQUIRE(par.ok());
    REQUIRE(std::get<cmd::SetPluginParam>(*par.command).valueNormalized == Catch::Approx(0.75f));
    REQUIRE_FALSE(CommandParser::parse(":param ins1 1 Gain 1.5").ok());

    REQUIRE(std::holds_alternative<cmd::TogglePianoRoll>(*CommandParser::parse(":pr").command));
    REQUIRE(std::holds_alternative<cmd::ToggleBrowser>(*CommandParser::parse(":browser /tmp").command));
}

TEST_CASE("ModalInputRouter Phase 2 bindings and 100,000-keystroke randomized fuzz across all panes/modes", "[phase2][vim][fuzz]")
{
    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;
    ctx.pianoRollVisible = true;
    ctx.browserVisible = true;
    ctx.browserItemCount = 12;

    // Test u / Ctrl-r (Redo on Mixer; Channel Rack/Piano Roll Ctrl-r toggles MIDI Recording) / / / gp / gb / go
    auto cUndo = router.handleKey(KeyInput{'u'}, ctx);
    REQUIRE(cUndo.size() == 1);
    REQUIRE(std::holds_alternative<cmd::Undo>(cUndo[0]));

    router.syncFocusAndCursor(FocusedPane::Mixer, CursorPos{}, ctx);
    auto cRedo = router.handleKey(KeyInput{'r', false, false, false, false, false, true}, ctx);
    REQUIRE(cRedo.size() == 1);
    REQUIRE(std::holds_alternative<cmd::Redo>(cRedo[0]));
    router.syncFocusAndCursor(FocusedPane::ChannelRack, CursorPos{}, ctx);

    auto cPal = router.handleKey(KeyInput{'/'}, ctx);
    REQUIRE(router.mode() == InputMode::FuzzyPalette);
    REQUIRE(std::holds_alternative<cmd::OpenFuzzyPalette>(cPal[0]));
    router.handleKey(KeyInput{'l'}, ctx);
    router.handleKey(KeyInput{'e'}, ctx);
    REQUIRE(router.fuzzyQuery() == "le");
    router.handleKey(KeyInput{0, true}, ctx); // Escape
    REQUIRE(router.mode() == InputMode::Normal);

    // Focus Piano Roll and test note draw, Slide, resize, Visual transpose
    router.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 0, 60, 0, 0}, ctx);
    auto cNote = router.handleKey(KeyInput{0, false, true}, ctx); // Enter
    REQUIRE(std::holds_alternative<cmd::TogglePianoRollNote>(cNote[0]));
    auto cSlide = router.handleKey(KeyInput{'S', false, false, false, false, false, false, true}, ctx);
    REQUIRE(std::holds_alternative<cmd::ToggleNoteSlide>(cSlide[0]));
    auto cResize = router.handleKey(KeyInput{'>'}, ctx);
    REQUIRE(std::holds_alternative<cmd::ResizeNote>(cResize[0]));

    // Visual transpose +12 (v, l, Ctrl-k) stays in Visual mode
    router.handleKey(KeyInput{'v'}, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    router.handleKey(KeyInput{'l'}, ctx);
    auto cTrans = router.handleKey(KeyInput{'k', false, false, false, false, false, true}, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(std::holds_alternative<cmd::TransposePianoRollRange>(cTrans[0]));
    REQUIRE(std::get<cmd::TransposePianoRollRange>(cTrans[0]).semitones == 12);
    router.handleKey(KeyInput{0, true}, ctx); // Esc back to Normal

    // 100,000-keystroke deterministic fuzz across all 4 panes & 6 modes
    std::mt19937 rng(1337);
    const char chars[] = "hjklvydxpuiP:gbo/S<>-=[]QK0123456789wr";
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
        REQUIRE(cur.channel >= 0);
        REQUIRE(cur.channel < ctx.numChannels);
        REQUIRE(cur.step >= 0);
        REQUIRE(cur.step < ctx.patternLength);
        REQUIRE(cur.midiNote >= 0);
        REQUIRE(cur.midiNote <= 127);
        REQUIRE(cur.noteTick >= 0);
        REQUIRE(cur.mixerStrip >= 0);
        REQUIRE(cur.mixerStrip <= kNumMixerInserts);
    }
}
