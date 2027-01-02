#include "TestHelpers.h"
#include "engine/AudioEngine.h"
#include "engine/Logger.h"
#include "engine/Metronome.h"
#include "engine/SampleLoader.h"
#include "engine/IPluginHostTransport.h"
#include "engine/OutOfProcessPluginNode.h"
#include "engine/TestPluginNode.h"
#include "model/CommandParser.h"
#include "model/ProjectState.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

namespace
{

void writeTestWav(const std::filesystem::path& path, double sampleRate, const std::vector<float>& samples)
{
    std::ofstream out(path, std::ios::binary);
    REQUIRE(out.is_open());

    const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    const uint32_t riffSize = 36 + dataBytes;
    const uint16_t audioFormat = 1;
    const uint16_t numChannels = 1;
    const uint32_t sr = static_cast<uint32_t>(sampleRate);
    const uint16_t bitsPerSample = 16;
    const uint16_t blockAlign = numChannels * (bitsPerSample / 8);
    const uint32_t byteRate = sr * blockAlign;
    const uint32_t fmtSize = 16;

    out.write("RIFF", 4);
    out.write(reinterpret_cast<const char*>(&riffSize), 4);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    out.write(reinterpret_cast<const char*>(&fmtSize), 4);
    out.write(reinterpret_cast<const char*>(&audioFormat), 2);
    out.write(reinterpret_cast<const char*>(&numChannels), 2);
    out.write(reinterpret_cast<const char*>(&sr), 4);
    out.write(reinterpret_cast<const char*>(&byteRate), 4);
    out.write(reinterpret_cast<const char*>(&blockAlign), 2);
    out.write(reinterpret_cast<const char*>(&bitsPerSample), 2);
    out.write("data", 4);
    out.write(reinterpret_cast<const char*>(&dataBytes), 4);

    for (float s : samples)
    {
        const float clamped = std::clamp(s, -1.0f, 1.0f);
        const int16_t pcm = static_cast<int16_t>(clamped * 32767.0f);
        out.write(reinterpret_cast<const char*>(&pcm), 2);
    }
}

} // namespace

TEST_CASE("AudioEngine processBlock hot-swaps plans and samples with zero RT allocations", "[engine][rt]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);

    std::array<leeos::MixerNodeSpec, leeos::kNumMixerNodes> nodes{};
    for (int i = 0; i < leeos::kNumMixerNodes; ++i)
        nodes[i].nodeId = i;
    std::vector<leeos::MixerEdgeSpec> edges{{1, leeos::kMasterNodeId}};

    auto plan1 = leeos::MixerDag::compile(nodes, edges, 512, 48000.0);
    auto plan2 = leeos::MixerDag::compile(nodes, edges, 512, 48000.0);
    REQUIRE(plan1.ok());
    REQUIRE(plan2.ok());

    auto sample1 = std::make_shared<leeos::SampleData>();
    sample1->sampleRate = 48000.0;
    sample1->numChannels = 1;
    sample1->numFrames = 64;
    sample1->left.assign(64, 0.5f);

    auto sample2 = std::make_shared<leeos::SampleData>();
    sample2->sampleRate = 48000.0;
    sample2->numChannels = 1;
    sample2->numFrames = 64;
    sample2->left.assign(64, 0.25f);

    leeos::AudioCommand swap1;
    swap1.type = leeos::AudioCommandType::SwapPlan;
    swap1.ptrValue = plan1.plan.get();
    REQUIRE(engine.commandQueue().tryPush(swap1));

    leeos::AudioCommand setSample1;
    setSample1.type = leeos::AudioCommandType::SetChannelSample;
    setSample1.channelIndex = 0;
    setSample1.ptrValue = sample1.get();
    REQUIRE(engine.commandQueue().tryPush(setSample1));

    std::vector<float> outL(512, 0.0f);
    std::vector<float> outR(512, 0.0f);

    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 512);
        REQUIRE(guard.allocations() == 0);
    }
    leeos::test::assertBufferFinite(outL.data(), outR.data(), 512);
    REQUIRE(engine.activePlan() == plan1.plan.get());

    // Hot-swap to plan2 and sample2; old pointers must land in trashQueue_
    leeos::AudioCommand swap2;
    swap2.type = leeos::AudioCommandType::SwapPlan;
    swap2.ptrValue = plan2.plan.get();
    REQUIRE(engine.commandQueue().tryPush(swap2));

    leeos::AudioCommand setSample2;
    setSample2.type = leeos::AudioCommandType::SetChannelSample;
    setSample2.channelIndex = 0;
    setSample2.ptrValue = sample2.get();
    REQUIRE(engine.commandQueue().tryPush(setSample2));

    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 512);
        REQUIRE(guard.allocations() == 0);
    }
    REQUIRE(engine.activePlan() == plan2.plan.get());

    leeos::RetiredPtr retired1;
    leeos::RetiredPtr retired2;
    REQUIRE(engine.trashQueue().tryPop(retired1));
    REQUIRE(engine.trashQueue().tryPop(retired2));
    REQUIRE(retired1.kind == leeos::RetiredKind::CompiledPlan);
    REQUIRE(retired1.ptr == plan1.plan.get());
    REQUIRE(retired2.kind == leeos::RetiredKind::SampleDataPtr);
    REQUIRE(retired2.ptr == sample1.get());
}

TEST_CASE("AudioEngine chunks oversized blocks cleanly with zero allocations", "[engine][rt]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);

    std::array<leeos::MixerNodeSpec, leeos::kNumMixerNodes> nodes{};
    for (int i = 0; i < leeos::kNumMixerNodes; ++i)
        nodes[i].nodeId = i;
    std::vector<leeos::MixerEdgeSpec> edges{{1, leeos::kMasterNodeId}};
    auto plan = leeos::MixerDag::compile(nodes, edges, 512, 48000.0);
    REQUIRE(plan.ok());

    leeos::AudioCommand swap;
    swap.type = leeos::AudioCommandType::SwapPlan;
    swap.ptrValue = plan.plan.get();
    REQUIRE(engine.commandQueue().tryPush(swap));

    const int oversized = leeos::kDefaultMaxBlockSize + 777;
    std::vector<float> outL(static_cast<size_t>(oversized), 0.0f);
    std::vector<float> outR(static_cast<size_t>(oversized), 0.0f);

    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), oversized);
        REQUIRE(guard.allocations() == 0);
    }
    leeos::test::assertBufferFinite(outL.data(), outR.data(), oversized);
}

TEST_CASE("ProjectState dispatches commands, rejects DAG cycles, and reaps trash queue", "[model][state]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);

    auto manualExec = std::make_unique<leeos::ManualSampleExecutor>();
    auto* execPtr = manualExec.get();
    leeos::SampleLoader loader(std::move(manualExec));

    leeos::ProjectState state(engine, loader, true);
    REQUIRE(state.channelCount() == 4);
    REQUIRE(state.livePlanCount() == 1);

    std::vector<float> outL(512, 0.0f);
    std::vector<float> outR(512, 0.0f);
    engine.processBlock(outL.data(), outR.data(), 512);

    // AddChannel, ToggleStep, PasteSteps
    state.applyCommand(leeos::cmd::AddChannel{"Perc"});
    REQUIRE(state.channelCount() == 5);
    REQUIRE(state.channels()[4].name == "Perc");

    state.applyCommand(leeos::cmd::ToggleStep{0, 0});
    REQUIRE(state.stepAt(0, 0));

    leeos::YankBuffer yank;
    yank.numChannels = 1;
    yank.numSteps = 2;
    yank.steps = {true, false};
    state.applyCommand(leeos::cmd::PasteSteps{0, 4, 2, yank});
    REQUIRE(state.stepAt(0, 4));
    REQUIRE_FALSE(state.stepAt(0, 5));
    REQUIRE(state.stepAt(0, 6));
    REQUIRE_FALSE(state.stepAt(0, 7));

    // SetFaderDb, SetPan, SetCutSelf, SetBpm, SetPatternLength
    state.applyCommand(leeos::cmd::SetFaderDb{{leeos::TargetKind::Channel, 0}, -6.0f});
    REQUIRE_THAT(state.channels()[0].gainDb, Catch::Matchers::WithinAbs(-6.0f, 1e-4f));
    state.applyCommand(leeos::cmd::SetPan{{leeos::TargetKind::Channel, 0}, 0.5f});
    REQUIRE_THAT(state.channels()[0].pan, Catch::Matchers::WithinAbs(0.5f, 1e-4f));
    state.applyCommand(leeos::cmd::SetCutSelf{0, leeos::CutSelfAction::On});
    REQUIRE(state.channels()[0].cutSelf);
    state.applyCommand(leeos::cmd::SetBpm{140.0});
    REQUIRE_THAT(state.bpm(), Catch::Matchers::WithinAbs(140.0, 1e-6));
    state.applyCommand(leeos::cmd::SetPatternLength{32});
    REQUIRE(state.patternLength() == 32);

    // LoadSample via ManualSampleExecutor
    const auto tmpWav1 = std::filesystem::temp_directory_path() / "leeos_test_state_1.wav";
    const auto tmpWav2 = std::filesystem::temp_directory_path() / "leeos_test_state_2.wav";
    writeTestWav(tmpWav1, 48000.0, std::vector<float>(128, 0.8f));
    writeTestWav(tmpWav2, 48000.0, std::vector<float>(128, 0.4f));

    state.applyCommand(leeos::cmd::LoadSample{0, tmpWav1.string()});
    execPtr->pump();
    state.pollSampleLoader();
    INFO("lastError: " << state.lastError());
    REQUIRE(state.lastError().empty());
    REQUIRE(state.liveSampleCount() == 1);
    REQUIRE(state.channels()[0].activeSample != nullptr);
    engine.processBlock(outL.data(), outR.data(), 512);

    state.applyCommand(leeos::cmd::LoadSample{0, tmpWav2.string()});
    execPtr->pump();
    state.pollSampleLoader();
    REQUIRE(state.liveSampleCount() == 2);
    engine.processBlock(outL.data(), outR.data(), 512);

    // RouteMixerNode valid + cycle rejection
    state.applyCommand(leeos::cmd::RouteMixerNode{1, 2});
    REQUIRE(state.lastError().empty());
    REQUIRE(state.livePlanCount() == 2);
    engine.processBlock(outL.data(), outR.data(), 512);

    const auto* validPlanBeforeCycle = engine.activePlan();
    state.applyCommand(leeos::cmd::RouteMixerNode{2, 1});
    REQUIRE_FALSE(state.lastError().empty());
    engine.processBlock(outL.data(), outR.data(), 512);
    REQUIRE(engine.activePlan() == validPlanBeforeCycle);

    // Reap trash queue -> livePlans_ drops back to 1, old sample & replaced note schedules are reclaimed
    const size_t reaped = state.reapTrashQueue();
    REQUIRE(reaped >= 2);
    REQUIRE(state.livePlanCount() == 1);
    REQUIRE(state.liveSampleCount() == 1);

    // Always-live MIDI queue triggering
    REQUIRE(engine.midiQueue().tryPush(leeos::MidiNoteEvent{0, 60, 1.0f, true, 0}));
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 512);
        REQUIRE(guard.allocations() == 0);
    }
    float maxAbs = 0.0f;
    for (float s : outL)
        maxAbs = std::max(maxAbs, std::abs(s));
    REQUIRE(maxAbs > 0.01f);

    std::error_code ec;
    std::filesystem::remove(tmpWav1, ec);
    std::filesystem::remove(tmpWav2, ec);
}

