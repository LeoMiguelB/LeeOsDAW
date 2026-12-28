#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/MixerDag.h"
#include "engine/TestPluginNode.h"
#include "TestHelpers.h"

#include <cmath>
#include <memory>
#include <vector>

using namespace leeos;

TEST_CASE("MixerDag parallel pre-fader vs post-fader sends and longest-path PDC alignment", "[phase3][mixer][pdc][rt]")
{
    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<std::size_t>(i)].nodeId = i;

    auto wetDelay = std::make_shared<TestPluginNode>(TestPluginMode::Effect, "Wet512", 512);
    wetDelay->prepare(48000.0, 1024);
    nodes[5].fxSlots[0] = wetDelay.get();
    nodes[5].fxSlotCount = 1;

    // Insert 1 -> Master (PostFader, 1.0) AND Insert 1 -> Insert 5 (PreFader, 0.5), Insert 5 -> Master (PostFader, 1.0)
    std::vector<MixerEdgeSpec> edges;
    edges.push_back(MixerEdgeSpec{1, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    edges.push_back(MixerEdgeSpec{1, 5, 0.5f, SendTapPoint::PreFader});
    edges.push_back(MixerEdgeSpec{5, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    for (int i = 2; i <= kNumMixerInserts; ++i)
    {
        if (i != 5)
            edges.push_back(MixerEdgeSpec{i, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    }

    auto compiled = MixerDag::compile(nodes, edges, 1024, 48000.0);
    REQUIRE(compiled.ok());
    REQUIRE(compiled.plan->totalMasterLatencySamples == 512);

    std::array<StripRuntimeControls, kNumMixerNodes> controls{};
    for (auto& c : controls)
    {
        c.prepare(48000.0, 0.1);
        c.resetSmoothers(1.0f, 0.0f);
    }

    // Set Insert 1 fader to 0.0 (silence dry post-fader) — PreFader send to Insert 5 MUST still pass!
    controls[1].resetSmoothers(0.0f, 0.0f);

    std::vector<float> outL(1024, 0.0f);
    std::vector<float> outR(1024, 0.0f);
    compiled.plan->clearScratchBuffers(1024);
    compiled.plan->nodeInputL(1)[0] = 1.0f;
    compiled.plan->nodeInputR(1)[0] = 1.0f;

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        compiled.plan->execute(controls, nullptr, outL.data(), outR.data(), 1024);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(outL.data(), outR.data(), 1024);

    // Impulse arrives at exact sample 512 via PreFader send even though Insert 1 fader == 0!
    REQUIRE(std::abs(outL[0]) < 1e-6f);
    REQUIRE(outL[512] > 0.1f);
}

TEST_CASE("MixerDag sidechain routes key audio into FX plugin without main-bus bleed", "[phase3][mixer][sidechain][rt]")
{
    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<std::size_t>(i)].nodeId = i;

    auto ducker = std::make_shared<TestPluginNode>(TestPluginMode::Effect, "Ducker", 0);
    ducker->prepare(48000.0, 512);
    nodes[4].fxSlots[0] = ducker.get();
    nodes[4].fxSlotCount = 1;

    // Insert 1 is sidechain key ONLY into Insert 4 (NOT routed to Master!)
    std::vector<MixerEdgeSpec> edges;
    edges.push_back(MixerEdgeSpec{1, 4, 1.0f, SendTapPoint::Sidechain});
    edges.push_back(MixerEdgeSpec{4, kMasterNodeId, 1.0f, SendTapPoint::PostFader});

    auto compiled = MixerDag::compile(nodes, edges, 512, 48000.0);
    REQUIRE(compiled.ok());

    std::array<StripRuntimeControls, kNumMixerNodes> controls{};
    for (auto& c : controls)
    {
        c.prepare(48000.0, 0.1);
        c.resetSmoothers(1.0f, 0.0f);
    }

    // First: Insert 4 carries 0.5 constant signal, Insert 1 silent -> unducked level
    std::vector<float> unduckedL(128, 0.0f), unduckedR(128, 0.0f);
    compiled.plan->clearScratchBuffers(128);
    std::fill_n(compiled.plan->nodeInputL(4), 128, 0.5f);
    std::fill_n(compiled.plan->nodeInputR(4), 128, 0.5f);
    compiled.plan->execute(controls, nullptr, unduckedL.data(), unduckedR.data(), 128);

    // Second: Insert 4 carries 0.5, Insert 1 carries loud 1.0 key -> Insert 4 MUST duck significantly!
    std::vector<float> duckedL(128, 0.0f), duckedR(128, 0.0f);
    compiled.plan->clearScratchBuffers(128);
    std::fill_n(compiled.plan->nodeInputL(1), 128, 1.0f);
    std::fill_n(compiled.plan->nodeInputR(1), 128, 1.0f);
    std::fill_n(compiled.plan->nodeInputL(4), 128, 0.5f);
    std::fill_n(compiled.plan->nodeInputR(4), 128, 0.5f);

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        compiled.plan->execute(controls, nullptr, duckedL.data(), duckedR.data(), 128);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    REQUIRE(duckedL[64] < unduckedL[64] * 0.4f);

    // Third: Insert 4 silent, Insert 1 loud 1.0 -> Master MUST be silent (zero sidechain bleed!)
    std::vector<float> bleedL(128, 0.0f), bleedR(128, 0.0f);
    compiled.plan->clearScratchBuffers(128);
    std::fill_n(compiled.plan->nodeInputL(1), 128, 1.0f);
    std::fill_n(compiled.plan->nodeInputR(1), 128, 1.0f);
    compiled.plan->execute(controls, nullptr, bleedL.data(), bleedR.data(), 128);
    REQUIRE(std::abs(bleedL[64]) < 1e-6f);
}
