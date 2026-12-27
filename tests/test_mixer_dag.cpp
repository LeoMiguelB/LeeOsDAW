#include "TestHelpers.h"
#include "engine/MixerDag.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

using namespace leeos;

namespace
{

std::array<MixerNodeSpec, kNumMixerNodes> makeDefaultNodes()
{
    std::array<MixerNodeSpec, kNumMixerNodes> nodes{};
    for (int i = 0; i < kNumMixerNodes; ++i)
        nodes[static_cast<std::size_t>(i)].nodeId = i;
    return nodes;
}

void initDefaultControls(std::array<StripRuntimeControls, kNumMixerNodes>& controls, double sampleRate = 48000.0)
{
    for (auto& c : controls)
    {
        c.prepare(sampleRate, 7.0);
        c.resetSmoothers(1.0f, 0.0f);
    }
}

int indexOf(const std::vector<int>& order, int nodeId)
{
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        if (order[i] == nodeId)
            return static_cast<int>(i);
    }
    return -1;
}

} // namespace

TEST_CASE("MixerDag: topological order for multi-insert summing", "[mixer_dag]")
{
    auto nodes = makeDefaultNodes();
    // Insert 1 + Insert 2 -> Insert 3 -> Master (0)
    std::vector<MixerEdgeSpec> edges = {
        {1, 3},
        {2, 3},
        {3, kMasterNodeId},
    };

    auto res = MixerDag::compile(nodes, edges);
    REQUIRE(res.ok());
    REQUIRE_FALSE(res.hasCycle);
    REQUIRE(res.plan->executionOrder.size() == kNumMixerNodes);

    const int idx1 = indexOf(res.plan->executionOrder, 1);
    const int idx2 = indexOf(res.plan->executionOrder, 2);
    const int idx3 = indexOf(res.plan->executionOrder, 3);
    const int idxM = indexOf(res.plan->executionOrder, kMasterNodeId);

    REQUIRE(idx1 < idx3);
    REQUIRE(idx2 < idx3);
    REQUIRE(idx3 < idxM);
}

TEST_CASE("MixerDag: rejects self-loop, 2-node cycle, and 3-node cycle", "[mixer_dag]")
{
    auto nodes = makeDefaultNodes();

    SECTION("Direct self-loop 1 -> 1")
    {
        auto res = MixerDag::compile(nodes, {{1, 1}});
        REQUIRE_FALSE(res.ok());
        REQUIRE(res.hasCycle);
        REQUIRE(res.plan == nullptr);
        REQUIRE_FALSE(res.error.empty());
    }

    SECTION("2-node cycle 1 -> 2 -> 1")
    {
        auto res = MixerDag::compile(nodes, {{1, 2}, {2, 1}});
        REQUIRE_FALSE(res.ok());
        REQUIRE(res.hasCycle);
        REQUIRE(res.plan == nullptr);
    }

    SECTION("3-node cycle 1 -> 2 -> 3 -> 1")
    {
        auto res = MixerDag::compile(nodes, {{1, 2}, {2, 3}, {3, 1}, {3, kMasterNodeId}});
        REQUIRE_FALSE(res.ok());
        REQUIRE(res.hasCycle);
        REQUIRE(res.plan == nullptr);
    }
}

TEST_CASE("MixerDag: longest-path PDC aligns parallel branches with unequal latency", "[mixer_dag][pdc]")
{
    auto nodes = makeDefaultNodes();
    nodes[1].ownLatencySamples = 0;
    nodes[2].ownLatencySamples = 512;

    std::vector<MixerEdgeSpec> edges = {
        {1, kMasterNodeId},
        {2, kMasterNodeId},
    };

    constexpr int blockSize = 1024;
    auto res = MixerDag::compile(nodes, edges, blockSize, 48000.0);
    REQUIRE(res.ok());
    REQUIRE(res.plan->totalMasterLatencySamples == 512);

    std::array<StripRuntimeControls, kNumMixerNodes> controls{};
    initDefaultControls(controls, 48000.0);
    res.plan->clearScratchBuffers(blockSize);

    // Inject Dirac impulse at sample 0 into both Insert 1 (0 lat) and Insert 2 (512 lat)
    res.plan->nodeInputL(1)[0] = 1.0f;
    res.plan->nodeInputR(1)[0] = 1.0f;
    res.plan->nodeInputL(2)[0] = 1.0f;
    res.plan->nodeInputR(2)[0] = 1.0f;

    std::vector<float> outL(blockSize, 0.0f);
    std::vector<float> outR(blockSize, 0.0f);
    res.plan->execute(controls, nullptr, outL.data(), outR.data(), blockSize);

    // At pan=0, each insert attenuates by cos(pi/4) = sqrt(0.5), Master also attenuates by sqrt(0.5).
    // Two aligned impulses sum to 2 * 0.5 = 1.0f at exact sample index 512, and 0.0f everywhere else.
    for (int i = 0; i < blockSize; ++i)
    {
        if (i == 512)
        {
            REQUIRE(outL[static_cast<std::size_t>(i)] == Catch::Approx(1.0f).margin(1e-5f));
            REQUIRE(outR[static_cast<std::size_t>(i)] == Catch::Approx(1.0f).margin(1e-5f));
        }
        else
        {
            REQUIRE(outL[static_cast<std::size_t>(i)] == 0.0f);
            REQUIRE(outR[static_cast<std::size_t>(i)] == 0.0f);
        }
    }
}

