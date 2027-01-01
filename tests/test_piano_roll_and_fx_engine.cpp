#include "TestHelpers.h"
#include "engine/AudioEngine.h"
#include "engine/MixerDag.h"
#include "engine/TestPluginNode.h"
#include "model/PianoRoll.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

using namespace leeos;

namespace
{

std::shared_ptr<SampleData> makeSineSample(double sampleRate, double freqHz, int numFrames)
{
    auto s = std::make_shared<SampleData>();
    s->sampleRate = sampleRate;
    s->numChannels = 1;
    s->numFrames = numFrames;
    s->left.resize(static_cast<size_t>(numFrames));
    s->right.resize(static_cast<size_t>(numFrames));
    for (int i = 0; i < numFrames; ++i)
    {
        const float v = static_cast<float>(0.8 * std::sin(2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate));
        s->left[static_cast<size_t>(i)] = v;
        s->right[static_cast<size_t>(i)] = v;
    }
    return s;
}

std::shared_ptr<SampleData> makeImpulseSample(double sampleRate, int numFrames = 64)
{
    auto s = std::make_shared<SampleData>();
    s->sampleRate = sampleRate;
    s->numChannels = 1;
    s->numFrames = numFrames;
    s->left.assign(static_cast<size_t>(numFrames), 0.0f);
    s->right.assign(static_cast<size_t>(numFrames), 0.0f);
    s->left[0] = 1.0f;
    s->right[0] = 1.0f;
    return s;
}

int countZeroCrossings(const std::vector<float>& buf, int startIdx, int endIdx)
{
    int count = 0;
    for (int i = startIdx + 1; i < endIdx; ++i)
    {
        if ((buf[static_cast<size_t>(i - 1)] <= 0.0f && buf[static_cast<size_t>(i)] > 0.0f) ||
            (buf[static_cast<size_t>(i - 1)] >= 0.0f && buf[static_cast<size_t>(i)] < 0.0f))
        {
            ++count;
        }
    }
    return count;
}

} // namespace

TEST_CASE("AudioEngine evaluates CompiledNoteSchedule chords and FL-style Slide pitch glides with zero RT allocs", "[pianoroll][engine][rt]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);

    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    std::vector<MixerEdgeSpec> edges;
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<size_t>(i)].nodeId = i;
    for (int i = 1; i < kNumMixerNodes; ++i)
        edges.push_back(MixerEdgeSpec{i, kMasterNodeId});

    auto compiledPlan = MixerDag::compile(nodes, edges, 4096, 48000.0);
    REQUIRE(compiledPlan.ok());

    auto sineSample = makeSineSample(48000.0, 200.0, 48000);

    // Channel 0: sustained C4 (60) for 960 ticks + Slide note to C5 (72) from tick 240..480 (1 octave up -> 400 Hz)
    std::vector<PianoRollClip> clips(1);
    clips[0].addNote(0, 960, 60, 1.0f, false);
    clips[0].addNote(240, 240, 72, 1.0f, true);
    auto schedule = compileNoteSchedule(clips, 16);

    AudioCommand cmdPlan;
    cmdPlan.type = AudioCommandType::SwapPlan;
    cmdPlan.ptrValue = compiledPlan.plan.get();
    REQUIRE(engine.commandQueue().tryPush(cmdPlan));

    AudioCommand cmdSample;
    cmdSample.type = AudioCommandType::SetChannelSample;
    cmdSample.channelIndex = 0;
    cmdSample.ptrValue = sineSample.get();
    REQUIRE(engine.commandQueue().tryPush(cmdSample));

    AudioCommand cmdParams;
    cmdParams.type = AudioCommandType::SetChannelParams;
    cmdParams.channelIndex = 0;
    cmdParams.floatValue1 = 1.0f;
    cmdParams.floatValue2 = 0.0f;
    cmdParams.intValue = 1;
    REQUIRE(engine.commandQueue().tryPush(cmdParams));

    AudioCommand cmdSched;
    cmdSched.type = AudioCommandType::SwapNoteSchedule;
    cmdSched.ptrValue = schedule.get();
    REQUIRE(engine.commandQueue().tryPush(cmdSched));

    AudioCommand cmdBpm;
    cmdBpm.type = AudioCommandType::SetBpm;
    cmdBpm.doubleValue = 120.0; // 240 ticks = 6000 samples
    REQUIRE(engine.commandQueue().tryPush(cmdBpm));

    AudioCommand cmdPlay;
    cmdPlay.type = AudioCommandType::SetTransportPlaying;
    cmdPlay.boolValue1 = true;
    cmdPlay.boolValue2 = true;
    REQUIRE(engine.commandQueue().tryPush(cmdPlay));

    // Render 24000 samples (960 ticks = 0.5 s) in 128-sample blocks
    constexpr int totalSamples = 24000;
    std::vector<float> outL(totalSamples, 0.0f);
    std::vector<float> outR(totalSamples, 0.0f);

    for (int off = 0; off < totalSamples; off += 128)
    {
        const int n = std::min(128, totalSamples - off);
        std::size_t allocs = 0;
        {
            leeos::test::RtAllocGuard guard;
            engine.processBlock(outL.data() + off, outR.data() + off, n);
            allocs = guard.allocations();
        }
        REQUIRE(allocs == 0);
    }
    leeos::test::assertBufferFinite(outL.data(), outR.data(), totalSamples);

    // Before slide (samples 500..5500, ~200 Hz) vs after slide (samples 13000..18000, ~400 Hz)
    const int zcBefore = countZeroCrossings(outL, 500, 5500);
    const int zcAfter = countZeroCrossings(outL, 13000, 18000);
    REQUIRE(zcBefore > 30);
    REQUIRE(zcAfter > static_cast<int>(zcBefore * 1.8)); // ~2x frequency after 1-octave slide!

    // Swap out schedule and verify retirement on trashQueue
    AudioCommand cmdClearSched;
    cmdClearSched.type = AudioCommandType::SwapNoteSchedule;
    cmdClearSched.ptrValue = nullptr;
    REQUIRE(engine.commandQueue().tryPush(cmdClearSched));
    std::vector<float> tmpL(128, 0.0f), tmpR(128, 0.0f);
    engine.processBlock(tmpL.data(), tmpR.data(), 128);

    RetiredPtr retired;
    REQUIRE(engine.trashQueue().tryPop(retired));
    REQUIRE(retired.kind == RetiredKind::NoteSchedule);
    REQUIRE(retired.ptr == schedule.get());

    engine.clearActivePlanForTeardown();
}

