#pragma once

#include "engine/AudioTypes.h"
#include "engine/EngineConstants.h"
#include "engine/EngineTelemetry.h"
#include "engine/MixerDag.h"
#include "engine/PatternEvaluator.h"
#include "engine/SamplerVoicePool.h"
#include "engine/SpscQueue.h"
#include "engine/TransportClock.h"

#include <array>
#include <atomic>

namespace leeos
{

/**
 * @brief Real-time audio engine processing TransportClock, SamplerVoicePool,
 * PatternEvaluator, and CompiledAudioPlan without any heap allocations or locks.
 *
 * AudioCommand::SetChannelParams field mapping:
 * - floatValue1 = gainLinear
 * - floatValue2 = pan
 * - intValue    = targetInsert (0..kNumMixerInserts)
 * - doubleValue = pitchSemitones
 * - boolValue1  = mute
 * - boolValue2  = solo
 * - boolValue3  = cutSelf
 */
class AudioEngine
{
public:
    AudioEngine();

    void prepareToPlay(double sampleRate, int maxBlockSize);

    void processBlock(float* outL, float* outR, int numSamples) noexcept LEEOS_NONBLOCKING;

    SpscQueue<AudioCommand, kCommandQueueCapacity>& commandQueue() noexcept { return commandQueue_; }
    SpscQueue<MidiNoteEvent, kMidiQueueCapacity>& midiQueue() noexcept { return midiQueue_; }
    SpscQueue<RetiredPtr, kTrashQueueCapacity>& trashQueue() noexcept { return trashQueue_; }

    EngineTelemetry& telemetry() noexcept { return telemetry_; }
    const EngineTelemetry& telemetry() const noexcept { return telemetry_; }

    std::array<StripRuntimeControls, kNumMixerNodes>& stripControls() noexcept { return stripControls_; }
    const std::array<StripRuntimeControls, kNumMixerNodes>& stripControls() const noexcept { return stripControls_; }

    double sampleRate() const noexcept { return sampleRate_; }
    int maxBlockSize() const noexcept { return maxBlockSize_; }
    CompiledAudioPlan* activePlan() const noexcept { return activePlan_.load(std::memory_order_acquire); }
    int activeChannelCount() const noexcept { return numActiveChannels_; }
    int armedChannel() const noexcept { return armedChannel_; }
    const TransportClock& transportClock() const noexcept { return clock_; }

    void clearActivePlanForTeardown() noexcept { activePlan_.store(nullptr, std::memory_order_release); }

private:
    SpscQueue<AudioCommand, kCommandQueueCapacity> commandQueue_;
    SpscQueue<MidiNoteEvent, kMidiQueueCapacity> midiQueue_;
    SpscQueue<RetiredPtr, kTrashQueueCapacity> trashQueue_;

    TransportClock clock_;
    SamplerVoicePool voicePool_;
    PatternEvaluator evaluator_;
    EngineTelemetry telemetry_;

    std::atomic<CompiledAudioPlan*> activePlan_{nullptr};
    std::array<StripRuntimeControls, kNumMixerNodes> stripControls_{};

    int numActiveChannels_ = 0;
    int armedChannel_ = 0;
    int maxBlockSize_ = kDefaultMaxBlockSize;
    double sampleRate_ = 48000.0;

    std::array<StepCrossingEvent, 64> stepEvents_{};
    std::array<MidiNoteEvent, 256> midiEvents_{};
};

} // namespace leeos