TEST_CASE("ProjectState sandbox policy, crash health polling, and state-cached reload", "[model][state][plugin_sandbox]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    REQUIRE(state.sandboxManager().mode() == leeos::SandboxMode::PerPlugin);
    state.applyCommand(leeos::cmd::SetSandboxMode{leeos::SandboxMode::Shared});
    REQUIRE(state.sandboxManager().mode() == leeos::SandboxMode::Shared);
    state.applyCommand(leeos::cmd::SetSandboxMode{leeos::SandboxMode::Off});
    REQUIRE(state.sandboxManager().mode() == leeos::SandboxMode::Off);
    state.applyCommand(leeos::cmd::SetSandboxMode{leeos::SandboxMode::PerPlugin});
    REQUIRE(state.sandboxManager().mode() == leeos::SandboxMode::PerPlugin);

    std::vector<std::shared_ptr<leeos::MockPluginHostTransport>> mocks;
    state.sandboxManager().setTransportFactory([&mocks]() -> std::shared_ptr<leeos::IPluginHostTransport> {
        auto m = std::make_shared<leeos::MockPluginHostTransport>();
        mocks.push_back(m);
        return m;
    });
    state.sandboxManager().setSandboxTestPlugins(true);

    leeos::PluginDescriptor desc{};
    desc.id = "test:sandbox_inst";
    desc.name = "SandboxedSynth";
    desc.vendor = "Test";
    desc.path = "builtin";
    desc.format = leeos::PluginFormat::Test;
    desc.isInstrument = true;
    desc.numInputs = 0;
    desc.numOutputs = 2;

    auto loaded = state.sandboxManager().loadPlugin(desc, 48000.0, 128);
    REQUIRE(loaded.ok());
    REQUIRE(state.setChannelInstrumentPlugin(0, loaded.plugin));
    REQUIRE(mocks.size() == 1u);

    auto* oop = dynamic_cast<leeos::OutOfProcessPluginNode*>(state.channels()[0].instrumentPlugin);
    REQUIRE(oop != nullptr);
    REQUIRE(oop->loadStateBytes({11u, 22u, 33u}));

    mocks[0]->injectCrashNow(11);
    auto summary = state.pollPluginHealth();
    REQUIRE(summary.crashedNodes.size() == 1u);
    REQUIRE(state.lastError().find("CRASHED") != std::string::npos);

    REQUIRE(state.reloadPlugin(leeos::CommandTarget{leeos::TargetKind::Channel, 0}, 0, false));
    REQUIRE(state.lastError().empty());
    REQUIRE(oop->healthState() == leeos::PluginHealthState::Healthy);
    REQUIRE(mocks.size() == 2u);
    REQUIRE(mocks[1]->storedState(0u) == std::vector<uint8_t>({11u, 22u, 33u}));
}

TEST_CASE("ProjectState FL transport stop-rewind vs pause, rename undo/save, snap, and stepview",
          "[model][state][ergonomics]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    std::vector<float> outL(512, 0.0f), outR(512, 0.0f);

    // Start playback, advance, Pause preserves tick, Resume continues, Stop rewinds to 0 / 1:1:1.
    state.applyCommand(leeos::cmd::TogglePlay{});
    REQUIRE(state.isPlaying());
    for (int i = 0; i < 10; ++i)
        engine.processBlock(outL.data(), outR.data(), 512);
    const double midTick = engine.telemetry().playheadTick.load(std::memory_order_relaxed);
    REQUIRE(midTick > 0.0);

    state.applyCommand(leeos::cmd::TogglePause{});
    REQUIRE_FALSE(state.isPlaying());
    engine.processBlock(outL.data(), outR.data(), 512);
    REQUIRE(engine.telemetry().playheadTick.load(std::memory_order_relaxed) == Catch::Approx(midTick).margin(1e-3));

    state.applyCommand(leeos::cmd::TogglePause{});
    REQUIRE(state.isPlaying());
    engine.processBlock(outL.data(), outR.data(), 512);
    REQUIRE(engine.telemetry().playheadTick.load(std::memory_order_relaxed) > midTick);

    state.applyCommand(leeos::cmd::TogglePlay{}); // Stop rewinds to tick 0
    REQUIRE_FALSE(state.isPlaying());
    engine.processBlock(outL.data(), outR.data(), 512);
    REQUIRE(engine.telemetry().playheadTick.load(std::memory_order_relaxed) == 0.0);
    REQUIRE(engine.telemetry().currentBar.load(std::memory_order_relaxed) == 1);
    REQUIRE(engine.telemetry().currentBeat.load(std::memory_order_relaxed) == 1);
    REQUIRE(engine.telemetry().currentStep.load(std::memory_order_relaxed) == 0);

    // Channel rename + undo/redo + empty rejection + .leeos v2 persistence.
    const std::string origName = state.channels()[0].name;
    state.applyCommand(leeos::cmd::RenameChannel{0, "   ", false});
    REQUIRE_FALSE(state.lastError().empty());
    REQUIRE(state.channels()[0].name == origName);

    state.applyCommand(leeos::cmd::RenameChannel{0, "Punch Kick", false});
    REQUIRE(state.lastError().empty());
    REQUIRE(state.channels()[0].name == "Punch Kick");

    const auto tmpProj = std::filesystem::temp_directory_path() / "leeos_rename_test.leeos";
    REQUIRE(state.saveToFile(tmpProj.string()).ok);
    REQUIRE(state.undo());
    REQUIRE(state.channels()[0].name == origName);
    REQUIRE(state.redo());
    REQUIRE(state.channels()[0].name == "Punch Kick");

    REQUIRE(state.loadFromFile(tmpProj.string()).ok());
    REQUIRE(state.channels()[0].name == "Punch Kick");
    std::error_code ec;
    std::filesystem::remove(tmpProj, ec);

    // GridSnap independent PR vs PL + cycling + stepViewOverride.
    REQUIRE(state.pianoRollSnap() == leeos::GridSnap::Sixteenth);
    REQUIRE(state.playlistSnap() == leeos::GridSnap::Bar);
    state.applyCommand(leeos::cmd::SetGridSnap{leeos::GridSnap::TripletQuarter, false, 1});
    REQUIRE(state.pianoRollSnap() == leeos::GridSnap::TripletQuarter);
    state.applyCommand(leeos::cmd::SetGridSnap{leeos::GridSnap::Half, false, 2});
    REQUIRE(state.playlistSnap() == leeos::GridSnap::Half);

    REQUIRE_FALSE(state.stepViewOverride());
    state.applyCommand(leeos::cmd::ToggleStepView{});
    REQUIRE(state.stepViewOverride());
}

TEST_CASE("ProjectState FL-style step fill presets (every 2/3/4, offset, add/toggle/clear, range, undo)",
          "[model][state][fill]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    REQUIRE(state.patternLength() == 16);
    REQUIRE(state.channelCount() >= 2);

    const auto mask = [&state](int ch) {
        return state.channels()[static_cast<std::size_t>(ch)].stepMask;
    };
    const auto setMask = [&state](int ch, uint64_t m) {
        auto& c = state.channelsMutable()[static_cast<std::size_t>(ch)];
        c.pianoRoll.clear();
        c.pianoRoll.migrateLegacyStepMask(m, state.patternLength());
        c.stepMask = c.pianoRoll.deriveStepMask(state.patternLength());
    };
    using Mode = leeos::StepFillMode;
    const auto fill = [&state](int ch, int every, int offset = 0,
                               Mode mode = Mode::Replace, int minStep = 0, int maxStep = -1) {
        state.applyCommand(leeos::cmd::FillChannelSteps{ch, ch, false, every, offset, mode, minStep, maxStep});
    };

    // Replace presets (FL "Fill each N steps"), starting from a dirty pattern.
    setMask(0, 0xFFFFu);
    fill(0, 2);
    REQUIRE(mask(0) == 0x5555u); // steps 1,3,5,... (1-based odd positions)
    REQUIRE(state.lastStatusMessage().find("Fill every 2") != std::string::npos);
    REQUIRE(state.lastError().empty());

    fill(0, 3);
    REQUIRE(mask(0) == 0x9249u); // steps 0,3,6,9,12,15

    fill(0, 4, 1);
    REQUIRE(mask(0) == 0x2222u); // steps 1,5,9,13 (offbeat)

    fill(0, 1);
    REQUIRE(mask(0) == 0xFFFFu);

    // Add keeps existing steps; Toggle flips only the hits.
    setMask(0, uint64_t{1} << 1);
    fill(0, 4, 0, Mode::Add);
    REQUIRE(mask(0) == ((uint64_t{1} << 1) | 0x1111u));

    setMask(0, 0xFFFFu);
    fill(0, 2, 0, Mode::Toggle);
    REQUIRE(mask(0) == 0xAAAAu);

    // Range replace only touches [minStep, maxStep]; outside steps survive.
    setMask(0, 0xFFFFu);
    fill(0, 2, 0, Mode::Replace, 4, 11);
    REQUIRE(mask(0) == 0xF55Fu); // 4,6,8,10 stay on in range; 5,7,9,11 forced off

    // Clear range (every == 0) and clear whole channel.
    fill(0, 0, 0, Mode::Replace, 0, 7);
    REQUIRE(mask(0) == 0xF500u);
    fill(0, 0);
    REQUIRE(mask(0) == 0u);

    // Multi-channel range fill.
    setMask(0, 0u);
    setMask(1, 0u);
    state.applyCommand(leeos::cmd::FillChannelSteps{0, 1, false, 4, 0, Mode::Replace, 0, -1});
    REQUIRE(mask(0) == 0x1111u);
    REQUIRE(mask(1) == 0x1111u);

    // Focused-channel resolution (used by bare :fill and the / palette).
    leeos::CursorPos focused{};
    focused.channel = 1;
    state.setFocusedCursorForReload(focused);
    setMask(0, 0u);
    setMask(1, 0u);
    state.applyCommand(leeos::cmd::FillChannelSteps{0, 0, true, 2, 0, Mode::Replace, 0, -1});
    REQUIRE(mask(0) == 0u);
    REQUIRE(mask(1) == 0x5555u);

    // Undo/redo around a fill.
    setMask(0, 0u);
    fill(0, 2);
    REQUIRE(mask(0) == 0x5555u);
    REQUIRE(state.undo());
    REQUIRE(mask(0) == 0u);
    REQUIRE(state.redo());
    REQUIRE(mask(0) == 0x5555u);

    // Invalid interval is rejected without touching the pattern.
    const uint64_t before = mask(0);
    state.applyCommand(leeos::cmd::FillChannelSteps{0, 0, false, -1, 0, Mode::Replace, 0, -1});
    REQUIRE_FALSE(state.lastError().empty());
    REQUIRE(mask(0) == before);

    // Fill respects a longer pattern length.
    state.applyCommand(leeos::cmd::SetPatternLength{32});
    REQUIRE(state.patternLength() == 32);
    fill(0, 2);
    REQUIRE(mask(0) == 0x55555555u);
}