TEST_CASE("MixerDag: zero-latency pass-through when all nodes have 0 latency", "[mixer_dag][pdc]")
{
    auto nodes = makeDefaultNodes();
    std::vector<MixerEdgeSpec> edges = {{1, kMasterNodeId}, {2, kMasterNodeId}};

    constexpr int blockSize = 128;
    auto res = MixerDag::compile(nodes, edges, blockSize, 48000.0);
    REQUIRE(res.ok());
    REQUIRE(res.plan->totalMasterLatencySamples == 0);
    for (const auto& edge : res.plan->edges)
        REQUIRE(edge.compDelaySamples == 0);

    std::array<StripRuntimeControls, kNumMixerNodes> controls{};
    initDefaultControls(controls, 48000.0);
    res.plan->clearScratchBuffers(blockSize);
    res.plan->nodeInputL(1)[0] = 1.0f;
    res.plan->nodeInputR(1)[0] = 1.0f;

    std::vector<float> outL(blockSize, 0.0f);
    std::vector<float> outR(blockSize, 0.0f);
    res.plan->execute(controls, nullptr, outL.data(), outR.data(), blockSize);

    // 1.0 * sqrt(0.5) * sqrt(0.5) = 0.5f at sample 0
    REQUIRE(outL[0] == Catch::Approx(0.5f).margin(1e-5f));
    REQUIRE(outR[0] == Catch::Approx(0.5f).margin(1e-5f));
    for (int i = 1; i < blockSize; ++i)
    {
        REQUIRE(outL[static_cast<std::size_t>(i)] == 0.0f);
        REQUIRE(outR[static_cast<std::size_t>(i)] == 0.0f);
    }
}

