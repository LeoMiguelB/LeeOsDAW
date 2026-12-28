#pragma once

#include "EngineConstants.h"
#include "EngineTelemetry.h"
#include "OnePoleSmoother.h"
#include "PdcDelayLine.h"
#include "PluginNode.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace leeos
{

struct MixerEdgeSpec
{
    int fromNode = 1;
    int toNode = kMasterNodeId;
};

struct MixerNodeSpec
{
    int nodeId = 0;
    int ownLatencySamples = 0;
    float gainLinear = 1.0f;
    float pan = 0.0f;
    bool mute = false;
    bool solo = false;
    std::array<IPluginNode*, kMaxFxSlotsPerInsert> fxSlots{};
    int fxSlotCount = 0;
};

struct PanGains
{
    float left = 0.70710678f;
    float right = 0.70710678f;
};

struct ConstantPowerPan
{
    static PanGains compute(float pan) noexcept
    {
        const float clamped = std::clamp(pan, -1.0f, 1.0f);
        const float theta = (clamped + 1.0f) * (std::numbers::pi_v<float> * 0.25f);
        return PanGains{std::cos(theta), std::sin(theta)};
    }
};

struct StripRuntimeControls
{
    std::atomic<float> targetGainLinear{1.0f};
    std::atomic<float> targetPan{0.0f};
    std::atomic<bool> mute{false};
    std::atomic<bool> solo{false};
    OnePoleSmoother gainSmoother;
    OnePoleSmoother panSmoother;

    void prepare(double sampleRate, double timeConstantMs = 7.0) noexcept
    {
        gainSmoother.prepare(sampleRate, timeConstantMs);
        panSmoother.prepare(sampleRate, timeConstantMs);
    }

    void resetSmoothers(float gainLinear, float pan) noexcept
    {
        targetGainLinear.store(gainLinear, std::memory_order_relaxed);
        targetPan.store(pan, std::memory_order_relaxed);
        gainSmoother.reset(gainLinear);
        panSmoother.reset(pan);
    }
};

struct CompiledEdge
{
    int fromNode = 0;
    int toNode = 0;
    int compDelaySamples = 0;
    PdcDelayLine delayLine;
};

struct CompiledAudioPlan
{
    std::vector<int> executionOrder;
    std::array<int, kNumMixerNodes> ownLatencySamples{};
    std::array<int, kNumMixerNodes> maxArrivalSamples{};
    int totalMasterLatencySamples = 0;

    std::vector<CompiledEdge> edges;
    std::array<int, kNumMixerNodes> incomingStart{};
    std::array<int, kNumMixerNodes> incomingCount{};
    std::array<PdcDelayLine, kNumMixerNodes> nodeOwnLatencyLines;
    std::array<std::array<IPluginNode*, kMaxFxSlotsPerInsert>, kNumMixerNodes> nodeFxSlots{};
    std::array<int, kNumMixerNodes> nodeFxCounts{};

    int maxBlockSize = kDefaultMaxBlockSize;
    std::array<std::vector<float>, kNumMixerNodes> scratchL;
    std::array<std::vector<float>, kNumMixerNodes> scratchR;

    void clearScratchBuffers(int numSamples) noexcept;
    float* nodeInputL(int nodeId) noexcept;
    float* nodeInputR(int nodeId) noexcept;

    void execute(std::array<StripRuntimeControls, kNumMixerNodes>& controls,
                 EngineTelemetry* telemetry,
                 float* outL,
                 float* outR,
                 int numSamples) noexcept;
};

struct DagCompileResult
{
    std::unique_ptr<CompiledAudioPlan> plan;
    bool hasCycle = false;
    std::string error;

    bool ok() const noexcept
    {
        return plan != nullptr && !hasCycle;
    }
};

class MixerDag
{
public:
    static DagCompileResult compile(const std::array<MixerNodeSpec, kNumMixerNodes>& nodes,
                                    const std::vector<MixerEdgeSpec>& edges,
                                    int maxBlockSize = kDefaultMaxBlockSize,
                                    double sampleRate = 48000.0);
};

} // namespace leeos
