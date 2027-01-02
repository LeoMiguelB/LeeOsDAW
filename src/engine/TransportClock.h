#pragma once

#include "engine/EngineConstants.h"

#include <atomic>
#include <cstdint>

namespace leeos
{

struct StepCrossingEvent
{
    int stepIndex = 0;
    int sampleOffset = 0;
};

class TransportClock
{
public:
    void prepare(double sampleRate) noexcept;

    void setBpm(double bpm) noexcept;
    double bpm() const noexcept;

    void setPlaying(bool playing) noexcept;
    bool isPlaying() const noexcept;

    void setPatternSteps(int steps) noexcept;
    int patternSteps() const noexcept;

    // Effective count-in bars (0 = disabled). Stored here, not derived from
    // any metronome flag: the command layer forwards 0 when the metronome
    // is off. See openspec/changes/transport-metronome-count-in/design.md.
    void setCountInBars(int bars) noexcept;
    int countInBars() const noexcept { return countInBars_; }
    bool isInCountIn() const noexcept;
    int countInBarsRemaining() const noexcept;
    // Remaining pre-roll ticks until count-in ends (0.0 when not in count-in).
    double countInRemainingTicks() const noexcept;
    // Tick at which pre-roll ends and playback begins (the transport start
    // position). -inf-equivalent (very negative) when no pre-roll is armed,
    // so engine gating comparisons are inert when count-in is unused.
    double countInEndTick() const noexcept { return countInEndTick_; }

    void reset() noexcept;
    void seekToTick(int64_t tick) noexcept;

    int advanceBlock(int numSamples, StepCrossingEvent* outEvents, int maxEvents) noexcept;

    double currentTick() const noexcept;
    double totalTicks() const noexcept { return totalTicks_; }
    int currentStep() const noexcept;
    int currentBar() const noexcept;
    int currentBeat() const noexcept;

    double ticksPerSample() const noexcept;
    double patternLengthTicks() const noexcept;
    double lastBlockStartTotalTicks() const noexcept { return lastBlockStartTotalTicks_; }
    double lastBlockEndTotalTicks() const noexcept { return lastBlockEndTotalTicks_; }

private:
    void beginCountIn() noexcept;
    void cancelCountIn(bool jumpToEnd) noexcept;

    double sampleRate_ = 48000.0;
    std::atomic<double> bpm_{120.0};
    bool playing_ = false;
    int patternSteps_ = kDefaultPatternSteps;
    double totalTicks_ = 0.0;
    double lastBlockStartTotalTicks_ = 0.0;
    double lastBlockEndTotalTicks_ = 0.0;
    int64_t totalSamples_ = 0;
    int64_t segmentStartSample_ = 0;
    double segmentStartTicks_ = 0.0;
    double activeBpm_ = 120.0;
    int64_t lastFiredStepTotalIndex_ = -1;
    int countInBars_ = 0;
    bool countInActive_ = false;
    // Set when a pause cancels a running pre-roll by jumping to the start
    // position: the following resume plays immediately (design D3). Cleared
    // by reset()/seek/a count-in change, so a fresh stop->play counts in again.
    bool resumeSkipsCountIn_ = false;
    double countInEndTick_ = -1e18;
};

} // namespace leeos
