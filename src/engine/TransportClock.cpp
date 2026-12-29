#include "engine/TransportClock.h"

#include <algorithm>
#include <cmath>

namespace leeos
{

void TransportClock::prepare(double sampleRate) noexcept
{
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
    segmentStartTicks_ = totalTicks_;
    segmentStartSample_ = totalSamples_;
    activeBpm_ = bpm_.load(std::memory_order_relaxed);
}

void TransportClock::setBpm(double bpm) noexcept
{
    bpm_.store(std::clamp(bpm, 20.0, 999.0), std::memory_order_relaxed);
}

double TransportClock::bpm() const noexcept
{
    return bpm_.load(std::memory_order_relaxed);
}

void TransportClock::setPlaying(bool playing) noexcept
{
    if (playing && !playing_ && totalTicks_ == 0.0)
        lastFiredStepTotalIndex_ = -1;

    playing_ = playing;
}

bool TransportClock::isPlaying() const noexcept
{
    return playing_;
}

void TransportClock::setPatternSteps(int steps) noexcept
{
    patternSteps_ = std::clamp(steps, 1, kMaxSteps);
}

int TransportClock::patternSteps() const noexcept
{
    return patternSteps_;
}

void TransportClock::reset() noexcept
{
    totalTicks_ = 0.0;
    lastBlockStartTotalTicks_ = 0.0;
    lastBlockEndTotalTicks_ = 0.0;
    totalSamples_ = 0;
    segmentStartSample_ = 0;
    segmentStartTicks_ = 0.0;
    activeBpm_ = bpm_.load(std::memory_order_relaxed);
    lastFiredStepTotalIndex_ = -1;
}

void TransportClock::seekToTick(int64_t tick) noexcept
{
    const double clampedTick = static_cast<double>(std::max<int64_t>(0, tick));
    totalTicks_ = clampedTick;
    lastBlockStartTotalTicks_ = clampedTick;
    lastBlockEndTotalTicks_ = clampedTick;
    segmentStartTicks_ = clampedTick;
    segmentStartSample_ = totalSamples_;
    activeBpm_ = bpm_.load(std::memory_order_relaxed);
    lastFiredStepTotalIndex_ = static_cast<int64_t>(std::ceil((clampedTick - 1e-9) / kTicksPerSixteenth)) - 1;
}

int TransportClock::advanceBlock(int numSamples, StepCrossingEvent* outEvents, int maxEvents) noexcept
{
    lastBlockStartTotalTicks_ = totalTicks_;
    lastBlockEndTotalTicks_ = totalTicks_;
    if (!playing_ || numSamples <= 0)
        return 0;

    const double currentBpm = bpm_.load(std::memory_order_relaxed);
    if (currentBpm != activeBpm_)
    {
        segmentStartTicks_ = totalTicks_;
        segmentStartSample_ = totalSamples_;
        activeBpm_ = currentBpm;
    }

    const double tps = (activeBpm_ * kPpqn) / (60.0 * sampleRate_);
    if (tps <= 0.0)
        return 0;

    const double endTotalTicks =
        segmentStartTicks_ + static_cast<double>((totalSamples_ + numSamples) - segmentStartSample_) * tps;

    constexpr double kTickEpsilon = 1e-9;
    constexpr double kSampleEpsilon = 1e-7;
    int eventCount = 0;
    int64_t nextStepTotalIdx = lastFiredStepTotalIndex_ + 1;

    while (true)
    {
        const double boundaryTick = static_cast<double>(nextStepTotalIdx) * kTicksPerSixteenth;
        if (boundaryTick >= endTotalTicks - kTickEpsilon)
            break;

        const double exactSamplesFromSegment = (boundaryTick - segmentStartTicks_) / tps;
        const int64_t exactAbsSample =
            segmentStartSample_ + static_cast<int64_t>(std::ceil(exactSamplesFromSegment - kSampleEpsilon));
        const int offset = std::clamp<int>(static_cast<int>(exactAbsSample - totalSamples_), 0, numSamples - 1);

        if (outEvents != nullptr && eventCount < maxEvents)
        {
            const int wrappedStep = static_cast<int>(nextStepTotalIdx % static_cast<int64_t>(patternSteps_));
            outEvents[eventCount] = StepCrossingEvent{wrappedStep, offset};
            ++eventCount;
        }

        lastFiredStepTotalIndex_ = nextStepTotalIdx;
        ++nextStepTotalIdx;
    }

    totalSamples_ += numSamples;
    totalTicks_ = endTotalTicks;
    lastBlockEndTotalTicks_ = endTotalTicks;
    return eventCount;
}

double TransportClock::ticksPerSample() const noexcept
{
    const double currentBpm = bpm_.load(std::memory_order_relaxed);
    return (currentBpm * kPpqn) / (60.0 * sampleRate_);
}

double TransportClock::patternLengthTicks() const noexcept
{
    return static_cast<double>(patternSteps_) * kTicksPerSixteenth;
}

double TransportClock::currentTick() const noexcept
{
    const double patternLengthTicks = static_cast<double>(patternSteps_) * kTicksPerSixteenth;
    if (patternLengthTicks <= 0.0)
        return 0.0;

    return std::fmod(totalTicks_, patternLengthTicks);
}

int TransportClock::currentStep() const noexcept
{
    const int step = static_cast<int>(std::floor((currentTick() + 1e-9) / kTicksPerSixteenth));
    return std::clamp(step, 0, patternSteps_ - 1);
}

int TransportClock::currentBar() const noexcept
{
    return static_cast<int>((totalTicks_ + 1e-9) / (kPpqn * 4.0)) + 1;
}

int TransportClock::currentBeat() const noexcept
{
    return (static_cast<int>((totalTicks_ + 1e-9) / kPpqn) % 4) + 1;
}

} // namespace leeos