TEST_CASE("Steps sound alongside Piano Roll notes (FL both-sound) in Pattern mode",
          "[engine][state][both-sound]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    // Channel 1 hosts a synth instrument; steps 1 & 2 active; PR note at tick 960.
    auto synth = std::make_shared<leeos::TestPluginNode>(leeos::TestPluginMode::Synth, "LeadSynth", 0);
    synth->prepare(48000.0, 512);
    REQUIRE(state.setChannelInstrumentPlugin(0, synth));

    state.applyCommand(leeos::cmd::ToggleStep{0, 0});
    state.applyCommand(leeos::cmd::ToggleStep{0, 1});
    state.applyCommand(leeos::cmd::TogglePianoRollNote{0, 960, 72, 240, 0.85f});
    {
        std::vector<leeos::PianoRollClip> clips;
        clips.reserve(state.channels().size());
        for (const auto& ch : state.channels())
            clips.push_back(ch.pianoRoll);
        auto schedule = leeos::compileNoteSchedule(clips, state.patternLength());
        REQUIRE(schedule->patternLengthTicks == 3840);
        bool sawNoteOn72 = false;
        bool sawNoteOff72 = false;
        for (const auto& ev : schedule->events)
        {
            if (ev.channelIndex == 0 && ev.midiNote == 72)
            {
                if (ev.kind == leeos::ScheduledEventKind::NoteOn)
                {
                    sawNoteOn72 = true;
                    REQUIRE(ev.tick == 960);
                    REQUIRE(ev.velocity == Catch::Approx(0.85f).margin(1e-6f));
                }
                if (ev.kind == leeos::ScheduledEventKind::NoteOff)
                {
                    sawNoteOff72 = true;
                    REQUIRE(ev.tick == 1200);
                }
            }
        }
        REQUIRE(sawNoteOn72);
        REQUIRE(sawNoteOff72);
    }
    synth->resetObservation();

    // Pre-fix behavior: channelUsesPianoRoll[0] == true silenced ALL steps on ch 1,
    // so no step hits would sound before tick 960. Now: step hits at ticks 0 & 240
    // must fire (NoteOn 60) alongside the (not yet reached) PR note.
    state.applyCommand(leeos::cmd::TogglePlay{});
    std::vector<float> outL(512, 0.0f), outR(512, 0.0f);
    float peak = 0.0f;
    for (int i = 0; i < 96; ++i)
    {
        engine.processBlock(outL.data(), outR.data(), 512);
        for (float s : outL)
            peak = std::max(peak, std::abs(s));
    }
    REQUIRE(peak > 0.02f);
    bool sawNoteOn72 = false;
    bool sawNoteOff72 = false;
    for (int i = 0; i < synth->observedEventCount(); ++i)
    {
        const auto ev = synth->observedEvent(i);
        if (ev.kind == leeos::PluginEventKind::NoteOn && ev.midiNote == 72)
        {
            sawNoteOn72 = true;
            REQUIRE(ev.velocity == Catch::Approx(0.85f).margin(1e-6f));
            REQUIRE(ev.sampleOffset == 448);
        }
        if (ev.kind == leeos::PluginEventKind::NoteOff && ev.midiNote == 72)
        {
            sawNoteOff72 = true;
            REQUIRE(ev.sampleOffset == 304);
        }
    }
    REQUIRE(sawNoteOn72);
    REQUIRE(sawNoteOff72);
}

TEST_CASE("Absolute songTick telemetry advances past pattern length while playheadTick wraps",
          "[engine][state][telemetry]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    // Short pattern: 2 steps = 480 ticks. 30 blocks of 512 samples ~= 614 ticks.
    state.applyCommand(leeos::cmd::SetPatternLength{2});
    state.applyCommand(leeos::cmd::TogglePlay{});
    std::vector<float> outL(512, 0.0f), outR(512, 0.0f);
    for (int i = 0; i < 30; ++i)
        engine.processBlock(outL.data(), outR.data(), 512);

    const double songTick = engine.telemetry().songTick.load(std::memory_order_relaxed);
    const double playhead = engine.telemetry().playheadTick.load(std::memory_order_relaxed);
    REQUIRE(songTick > 480.0);
    REQUIRE(playhead < 480.0);
}

TEST_CASE(":clearpr clears unified Piano Roll notes and steps; :pitch sets sampler transpose",
          "[model][state][clearpr][pitch]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    state.applyCommand(leeos::cmd::ToggleStep{0, 0});
    state.applyCommand(leeos::cmd::TogglePianoRollNote{0, 240, 64, 240, 0.9f});
    state.applyCommand(leeos::cmd::ToggleNoteSlide{0, 720, 67});
    REQUIRE_FALSE(state.channels()[0].pianoRoll.empty());
    REQUIRE(state.stepAt(0, 0));

    state.applyCommand(leeos::cmd::ClearPianoRollChannel{0, false});
    REQUIRE(state.channels()[0].pianoRoll.empty());
    REQUIRE_FALSE(state.stepAt(0, 0)); // unified single source of truth: step hits cleared too
    REQUIRE(state.lastStatusMessage().find("Piano Roll cleared") != std::string::npos);

    REQUIRE(state.undo());
    REQUIRE_FALSE(state.channels()[0].pianoRoll.empty());
    REQUIRE(state.stepAt(0, 0));

    // Focused-channel resolution.
    leeos::CursorPos focused{};
    focused.channel = 1;
    state.setFocusedCursorForReload(focused);
    state.applyCommand(leeos::cmd::TogglePianoRollNote{1, 0, 60, 240, 0.9f});
    state.applyCommand(leeos::cmd::ClearPianoRollChannel{0, true});
    REQUIRE(state.channels()[1].pianoRoll.empty());
    REQUIRE(state.channels()[0].pianoRoll.empty() == false); // ch 1 untouched by clear

    // :pitch explicit + focused + clamping at the handler.
    state.applyCommand(leeos::cmd::SetChannelPitch{0, false, -12});
    REQUIRE(state.channels()[0].pitchSemitones == -12);
    state.applyCommand(leeos::cmd::SetChannelPitch{0, true, 3});
    REQUIRE(state.channels()[1].pitchSemitones == 3);
    state.applyCommand(leeos::cmd::SetChannelPitch{0, false, 99});
    REQUIRE(state.channels()[0].pitchSemitones == 48);
    REQUIRE(state.undo()); // pitch participates in undo
    REQUIRE(state.channels()[0].pitchSemitones == -12);

    // Persistence round-trip carries pitch.
    const auto tmpProj = std::filesystem::temp_directory_path() / "leeos_clearpr_pitch_test.leeos";
    REQUIRE(state.saveToFile(tmpProj.string()).ok);
    REQUIRE(state.loadFromFile(tmpProj.string()).ok());
    REQUIRE(state.channels()[0].pitchSemitones == -12);
    std::error_code ec;
    std::filesystem::remove(tmpProj, ec);
}

TEST_CASE("Pan automation clips via AddAutomationClip MixerPan", "[model][state][automation]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    REQUIRE(state.playlist().clips().empty());
    state.applyCommand(leeos::cmd::AddAutomationClip{
        1, 0, leeos::kTicksPerBar * 2, leeos::AutomationTargetKind::MixerPan, 1, 0.0f, 1.0f});
    REQUIRE(state.playlist().clips().size() == 1);
    const auto& clip = state.playlist().clips().back();
    REQUIRE(clip.kind == leeos::PlaylistClipKind::Automation);
    REQUIRE(clip.autoTargetKind == leeos::AutomationTargetKind::MixerPan);
    REQUIRE(clip.autoTargetNodeId == 1);
    REQUIRE(clip.label.find("Auto Pan") != std::string::npos);
}

TEST_CASE("Pattern clone, tombstone delete, and rename with stable playlist indices",
          "[model][state][patterns]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    // Pattern 1: a step. Pattern 2: created via :pat selection.
    state.applyCommand(leeos::cmd::ToggleStep{0, 0});
    state.applyCommand(leeos::cmd::SelectPattern{1, "Verse"});
    REQUIRE(state.activePatternIndex() == 1);
    state.applyCommand(leeos::cmd::ToggleStep{0, 4});

    // Clone active (Verse) with a name -> appended slot 3, becomes active.
    state.applyCommand(leeos::cmd::ClonePattern{0, true, "Hook"});
    REQUIRE(state.patterns().size() == 3);
    REQUIRE(state.activePatternIndex() == 2);
    REQUIRE(state.patterns()[2].name == "Hook");
    REQUIRE(state.patterns()[2].channelSteps[0] == state.patterns()[1].channelSteps[0]);
    REQUIRE(state.undo());
    REQUIRE(state.patterns().size() == 2);

    // Playlist clips referencing patterns 2 & 3.
    state.applyCommand(leeos::cmd::TogglePlaylistClip{0, 0, leeos::kTicksPerBar, 1});
    state.applyCommand(leeos::cmd::ClonePattern{1, false, "Hook"});
    state.applyCommand(leeos::cmd::TogglePlaylistClip{1, 0, leeos::kTicksPerBar, 2});
    REQUIRE(state.playlist().clips().size() == 2);

    // Delete pattern 2 (0-based 1): tombstone; clip referencing it removed; clip 3 kept.
    state.applyCommand(leeos::cmd::DeletePattern{1});
    REQUIRE(state.patterns()[1].tombstone);
    REQUIRE(state.patterns().size() == 3); // indices stable
    REQUIRE(state.playlist().clips().size() == 1);
    REQUIRE(state.playlist().clips()[0].patternIndex == 2);
    REQUIRE(state.activePatternIndex() != 1); // active can't sit on a tombstone

    // Undo the delete: slot live again, both clips restored.
    REQUIRE(state.undo());
    REQUIRE_FALSE(state.patterns()[1].tombstone);
    REQUIRE(state.playlist().clips().size() == 2);

    // Selecting a tombstoned slot revives it fresh.
    state.applyCommand(leeos::cmd::DeletePattern{1});
    REQUIRE(state.patterns()[1].tombstone);
    state.applyCommand(leeos::cmd::SelectPattern{1, ""});
    REQUIRE_FALSE(state.patterns()[1].tombstone);
    REQUIRE(state.patterns()[1].channelSteps[0] == 0);

    // Deleting the active pattern falls back to the first live pattern.
    state.applyCommand(leeos::cmd::SelectPattern{2, ""}); // active = 0-based 2
    state.applyCommand(leeos::cmd::DeletePattern{2});
    REQUIRE(state.patterns()[2].tombstone);
    REQUIRE(state.activePatternIndex() == 0);
    REQUIRE(state.channels()[0].stepMask == state.patterns()[0].channelSteps[0]);

    // Last live pattern cannot be deleted.
    state.applyCommand(leeos::cmd::DeletePattern{1});
    REQUIRE(state.activePatternIndex() == 0); // fell back to pattern 1 again
    state.applyCommand(leeos::cmd::DeletePattern{0});
    REQUIRE_FALSE(state.patterns()[0].tombstone);
    REQUIRE_FALSE(state.lastError().empty());
    REQUIRE(state.patterns().size() == 3);

    // Rename explicit + active + empty rejected.
    state.applyCommand(leeos::cmd::RenamePattern{0, false, "Intro"});
    REQUIRE(state.patterns()[0].name == "Intro");
    state.applyCommand(leeos::cmd::RenamePattern{0, true, "Drop"});
    REQUIRE(state.patterns()[static_cast<std::size_t>(state.activePatternIndex())].name == "Drop");
    state.applyCommand(leeos::cmd::RenamePattern{0, false, "   "});
    REQUIRE_FALSE(state.lastError().empty());

    // Tombstone survives save/load.
    const auto tmpProj = std::filesystem::temp_directory_path() / "leeos_patterns_test.leeos";
    REQUIRE(state.saveToFile(tmpProj.string()).ok);
    REQUIRE(state.loadFromFile(tmpProj.string()).ok());
    REQUIRE(state.patterns()[2].tombstone);
    REQUIRE(state.patterns()[0].name == "Drop");
    std::error_code ec;
    std::filesystem::remove(tmpProj, ec);
}

