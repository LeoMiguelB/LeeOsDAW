#pragma once

#include "EngineConstants.h"

#include <array>
#include <atomic>

namespace leeos
{

struct EngineTelemetry
{
    std::atomic<double> playheadTick{0.0};
    // Absolute unwrapped transport tick (never wraps at pattern end); reset on stop-rewind.
    std::atomic<double> songTick{0.0};
    std::atomic<int> currentStep{0};
    std::atomic<int> currentBar{1};
    std::atomic<int> currentBeat{1};
    std::atomic<bool> isPlaying{false};
    std::atomic<int> countInBarsRemaining{0};
    std::atomic<double> countInRemainingTicks{0.0};
    std::atomic<float> cpuLoad{0.0f};
    std::atomic<float> auditionProgress{-1.0f};
    std::array<std::atomic<float>, kNumMixerNodes> peakLeft{};
    std::array<std::atomic<float>, kNumMixerNodes> peakRight{};

    static_assert(std::atomic<double>::is_always_lock_free, "atomic<double> must be lock-free");
    static_assert(std::atomic<int>::is_always_lock_free, "atomic<int> must be lock-free");
    static_assert(std::atomic<bool>::is_always_lock_free, "atomic<bool> must be lock-free");
    static_assert(std::atomic<float>::is_always_lock_free, "atomic<float> must be lock-free");

    void reset() noexcept
    {
        playheadTick.store(0.0, std::memory_order_relaxed);
        songTick.store(0.0, std::memory_order_relaxed);
        currentStep.store(0, std::memory_order_relaxed);
        currentBar.store(1, std::memory_order_relaxed);
        currentBeat.store(1, std::memory_order_relaxed);
        isPlaying.store(false, std::memory_order_relaxed);
        countInBarsRemaining.store(0, std::memory_order_relaxed);
        countInRemainingTicks.store(0.0, std::memory_order_relaxed);
        cpuLoad.store(0.0f, std::memory_order_relaxed);
        auditionProgress.store(-1.0f, std::memory_order_relaxed);

        for (auto& peak : peakLeft)
            peak.store(0.0f, std::memory_order_relaxed);
        for (auto& peak : peakRight)
            peak.store(0.0f, std::memory_order_relaxed);
    }
};

} // namespace leeos
