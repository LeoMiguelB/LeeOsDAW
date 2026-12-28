#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/MixerDag.h"
#include "engine/TestPluginNode.h"
#include "model/Playlist.h"
#include "TestHelpers.h"

#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

using namespace leeos;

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
