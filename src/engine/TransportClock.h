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
};

} // namespace leeos
