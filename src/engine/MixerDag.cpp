#include "MixerDag.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <utility>

namespace leeos
{

void CompiledAudioPlan::clearScratchBuffers(int numSamples) noexcept
{
    const int n = std::clamp(numSamples, 0, maxBlockSize);
    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        std::fill_n(scratchL[idx].data(), n, 0.0f);
        std::fill_n(scratchR[idx].data(), n, 0.0f);
        std::fill_n(preFaderL[idx].data(), n, 0.0f);
        std::fill_n(preFaderR[idx].data(), n, 0.0f);
        if (hasSidechainInput[idx])
        {
            std::fill_n(sidechainL[idx].data(), n, 0.0f);
            std::fill_n(sidechainR[idx].data(), n, 0.0f);
        }
    }
}

float* CompiledAudioPlan::nodeInputL(int nodeId) noexcept
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return nullptr;
    return scratchL[static_cast<std::size_t>(nodeId)].data();
}

float* CompiledAudioPlan::nodeInputR(int nodeId) noexcept
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return nullptr;
    return scratchR[static_cast<std::size_t>(nodeId)].data();
}

void CompiledAudioPlan::execute(std::array<StripRuntimeControls, kNumMixerNodes>& controls,
                                EngineTelemetry* telemetry,
                                float* outL,
                                float* outR,
                                int numSamples) noexcept
{
    if (numSamples <= 0 || outL == nullptr || outR == nullptr)
        return;

    const int n = std::min(numSamples, maxBlockSize);

    bool anySolo = false;
    for (int i = 1; i < kNumMixerNodes; ++i)
    {
        if (controls[static_cast<std::size_t>(i)].solo.load(std::memory_order_relaxed))
        {
            anySolo = true;
            break;
        }
    }

    std::array<bool, kNumMixerNodes> carriesSolo{};

    for (const int u : executionOrder)
    {
        const auto uIdx = static_cast<std::size_t>(u);
        if (u != kMasterNodeId && controls[uIdx].solo.load(std::memory_order_relaxed))
            carriesSolo[uIdx] = true;

        const int start = incomingStart[uIdx];
        const int count = incomingCount[uIdx];
        for (int eIdx = start; eIdx < start + count; ++eIdx)
        {
            auto& edge = edges[static_cast<std::size_t>(eIdx)];
            const auto fromIdx = static_cast<std::size_t>(edge.fromNode);
            if (edge.tapPoint == SendTapPoint::Sidechain)
            {
                edge.delayLine.processBlockAddScaled(scratchL[fromIdx].data(),
                                                     scratchR[fromIdx].data(),
                                                     sidechainL[uIdx].data(),
                                                     sidechainR[uIdx].data(),
                                                     n,
                                                     edge.sendGainLinear);
            }
            else if (edge.tapPoint == SendTapPoint::PreFader)
            {
                edge.delayLine.processBlockAddScaled(preFaderL[fromIdx].data(),
                                                     preFaderR[fromIdx].data(),
                                                     scratchL[uIdx].data(),
                                                     scratchR[uIdx].data(),
                                                     n,
                                                     edge.sendGainLinear);
                if (carriesSolo[fromIdx])
                    carriesSolo[uIdx] = true;
            }
            else
            {
                edge.delayLine.processBlockAddScaled(scratchL[fromIdx].data(),
                                                     scratchR[fromIdx].data(),
                                                     scratchL[uIdx].data(),
                                                     scratchR[uIdx].data(),
                                                     n,
                                                     edge.sendGainLinear);
                if (carriesSolo[fromIdx])
                    carriesSolo[uIdx] = true;
            }
        }

        nodeOwnLatencyLines[uIdx].processBlockInPlace(scratchL[uIdx].data(), scratchR[uIdx].data(), n);

        const PluginEventSlice fxSlice{
            nullptr,
            0,
            hasSidechainInput[uIdx] ? sidechainL[uIdx].data() : nullptr,
            hasSidechainInput[uIdx] ? sidechainR[uIdx].data() : nullptr};

        const int fxCount = std::clamp(nodeFxCounts[uIdx], 0, kMaxFxSlotsPerInsert);
        for (int slot = 0; slot < fxCount; ++slot)
        {
            if (IPluginNode* fx = nodeFxSlots[uIdx][static_cast<std::size_t>(slot)];
                fx != nullptr && !fx->isBypassed())
            {
                fx->processBlock(scratchL[uIdx].data(), scratchR[uIdx].data(), n, fxSlice);
            }
        }

        // Capture pre-fader tap right after FX chain and before strip fader/pan/mute
        std::copy_n(scratchL[uIdx].data(), n, preFaderL[uIdx].data());
        std::copy_n(scratchR[uIdx].data(), n, preFaderR[uIdx].data());

        auto& ctrl = controls[uIdx];
        ctrl.gainSmoother.setTarget(ctrl.targetGainLinear.load(std::memory_order_relaxed));
        ctrl.panSmoother.setTarget(ctrl.targetPan.load(std::memory_order_relaxed));

        const bool isMuted = ctrl.mute.load(std::memory_order_relaxed);
        const bool suppressedBySolo = anySolo && (u != kMasterNodeId) && !carriesSolo[uIdx];
        const bool silenced = isMuted || suppressedBySolo;

        float peakL = 0.0f;
        float peakR = 0.0f;

        if (silenced)
        {
            for (int s = 0; s < n; ++s)
            {
                (void)ctrl.gainSmoother.next();
                (void)ctrl.panSmoother.next();
            }
            std::fill_n(scratchL[uIdx].data(), n, 0.0f);
            std::fill_n(scratchR[uIdx].data(), n, 0.0f);
        }
        else
        {
            float* bufL = scratchL[uIdx].data();
            float* bufR = scratchR[uIdx].data();
            for (int s = 0; s < n; ++s)
            {
                const float g = ctrl.gainSmoother.next();
                const PanGains p = ConstantPowerPan::compute(ctrl.panSmoother.next());
                const float l = bufL[s] * g * p.left;
                const float r = bufR[s] * g * p.right;
                bufL[s] = l;
                bufR[s] = r;
                peakL = std::max(peakL, std::abs(l));
                peakR = std::max(peakR, std::abs(r));
            }
        }

        if (telemetry != nullptr)
        {
            telemetry->peakLeft[uIdx].store(peakL, std::memory_order_relaxed);
            telemetry->peakRight[uIdx].store(peakR, std::memory_order_relaxed);
        }
    }

    std::copy_n(scratchL[static_cast<std::size_t>(kMasterNodeId)].data(), n, outL);
    std::copy_n(scratchR[static_cast<std::size_t>(kMasterNodeId)].data(), n, outR);
}