TEST_CASE("RT audition voice is alloc-free, independent of transport/channels, fades out cleanly, and reclaims via TrashQ", "[engine][audition]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    auto makeTone = [](float amp, int frames) {
        auto s = std::make_shared<leeos::SampleData>();
        s->sampleRate = 48000.0;
        s->bitsPerSample = 24;
        s->numChannels = 2;
        s->numFrames = frames;
        s->left.assign(static_cast<std::size_t>(frames), amp);
        s->right.assign(static_cast<std::size_t>(frames), amp);
        return s;
    };

    auto toneA = makeTone(0.5f, 1024);
    auto toneB = makeTone(-0.4f, 1024);

    std::vector<float> outL(256, 0.0f);
    std::vector<float> outR(256, 0.0f);

    // Audition runs cleanly with transport stopped and leaves Channel 0 sample untouched.
    REQUIRE_FALSE(state.isPlaying());
    state.auditionSampleData(toneA);
    REQUIRE(state.liveAuditionSampleCount() == 1);
    REQUIRE(state.channels()[0].activeSample == nullptr);

    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 256);
    }
    REQUIRE(outL[0] == Catch::Approx(0.5f));
    const float prog = engine.telemetry().auditionProgress.load(std::memory_order_relaxed);
    REQUIRE(prog > 0.0f);
    REQUIRE(prog < 1.0f);

    // Replace mid-flight -> 2ms fade-out ramps down without jumping straight to toneB.
    state.auditionSampleData(toneB);
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 256);
    }
    REQUIRE(outL[0] > 0.0f);
    REQUIRE(outL[10] < outL[0]);
    REQUIRE(outL[255] == Catch::Approx(-0.4f));

    // Stop audition -> fades out and pushes toneB to TrashQ.
    state.stopAudition();
    for (int i = 0; i < 4; ++i)
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 256);
    }
    REQUIRE(engine.telemetry().auditionProgress.load(std::memory_order_relaxed) < 0.0f);
    REQUIRE(state.reapTrashQueue() >= 2);
    REQUIRE(state.liveAuditionSampleCount() == 0);
}

TEST_CASE("ProjectState persists browser_roots.json, discards stale previews, and creates channel from sample stem", "[state][sample_picker]")
{
    namespace fs = std::filesystem;
    const auto tmpDir = fs::temp_directory_path() / "leeos_state_roots_test";
    const auto rootsDir = tmpDir / "Drums";
    fs::create_directories(rootsDir);
    const auto rootsJson = tmpDir / "browser_roots.json";

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    state.replaceSampleIndexExecutor(std::make_unique<leeos::ManualSampleIndexExecutor>());
    state.setLibraryRootsFilePath(rootsJson);

    REQUIRE(state.addLibraryRoot(rootsDir.string()));
    REQUIRE(state.libraryRoots().size() == 1);
    REQUIRE(fs::exists(rootsJson));

    // Reload roots into a fresh ProjectState instance.
    leeos::ProjectState state2(engine, loader, true);
    state2.replaceSampleIndexExecutor(std::make_unique<leeos::ManualSampleIndexExecutor>());
    state2.setLibraryRootsFilePath(rootsJson);
    REQUIRE(state2.libraryRoots().size() == 1);
    REQUIRE(state2.removeLibraryRoot(0));
    REQUIRE(state2.libraryRoots().empty());

    // LoadSampleNewChannel appends a new channel named from file stem.
    const int beforeCount = state.channelCount();
    state.applyCommand(leeos::cmd::LoadSampleNewChannel{"/tmp/Snare_Tight_03.wav"});
    REQUIRE(state.channelCount() == beforeCount + 1);
    REQUIRE(state.channels().back().name == "Snare_Tight_03");

    // Stale preview request IDs are ignored.
    const uint64_t r1 = state.requestSamplePreview("/missing/first.wav", false);
    const uint64_t r2 = state.requestSamplePreview("/missing/second.wav", false);
    REQUIRE(r2 > r1);
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE(state.lastError().find("second.wav") != std::string::npos);

    std::error_code ec;
    fs::remove_all(tmpDir, ec);
}

TEST_CASE("ProjectState async AddAudioClip placeholder, cached fast path, error cleanup, and undoable MovePlaylistClip", "[state][playlist][async]")
{
    namespace fs = std::filesystem;
    const auto tmpWav = fs::temp_directory_path() / "leeos_async_clip_state.wav";
    {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(new juce::FileOutputStream(juce::File(tmpWav.string())));
        REQUIRE(fos->openedOk());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 48000.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(2, 48000); // 1.0 s => 2 beats @ 120 BPM => 1920 ticks
        for (int i = 0; i < 48000; ++i)
        {
            const float val = (i < 24000) ? 0.6f : 0.2f;
            buf.setSample(0, i, val);
            buf.setSample(1, i, val);
        }
        writer->writeFromAudioSampleBuffer(buf, 0, 48000);
    }

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    state.applyCommand(leeos::cmd::SetBpm{120.0});

    // Cold cache miss inserts placeholder clip immediately routed to Master (0)
    state.applyCommand(leeos::cmd::AddAudioClip{1, leeos::kTicksPerBar, tmpWav.string()});
    REQUIRE(state.playlist().clips().size() == 1);
    const uint32_t firstId = state.playlist().clips()[0].id;
    REQUIRE(state.playlist().clips()[0].pendingDecode);
    REQUIRE_FALSE(state.playlist().clips()[0].hasWaveformPeaks);
    REQUIRE(state.playlist().clips()[0].targetInsert == leeos::kMasterNodeId);
    REQUIRE(state.playlist().clips()[0].durationTicks == leeos::kTicksPerBar);

    // Resolve via ManualSampleExecutor: keeps clipId, computes peaks & durationTicks
    loader.pumpExecutor();
    state.pollSampleLoader();
    const auto* resolved = state.playlist().findClipById(firstId);
    REQUIRE(resolved != nullptr);
    REQUIRE_FALSE(resolved->pendingDecode);
    REQUIRE(resolved->hasWaveformPeaks);
    REQUIRE(resolved->durationTicks == 1920);
    REQUIRE(resolved->waveformPeaks.front() > resolved->waveformPeaks.back());

    // Cached fast path resolves immediately without pendingDecode
    state.applyCommand(leeos::cmd::AddAudioClip{2, 0, tmpWav.string()});
    REQUIRE(state.playlist().clips().size() == 2);
    const auto& cached = state.playlist().clips()[1];
    REQUIRE_FALSE(cached.pendingDecode);
    REQUIRE(cached.hasWaveformPeaks);
    REQUIRE(cached.targetInsert == leeos::kMasterNodeId);
    REQUIRE(cached.durationTicks == 1920);

    // Undoable MovePlaylistClip
    state.applyCommand(leeos::cmd::MovePlaylistClip{firstId, 4, leeos::kTicksPerBar * 3});
    REQUIRE(state.playlist().findClipById(firstId)->trackIndex == 4);
    REQUIRE(state.playlist().findClipById(firstId)->startTick == leeos::kTicksPerBar * 3);
    REQUIRE(state.undo());
    REQUIRE(state.playlist().findClipById(firstId)->trackIndex == 1);
    REQUIRE(state.playlist().findClipById(firstId)->startTick == leeos::kTicksPerBar);
    REQUIRE(state.redo());
    REQUIRE(state.playlist().findClipById(firstId)->trackIndex == 4);
    REQUIRE(state.playlist().findClipById(firstId)->startTick == leeos::kTicksPerBar * 3);

    // Decode failure removes placeholder and surfaces error
    state.applyCommand(leeos::cmd::AddAudioClip{5, 0, "/nonexistent/does_not_exist.wav"});
    REQUIRE(state.playlist().clips().size() == 3);
    REQUIRE(state.playlist().clips()[2].pendingDecode);
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE(state.playlist().clips().size() == 2);
    REQUIRE_FALSE(state.lastError().empty());

    std::error_code ec;
    fs::remove(tmpWav, ec);
}

