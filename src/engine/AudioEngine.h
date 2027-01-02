#pragma once

#include "engine/AudioTypes.h"
#include "engine/AudioRecorder.h"
#include "engine/EngineConstants.h"
#include "engine/EngineTelemetry.h"
#include "engine/Logger.h"
#include "engine/MixerDag.h"
#include "engine/OnePoleSmoother.h"
#include "engine/PatternEvaluator.h"
#include "engine/PluginNode.h"
#include "engine/SamplerVoicePool.h"
#include "engine/SpscQueue.h"
#include "engine/TransportClock.h"
#include "model/PianoRoll.h"
#include "model/Playlist.h"

#include <array>
#include <atomic>
#include <vector>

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
    void processBlockWithInput(const float* inL, const float* inR, float* outL, float* outR, int numSamples) noexcept LEEOS_NONBLOCKING;

    AudioRecorder& recorder() noexcept { return recorder_; }
    const AudioRecorder& recorder() const noexcept { return recorder_; }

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
    const CompiledNoteSchedule* activeNoteSchedule() const noexcept { return activeNoteSchedule_.load(std::memory_order_acquire); }
    CompiledPlaylistPlan* activePlaylistPlan() const noexcept { return activePlaylistPlan_.load(std::memory_order_acquire); }
    TransportMode transportMode() const noexcept { return transportMode_.load(std::memory_order_relaxed); }
    bool metronomeEnabled() const noexcept { return metronomeEnabled_; }
    bool expressionActive() const noexcept { return expressionActive_; }
    float expressionVolumeGain() const noexcept { return exprVolumeSmoother_.current(); }
    float expressionAxisB() const noexcept { return exprAxisBSmoother_.current(); }
    float expressionAxisC() const noexcept { return exprAxisCSmoother_.current(); }
    int activeChannelCount() const noexcept { return numActiveChannels_; }
    int armedChannel() const noexcept { return armedChannel_; }
    const TransportClock& transportClock() const noexcept { return clock_; }

    void clearActivePlanForTeardown() noexcept
    {
        activePlan_.store(nullptr, std::memory_order_release);
        activeNoteSchedule_.store(nullptr, std::memory_order_release);
        activePlaylistPlan_.store(nullptr, std::memory_order_release);
        auditionSample_ = nullptr;
        pendingAuditionSample_ = nullptr;
        auditionReadPos_ = 0.0;
        auditionFadingOut_ = false;
        auditionFadeGain_ = 1.0f;
        telemetry_.auditionProgress.store(-1.0f, std::memory_order_relaxed);
    }

private:
    void pushChannelPluginEvent(int channelIndex, const PluginEvent& ev) noexcept;
    void renderAuditionBlock(float* outL, float* outR, int numSamples) noexcept LEEOS_NONBLOCKING;
    void renderMetronomeClicks(float* outL, float* outR, int numEvents, int availableSamples) noexcept LEEOS_NONBLOCKING;

    SpscQueue<AudioCommand, kCommandQueueCapacity> commandQueue_;
    SpscQueue<MidiNoteEvent, kMidiQueueCapacity> midiQueue_;
    SpscQueue<RetiredPtr, kTrashQueueCapacity> trashQueue_;

    TransportClock clock_;
    SamplerVoicePool voicePool_;
    EngineTelemetry telemetry_;
    AudioRecorder recorder_;

    // RT-safe smoothed 2D expression controller outputs
    bool expressionActive_ = false;
    OnePoleSmoother exprVolumeSmoother_;
    OnePoleSmoother exprAxisBSmoother_;
    OnePoleSmoother exprAxisCSmoother_;

    std::atomic<CompiledAudioPlan*> activePlan_{nullptr};
    std::atomic<const CompiledNoteSchedule*> activeNoteSchedule_{nullptr};
    std::atomic<CompiledPlaylistPlan*> activePlaylistPlan_{nullptr};
    std::atomic<TransportMode> transportMode_{TransportMode::Pattern};
    std::array<StripRuntimeControls, kNumMixerNodes> stripControls_{};

    int numActiveChannels_ = 0;
    int armedChannel_ = 0;
    bool metronomeEnabled_ = false;
    int maxBlockSize_ = kDefaultMaxBlockSize;
    double sampleRate_ = 48000.0;
    Logger* logger_ = nullptr;
    uint64_t lastLoggedRecOverruns_ = 0;

    const SampleData* auditionSample_ = nullptr;
    const SampleData* pendingAuditionSample_ = nullptr;
    double auditionReadPos_ = 0.0;
    float auditionGain_ = 1.0f;
    float pendingAuditionGain_ = 1.0f;
    bool auditionFadingOut_ = false;
    float auditionFadeGain_ = 1.0f;
    float auditionFadeStep_ = 1.0f / 96.0f;

    std::array<StepCrossingEvent, 64> stepEvents_{};
    std::array<MidiNoteEvent, 256> midiEvents_{};
    std::array<std::array<PluginEvent, 128>, kMaxChannels> channelPluginEvents_{};
    std::array<int, kMaxChannels> channelPluginEventCounts_{};
    std::vector<float> pluginScratchL_;
    std::vector<float> pluginScratchR_;
};

} // namespace leeos
