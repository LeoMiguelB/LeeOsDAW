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
    if (playing)
    {
        if (!playing_)
        {
            if (totalTicks_ == 0.0)
                lastFiredStepTotalIndex_ = -1;
            playing_ = true;
            if (countInBars_ > 0 && !isInCountIn() && !resumeSkipsCountIn_)
                beginCountIn();
            resumeSkipsCountIn_ = false;
        }
        return;
    }

    // Pause/stop cancels any running count-in by jumping to the transport
    // start position: resume starts the pattern immediately, and a later
    // stop-rewind (reset) discards position anyway. No stuck pre-roll.
    if (isInCountIn())
        resumeSkipsCountIn_ = true;
    if (countInActive_)
        cancelCountIn(true);
    playing_ = false;
}

void TransportClock::setCountInBars(int bars) noexcept
{
    const int clamped = std::clamp(bars, 0, 8);
    resumeSkipsCountIn_ = false;
    if (isInCountIn())
    {
        if (clamped == countInBars_)
            return;
        // Cancel the running pre-roll (jumping to its start position), then
        // re-arm from there at the new length when still playing.
        cancelCountIn(true);
        countInBars_ = clamped;
        if (clamped > 0 && playing_)
            beginCountIn();
        return;
    }
    countInBars_ = clamped;
}

bool TransportClock::isInCountIn() const noexcept
{
    return countInActive_ && totalTicks_ < countInEndTick_ - 1e-9;
}

int TransportClock::countInBarsRemaining() const noexcept
{
    if (!isInCountIn())
        return 0;
    const double remainingTicks = countInEndTick_ - totalTicks_;
    return static_cast<int>(std::ceil(remainingTicks / static_cast<double>(kTicksPerBar) - 1e-9));
}

double TransportClock::countInRemainingTicks() const noexcept
{
    if (!isInCountIn())
        return 0.0;
    return std::max(0.0, countInEndTick_ - totalTicks_);
}

void TransportClock::beginCountIn() noexcept
{
    countInEndTick_ = totalTicks_;
    const double shiftTicks = static_cast<double>(countInBars_) * static_cast<double>(kTicksPerBar);
    totalTicks_ -= shiftTicks;
    segmentStartTicks_ -= shiftTicks;
    lastBlockStartTotalTicks_ -= shiftTicks;
    lastBlockEndTotalTicks_ -= shiftTicks;
    lastFiredStepTotalIndex_ -= static_cast<int64_t>(countInBars_) * 16;
    countInActive_ = true;
}

void TransportClock::cancelCountIn(bool jumpToEnd) noexcept
{
    if (jumpToEnd && countInActive_)
    {
        const double delta = countInEndTick_ - totalTicks_;
        if (delta > 0.0)
        {
            totalTicks_ += delta;
            segmentStartTicks_ += delta;
            lastBlockStartTotalTicks_ += delta;
            lastBlockEndTotalTicks_ += delta;
            lastFiredStepTotalIndex_ =
                static_cast<int64_t>(std::ceil((totalTicks_ - 1e-9) / kTicksPerSixteenth)) - 1;
        }
    }
    countInActive_ = false;
    countInEndTick_ = -1e18;
}

bool TransportClock::isPlaying() const noexcept
{
    return playing_;
}

void TransportClock::setPatternSteps(int steps) noexcept
{
    patternSteps_ = std::max(1, steps);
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
    countInActive_ = false;
    resumeSkipsCountIn_ = false;
    countInEndTick_ = -1e18;
}

void TransportClock::seekToTick(int64_t tick) noexcept
{
    // Seeking cancels any running count-in; a subsequent play transition
    // starts a fresh pre-roll from the seek target.
    countInActive_ = false;
    resumeSkipsCountIn_ = false;
    countInEndTick_ = -1e18;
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
            const int64_t steps = static_cast<int64_t>(patternSteps_);
            int wrappedStep = static_cast<int>(nextStepTotalIdx % steps);
            if (wrappedStep < 0)
                wrappedStep += static_cast<int>(steps);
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

    const double shown = (countInActive_ && totalTicks_ < countInEndTick_) ? countInEndTick_ : totalTicks_;
    double wrapped = std::fmod(shown, patternLengthTicks);
    if (wrapped < 0.0)
        wrapped += patternLengthTicks;
    return wrapped;
}

int TransportClock::currentStep() const noexcept
{
    const int step = static_cast<int>(std::floor((currentTick() + 1e-9) / kTicksPerSixteenth));
    return std::clamp(step, 0, patternSteps_ - 1);
}

int TransportClock::currentBar() const noexcept
{
    const double shown = (countInActive_ && totalTicks_ < countInEndTick_) ? countInEndTick_ : totalTicks_;
    return std::max(1, static_cast<int>((shown + 1e-9) / (kPpqn * 4.0)) + 1);
}

int TransportClock::currentBeat() const noexcept
{
    const double shown = (countInActive_ && totalTicks_ < countInEndTick_) ? countInEndTick_ : totalTicks_;
    const int beat = static_cast<int>(std::floor((shown + 1e-9) / kPpqn)) % 4;
    return (beat < 0 ? beat + 4 : beat) + 1;
}

} // namespace leeos