DagCompileResult MixerDag::compile(const std::array<MixerNodeSpec, kNumMixerNodes>& nodes,
                                   const std::vector<MixerEdgeSpec>& edges,
                                   int maxBlockSize,
                                   double /*sampleRate*/)
{
    DagCompileResult result;

    if (maxBlockSize <= 0)
    {
        result.error = "maxBlockSize must be positive";
        return result;
    }

    // Validate and deduplicate edges
    std::vector<MixerEdgeSpec> uniqueEdges;
    uniqueEdges.reserve(edges.size());
    for (const auto& e : edges)
    {
        if (e.fromNode < 0 || e.fromNode >= kNumMixerNodes || e.toNode < 0 || e.toNode >= kNumMixerNodes)
        {
            result.error = "Edge endpoint nodeId out of range";
            return result;
        }
        if (e.fromNode == e.toNode)
        {
            result.hasCycle = true;
            result.error = "Self-loop routing cycle detected on node " + std::to_string(e.fromNode);
            return result;
        }

        const bool duplicate = std::any_of(uniqueEdges.begin(), uniqueEdges.end(), [&](const MixerEdgeSpec& existing) {
            return existing.fromNode == e.fromNode
                && existing.toNode == e.toNode
                && existing.tapPoint == e.tapPoint;
        });
        if (!duplicate)
            uniqueEdges.push_back(e);
    }

    // Build adjacency list & in-degree array for Kahn's algorithm
    std::array<std::vector<int>, kNumMixerNodes> outgoing;
    std::array<int, kNumMixerNodes> inDegree{};
    for (const auto& e : uniqueEdges)
    {
        outgoing[static_cast<std::size_t>(e.fromNode)].push_back(e.toNode);
        ++inDegree[static_cast<std::size_t>(e.toNode)];
    }

    std::queue<int> ready;
    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        if (inDegree[static_cast<std::size_t>(i)] == 0)
            ready.push(i);
    }

    std::vector<int> executionOrder;
    executionOrder.reserve(kNumMixerNodes);
    while (!ready.empty())
    {
        const int u = ready.front();
        ready.pop();
        executionOrder.push_back(u);

        for (const int v : outgoing[static_cast<std::size_t>(u)])
        {
            auto& deg = inDegree[static_cast<std::size_t>(v)];
            --deg;
            if (deg == 0)
                ready.push(v);
        }
    }

    if (static_cast<int>(executionOrder.size()) != kNumMixerNodes)
    {
        result.hasCycle = true;
        result.error = "Routing cycle detected in mixer DAG";
        return result;
    }

    auto plan = std::make_unique<CompiledAudioPlan>();
    plan->executionOrder = std::move(executionOrder);
    plan->maxBlockSize = maxBlockSize;

    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        const int mockLat = std::max(0, nodes[idx].ownLatencySamples);
        const int fxCount = std::clamp(nodes[idx].fxSlotCount, 0, kMaxFxSlotsPerInsert);
        int fxLatency = 0;
        plan->nodeFxCounts[idx] = fxCount;
        for (int s = 0; s < fxCount; ++s)
        {
            IPluginNode* fx = nodes[idx].fxSlots[static_cast<std::size_t>(s)];
            plan->nodeFxSlots[idx][static_cast<std::size_t>(s)] = fx;
            if (fx != nullptr && !fx->isBypassed())
                fxLatency += std::max(0, fx->ownLatencySamples());
        }

        plan->ownLatencySamples[idx] = mockLat + fxLatency;
        plan->nodeOwnLatencyLines[idx].allocate(mockLat);
        plan->scratchL[idx].assign(static_cast<std::size_t>(maxBlockSize), 0.0f);
        plan->scratchR[idx].assign(static_cast<std::size_t>(maxBlockSize), 0.0f);
        plan->preFaderL[idx].assign(static_cast<std::size_t>(maxBlockSize), 0.0f);
        plan->preFaderR[idx].assign(static_cast<std::size_t>(maxBlockSize), 0.0f);
        plan->sidechainL[idx].assign(static_cast<std::size_t>(maxBlockSize), 0.0f);
        plan->sidechainR[idx].assign(static_cast<std::size_t>(maxBlockSize), 0.0f);
        plan->hasSidechainInput[idx] = false;
    }

    // Forward longest-path PDC pass in topological order
    for (const int u : plan->executionOrder)
    {
        const auto uIdx = static_cast<std::size_t>(u);
        const int branchEnd = plan->maxArrivalSamples[uIdx] + plan->ownLatencySamples[uIdx];
        for (const int v : outgoing[uIdx])
        {
            const auto vIdx = static_cast<std::size_t>(v);
            plan->maxArrivalSamples[vIdx] = std::max(plan->maxArrivalSamples[vIdx], branchEnd);
        }
    }

    plan->totalMasterLatencySamples =
        plan->maxArrivalSamples[static_cast<std::size_t>(kMasterNodeId)] +
        plan->ownLatencySamples[static_cast<std::size_t>(kMasterNodeId)];

    // Sort edges by destination node so incomingStart/incomingCount index contiguously
    std::sort(uniqueEdges.begin(), uniqueEdges.end(), [](const MixerEdgeSpec& a, const MixerEdgeSpec& b) {
        if (a.toNode != b.toNode)
            return a.toNode < b.toNode;
        return a.fromNode < b.fromNode;
    });

    plan->edges.resize(uniqueEdges.size());
    for (std::size_t i = 0; i < uniqueEdges.size(); ++i)
    {
        const auto& spec = uniqueEdges[i];
        const int branchEnd = plan->maxArrivalSamples[static_cast<std::size_t>(spec.fromNode)] +
                              plan->ownLatencySamples[static_cast<std::size_t>(spec.fromNode)];
        const int compDelay = plan->maxArrivalSamples[static_cast<std::size_t>(spec.toNode)] - branchEnd;

        auto& ce = plan->edges[i];
        ce.fromNode = spec.fromNode;
        ce.toNode = spec.toNode;
        ce.sendGainLinear = std::max(0.0f, spec.sendGainLinear);
        ce.tapPoint = spec.tapPoint;
        ce.compDelaySamples = std::max(0, compDelay);
        ce.delayLine.allocate(ce.compDelaySamples);

        const auto toIdx = static_cast<std::size_t>(spec.toNode);
        if (spec.tapPoint == SendTapPoint::Sidechain)
            plan->hasSidechainInput[toIdx] = true;
        if (plan->incomingCount[toIdx] == 0)
            plan->incomingStart[toIdx] = static_cast<int>(i);
        ++plan->incomingCount[toIdx];
    }

    result.plan = std::move(plan);
    return result;
}

} // namespace leeos