TEST_CASE("Pass 2: live pattern cycling, CreateNewPattern, cross-pattern channel delete/clone/move, shared SampleData reaping, and RT contraction", "[state][engine][pass2]")
{
    using namespace leeos;

    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);

    // Plugin factory returning fresh independent TestPluginNode instances
    int createdPlugins = 0;
    state.setPluginFactory([&createdPlugins](const std::string& id, bool isInst, std::string&) {
        ++createdPlugins;
        return std::make_shared<TestPluginNode>(
            isInst ? TestPluginMode::Synth : TestPluginMode::Effect,
            id,
            0);
    });

    // Single live pattern cycle is a no-op
    REQUIRE_FALSE(state.cyclePattern(1));
    REQUIRE(state.livePatternCount() == 1);

    // CreateNewPattern creates Pat 2 and Pat 3, delete Pat 2 leaves tombstone, cycle skips it
    REQUIRE(state.createNewPattern("Verse"));
    REQUIRE(state.activePatternIndex() == 1);
    REQUIRE(state.createNewPattern("Chorus"));
    REQUIRE(state.activePatternIndex() == 2);
    state.applyCommand(cmd::DeletePattern{1});
    REQUIRE(state.livePatternCount() == 2);

    // Cycle forward from Pat 3 wraps directly to Pat 1 (skipping tombstoned Pat 2)
    REQUIRE(state.cyclePattern(1));
    REQUIRE(state.activePatternIndex() == 0);
    REQUIRE(state.cyclePattern(-1));
    REQUIRE(state.activePatternIndex() == 2);

    // CreateNewPattern reuses lowest tombstoned slot (Pat 2 = index 1)
    const size_t undoBeforeNew = state.undoDepth();
    REQUIRE(state.createNewPattern("Bridge"));
    REQUIRE(state.activePatternIndex() == 1);
    REQUIRE(state.patterns()[1].name == "Bridge");
    REQUIRE(state.undoDepth() == undoBeforeNew + 1);
    REQUIRE(state.undo());
    REQUIRE(state.patterns()[1].tombstone);

    // 64-slot limit rejection
    for (int i = state.livePatternCount(); i < kMaxPatterns; ++i)
        REQUIRE(state.createNewPattern());
    REQUIRE(state.livePatternCount() == kMaxPatterns);
    REQUIRE_FALSE(state.createNewPattern());

    // Multi-pattern channel alignment on Clone / Move / Delete + instrument clone isolation
    state.selectPattern(0);
    state.applyCommand(cmd::SetStep{0, 0, true});
    state.applyCommand(cmd::SetStep{1, 4, true});
    state.applyCommand(cmd::TogglePianoRollNote{1, 480, 64, 240, 0.9f});
    state.applyCommand(cmd::LoadInstrumentPlugin{1, "test.inst"});
    REQUIRE(state.channels()[1].instrumentPlugin != nullptr);
    state.channels()[1].instrumentPlugin->setParamNormalized(0, 0.77f);
    IPluginNode* origInstPtr = state.channels()[1].instrumentPlugin;

    // Also add channel-targeted automation clip targeting channel 2 (index 1)
    PlaylistClip autoClip;
    autoClip.kind = PlaylistClipKind::Automation;
    autoClip.autoTargetIsChannel = true;
    autoClip.autoTargetNodeId = 1;
    autoClip.trackIndex = 0;
    autoClip.startTick = 0;
    autoClip.durationTicks = kTicksPerBar;
    state.playlistMutable().clipsMutable().push_back(autoClip);

    // Set distinct pattern 2 step on channel 1
    state.selectPattern(2);
    state.applyCommand(cmd::SetStep{1, 8, true});
    state.selectPattern(0);

    // Clone channel 1 (index 1) -> inserted at index 2 with independent instrument plugin & copied state
    REQUIRE(state.cloneChannel(1));
    REQUIRE(state.channelCount() == 5);
    REQUIRE(state.channels()[2].instrumentPlugin != nullptr);
    REQUIRE(state.channels()[2].instrumentPlugin != origInstPtr);
    REQUIRE(state.channels()[2].instrumentPlugin->getParamNormalized(0) == Catch::Approx(0.77f).margin(1e-3f));
    REQUIRE(state.stepAt(2, 4));
    REQUIRE(state.channels()[2].pianoRoll.findNoteAt(480, 64) != nullptr);
    REQUIRE(state.patterns()[2].channelSteps[2] == (uint64_t{1} << 8));

    // Move channel 2 -> 0
    REQUIRE(state.moveChannel(2, 0));
    REQUIRE(state.stepAt(0, 4));
    REQUIRE(state.patterns()[2].channelSteps[0] == (uint64_t{1} << 8));
    REQUIRE(state.playlist().clips()[0].autoTargetNodeId == 2); // shifted from 1 -> 2

    // Undo move & undo clone
    REQUIRE(state.undo());
    REQUIRE(state.stepAt(2, 4));
    REQUIRE(state.undo());
    REQUIRE(state.channelCount() == 4);

    // Delete channel 0..2 leaving 1 channel; refuse deleting last remaining channel
    REQUIRE(state.deleteChannel(3));
    REQUIRE(state.deleteChannel(2));
    REQUIRE(state.deleteChannel(1));
    REQUIRE(state.channelCount() == 1);
    const size_t undoBeforeLast = state.undoDepth();
    REQUIRE_FALSE(state.deleteChannel(0));
    REQUIRE(state.channelCount() == 1);
    REQUIRE(state.undoDepth() == undoBeforeLast);
    REQUIRE_FALSE(state.lastError().empty());

    // RT-safe SetActiveChannelCount contraction & shared SampleData ref-checked reaping
    REQUIRE(state.undo());
    REQUIRE(state.undo());
    REQUIRE(state.undo());
    REQUIRE(state.channelCount() == 4);

    // Load a real sample file into channel 0, clone channel 0 so 0 and 1 share SampleData*
    const auto tmpWav = std::filesystem::temp_directory_path() / "leeos_pass2_shared.wav";
    {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(new juce::FileOutputStream(juce::File(tmpWav.string())));
        REQUIRE(fos->openedOk());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 48000.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(2, 4096);
        for (int i = 0; i < 4096; ++i)
        {
            buf.setSample(0, i, 0.25f * std::sin(static_cast<float>(i) * 0.1f));
            buf.setSample(1, i, 0.25f * std::sin(static_cast<float>(i) * 0.1f));
        }
        writer->writeFromAudioSampleBuffer(buf, 0, 4096);
    }
    state.applyCommand(cmd::LoadSample{0, tmpWav.string()});
    loader.pumpExecutor();
    state.pollSampleLoader();
    const SampleData* sharedPtr = state.channels()[0].activeSample;
    REQUIRE(sharedPtr != nullptr);
    REQUIRE(state.cloneChannel(0));
    REQUIRE(state.channels()[1].activeSample == sharedPtr);

    std::vector<float> bufL(512), bufR(512);
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(bufL.data(), bufR.data(), 512);
        REQUIRE(guard.allocations() == 0);
    }

    // Delete channel 1 (trailing cloned reference); sharedPtr MUST remain alive for channel 0
    REQUIRE(state.deleteChannel(1));
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(bufL.data(), bufR.data(), 512);
        REQUIRE(guard.allocations() == 0);
    }
    state.reapTrashQueue();
    REQUIRE(state.liveSampleCount() >= 1);
    REQUIRE(state.channels()[0].activeSample == sharedPtr);

    // Golden-render soak: play -> mutate (clone/move/delete) -> undo -> deterministic parity
    state.applyCommand(cmd::SetStep{0, 0, true});
    AudioCommand startPlay;
    startPlay.type = AudioCommandType::SetTransportPlaying;
    startPlay.boolValue1 = true;
    startPlay.boolValue2 = true;
    engine.commandQueue().tryPush(startPlay);

    std::vector<float> refL(2048, 0.0f), refR(2048, 0.0f);
    for (int off = 0; off < 2048; off += 512)
        engine.processBlock(refL.data() + off, refR.data() + off, 512);
    for (int i = 0; i < 2048; ++i)
    {
        REQUIRE(std::isfinite(refL[static_cast<std::size_t>(i)]));
        REQUIRE(std::isfinite(refR[static_cast<std::size_t>(i)]));
    }

    REQUIRE(state.cloneChannel(0));
    REQUIRE(state.moveChannel(1, 3));
    REQUIRE(state.deleteChannel(3));
    for (int k = 0; k < 4; ++k)
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(bufL.data(), bufR.data(), 512);
        REQUIRE(guard.allocations() == 0);
        for (int i = 0; i < 512; ++i)
        {
            REQUIRE(std::isfinite(bufL[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(bufR[static_cast<std::size_t>(i)]));
        }
    }
    state.reapTrashQueue();

    REQUIRE(state.undo());
    REQUIRE(state.undo());
    REQUIRE(state.undo());
    engine.commandQueue().tryPush(startPlay);
    std::vector<float> postL(2048, 0.0f), postR(2048, 0.0f);
    for (int off = 0; off < 2048; off += 512)
        engine.processBlock(postL.data() + off, postR.data() + off, 512);

    float maxDiff = 0.0f;
    for (int i = 0; i < 2048; ++i)
    {
        maxDiff = std::max(maxDiff, std::abs(refL[static_cast<std::size_t>(i)] - postL[static_cast<std::size_t>(i)]));
        maxDiff = std::max(maxDiff, std::abs(refR[static_cast<std::size_t>(i)] - postR[static_cast<std::size_t>(i)]));
    }
    REQUIRE(maxDiff < 1e-6f);

    engine.clearActivePlanForTeardown();
    std::error_code ec;
    std::filesystem::remove(tmpWav, ec);
}

