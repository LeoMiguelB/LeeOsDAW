#include "engine/AudioEngine.h"

#include <algorithm>

namespace leeos
{

AudioEngine::AudioEngine()
{
    for (auto& ctrl : stripControls_)
    {
        ctrl.prepare(sampleRate_, 7.0);
        ctrl.resetSmoothers(1.0f, 0.0f);
    }
    clock_.prepare(sampleRate_);
    voicePool_.prepare(sampleRate_);
    telemetry_.reset();
}

void AudioEngine::prepareToPlay(double sampleRate, int maxBlockSize)
{
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
    maxBlockSize_ = std::max(maxBlockSize, kDefaultMaxBlockSize);

    clock_.prepare(sampleRate_);
    voicePool_.prepare(sampleRate_);
    for (auto& ctrl : stripControls_)
    {
        ctrl.prepare(sampleRate_, 7.0);
    }
}

void AudioEngine::processBlock(float* outL, float* outR, int numSamples) noexcept LEEOS_NONBLOCKING
{
    if (outL == nullptr || outR == nullptr || numSamples <= 0)
        return;

    int numMidiEvents = 0;
    const int maxMidiEvents = static_cast<int>(midiEvents_.size());

    AudioCommand cmd;
    while (commandQueue_.tryPop(cmd))
    {
        switch (cmd.type)
        {
        case AudioCommandType::SwapPlan:
        {
            auto* newPlan = static_cast<CompiledAudioPlan*>(const_cast<void*>(cmd.ptrValue));
            auto* oldPlan = activePlan_.exchange(newPlan, std::memory_order_acq_rel);
            if (oldPlan != nullptr)
                trashQueue_.tryPush(RetiredPtr{RetiredKind::CompiledPlan, oldPlan});
            break;
        }
        case AudioCommandType::SetChannelSteps:
        {
            if (cmd.channelIndex >= 0 && cmd.channelIndex < kMaxChannels)
            {
                auto& st = voicePool_.channelState(cmd.channelIndex);
                st.stepMask = cmd.stepMask;
                st.active = true;
                numActiveChannels_ = std::max(numActiveChannels_, cmd.channelIndex + 1);
            }
            break;
        }
        case AudioCommandType::SetPatternLength:
        {
            clock_.setPatternSteps(cmd.intValue);
            break;
        }
        case AudioCommandType::SetChannelSample:
        {
            if (cmd.channelIndex >= 0 && cmd.channelIndex < kMaxChannels)
            {
                const SampleData* oldSample = voicePool_.channelState(cmd.channelIndex).sample;
                voicePool_.setChannelSample(cmd.channelIndex, static_cast<const SampleData*>(cmd.ptrValue));
                voicePool_.channelState(cmd.channelIndex).active = true;
                numActiveChannels_ = std::max(numActiveChannels_, cmd.channelIndex + 1);
                if (oldSample != nullptr)
                    trashQueue_.tryPush(RetiredPtr{RetiredKind::SampleDataPtr, oldSample});
            }
            break;
        }
        case AudioCommandType::SetChannelParams:
        {
            if (cmd.channelIndex >= 0 && cmd.channelIndex < kMaxChannels)
            {
                auto& st = voicePool_.channelState(cmd.channelIndex);
                st.gainLinear = cmd.floatValue1;
                st.pan = cmd.floatValue2;
                st.targetInsert = std::clamp(cmd.intValue, 0, kNumMixerInserts);
                st.pitchSemitones = static_cast<int>(cmd.doubleValue);
                st.mute = cmd.boolValue1;
                st.solo = cmd.boolValue2;
                st.cutSelf = cmd.boolValue3;
                st.active = true;
                numActiveChannels_ = std::max(numActiveChannels_, cmd.channelIndex + 1);
            }
            break;
        }
        case AudioCommandType::SetTransportPlaying:
        {
            clock_.setPlaying(cmd.boolValue1);
            if (cmd.boolValue2)
                clock_.reset();
            break;
        }
        case AudioCommandType::SetBpm:
        {
            clock_.setBpm(cmd.doubleValue);
            break;
        }
        case AudioCommandType::SetArmedChannel:
        {
            armedChannel_ = std::clamp(cmd.channelIndex, 0, kMaxChannels - 1);
            break;
        }
        case AudioCommandType::TriggerLiveNote:
        {
            const int ch = (cmd.channelIndex >= 0) ? cmd.channelIndex : armedChannel_;
            if (cmd.boolValue1 && numMidiEvents < maxMidiEvents)
            {
                midiEvents_[numMidiEvents++] = MidiNoteEvent{
                    ch,
                    cmd.intValue,
                    cmd.floatValue1,
                    true,
                    0
                };
            }
            break;
        }
        case AudioCommandType::AllNotesOff:
        {
            voicePool_.allNotesOff();
            break;
        }
        }
    }

    MidiNoteEvent midiEvt;
    while (numMidiEvents < maxMidiEvents && midiQueue_.tryPop(midiEvt))
    {
        midiEvents_[numMidiEvents++] = midiEvt;
    }

    CompiledAudioPlan* plan = activePlan_.load(std::memory_order_acquire);
    if (plan == nullptr)
    {
        std::fill_n(outL, numSamples, 0.0f);
        std::fill_n(outR, numSamples, 0.0f);
        clock_.advanceBlock(numSamples, stepEvents_.data(), static_cast<int>(stepEvents_.size()));

        telemetry_.playheadTick.store(clock_.currentTick(), std::memory_order_relaxed);
        telemetry_.currentStep.store(clock_.currentStep(), std::memory_order_relaxed);
        telemetry_.currentBar.store(clock_.currentBar(), std::memory_order_relaxed);
        telemetry_.currentBeat.store(clock_.currentBeat(), std::memory_order_relaxed);
        telemetry_.isPlaying.store(clock_.isPlaying(), std::memory_order_relaxed);
        return;
    }

    const int maxChunk = std::max(1, std::min(plan->maxBlockSize, kDefaultMaxBlockSize));
    int offset = 0;
    while (offset < numSamples)
    {
        const int chunkSamples = std::min(maxChunk, numSamples - offset);
        plan->clearScratchBuffers(chunkSamples);

        const int numSteps = clock_.advanceBlock(chunkSamples, stepEvents_.data(), static_cast<int>(stepEvents_.size()));
        evaluator_.evaluateStepCrossings(stepEvents_.data(), numSteps, numActiveChannels_, voicePool_);

        if (offset == 0 && numMidiEvents > 0)
        {
            evaluator_.evaluateMidiEvents(midiEvents_.data(), numMidiEvents, armedChannel_, numActiveChannels_, voicePool_);
        }

        const bool anyChSolo = voicePool_.anyChannelSoloed();
        for (int ch = 0; ch < numActiveChannels_; ++ch)
        {
            const auto& st = voicePool_.channelState(ch);
            if (!st.active)
                continue;

            const int target = std::clamp(st.targetInsert, 0, kNumMixerInserts);
            voicePool_.renderChannelBlock(
                ch,
                plan->nodeInputL(target),
                plan->nodeInputR(target),
                chunkSamples,
                anyChSolo);
        }

        plan->execute(stripControls_, &telemetry_, outL + offset, outR + offset, chunkSamples);
        offset += chunkSamples;
    }

    telemetry_.playheadTick.store(clock_.currentTick(), std::memory_order_relaxed);
    telemetry_.currentStep.store(clock_.currentStep(), std::memory_order_relaxed);
    telemetry_.currentBar.store(clock_.currentBar(), std::memory_order_relaxed);
    telemetry_.currentBeat.store(clock_.currentBeat(), std::memory_order_relaxed);
    telemetry_.isPlaying.store(clock_.isPlaying(), std::memory_order_relaxed);
}

} // namespace leeos