TEST_CASE("MixerDag + AudioEngine aligns 512-sample TestPluginNode FX with parallel 0-latency insert via PDC", "[plugins][mixer][pdc][rt]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 1024);

    auto fx512 = std::make_shared<TestPluginNode>(TestPluginMode::Effect, "Delay512", 512);
    fx512->prepare(48000.0, 1024);
    fx512->setParamNormalized(TestPluginNode::kParamGain, 1.0f);
    fx512->setParamNormalized(TestPluginNode::kParamSecondary, 0.0f);

    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    std::vector<MixerEdgeSpec> edges;
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<size_t>(i)].nodeId = i;
    for (int i = 1; i < kNumMixerNodes; ++i)
        edges.push_back(MixerEdgeSpec{i, kMasterNodeId});

    nodes[1].fxSlots[0] = fx512.get();
    nodes[1].fxSlotCount = 1;

    auto compiled = MixerDag::compile(nodes, edges, 4096, 48000.0);
    REQUIRE(compiled.ok());
    REQUIRE(compiled.plan->ownLatencySamples[1] == 512);
    REQUIRE(compiled.plan->totalMasterLatencySamples == 512);

    auto impulse = makeImpulseSample(48000.0, 64);

    AudioCommand cmdPlan;
    cmdPlan.type = AudioCommandType::SwapPlan;
    cmdPlan.ptrValue = compiled.plan.get();
    engine.commandQueue().tryPush(cmdPlan);

    // Channel 0 -> Insert 1 (512-sample FX), Channel 1 -> Insert 2 (0-sample FX)
    for (int ch = 0; ch < 2; ++ch)
    {
        AudioCommand cs;
        cs.type = AudioCommandType::SetChannelSample;
        cs.channelIndex = ch;
        cs.ptrValue = impulse.get();
        engine.commandQueue().tryPush(cs);

        AudioCommand cp;
        cp.type = AudioCommandType::SetChannelParams;
        cp.channelIndex = ch;
        cp.floatValue1 = 1.0f;
        cp.floatValue2 = 0.0f;
        cp.intValue = ch + 1;
        engine.commandQueue().tryPush(cp);

        engine.midiQueue().tryPush(MidiNoteEvent{ch, 60, 1.0f, true, 0});
    }

    std::vector<float> outL(1024, 0.0f);
    std::vector<float> outR(1024, 0.0f);

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 1024);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(outL.data(), outR.data(), 1024);

    // Both branches sum coherently on exact sample 512; zero energy at sample 0!
    REQUIRE(std::abs(outL[0]) < 1e-6f);
    REQUIRE(outL[512] > 0.6f); // two centered branches summed: 2 * (sqrt(0.5)^3) = ~0.7071
    REQUIRE(std::abs(outL[511]) < 1e-5f);
    REQUIRE(std::abs(outL[513]) < 1e-5f);

    // Bypass FX, recompile -> latency drops to 0 and impulse arrives at sample 0
    fx512->setBypassed(true);
    auto compiledBypass = MixerDag::compile(nodes, edges, 4096, 48000.0);
    REQUIRE(compiledBypass.ok());
    REQUIRE(compiledBypass.plan->totalMasterLatencySamples == 0);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("AudioEngine hosts TestPluginNode Synth as channel instrument with zero RT allocs", "[plugins][engine][rt]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);

    auto synth = std::make_shared<TestPluginNode>(TestPluginMode::Synth, "LeadSynth", 0);
    synth->prepare(48000.0, 512);

    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    std::vector<MixerEdgeSpec> edges;
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<size_t>(i)].nodeId = i;
    for (int i = 1; i < kNumMixerNodes; ++i)
        edges.push_back(MixerEdgeSpec{i, kMasterNodeId});
    auto compiled = MixerDag::compile(nodes, edges, 4096, 48000.0);
    REQUIRE(compiled.ok());

    AudioCommand cPlan;
    cPlan.type = AudioCommandType::SwapPlan;
    cPlan.ptrValue = compiled.plan.get();
    engine.commandQueue().tryPush(cPlan);

    AudioCommand cParams;
    cParams.type = AudioCommandType::SetChannelParams;
    cParams.channelIndex = 0;
    cParams.floatValue1 = 1.0f;
    cParams.floatValue2 = 0.0f;
    cParams.intValue = 1;
    engine.commandQueue().tryPush(cParams);

    AudioCommand cInst;
    cInst.type = AudioCommandType::SetChannelInstrumentPlugin;
    cInst.channelIndex = 0;
    cInst.ptrValue = synth.get();
    engine.commandQueue().tryPush(cInst);

    engine.midiQueue().tryPush(MidiNoteEvent{0, 64, 0.9f, true, 0});

    std::vector<float> outL(512, 0.0f);
    std::vector<float> outR(512, 0.0f);
    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        engine.processBlock(outL.data(), outR.data(), 512);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(outL.data(), outR.data(), 512);

    float peak = 0.0f;
    for (float s : outL)
        peak = std::max(peak, std::abs(s));
    REQUIRE(peak > 0.02f);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("AudioEngine count-in gates pattern notes until pre-roll ends, clicks on every beat", "[engine][countin]")
{
    // 120 BPM at 48 kHz: beat = 24000 samples, bar = 96000 samples.
    constexpr int kBlock = 512;
    constexpr int kPreRoll = 96000; // 1 bar
    constexpr int kTotal = kPreRoll + 24000;

    auto peakIn = [](const std::vector<float>& buf, int begin, int end) {
        float peak = 0.0f;
        for (int i = begin; i < end && i < static_cast<int>(buf.size()); ++i)
            peak = std::max(peak, std::abs(buf[static_cast<size_t>(i)]));
        return peak;
    };

    auto setup = [](AudioEngine& engine, std::unique_ptr<CompiledAudioPlan>& planOut,
                    std::shared_ptr<const CompiledNoteSchedule>& schedOut,
                    std::shared_ptr<SampleData>& sampleOut, int countInBars) {
        std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
        std::vector<MixerEdgeSpec> edges;
        for (int i = 0; i < kNumMixerNodes; ++i)
        {
            nodes[static_cast<size_t>(i)].nodeId = i;
            nodes[static_cast<size_t>(i)].fxSlotCount = 0;
        }
        for (int i = 1; i < kNumMixerNodes; ++i)
            edges.push_back(MixerEdgeSpec{i, kMasterNodeId});
        auto compiled = MixerDag::compile(nodes, edges, 4096, 48000.0);
        planOut = std::move(compiled.plan);

        sampleOut = makeSineSample(48000.0, 200.0, 48000);
        std::vector<PianoRollClip> clips(1);
        clips[0].addNote(0, 960, 60, 1.0f, false);
        schedOut = compileNoteSchedule(clips, 16);

        AudioCommand c;
        c.type = AudioCommandType::SwapPlan; c.ptrValue = planOut.get();
        engine.commandQueue().tryPush(c);
        c = AudioCommand{}; c.type = AudioCommandType::SwapNoteSchedule; c.ptrValue = schedOut.get();
        engine.commandQueue().tryPush(c);
        c = AudioCommand{}; c.type = AudioCommandType::SetChannelSample; c.channelIndex = 0; c.ptrValue = sampleOut.get();
        engine.commandQueue().tryPush(c);
        c = AudioCommand{}; c.type = AudioCommandType::SetChannelParams; c.channelIndex = 0;
        c.floatValue1 = 1.0f; c.floatValue2 = 0.0f; c.intValue = 1;
        engine.commandQueue().tryPush(c);
        c = AudioCommand{}; c.type = AudioCommandType::SetBpm; c.doubleValue = 120.0;
        engine.commandQueue().tryPush(c);
        c = AudioCommand{}; c.type = AudioCommandType::SetMetronomeEnabled; c.boolValue1 = true;
        engine.commandQueue().tryPush(c);
        c = AudioCommand{}; c.type = AudioCommandType::SetCountInBars; c.intValue = countInBars;
        engine.commandQueue().tryPush(c);
        c = AudioCommand{}; c.type = AudioCommandType::SetTransportPlaying; c.boolValue1 = true; c.boolValue2 = true;
        engine.commandQueue().tryPush(c);
    };

    SECTION("1-bar count-in: clicks during pre-roll, note only after it ends")
    {
        AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        std::unique_ptr<CompiledAudioPlan> plan;
        std::shared_ptr<const CompiledNoteSchedule> sched;
        std::shared_ptr<SampleData> sample;
        setup(engine, plan, sched, sample, 1);

        std::vector<float> outL(static_cast<size_t>(kTotal), 0.0f);
        std::vector<float> outR(static_cast<size_t>(kTotal), 0.0f);
        engine.processBlock(outL.data(), outR.data(), kBlock);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);
        for (int off = kBlock; off < kTotal; off += kBlock)
        {
            const int n = std::min(kBlock, kTotal - off);
            engine.processBlock(outL.data() + off, outR.data() + off, n);
        }
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 0);

        // Click on every beat of the pre-roll bar.
        REQUIRE(peakIn(outL, 0, 600) > 0.05f);
        REQUIRE(peakIn(outL, 24000, 24600) > 0.05f);
        REQUIRE(peakIn(outL, 48000, 48600) > 0.05f);
        REQUIRE(peakIn(outL, 72000, 72600) > 0.05f);
        // No pattern note energy between clicks during pre-roll (gated).
        REQUIRE(peakIn(outL, 12000, 23000) == 0.0f);
        REQUIRE(peakIn(outL, 60000, 71000) == 0.0f);
        // Note sounds after pre-roll ends (past the downbeat click decay).
        REQUIRE(peakIn(outL, kPreRoll + 3000, kPreRoll + 12000) > 0.1f);
        engine.clearActivePlanForTeardown();
    }

    SECTION("count-in 0: note starts immediately")
    {
        AudioEngine engine;
        engine.prepareToPlay(48000.0, kBlock);
        std::unique_ptr<CompiledAudioPlan> plan;
        std::shared_ptr<const CompiledNoteSchedule> sched;
        std::shared_ptr<SampleData> sample;
        setup(engine, plan, sched, sample, 0);

        std::vector<float> outL(24000, 0.0f);
        std::vector<float> outR(24000, 0.0f);
        for (int off = 0; off < 24000; off += kBlock)
        {
            const int n = std::min(kBlock, 24000 - off);
            engine.processBlock(outL.data() + off, outR.data() + off, n);
        }
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 0);
        REQUIRE(peakIn(outL, 3000, 12000) > 0.1f); // sustained note, past click decay
        engine.clearActivePlanForTeardown();
    }
}

