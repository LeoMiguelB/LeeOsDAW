#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/MixerDag.h"
#include "engine/TestPluginNode.h"
#include "model/Playlist.h"
#include "TestHelpers.h"

#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

using namespace leeos;

namespace
{

double estimateFrequencyZeroCrossings(const std::vector<float>& buffer, int start, int end, double sampleRate)
{
    int crossings = 0;
    for (int i = start + 1; i < end; ++i)
    {
        if (buffer[static_cast<std::size_t>(i - 1)] <= 0.0f && buffer[static_cast<std::size_t>(i)] > 0.0f)
            ++crossings;
    }
    return static_cast<double>(crossings) / (static_cast<double>(end - start) / sampleRate);
}

} // namespace

TEST_CASE("Song mode Playlist Pattern clip delivers authored Piano Roll notes to instrument plugins",
          "[engine][playlist][piano_roll][plugin]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);

    auto synth = std::make_shared<TestPluginNode>(TestPluginMode::Synth, "PatternSynth", 0);
    synth->prepare(48000.0, 512);

    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    std::vector<MixerEdgeSpec> edges;
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<std::size_t>(i)].nodeId = i;
    for (int i = 1; i <= kNumMixerInserts; ++i)
        edges.push_back(MixerEdgeSpec{i, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    auto dag = MixerDag::compile(nodes, edges, 4096, 48000.0);
    REQUIRE(dag.ok());

    std::vector<PatternData> patterns(1);
    patterns[0].channelPianoRolls[0].addNote(960, 240, 72, 0.85f, false);

    PlaylistModel pl;
    PlaylistClip clip;
    clip.kind = PlaylistClipKind::Pattern;
    clip.trackIndex = 0;
    clip.startTick = kTicksPerBar / 2;
    clip.durationTicks = kTicksPerBar;
    clip.patternOffsetTicks = 960;
    clip.patternIndex = 0;
    pl.addClip(clip);

    auto compiled = compilePlaylistPlan(pl, patterns, 4);
    REQUIRE(compiled != nullptr);
    REQUIRE(compiled->songNoteEvents.size() == 2u);
    REQUIRE(compiled->songNoteEvents[0].tick == clip.startTick);
    REQUIRE(compiled->songNoteEvents[0].channelIndex == 0);
    REQUIRE(compiled->songNoteEvents[0].midiNote == 72);
    REQUIRE(compiled->songNoteEvents[0].velocity == Catch::Approx(0.85f).margin(1e-6f));
    REQUIRE(compiled->songNoteEvents[0].kind == ScheduledEventKind::NoteOn);
    REQUIRE(compiled->songNoteEvents[1].kind == ScheduledEventKind::NoteOff);
    REQUIRE(compiled->songNoteEvents[1].midiNote == 72);

    AudioCommand c;
    c.type = AudioCommandType::SwapPlan;
    c.ptrValue = dag.plan.get();
    engine.commandQueue().tryPush(c);
    c = {};
    c.type = AudioCommandType::SetChannelParams;
    c.channelIndex = 0;
    c.floatValue1 = 1.0f;
    c.intValue = 1;
    engine.commandQueue().tryPush(c);
    c = {};
    c.type = AudioCommandType::SetChannelInstrumentPlugin;
    c.channelIndex = 0;
    c.ptrValue = synth.get();
    engine.commandQueue().tryPush(c);
    c = {};
    c.type = AudioCommandType::SwapPlaylistPlan;
    c.ptrValue = compiled.get();
    engine.commandQueue().tryPush(c);
    c = {};
    c.type = AudioCommandType::SetTransportMode;
    c.intValue = 1;
    engine.commandQueue().tryPush(c);
    c = {};
    c.type = AudioCommandType::SetBpm;
    c.doubleValue = 120.0;
    engine.commandQueue().tryPush(c);
    c = {};
    c.type = AudioCommandType::SetTransportPlaying;
    c.boolValue1 = true;
    engine.commandQueue().tryPush(c);

    synth->resetObservation();
    std::vector<float> outL(98304, 0.0f);
    std::vector<float> outR(98304, 0.0f);
    for (int off = 0; off < 98304; off += 512)
        engine.processBlock(outL.data() + off, outR.data() + off, 512);

    bool sawNoteOn72 = false;
    bool sawNoteOff72 = false;
    float peak = 0.0f;
    for (float s : outL)
        peak = std::max(peak, std::abs(s));
    for (int i = 0; i < synth->observedEventCount(); ++i)
    {
        const auto ev = synth->observedEvent(i);
        if (ev.kind == PluginEventKind::NoteOn && ev.midiNote == 72)
        {
            sawNoteOn72 = true;
            REQUIRE(ev.velocity == Catch::Approx(0.85f).margin(1e-6f));
            REQUIRE(ev.sampleOffset == 384);
        }
        if (ev.kind == PluginEventKind::NoteOff && ev.midiNote == 72)
        {
            sawNoteOff72 = true;
            REQUIRE(ev.sampleOffset == 240);
        }
    }
    REQUIRE(sawNoteOn72);
    REQUIRE(sawNoteOff72);
    REQUIRE(peak > 0.02f);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("AudioEngine Song mode plays Pattern clips, STFT-stretched Audio clips, and Automation with zero RT allocs", "[phase3][playlist][engine][rt]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);

    auto synth = std::make_shared<TestPluginNode>(TestPluginMode::Synth, "LeadSynth", 0);
    synth->prepare(48000.0, 512);

    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    std::vector<MixerEdgeSpec> edges;
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<std::size_t>(i)].nodeId = i;
    for (int i = 1; i <= kNumMixerInserts; ++i)
        edges.push_back(MixerEdgeSpec{i, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    auto dag = MixerDag::compile(nodes, edges, 4096, 48000.0);
    REQUIRE(dag.ok());

    SampleData loopSample;
    loopSample.sampleRate = 48000.0;
    loopSample.numFrames = 48000;
    loopSample.left.resize(48000);
    loopSample.right.resize(48000);
    for (int i = 0; i < 48000; ++i)
    {
        const float v = 0.4f * std::sin(2.0f * std::numbers::pi_v<float> * 220.0f * static_cast<float>(i) / 48000.0f);
        loopSample.left[static_cast<std::size_t>(i)] = v;
        loopSample.right[static_cast<std::size_t>(i)] = v;
    }

    std::vector<PatternData> patterns(1);
    patterns[0].channelPianoRolls[0].addNote(0, 960, 60, 0.9f, false);

    PlaylistModel pl;
    PlaylistClip pClip;
    pClip.kind = PlaylistClipKind::Pattern;
    pClip.trackIndex = 0;
    pClip.startTick = 0;
    pClip.durationTicks = kTicksPerBar;
    pClip.patternIndex = 0;
    pl.addClip(pClip);

    PlaylistClip aClip;
    aClip.kind = PlaylistClipKind::Audio;
    aClip.trackIndex = 1;
    aClip.startTick = 0;
    aClip.durationTicks = kTicksPerBar;
    aClip.sample = &loopSample;
    aClip.targetInsert = 2;
    aClip.stretchEnabled = true;
    aClip.stretchRatio = 1.25f;
    aClip.originalBpm = 120.0;
    pl.addClip(aClip);

    PlaylistClip autoClip;
    autoClip.kind = PlaylistClipKind::Automation;
    autoClip.trackIndex = 2;
    autoClip.startTick = 0;
    autoClip.durationTicks = kTicksPerBar;
    autoClip.autoTargetKind = AutomationTargetKind::PluginParam;
    autoClip.autoTargetPlugin = synth.get();
    autoClip.autoParamId = 0;
    autoClip.autoPoints = {{0, 0.2f}, {kTicksPerBar, 0.9f}};
    pl.addClip(autoClip);

    auto compiledPl = compilePlaylistPlan(pl, patterns, 4);
    REQUIRE(compiledPl != nullptr);

    // Push setup commands
    {
        AudioCommand c;
        c.type = AudioCommandType::SwapPlan;
        c.ptrValue = dag.plan.get();
        engine.commandQueue().tryPush(c);
    }
    {
        AudioCommand c;
        c.type = AudioCommandType::SetChannelParams;
        c.channelIndex = 0;
        c.floatValue1 = 1.0f;
        c.intValue = 1;
        engine.commandQueue().tryPush(c);
    }
    {
        AudioCommand c;
        c.type = AudioCommandType::SetChannelInstrumentPlugin;
        c.channelIndex = 0;
        c.ptrValue = synth.get();
        engine.commandQueue().tryPush(c);
    }
    {
        AudioCommand c;
        c.type = AudioCommandType::SwapPlaylistPlan;
        c.ptrValue = compiledPl.get();
        engine.commandQueue().tryPush(c);
    }
    {
        AudioCommand c;
        c.type = AudioCommandType::SetTransportMode;
        c.intValue = 1; // Song mode
        engine.commandQueue().tryPush(c);
    }
    {
        AudioCommand c;
        c.type = AudioCommandType::SetBpm;
        c.doubleValue = 120.0;
        engine.commandQueue().tryPush(c);
    }
    {
        AudioCommand c;
        c.type = AudioCommandType::SetTransportPlaying;
        c.boolValue1 = true;
        engine.commandQueue().tryPush(c);
    }

    constexpr int totalFrames = 24000;
    std::vector<float> outL(totalFrames, 0.0f);
    std::vector<float> outR(totalFrames, 0.0f);
    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        for (int off = 0; off < totalFrames; off += 256)
        {
            const int n = std::min(256, totalFrames - off);
            engine.processBlock(outL.data() + off, outR.data() + off, n);
        }
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(outL.data(), outR.data(), totalFrames);

    float peak = 0.0f;
    for (float s : outL)
        peak = std::max(peak, std::abs(s));
    REQUIRE(peak > 0.05f);

    // Automation ramped synth param 0 upward from 0.2 toward 0.9
    REQUIRE(synth->getParamNormalized(0) > 0.35f);

    // Swap a replacement plan and verify old plan retires via TrashQ
    auto compiledPl2 = compilePlaylistPlan(pl, patterns, 4);
    AudioCommand swap2;
    swap2.type = AudioCommandType::SwapPlaylistPlan;
    swap2.ptrValue = compiledPl2.get();
    engine.commandQueue().tryPush(swap2);
    engine.processBlock(outL.data(), outR.data(), 128);

    RetiredPtr retired;
    bool foundPlaylist = false;
    while (engine.trashQueue().tryPop(retired))
    {
        if (retired.kind == RetiredKind::PlaylistPlan && retired.ptr == compiledPl.get())
            foundPlaylist = true;
    }
    REQUIRE(foundPlaylist);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("Playlist rendered pitch stays stable through stretch and natural-duration return",
          "[engine][playlist][stretch][pitch]")
{
    constexpr double sampleRate = 48000.0;
    constexpr double bpm = 120.0;
    constexpr double sourceFrequency = 440.0;
    constexpr int sampleFrames = 192000;
    constexpr int renderFrames = 24000;

    SampleData sample;
    sample.sampleRate = sampleRate;
    sample.numFrames = sampleFrames;
    sample.left.resize(sampleFrames);
    sample.right.resize(sampleFrames);
    for (int i = 0; i < sampleFrames; ++i)
    {
        const float value = 0.5f * static_cast<float>(
            std::sin(2.0 * std::numbers::pi * sourceFrequency * static_cast<double>(i) / sampleRate));
        sample.left[static_cast<std::size_t>(i)] = value;
        sample.right[static_cast<std::size_t>(i)] = value;
    }

    const auto renderClipPitch = [&](float pitchSemitones, bool returnToNaturalDuration)
    {
        PlaylistClip clip;
        clip.kind = PlaylistClipKind::Audio;
        clip.sample = &sample;
        clip.targetInsert = 1;
        clip.durationTicks = kTicksPerBar * 2;
        clip.pitchSemitones = pitchSemitones;
        REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, kTicksPerBar * 3, bpm));
        REQUIRE(clip.stretchRatio == Catch::Approx(1.5f).margin(1e-4f));
        if (returnToNaturalDuration)
        {
            REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, kTicksPerBar * 2, bpm));
            REQUIRE(clip.stretchEnabled);
            REQUIRE(clip.stretchRatio == 1.0f);
        }
        REQUIRE(clip.pitchSemitones == Catch::Approx(pitchSemitones));

        AudioEngine engine;
        engine.prepareToPlay(sampleRate, 512);

        std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
        std::vector<MixerEdgeSpec> edges;
        for (int i = 0; i < kNumMixerNodes; ++i)
            nodes[static_cast<std::size_t>(i)].nodeId = i;
        for (int i = 1; i <= kNumMixerInserts; ++i)
            edges.push_back(MixerEdgeSpec{i, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
        auto dag = MixerDag::compile(nodes, edges, 4096, sampleRate);
        REQUIRE(dag.ok());

        PlaylistModel playlist;
        playlist.addClip(clip);
        std::vector<PatternData> patterns(1);
        auto compiledPlaylist = compilePlaylistPlan(playlist, patterns, 1);
        REQUIRE(compiledPlaylist != nullptr);

        auto push = [&](const AudioCommand& command) { REQUIRE(engine.commandQueue().tryPush(command)); };
        {
            AudioCommand command;
            command.type = AudioCommandType::SwapPlan;
            command.ptrValue = dag.plan.get();
            push(command);
        }
        {
            AudioCommand command;
            command.type = AudioCommandType::SwapPlaylistPlan;
            command.ptrValue = compiledPlaylist.get();
            push(command);
        }
        {
            AudioCommand command;
            command.type = AudioCommandType::SetTransportMode;
            command.intValue = 1;
            push(command);
        }
        {
            AudioCommand command;
            command.type = AudioCommandType::SetBpm;
            command.doubleValue = bpm;
            push(command);
        }
        {
            AudioCommand command;
            command.type = AudioCommandType::SetTransportPlaying;
            command.boolValue1 = true;
            push(command);
        }

        std::vector<float> outputLeft(renderFrames, 0.0f);
        std::vector<float> outputRight(renderFrames, 0.0f);
        for (int offset = 0; offset < renderFrames; offset += 256)
            engine.processBlock(outputLeft.data() + offset, outputRight.data() + offset, std::min(256, renderFrames - offset));

        leeos::test::assertBufferFinite(outputLeft.data(), outputRight.data(), renderFrames);
        const double measuredFrequency = estimateFrequencyZeroCrossings(outputLeft, 12000, 20000, sampleRate);
        const double expectedFrequency = sourceFrequency * std::exp2(static_cast<double>(pitchSemitones) / 12.0);
        REQUIRE(measuredFrequency == Catch::Approx(expectedFrequency).margin(25.0));

        engine.clearActivePlanForTeardown();
        return measuredFrequency;
    };

    for (const float pitchSemitones : {0.0f, 7.0f})
    {
        DYNAMIC_SECTION("pitch offset " << pitchSemitones << " semitones")
        {
            const double stretchedFrequency = renderClipPitch(pitchSemitones, false);
            const double naturalFrequency = renderClipPitch(pitchSemitones, true);
            REQUIRE(naturalFrequency == Catch::Approx(stretchedFrequency).margin(15.0));
        }
    }
}

TEST_CASE("AudioEngine Song mode loops standard and STFT-stretched Audio clips identically across uneven block sizes", "[phase3][playlist][engine][rt][multiloop]")
{
    constexpr double kSr = 48000.0;
    constexpr double kBpm = 120.0;
    // 1 bar at 120 BPM = 2.0 seconds = 96000 frames
    constexpr int kLoopFrames = 96000;
    constexpr int kNumLoops = 3;

    SampleData sample;
    sample.sampleRate = kSr;
    sample.numFrames = kLoopFrames;
    sample.left.resize(kLoopFrames);
    sample.right.resize(kLoopFrames);
    for (int i = 0; i < kLoopFrames; ++i)
    {
        const float env = 0.25f + 0.5f * (static_cast<float>(i) / static_cast<float>(kLoopFrames));
        const float v = env * std::sin(2.0f * std::numbers::pi_v<float> * 261.63f * static_cast<float>(i) / static_cast<float>(kSr));
        sample.left[static_cast<std::size_t>(i)] = v;
        sample.right[static_cast<std::size_t>(i)] = v;
    }

    const auto runTest = [&](bool stretchEnabled, int blockSize)
    {
        AudioEngine engine;
        engine.prepareToPlay(kSr, 512);

        std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
        std::vector<MixerEdgeSpec> edges;
        for (int i = 0; i < kNumMixerNodes; ++i)
            nodes[static_cast<std::size_t>(i)].nodeId = i;
        for (int i = 1; i <= kNumMixerInserts; ++i)
            edges.push_back(MixerEdgeSpec{i, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
        auto dag = MixerDag::compile(nodes, edges, 4096, kSr);
        REQUIRE(dag.ok());

        std::vector<PatternData> patterns(1);
        PlaylistModel pl;
        PlaylistClip aClip;
        aClip.kind = PlaylistClipKind::Audio;
        aClip.trackIndex = 0;
        aClip.startTick = 0;
        aClip.durationTicks = kTicksPerBar;
        aClip.sample = &sample;
        aClip.targetInsert = 1;
        aClip.stretchEnabled = stretchEnabled;
        aClip.stretchRatio = 1.0f;
        aClip.originalBpm = stretchEnabled ? kBpm : 0.0;
        pl.addClip(aClip);

        auto compiledPl = compilePlaylistPlan(pl, patterns, 1);
        REQUIRE(compiledPl != nullptr);

        auto push = [&](const AudioCommand& c) { REQUIRE(engine.commandQueue().tryPush(c)); };
        {
            AudioCommand c; c.type = AudioCommandType::SwapPlan; c.ptrValue = dag.plan.get(); push(c);
        }
        {
            AudioCommand c; c.type = AudioCommandType::SwapPlaylistPlan; c.ptrValue = compiledPl.get(); push(c);
        }
        {
            AudioCommand c; c.type = AudioCommandType::SetTransportMode; c.intValue = 1; push(c);
        }
        {
            AudioCommand c; c.type = AudioCommandType::SetBpm; c.doubleValue = kBpm; push(c);
        }
        {
            AudioCommand c; c.type = AudioCommandType::SetTransportPlaying; c.boolValue1 = true; push(c);
        }

        const int totalFrames = kLoopFrames * kNumLoops;
        std::vector<float> outL(static_cast<std::size_t>(totalFrames), 0.0f);
        std::vector<float> outR(static_cast<std::size_t>(totalFrames), 0.0f);
        std::size_t allocs = 0;
        {
            leeos::test::RtAllocGuard guard;
            for (int off = 0; off < totalFrames; off += blockSize)
            {
                const int n = std::min(blockSize, totalFrames - off);
                engine.processBlock(outL.data() + off, outR.data() + off, n);
            }
            allocs = guard.allocations();
        }
        REQUIRE(allocs == 0);
        leeos::test::assertBufferFinite(outL.data(), outR.data(), totalFrames);

        auto rms = [&](int start, int count) {
            double sum = 0.0;
            for (int i = 0; i < count; ++i)
            {
                const double s = outL[static_cast<std::size_t>(start + i)];
                sum += s * s;
            }
            return std::sqrt(sum / static_cast<double>(count));
        };

        const double rms1 = rms(0, kLoopFrames);
        const double rms2 = rms(kLoopFrames, kLoopFrames);
        const double rms3 = rms(2 * kLoopFrames, kLoopFrames);
        REQUIRE(rms1 > 0.05);
        REQUIRE(rms2 == Catch::Approx(rms1).margin(stretchEnabled ? 0.02 : 1e-4));
        REQUIRE(rms3 == Catch::Approx(rms1).margin(stretchEnabled ? 0.02 : 1e-4));

        // Compare Loop 2 and Loop 3 sample-wise against Loop 1
        float maxDiff2 = 0.0f;
        float maxDiff3 = 0.0f;
        for (int i = 0; i < kLoopFrames; ++i)
        {
            const float s1 = outL[static_cast<std::size_t>(i)];
            const float s2 = outL[static_cast<std::size_t>(kLoopFrames + i)];
            const float s3 = outL[static_cast<std::size_t>(2 * kLoopFrames + i)];
            maxDiff2 = std::max(maxDiff2, std::abs(s2 - s1));
            maxDiff3 = std::max(maxDiff3, std::abs(s3 - s1));
        }
        if (!stretchEnabled)
        {
            REQUIRE(maxDiff2 < 1e-4f);
            REQUIRE(maxDiff3 < 1e-4f);
        }
        else
        {
            // STFT re-priming on each loop wrap stays closely consistent across loops
            REQUIRE(maxDiff2 < 0.05f);
            REQUIRE(maxDiff3 < 0.05f);
        }

        engine.clearActivePlanForTeardown();
    };

    for (int bs : {127, 128, 512})
    {
        SECTION("Standard blockSize=" + std::to_string(bs)) { runTest(false, bs); }
        SECTION("STFT stretch blockSize=" + std::to_string(bs)) { runTest(true, bs); }
    }
}

TEST_CASE("AudioEngine stretches 44.1 kHz sample on 48 kHz engine through full clip duration",
          "[phase3][playlist][engine][stretch][sr]")
{
    constexpr double kSampleSr = 44100.0;
    constexpr double kEngineSr = 48000.0;
    constexpr double kBpm = 120.0; // 1 bar = 2.0 s = 96000 engine frames
    constexpr int kSampleFrames = 88200; // 2.0 s at 44.1 kHz
    constexpr float kStretchRatio = 1.5f; // stretched clip = 3.0 s = 144000 engine frames

    SampleData sample;
    sample.sampleRate = kSampleSr;
    sample.numFrames = kSampleFrames;
    sample.left.resize(static_cast<std::size_t>(kSampleFrames));
    sample.right.resize(static_cast<std::size_t>(kSampleFrames));
    for (int i = 0; i < kSampleFrames; ++i)
    {
        const float v = 0.6f * std::sin(2.0f * std::numbers::pi_v<float> * 330.0f * static_cast<float>(i) / static_cast<float>(kSampleSr));
        sample.left[static_cast<std::size_t>(i)] = v;
        sample.right[static_cast<std::size_t>(i)] = v;
    }

    AudioEngine engine;
    engine.prepareToPlay(kEngineSr, 512);

    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    std::vector<MixerEdgeSpec> edges;
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<std::size_t>(i)].nodeId = i;
    for (int i = 1; i <= kNumMixerInserts; ++i)
        edges.push_back(MixerEdgeSpec{i, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    auto dag = MixerDag::compile(nodes, edges, 4096, kEngineSr);
    REQUIRE(dag.ok());

    std::vector<PatternData> patterns(1);
    PlaylistModel pl;
    PlaylistClip aClip;
    aClip.kind = PlaylistClipKind::Audio;
    aClip.trackIndex = 0;
    aClip.startTick = 0;
    aClip.durationTicks = static_cast<int64_t>(std::llround(static_cast<double>(kTicksPerBar) * kStretchRatio));
    aClip.sample = &sample;
    aClip.targetInsert = 1;
    aClip.stretchEnabled = true;
    aClip.stretchRatio = kStretchRatio;
    aClip.originalBpm = kBpm;
    pl.addClip(aClip);

    auto compiledPl = compilePlaylistPlan(pl, patterns, 1);
    REQUIRE(compiledPl != nullptr);

    auto push = [&](const AudioCommand& c) { REQUIRE(engine.commandQueue().tryPush(c)); };
    { AudioCommand c; c.type = AudioCommandType::SwapPlan; c.ptrValue = dag.plan.get(); push(c); }
    { AudioCommand c; c.type = AudioCommandType::SwapPlaylistPlan; c.ptrValue = compiledPl.get(); push(c); }
    { AudioCommand c; c.type = AudioCommandType::SetTransportMode; c.intValue = 1; push(c); }
    { AudioCommand c; c.type = AudioCommandType::SetBpm; c.doubleValue = kBpm; push(c); }
    { AudioCommand c; c.type = AudioCommandType::SetTransportPlaying; c.boolValue1 = true; push(c); }

    constexpr int totalFrames = 144000;
    std::vector<float> outL(static_cast<std::size_t>(totalFrames), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalFrames), 0.0f);
    for (int off = 0; off < totalFrames; off += 512)
    {
        const int n = std::min(512, totalFrames - off);
        engine.processBlock(outL.data() + off, outR.data() + off, n);
    }

    // Measure final ~5% of the stretched clip (would be silent if 44.1/48 srRatio was missing).
    constexpr int t0 = 136800; // 95% of 144000
    constexpr int t1 = 142560; // 99% of 144000
    double sumSq = 0.0;
    for (int i = t0; i < t1; ++i)
    {
        const double v = static_cast<double>(outL[static_cast<std::size_t>(i)]);
        sumSq += v * v;
    }
    const double tailRms = std::sqrt(sumSq / static_cast<double>(t1 - t0));
    REQUIRE(tailRms > 0.1);

    engine.clearActivePlanForTeardown();
}

#include "engine/AudioEngine.h"