TEST_CASE("Unified PianoRollClip single source of truth: step parity, isStepOneShot, zero double-trigger, and edit logs",
          "[model][piano_roll][unified]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    const auto logDir = std::filesystem::temp_directory_path() / "leeos_unified_edit_log_test";
    std::error_code ec;
    std::filesystem::remove_all(logDir, ec);
    REQUIRE(leeos::Logger::instance().init(logDir, 2));

    // 1. ToggleStep creates an isStepOneShot note at (step*240, 60) with NoteOn-only compilation
    state.applyCommand(leeos::cmd::ToggleStep{0, 0});
    REQUIRE(state.stepAt(0, 0));
    REQUIRE(state.channels()[0].pianoRoll.size() == 1u);
    const auto& n0 = state.channels()[0].pianoRoll.notes()[0];
    REQUIRE(n0.startTick == 0);
    REQUIRE(n0.durationTicks == static_cast<int64_t>(leeos::kTicksPerSixteenth));
    REQUIRE(n0.midiNote == 60);
    REQUIRE(n0.isStepOneShot == true);
    REQUIRE_FALSE(state.channels()[0].pianoRoll.requiresPianoRollPreview(state.patternLength()));

    // compileNoteSchedule emits NoteOn only (no NoteOff) for isStepOneShot notes
    {
        std::vector<leeos::PianoRollClip> clips{state.channels()[0].pianoRoll};
        auto sched = leeos::compileNoteSchedule(clips, 16);
        REQUIRE(sched->events.size() == 1u);
        REQUIRE(sched->events[0].kind == leeos::ScheduledEventKind::NoteOn);
    }

    // 2. Resizing the step note clears isStepOneShot -> standard NoteOn + NoteOff + triggers mini-preview
    state.applyCommand(leeos::cmd::ResizeNote{0, 0, 60, 240});
    REQUIRE(state.channels()[0].pianoRoll.notes()[0].isStepOneShot == false);
    REQUIRE(state.channels()[0].pianoRoll.requiresPianoRollPreview(state.patternLength()));
    {
        std::vector<leeos::PianoRollClip> clips{state.channels()[0].pianoRoll};
        auto sched = leeos::compileNoteSchedule(clips, 16);
        REQUIRE(sched->events.size() == 2u);
        REQUIRE(sched->events[0].kind == leeos::ScheduledEventKind::NoteOn);
        REQUIRE(sched->events[1].kind == leeos::ScheduledEventKind::NoteOff);
    }

    // 3. Visual-style DeletePianoRollRange deletes step hits directly
    state.applyCommand(leeos::cmd::SetStep{0, 4, true});
    REQUIRE(state.stepAt(0, 4));
    state.applyCommand(leeos::cmd::DeletePianoRollRange{0, 0, 3840, 0, 127});
    REQUIRE(state.channels()[0].pianoRoll.empty());
    REQUIRE_FALSE(state.stepAt(0, 0));
    REQUIRE_FALSE(state.stepAt(0, 4));

    // 4. Zero double-triggering in AudioEngine when step hit plays on a hosted instrument plugin
    struct CountingPlugin final : leeos::IPluginNode
    {
        leeos::PluginDescriptor desc{"count:inst", "Counter", "Test", "", leeos::PluginFormat::Test, true, 0, 2, 0};
        int noteOnCount = 0;
        const leeos::PluginDescriptor& descriptor() const noexcept override { return desc; }
        void prepare(double, int) override {}
        void reset() noexcept override {}
        void processBlock(float* l, float* r, int n, const leeos::PluginEventSlice& ev) noexcept override
        {
            std::fill_n(l, n, 0.0f);
            std::fill_n(r, n, 0.0f);
            for (int i = 0; i < ev.count; ++i)
                if (ev.events[i].kind == leeos::PluginEventKind::NoteOn)
                    ++noteOnCount;
        }
        int ownLatencySamples() const noexcept override { return 0; }
        bool isBypassed() const noexcept override { return false; }
        void setBypassed(bool) noexcept override {}
        int paramCount() const noexcept override { return 0; }
        leeos::PluginParamInfo paramInfo(int) const override { return {}; }
        void setParamNormalized(uint32_t, float) noexcept override {}
        float getParamNormalized(uint32_t) const noexcept override { return 0.0f; }
        std::vector<uint8_t> saveStateBytes() const override { return {}; }
        bool loadStateBytes(const std::vector<uint8_t>&) override { return true; }
    };
    auto counter = std::make_shared<CountingPlugin>();
    REQUIRE(state.setChannelInstrumentPlugin(0, counter));
    state.applyCommand(leeos::cmd::SetStep{0, 0, true});
    state.applyCommand(leeos::cmd::TogglePlay{});
    std::vector<float> outL(512, 0.0f), outR(512, 0.0f);
    engine.processBlock(outL.data(), outR.data(), 512);
    REQUIRE(counter->noteOnCount == 1); // Exactly 1 trigger, zero double-trigger!
    state.applyCommand(leeos::cmd::TogglePlay{});

    // Live QWERTY/MIDI note commands also reach a hosted instrument exactly once.
    counter->noteOnCount = 0;
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 64, 0.85f, true});
    engine.processBlock(outL.data(), outR.data(), 512);
    REQUIRE(counter->noteOnCount == 1);

    // 5. :clearpr logs INFO [edit]
    state.applyCommand(leeos::cmd::ClearPianoRollChannel{0, false});
    const auto logPath = leeos::Logger::instance().logFilePath();
    std::ifstream in(logPath);
    const std::string logText((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    REQUIRE(logText.find("[INFO ] [edit]") != std::string::npos);
    REQUIRE(logText.find("Cleared Piano Roll") != std::string::npos);

    leeos::Logger::instance().shutdown();
    std::filesystem::remove_all(logDir, ec);
    engine.clearActivePlanForTeardown();
}

TEST_CASE("ProjectState live MIDI recording captures notes into PianoRollClip with quantize, loop-wrap safety, heldLiveNotes, and undo",
          "[model][state][midirec][qwerty]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    // 1. Toggle MIDI recording on
    REQUIRE_FALSE(state.isMidiRecording());
    state.applyCommand(leeos::cmd::ToggleMidiRecording{});
    REQUIRE(state.isMidiRecording());

    // Start playback so live MIDI notes record
    state.applyCommand(leeos::cmd::TogglePlay{});
    REQUIRE(state.isPlaying());

    // Trigger NoteOn at tick 0 -> heldLiveNotes tracks bit 64
    engine.telemetry().playheadTick.store(0.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 64, 100.0f / 127.0f, true});
    REQUIRE(state.heldLiveNotes().test(64));
    REQUIRE(state.channels()[0].pianoRoll.empty()); // Note finalized on NoteOff

    // Advance playhead to tick 480 and release note -> note recorded into PianoRollClip
    engine.telemetry().playheadTick.store(480.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 64, 0.0f, false});
    REQUIRE_FALSE(state.heldLiveNotes().test(64));
    REQUIRE(state.channels()[0].pianoRoll.size() == 1u);
    {
        const auto& n = state.channels()[0].pianoRoll.notes()[0];
        REQUIRE(n.midiNote == 64);
        REQUIRE(n.startTick == 0);
        REQUIRE(n.durationTicks == 480);
        REQUIRE(n.velocity == Catch::Approx(100.0f / 127.0f).margin(1e-4f));
        REQUIRE_FALSE(n.isStepOneShot);
    }

    // 2. Undo / Redo works on recorded MIDI notes
    REQUIRE(state.undo());
    REQUIRE(state.channels()[0].pianoRoll.empty());
    REQUIRE(state.redo());
    REQUIRE(state.channels()[0].pianoRoll.size() == 1u);

    // 3. Loop-wrap safety: note started near pattern end (3600) and released after wrap (240) closes at pattern end (3840)
    engine.telemetry().playheadTick.store(3600.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 67, 0.85f, true});
    engine.telemetry().playheadTick.store(240.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 67, 0.0f, false});
    REQUIRE(state.channels()[0].pianoRoll.size() == 2u);
    const auto* wrapped = state.channels()[0].pianoRoll.findNoteAt(3600, 67);
    REQUIRE(wrapped != nullptr);
    REQUIRE(wrapped->durationTicks == 240); // 3840 - 3600

    // 4. AllNotesOff clears heldLiveNotes and finalizes any in-progress recorded notes
    engine.telemetry().playheadTick.store(960.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 72, 0.9f, true});
    REQUIRE(state.heldLiveNotes().test(72));
    engine.telemetry().playheadTick.store(1440.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::AllNotesOff{});
    REQUIRE_FALSE(state.heldLiveNotes().any());
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(960, 72) != nullptr);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("ProjectState excludes count-in MIDI from takes and records first downbeat note at tick zero",
          "[model][state][midirec][countin]")
{
    constexpr int kBlock = 512;
    constexpr int kPreRollSamples = 96000;
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, kBlock);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
    state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
    state.applyCommand(leeos::cmd::ToggleMidiRecording{});
    state.applyCommand(leeos::cmd::TogglePlay{});

    std::array<float, kBlock> outL{};
    std::array<float, kBlock> outR{};
    engine.processBlock(outL.data(), outR.data(), kBlock);
    REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);

    // Notes played during pre-roll may be monitored, but never start a take note.
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.8f, true});
    REQUIRE(state.heldLiveNotes().test(60));
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.0f, false});
    REQUIRE(state.channels()[0].pianoRoll.empty());

    int renderedSamples = kBlock;
    while (renderedSamples < kPreRollSamples)
    {
        const int count = std::min(kBlock, kPreRollSamples - renderedSamples);
        engine.processBlock(outL.data(), outR.data(), count);
        renderedSamples += count;
    }
    REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 0);
    REQUIRE(engine.telemetry().playheadTick.load(std::memory_order_relaxed) == Catch::Approx(0.0).margin(1e-6));

    // First note at downbeat is recorded at tick 0; following notes keep normal timing.
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 64, 0.9f, true});
    engine.telemetry().playheadTick.store(240.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 64, 0.0f, false});
    REQUIRE(state.channels()[0].pianoRoll.size() == 1u);
    const auto* firstNote = state.channels()[0].pianoRoll.findNoteAt(0, 64);
    REQUIRE(firstNote != nullptr);
    REQUIRE(firstNote->startTick == 0);
    REQUIRE(firstNote->durationTicks == 240);

    engine.telemetry().playheadTick.store(480.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 67, 0.7f, true});
    engine.telemetry().playheadTick.store(720.0, std::memory_order_relaxed);
    state.applyCommand(leeos::cmd::TriggerLiveNote{0, 67, 0.0f, false});
    REQUIRE(state.channels()[0].pianoRoll.size() == 2u);
    const auto* subsequentNote = state.channels()[0].pianoRoll.findNoteAt(480, 67);
    REQUIRE(subsequentNote != nullptr);
    REQUIRE(subsequentNote->startTick == 480);
    REQUIRE(subsequentNote->durationTicks == 240);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("AudioEngine metronome clicks land on beats only when enabled and playing", "[engine][metronome]")
{
    constexpr int kBlock = 512;
    constexpr int kTotal = 200 * kBlock; // 102400 samples at 48kHz
    // 120 BPM (default): sixteenth = 6000 samples, beat = 24000, bar = 96000.
    constexpr int kBeatSamples = 24000;

    auto render = [](leeos::AudioEngine& eng) {
        std::vector<float> outL(static_cast<std::size_t>(kTotal), 0.0f);
        std::vector<float> outR(static_cast<std::size_t>(kTotal), 0.0f);
        for (int off = 0; off < kTotal; off += kBlock)
            eng.processBlock(outL.data() + off, outR.data() + off, kBlock);
        return std::pair{outL, outR};
    };
    auto peakNear = [](const std::vector<float>& buf, int center) {
        float peak = 0.0f;
        for (int i = center; i < std::min(center + 600, static_cast<int>(buf.size())); ++i)
            peak = std::max(peak, std::abs(buf[static_cast<std::size_t>(i)]));
        return peak;
    };
    auto pushPlay = [](leeos::AudioEngine& eng, bool playing) {
        leeos::AudioCommand play;
        play.type = leeos::AudioCommandType::SetTransportPlaying;
        play.boolValue1 = playing;
        play.boolValue2 = true;
        eng.commandQueue().tryPush(play);
    };
    auto pushMetro = [](leeos::AudioEngine& eng, bool enabled) {
        leeos::AudioCommand metro;
        metro.type = leeos::AudioCommandType::SetMetronomeEnabled;
        metro.boolValue1 = enabled;
        eng.commandQueue().tryPush(metro);
    };

    SECTION("enabled + playing renders accented/regular beat clicks")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        pushMetro(engine, true);
        pushPlay(engine, true);
        const auto [outL, outR] = render(engine);
        REQUIRE(engine.metronomeEnabled());
        const float downbeat = peakNear(outL, 0);
        const float beat1 = peakNear(outL, kBeatSamples);
        const float beat2 = peakNear(outL, 2 * kBeatSamples);
        const float bar2 = peakNear(outL, 4 * kBeatSamples);
        REQUIRE(downbeat > 0.1f);
        REQUIRE(beat1 > 0.05f);
        REQUIRE(beat2 > 0.05f);
        REQUIRE(bar2 > 0.1f);
        REQUIRE(downbeat > beat1 * 1.3f); // downbeat accented over regular beat
        REQUIRE(peakNear(outR, 0) > 0.1f);
        // No click energy midway between beats (non-beat steps stay silent).
        REQUIRE(peakNear(outL, kBeatSamples / 2) == 0.0f);
    }

    SECTION("disabled + playing is silent")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        pushPlay(engine, true);
        const auto [outL, outR] = render(engine);
        REQUIRE(peakNear(outL, 0) == 0.0f);
        REQUIRE(peakNear(outL, kBeatSamples) == 0.0f);
        REQUIRE(peakNear(outR, 0) == 0.0f);
    }

    SECTION("enabled + stopped is silent")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        pushMetro(engine, true);
        const auto [outL, outR] = render(engine);
        REQUIRE(engine.metronomeEnabled());
        REQUIRE(peakNear(outL, 0) == 0.0f);
        REQUIRE(peakNear(outL, kBeatSamples) == 0.0f);
    }

    SECTION("ProjectState metronome commands forward state to the engine")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
        leeos::ProjectState state(engine, loader, true);
        state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
        REQUIRE(state.metronomeEnabled());
        state.applyCommand(leeos::cmd::TogglePlay{});
        const auto [outL, outR] = render(engine);
        REQUIRE(engine.metronomeEnabled());
        REQUIRE(peakNear(outL, 0) > 0.1f);
        REQUIRE(peakNear(outL, kBeatSamples) > 0.05f);

        state.applyCommand(leeos::cmd::SetMetronomeEnabled{false});
        REQUIRE_FALSE(state.metronomeEnabled());
        const auto [offL, offR] = render(engine);
        REQUIRE_FALSE(engine.metronomeEnabled());
        REQUIRE(peakNear(offL, 0) == 0.0f);
    }
}