TEST_CASE("ConstantPowerPan: power preservation and smooth transitions", "[mixer_dag][pan]")
{
    const float pans[] = {-1.0f, -0.75f, -0.5f, -0.25f, 0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    for (const float p : pans)
    {
        const auto gains = ConstantPowerPan::compute(p);
        const float power = gains.left * gains.left + gains.right * gains.right;
        REQUIRE(power == Catch::Approx(1.0f).margin(1e-5f));
    }

    const auto center = ConstantPowerPan::compute(0.0f);
    REQUIRE(center.left == Catch::Approx(std::sqrt(0.5f)).margin(1e-5f));
    REQUIRE(center.right == Catch::Approx(std::sqrt(0.5f)).margin(1e-5f));

    // Verify smooth step transition has bounded per-sample delta (no zipper jump)
    auto nodes = makeDefaultNodes();
    auto res = MixerDag::compile(nodes, {{1, kMasterNodeId}}, 256, 48000.0);
    REQUIRE(res.ok());

    std::array<StripRuntimeControls, kNumMixerNodes> controls{};
    initDefaultControls(controls, 48000.0);
    controls[1].resetSmoothers(1.0f, -1.0f);
    controls[1].targetPan.store(1.0f, std::memory_order_relaxed);

    res.plan->clearScratchBuffers(256);
    std::fill_n(res.plan->nodeInputL(1), 256, 1.0f);
    std::fill_n(res.plan->nodeInputR(1), 256, 1.0f);

    std::vector<float> outL(256, 0.0f);
    std::vector<float> outR(256, 0.0f);
    res.plan->execute(controls, nullptr, outL.data(), outR.data(), 256);

    float maxDelta = 0.0f;
    for (std::size_t i = 1; i < 256; ++i)
        maxDelta = std::max(maxDelta, std::abs(outL[i] - outL[i - 1]));

    REQUIRE(maxDelta < 0.01f);
}

TEST_CASE("MixerDag: 32-bit float internal headroom above 0 dBFS", "[mixer_dag]")
{
    auto nodes = makeDefaultNodes();
    auto res = MixerDag::compile(nodes, {{1, kMasterNodeId}, {2, kMasterNodeId}}, 64, 48000.0);
    REQUIRE(res.ok());

    std::array<StripRuntimeControls, kNumMixerNodes> controls{};
    initDefaultControls(controls, 48000.0);
    // Compensate -3 dB pan on inserts & master: set insert gain = 2.0, master gain = 0.5
    // Each insert outputs 2.0 * 2.0 * sqrt(0.5), summed = 4.0 * 2.0 * sqrt(0.5),
    // Master multiplies by 0.5 * sqrt(0.5) => 4.0 * 2.0 * 0.5 * 0.5 = 2.0?
    // Simpler: feed 4.0f (+12 dBFS) into Insert 1 & Insert 2 (sum = 8.0f),
    // with Insert gain = 1.0f and Master gain = 0.25f (-12 dB):
    // Output = (4.0 + 4.0) * sqrt(0.5) * 0.25 * sqrt(0.5) = 8.0 * 0.25 * 0.5 = 1.0f (unclipped!)
    controls[1].resetSmoothers(1.0f, 0.0f);
    controls[2].resetSmoothers(1.0f, 0.0f);
    controls[kMasterNodeId].resetSmoothers(0.25f, 0.0f);

    res.plan->clearScratchBuffers(64);
    std::fill_n(res.plan->nodeInputL(1), 64, 4.0f);
    std::fill_n(res.plan->nodeInputR(1), 64, 4.0f);
    std::fill_n(res.plan->nodeInputL(2), 64, 4.0f);
    std::fill_n(res.plan->nodeInputR(2), 64, 4.0f);

    std::vector<float> outL(64, 0.0f);
    std::vector<float> outR(64, 0.0f);
    res.plan->execute(controls, nullptr, outL.data(), outR.data(), 64);

    for (int i = 0; i < 64; ++i)
    {
        REQUIRE(outL[static_cast<std::size_t>(i)] == Catch::Approx(1.0f).margin(1e-5f));
        REQUIRE(outR[static_cast<std::size_t>(i)] == Catch::Approx(1.0f).margin(1e-5f));
    }
}

TEST_CASE("MixerDag: solo isolation, telemetry peaks, and zero RT allocations", "[mixer_dag]")
{
    auto nodes = makeDefaultNodes();
    // Insert 1 -> Insert 2 -> Master, Insert 3 -> Master
    std::vector<MixerEdgeSpec> edges = {
        {1, 2},
        {2, kMasterNodeId},
        {3, kMasterNodeId},
    };

    constexpr int blockSize = 64;
    auto res = MixerDag::compile(nodes, edges, blockSize, 48000.0);
    REQUIRE(res.ok());

    std::array<StripRuntimeControls, kNumMixerNodes> controls{};
    initDefaultControls(controls, 48000.0);
    controls[1].solo.store(true, std::memory_order_relaxed);

    EngineTelemetry telemetry;
    telemetry.reset();

    res.plan->clearScratchBuffers(blockSize);
    std::fill_n(res.plan->nodeInputL(1), blockSize, 1.0f);
    std::fill_n(res.plan->nodeInputR(1), blockSize, 1.0f);
    std::fill_n(res.plan->nodeInputL(3), blockSize, 10.0f);
    std::fill_n(res.plan->nodeInputR(3), blockSize, 10.0f);

    std::vector<float> outL(blockSize, 0.0f);
    std::vector<float> outR(blockSize, 0.0f);

    {
        test::RtAllocGuard guard;
        res.plan->execute(controls, &telemetry, outL.data(), outR.data(), blockSize);
        REQUIRE(guard.allocations() == 0);
    }

    // Insert 3 must be silenced; Insert 1 -> Insert 2 -> Master remains audible
    REQUIRE(telemetry.peakLeft[3].load(std::memory_order_relaxed) == 0.0f);
    REQUIRE(telemetry.peakLeft[1].load(std::memory_order_relaxed) > 0.5f);
    REQUIRE(telemetry.peakLeft[2].load(std::memory_order_relaxed) > 0.3f);
    REQUIRE(telemetry.peakLeft[kMasterNodeId].load(std::memory_order_relaxed) > 0.2f);
    REQUIRE(outL[0] > 0.2f);
}