TEST_CASE("AudioEngine renders live MIDI at its event offset during and after count-in", "[engine][countin][midi]")
{
    constexpr int kBlock = 512;
    constexpr int kPreRollSamples = 96000;
    constexpr int kLastClickEnd = 72000 + 1440;
    auto makeEngine = [kBlock](AudioEngine& engine, std::unique_ptr<CompiledAudioPlan>& plan,
                               std::shared_ptr<TestPluginNode>& plugin, int countInBars) {
        engine.prepareToPlay(48000.0, kBlock);
        std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
        std::vector<MixerEdgeSpec> edges;
        for (int i = 0; i < kNumMixerNodes; ++i)
        {
            nodes[static_cast<std::size_t>(i)].nodeId = i;
            nodes[static_cast<std::size_t>(i)].fxSlotCount = 0;
        }
        for (int i = 1; i < kNumMixerNodes; ++i)
            edges.push_back(MixerEdgeSpec{i, kMasterNodeId});
        auto compiled = MixerDag::compile(nodes, edges, 4096, 48000.0);
        REQUIRE(compiled.ok());
        plan = std::move(compiled.plan);
        plugin = std::make_shared<TestPluginNode>(TestPluginMode::Synth, "CountInLiveMidi");
        plugin->prepare(48000.0, kBlock);

        AudioCommand command;
        command.type = AudioCommandType::SwapPlan;
        command.ptrValue = plan.get();
        REQUIRE(engine.commandQueue().tryPush(command));
        command = AudioCommand{};
        command.type = AudioCommandType::SetChannelInstrumentPlugin;
        command.channelIndex = 0;
        command.ptrValue = plugin.get();
        REQUIRE(engine.commandQueue().tryPush(command));
        command = AudioCommand{};
        command.type = AudioCommandType::SetChannelParams;
        command.channelIndex = 0;
        command.floatValue1 = 1.0f;
        command.intValue = 1;
        REQUIRE(engine.commandQueue().tryPush(command));
        command = AudioCommand{};
        command.type = AudioCommandType::SetMetronomeEnabled;
        command.boolValue1 = countInBars > 0;
        REQUIRE(engine.commandQueue().tryPush(command));
        command = AudioCommand{};
        command.type = AudioCommandType::SetCountInBars;
        command.intValue = countInBars;
        REQUIRE(engine.commandQueue().tryPush(command));
        command = AudioCommand{};
        command.type = AudioCommandType::SetTransportPlaying;
        command.boolValue1 = true;
        command.boolValue2 = true;
        REQUIRE(engine.commandQueue().tryPush(command));
    };
    auto render = [kBlock](AudioEngine& engine, int samples) {
        std::array<float, kBlock> left{};
        std::array<float, kBlock> right{};
        while (samples > 0)
        {
            const int count = std::min(samples, kBlock);
            engine.processBlock(left.data(), right.data(), count);
            samples -= count;
        }
    };
    auto triggerAndCheckOffset = [kBlock](AudioEngine& engine, const std::shared_ptr<TestPluginNode>& plugin,
                                          int offset, PluginEventKind expectedKind = PluginEventKind::NoteOn) {
        plugin->resetObservation();
        MidiNoteEvent event{0, 60, expectedKind == PluginEventKind::NoteOn ? 0.8f : 0.0f,
                            expectedKind == PluginEventKind::NoteOn, offset};
        REQUIRE(engine.midiQueue().tryPush(event));
        std::array<float, kBlock> left{};
        std::array<float, kBlock> right{};
        engine.processBlock(left.data(), right.data(), kBlock);
        REQUIRE(plugin->observedEventCount() == 1);
        REQUIRE(plugin->observedEvent(0).kind == expectedKind);
        REQUIRE(plugin->observedEvent(0).sampleOffset == offset);
        if (expectedKind == PluginEventKind::NoteOn)
        {
            float peak = 0.0f;
            for (int i = offset + 1; i < kBlock; ++i)
                peak = std::max(peak, std::abs(left[static_cast<std::size_t>(i)]));
            REQUIRE(peak > 0.01f);
        }
    };

    SECTION("after final count-in click, live note is delivered immediately")
    {
        AudioEngine engine;
        std::unique_ptr<CompiledAudioPlan> plan;
        std::shared_ptr<TestPluginNode> plugin;
        makeEngine(engine, plan, plugin, 1);
        render(engine, kLastClickEnd + 160);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);

        triggerAndCheckOffset(engine, plugin, 137);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 1);

        // The live event is monitored during pre-roll; scheduled pattern notes
        // remain gated by the existing count-in regression above.
        render(engine, kPreRollSamples - kLastClickEnd - 160 - kBlock);
        triggerAndCheckOffset(engine, plugin, 91);
        REQUIRE(engine.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) == 0);
        engine.clearActivePlanForTeardown();
    }

    SECTION("count-in disabled preserves live event offset")
    {
        AudioEngine engine;
        std::unique_ptr<CompiledAudioPlan> plan;
        std::shared_ptr<TestPluginNode> plugin;
        makeEngine(engine, plan, plugin, 0);
        triggerAndCheckOffset(engine, plugin, 73);
        engine.clearActivePlanForTeardown();
    }
}