TEST_CASE("Metronome click synthesis has a deterministic transient and smooth boundaries", "[engine][metronome]")
{
    constexpr int kSamples = 1440;
    constexpr double kSampleRate = 48000.0;
    constexpr float kInitial = 0.125f;
    std::array<float, kSamples> accentedL{};
    std::array<float, kSamples> accentedR{};
    std::array<float, kSamples> repeatedL{};
    std::array<float, kSamples> repeatedR{};
    std::array<float, kSamples> regularL{};
    std::array<float, kSamples> regularR{};
    std::array<float, kSamples> repeatedRegularL{};
    std::array<float, kSamples> repeatedRegularR{};
    accentedL.fill(kInitial);
    accentedR.fill(kInitial);
    repeatedL.fill(kInitial);
    repeatedR.fill(kInitial);
    regularL.fill(kInitial);
    regularR.fill(kInitial);
    repeatedRegularL.fill(kInitial);
    repeatedRegularR.fill(kInitial);

    {
        leeos::test::RtAllocGuard guard;
        leeos::synthesizeMetronomeClick(accentedL.data(), accentedR.data(), kSamples, kSampleRate, true, 0.5f);
        leeos::synthesizeMetronomeClick(repeatedL.data(), repeatedR.data(), kSamples, kSampleRate, true, 0.5f);
        leeos::synthesizeMetronomeClick(regularL.data(), regularR.data(), kSamples, kSampleRate, false, 0.5f);
        leeos::synthesizeMetronomeClick(repeatedRegularL.data(), repeatedRegularR.data(), kSamples,
                                        kSampleRate, false, 0.5f);
        REQUIRE(guard.allocations() == 0);
    }

    auto peakAboveInitial = [](const auto& buffer) {
        float peak = 0.0f;
        for (float sample : buffer)
            peak = std::max(peak, std::abs(sample - kInitial));
        return peak;
    };
    const float accentedPeak = peakAboveInitial(accentedL);
    const float regularPeak = peakAboveInitial(regularL);
    REQUIRE(accentedPeak > regularPeak * 1.3f);

    for (int i = 0; i < kSamples; ++i)
    {
        REQUIRE(accentedL[static_cast<std::size_t>(i)] == repeatedL[static_cast<std::size_t>(i)]);
        REQUIRE(accentedR[static_cast<std::size_t>(i)] == repeatedR[static_cast<std::size_t>(i)]);
        REQUIRE(regularL[static_cast<std::size_t>(i)] == repeatedRegularL[static_cast<std::size_t>(i)]);
        REQUIRE(regularR[static_cast<std::size_t>(i)] == repeatedRegularR[static_cast<std::size_t>(i)]);
        REQUIRE(accentedL[static_cast<std::size_t>(i)] - kInitial
                == accentedR[static_cast<std::size_t>(i)] - kInitial);
        REQUIRE(regularL[static_cast<std::size_t>(i)] - kInitial
                == regularR[static_cast<std::size_t>(i)] - kInitial);
    }

    auto bodyZeroCrossings = [](const auto& buffer) {
        int crossings = 0;
        constexpr int begin = 300; // Skip the transient; inspect 6-16 ms.
        constexpr int end = 768;
        for (int i = begin + 1; i < end; ++i)
        {
            const float previous = buffer[static_cast<std::size_t>(i - 1)] - kInitial;
            const float current = buffer[static_cast<std::size_t>(i)] - kInitial;
            if ((previous < 0.0f && current >= 0.0f) || (previous > 0.0f && current <= 0.0f))
                ++crossings;
        }
        return crossings;
    };
    REQUIRE(bodyZeroCrossings(accentedL) > bodyZeroCrossings(regularL) * 1.5);

    auto highBandMagnitude = [](const auto& buffer) {
        double real = 0.0;
        double imag = 0.0;
        constexpr double frequency = 7000.0;
        constexpr int windowSamples = 192; // First 4 ms contain the noise transient.
        for (int i = 0; i < windowSamples; ++i)
        {
            const double phase = 2.0 * 3.14159265358979323846 * frequency * i / kSampleRate;
            const double sample = buffer[static_cast<std::size_t>(i)] - kInitial;
            real += sample * std::cos(phase);
            imag -= sample * std::sin(phase);
        }
        return std::sqrt(real * real + imag * imag);
    };
    REQUIRE(highBandMagnitude(accentedL) > 0.05);
    REQUIRE(highBandMagnitude(regularL) > 0.05);

    REQUIRE(accentedL[0] == kInitial);
    REQUIRE(regularL[0] == kInitial);
    REQUIRE(std::abs(accentedL[1] - accentedL[0]) < accentedPeak * 0.1f);
    REQUIRE(std::abs(regularL[1] - regularL[0]) < regularPeak * 0.1f);
    REQUIRE(std::abs(accentedL[kSamples - 192 - 1] - kInitial) > 1e-4f);
    REQUIRE(std::abs(regularL[kSamples - 192 - 1] - kInitial) > 1e-4f);
    REQUIRE(std::abs(accentedL[kSamples - 1] - kInitial) < 1e-6f);
    REQUIRE(std::abs(regularL[kSamples - 1] - kInitial) < 1e-6f);
    REQUIRE(std::abs(accentedL[kSamples - 2] - accentedL[kSamples - 1]) < accentedPeak * 0.05f);
    REQUIRE(std::abs(regularL[kSamples - 2] - regularL[kSamples - 1]) < regularPeak * 0.05f);

    std::array<float, 64> shortL{};
    std::array<float, 64> shortR{};
    leeos::synthesizeMetronomeClick(shortL.data(), shortR.data(), static_cast<int>(shortL.size()),
                                    kSampleRate, true, 0.5f);
    REQUIRE(shortL.front() == 0.0f);
    REQUIRE(shortL.back() == 0.0f);
}

TEST_CASE("ProjectState count-in commands forward effective bars to the engine", "[engine][countin]")
{
    constexpr int kBlock = 512;
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, kBlock);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
    state.applyCommand(leeos::cmd::SetMetronomeCountIn{2});
    state.applyCommand(leeos::cmd::TogglePlay{});

    std::vector<float> outL(kBlock, 0.0f), outR(kBlock, 0.0f);
    engine.processBlock(outL.data(), outR.data(), kBlock);
    REQUIRE(engine.telemetry().countInBarsRemaining.load() == 2);

    // Metronome off forwards effective 0 and cancels the running pre-roll.
    state.applyCommand(leeos::cmd::SetMetronomeEnabled{false});
    engine.processBlock(outL.data(), outR.data(), kBlock);
    REQUIRE(engine.telemetry().countInBarsRemaining.load() == 0);
}

TEST_CASE("Pattern length grows beyond 64 steps across parser, state, clock, schedule, and serializer",
          "[engine][steps][unbounded]")
{
    // 1. CommandParser accepts :steps > 64 and rejects < 1
    {
        auto ok = leeos::CommandParser::parse(":steps 128");
        REQUIRE(ok.command.has_value());
        auto* setLen = std::get_if<leeos::cmd::SetPatternLength>(&*ok.command);
        REQUIRE(setLen != nullptr);
        REQUIRE(setLen->steps == 128);

        auto badZero = leeos::CommandParser::parse(":steps 0");
        REQUIRE_FALSE(badZero.command.has_value());
        auto badNeg = leeos::CommandParser::parse(":steps -5");
        REQUIRE_FALSE(badNeg.command.has_value());
    }

    // 2. TransportClock keeps lengths > 64
    {
        leeos::TransportClock clock;
        clock.setPatternSteps(128);
        REQUIRE(clock.patternSteps() == 128);
    }

    // 3. ProjectState supports setting/toggling/querying steps >= 64
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);

    REQUIRE(state.patternLength() == 16);
    state.applyCommand(leeos::cmd::SetPatternLength{128});
    REQUIRE(state.patternLength() == 128);

    state.applyCommand(leeos::cmd::SetStep{0, 64, true});
    state.applyCommand(leeos::cmd::ToggleStep{0, 127});
    REQUIRE(state.stepAt(0, 64));
    REQUIRE(state.stepAt(0, 127));
    REQUIRE_FALSE(state.stepAt(0, 65));
    REQUIRE(state.channels()[0].pianoRoll.isStepGridCompatible(state.patternLength()));

    // 4. Compiled NoteSchedule includes step 64 and step 127
    {
        std::vector<leeos::PianoRollClip> clips{state.channels()[0].pianoRoll};
        auto sched = leeos::compileNoteSchedule(clips, state.patternLength());
        REQUIRE(sched->patternLengthTicks == 128 * static_cast<int64_t>(leeos::kTicksPerSixteenth));
        REQUIRE(sched->events.size() == 2u);
        REQUIRE(sched->events[0].tick == 64 * static_cast<int64_t>(leeos::kTicksPerSixteenth));
        REQUIRE(sched->events[1].tick == 127 * static_cast<int64_t>(leeos::kTicksPerSixteenth));
    }

    // 5. ProjectSerializer round-trips patternLength=128 and notes at step >= 64
    {
        const auto json = leeos::ProjectSerializer::toJsonString(state.captureSnapshot());
        const auto loaded = leeos::ProjectSerializer::fromJsonString(json);
        REQUIRE(loaded.ok());
        REQUIRE(loaded.snapshot->patternLength == 128);
        REQUIRE(loaded.snapshot->channels[0].notes.size() == 2u);
    }
}

TEST_CASE("ProjectSerializer folder storage: round-trip, move, legacy single file, missing media",
          "[model][serializer][project-folder]")
{
    namespace fs = std::filesystem;
    const fs::path base = fs::temp_directory_path() / "leeos_folder_storage_test";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base, ec);

    // Create a dummy external sample file
    const fs::path externalSample = base / "external_kick.wav";
    {
        std::ofstream ofs(externalSample, std::ios::binary);
        ofs << "RIFF0000WAVEfmt ";
    }

    // 1. Save to a project folder (no extension) -> creates subfolders, copies sample, writes relative path
    const fs::path projDir = base / "MySong";
    leeos::ProjectSnapshot snap;
    snap.bpm = 128.0;
    leeos::ChannelSnapshot ch;
    ch.name = "Kick";
    ch.samplePath = externalSample.string();
    snap.channels.push_back(ch);

    const auto saveRes = leeos::ProjectSerializer::saveToFile(snap, projDir.string());
    REQUIRE(saveRes.ok);
    REQUIRE(fs::exists(projDir / "project.leeos"));
    REQUIRE(fs::is_directory(projDir / "samples"));
    REQUIRE(fs::is_directory(projDir / "recordings"));
    REQUIRE(fs::is_directory(projDir / "exports"));
    REQUIRE(fs::is_directory(projDir / "backups"));
    REQUIRE(fs::exists(projDir / "samples" / "external_kick.wav"));

    // Verify stored JSON uses relative samplePath and schemaVersion = 3
    {
        std::ifstream ifs(projDir / "project.leeos");
        const std::string json((std::istreambuf_iterator<char>(ifs)),
                               std::istreambuf_iterator<char>());
        REQUIRE(json.find("\"schemaVersion\": 3") != std::string::npos);
        REQUIRE(json.find("samples/external_kick.wav") != std::string::npos);
    }

    // 2. Move the folder and remove the original external sample -> reload resolves moved sample
    const fs::path movedDir = base / "MovedSong";
    fs::rename(projDir, movedDir);
    fs::remove(externalSample, ec);

    const auto loadRes = leeos::ProjectSerializer::loadFromFile(movedDir.string());
    REQUIRE(loadRes.ok());
    REQUIRE(loadRes.snapshot->channels.size() == 1);
    const fs::path loadedSample(loadRes.snapshot->channels[0].samplePath);
    REQUIRE(loadedSample == (movedDir / "samples" / "external_kick.wav").lexically_normal());
    REQUIRE(fs::exists(loadedSample));

    // 3. Legacy single-file v2 load still works
    const fs::path legacyFile = base / "legacy_v2.leeos";
    {
        std::ofstream ofs(legacyFile);
        ofs << R"({"schemaVersion":2,"bpm":120.0,"patternLength":16,"channels":[{"name":"Hat","samplePath":"","stepMask":"0","gainDb":0.0,"pan":0.0,"pitchSemitones":0,"mute":false,"solo":false,"cutSelf":false,"targetInsert":0,"kind":"sampler","notes":[]}],"mixerNodes":[],"mixerEdges":[]})";
    }
    const auto legacyRes = leeos::ProjectSerializer::loadFromFile(legacyFile.string());
    REQUIRE(legacyRes.ok());
    REQUIRE(legacyRes.snapshot->bpm == Catch::Approx(120.0));

    // 4. Missing media on save/load warns
    leeos::ProjectSnapshot missingSnap;
    leeos::ChannelSnapshot missingCh;
    missingCh.name = "Ghost";
    missingCh.samplePath = (base / "does_not_exist.wav").string();
    missingSnap.channels.push_back(missingCh);
    const auto missingSaveRes = leeos::ProjectSerializer::saveToFile(missingSnap, (base / "MissingProj").string());
    REQUIRE(missingSaveRes.ok);
    REQUIRE_FALSE(missingSaveRes.warnings.empty());

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    const auto stateLoadRes = state.loadFromFile((base / "MissingProj").string());
    REQUIRE(stateLoadRes.ok());
    REQUIRE_FALSE(stateLoadRes.warnings.empty());

    // 5. PathsManagerModel::resolvedExportDir points to <projectFolder>/exports
    leeos::PathsManagerModel paths;
    const auto exportDir = paths.resolvedExportDir((movedDir / "project.leeos").string(), "");
    REQUIRE(exportDir == movedDir / "exports");

    fs::remove_all(base, ec);
}

TEST_CASE("Count-in downbeat pickup captures early/boundary MIDI notes and chords while dropping mid-count-in notes",
          "[model][state][countin][midirec]")
{
    namespace fs = std::filesystem;
    constexpr int kBlock = 512;
    // Default 120 BPM at 48 kHz -> 0.04 ticks/sample, 1 bar (3840 ticks) = 96000 samples.
    // Pickup window = kCountInPickupWindowTicks (240 ticks) = 6000 samples.
    auto advanceSamples = [kBlock](leeos::AudioEngine& eng, int totalSamples) {
        std::vector<float> outL(static_cast<std::size_t>(kBlock), 0.0f);
        std::vector<float> outR(static_cast<std::size_t>(kBlock), 0.0f);
        int remaining = totalSamples;
        while (remaining > 0)
        {
            const int n = std::min(kBlock, remaining);
            eng.processBlock(outL.data(), outR.data(), n);
            remaining -= n;
        }
    };

    SECTION("early single note within pickup window snaps to tick 0 and finalizes cleanly")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
        leeos::ProjectState state(engine, loader, true);

        state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
        state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
        state.applyCommand(leeos::cmd::ToggleMidiRecording{});
        state.applyCommand(leeos::cmd::TogglePlay{});

        // Advance to 3000 samples (120 ticks) before downbeat -> inside 240-tick pickup window
        advanceSamples(engine, 93000);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        REQUIRE(engine.telemetry().countInRemainingTicks.load(std::memory_order_relaxed)
                == Catch::Approx(120.0).margin(1e-2));

        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.9f, true});
        REQUIRE(state.channels()[0].pianoRoll.empty());

        // Advance 3000 samples to downbeat (tick 0), then 12000 samples to tick 480
        advanceSamples(engine, 3000);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 0);
        REQUIRE(engine.telemetry().countInRemainingTicks.load(std::memory_order_relaxed) == Catch::Approx(0.0));

        advanceSamples(engine, 12000);
        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.0f, false});

        REQUIRE(state.channels()[0].pianoRoll.size() == 1u);
        const auto& n = state.channels()[0].pianoRoll.notes()[0];
        REQUIRE(n.midiNote == 60);
        REQUIRE(n.startTick == 0);
        REQUIRE(n.durationTicks == 480);

        engine.clearActivePlanForTeardown();
    }

    SECTION("multi-note chord within pickup window is captured intact at tick 0")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
        leeos::ProjectState state(engine, loader, true);

        state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
        state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
        state.applyCommand(leeos::cmd::ToggleMidiRecording{});
        state.applyCommand(leeos::cmd::TogglePlay{});

        // Advance to 100 ticks before downbeat (93500 samples)
        advanceSamples(engine, 93500);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        REQUIRE(engine.telemetry().countInRemainingTicks.load(std::memory_order_relaxed)
                == Catch::Approx(100.0).margin(1e-2));

        for (int note : {60, 64, 67})
            state.applyCommand(leeos::cmd::TriggerLiveNote{0, note, 0.85f, true});

        advanceSamples(engine, 2500 + 12000); // cross downbeat + 480 ticks
        for (int note : {60, 64, 67})
            state.applyCommand(leeos::cmd::TriggerLiveNote{0, note, 0.0f, false});

        REQUIRE(state.channels()[0].pianoRoll.size() == 3u);
        for (int note : {60, 64, 67})
        {
            const auto* rec = state.channels()[0].pianoRoll.findNoteAt(0, note);
            REQUIRE(rec != nullptr);
            REQUIRE(rec->durationTicks == 480);
        }

        engine.clearActivePlanForTeardown();
    }

    SECTION("boundary-block hit before telemetry flips 1 -> 0 is captured at tick 0")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
        leeos::ProjectState state(engine, loader, true);

        state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
        state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
        state.applyCommand(leeos::cmd::ToggleMidiRecording{});
        state.applyCommand(leeos::cmd::TogglePlay{});

        // Stop 256 samples (10.24 ticks) before downbeat: strictly less than one 512-sample block.
        advanceSamples(engine, 96000 - 256);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        const double rem = engine.telemetry().countInRemainingTicks.load(std::memory_order_relaxed);
        REQUIRE(rem > 0.0);
        REQUIRE(rem < 20.48);

        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 62, 0.8f, true});

        // Step the boundary block; countInBarsRemaining flips to 0.
        advanceSamples(engine, 512);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 0);

        advanceSamples(engine, 12000 - 256); // land at tick 480
        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 62, 0.0f, false});

        const auto* rec = state.channels()[0].pianoRoll.findNoteAt(0, 62);
        REQUIRE(rec != nullptr);
        REQUIRE(rec->durationTicks == 480);

        engine.clearActivePlanForTeardown();
    }

    SECTION("mid-count-in note outside pickup window is audition-only and NOT recorded")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
        leeos::ProjectState state(engine, loader, true);

        state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
        state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
        state.applyCommand(leeos::cmd::ToggleMidiRecording{});
        state.applyCommand(leeos::cmd::TogglePlay{});

        // Advance only 1000 samples (40 ticks) -> 3800 ticks remaining (> 240 pickup window)
        advanceSamples(engine, 1000);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        REQUIRE(engine.telemetry().countInRemainingTicks.load(std::memory_order_relaxed)
                > leeos::kCountInPickupWindowTicks);

        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.9f, true});
        advanceSamples(engine, 1000);
        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.0f, false});

        REQUIRE(state.channels()[0].pianoRoll.empty());

        engine.clearActivePlanForTeardown();
    }

    SECTION("staccato pickup note released while still in count-in gets minTicks instead of full bar")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
        leeos::ProjectState state(engine, loader, true);

        state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
        state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
        state.applyCommand(leeos::cmd::ToggleMidiRecording{});
        state.applyCommand(leeos::cmd::TogglePlay{});

        advanceSamples(engine, 93000); // 120 ticks remaining
        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 65, 0.8f, true});
        advanceSamples(engine, 500);   // 100 ticks remaining (still in count-in)
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 65, 0.0f, false});

        REQUIRE(state.channels()[0].pianoRoll.size() == 1u);
        const auto& n = state.channels()[0].pianoRoll.notes()[0];
        REQUIRE(n.startTick == 0);
        REQUIRE(n.durationTicks == static_cast<int64_t>(leeos::kTicksPerSixteenth));

        engine.clearActivePlanForTeardown();
    }

    SECTION("non-zero start position snaps pickup note to start tick")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
        leeos::ProjectState state(engine, loader, true);

        leeos::AudioCommand seek;
        seek.type = leeos::AudioCommandType::SetPlayheadTick;
        seek.doubleValue = 960.0;
        engine.commandQueue().tryPush(seek);
        advanceSamples(engine, kBlock);

        state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
        state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
        state.applyCommand(leeos::cmd::ToggleMidiRecording{});
        state.applyCommand(leeos::cmd::TogglePlay{});

        advanceSamples(engine, 93000); // 120 ticks before tick 960
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 69, 0.85f, true});

        advanceSamples(engine, 3000 + 12000); // tick 960 + 480 = 1440
        state.applyCommand(leeos::cmd::TriggerLiveNote{0, 69, 0.0f, false});

        const auto* rec = state.channels()[0].pianoRoll.findNoteAt(960, 69);
        REQUIRE(rec != nullptr);
        REQUIRE(rec->durationTicks == 480);

        engine.clearActivePlanForTeardown();
    }

    SECTION("activePlan == nullptr still updates countInRemainingTicks telemetry")
    {
        leeos::AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        REQUIRE(engine.activePlan() == nullptr);

        leeos::AudioCommand ci;
        ci.type = leeos::AudioCommandType::SetCountInBars;
        ci.intValue = 1;
        engine.commandQueue().tryPush(ci);

        leeos::AudioCommand play;
        play.type = leeos::AudioCommandType::SetTransportPlaying;
        play.boolValue1 = true;
        engine.commandQueue().tryPush(play);

        advanceSamples(engine, 48000); // half bar
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        REQUIRE(engine.telemetry().countInRemainingTicks.load(std::memory_order_relaxed)
                == Catch::Approx(1920.0).margin(1e-2));
    }

    SECTION("non-RT Layer 1 Logger records transport, midirec, pickup capture, and mid-count-in drop")
    {
        const fs::path logDir = fs::temp_directory_path() / "leeosdaw_test_countin_log";
        std::error_code ec;
        fs::remove_all(logDir, ec);
        REQUIRE(leeos::Logger::instance().init(logDir, 1));
        const fs::path logPath = leeos::Logger::instance().logFilePath();

        {
            leeos::AudioEngine engine;
            engine.prepareToPlay(48000.0, kBlock);
            leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
            leeos::ProjectState state(engine, loader, true);

            state.applyCommand(leeos::cmd::SetMetronomeEnabled{true});
            state.applyCommand(leeos::cmd::SetMetronomeCountIn{1});
            state.applyCommand(leeos::cmd::ToggleMidiRecording{});
            state.applyCommand(leeos::cmd::TogglePlay{});

            // Mid-count-in drop
            advanceSamples(engine, 1000);
            state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.8f, true});
            state.applyCommand(leeos::cmd::TriggerLiveNote{0, 60, 0.0f, false});

            // Pickup capture
            advanceSamples(engine, 92000); // total 93000 -> 120 ticks remaining
            state.applyCommand(leeos::cmd::TriggerLiveNote{0, 64, 0.8f, true});
            advanceSamples(engine, 3000);
            state.applyCommand(leeos::cmd::TriggerLiveNote{0, 64, 0.0f, false});

            state.applyCommand(leeos::cmd::TogglePlay{});
            engine.clearActivePlanForTeardown();
        }

        leeos::Logger::instance().shutdown();
        std::ifstream ifs(logPath);
        REQUIRE(ifs.is_open());
        const std::string contents((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        fs::remove_all(logDir, ec);

        REQUIRE(contents.find("[transport] play ") != std::string::npos);
        REQUIRE(contents.find("[transport] stop ") != std::string::npos);
        REQUIRE(contents.find("[midirec] MIDI Record: ON") != std::string::npos);
        REQUIRE(contents.find("[midirec] Count-in drop (outside pickup window)") != std::string::npos);
        REQUIRE(contents.find("[midirec] Count-in pickup capture") != std::string::npos);
    }
}
