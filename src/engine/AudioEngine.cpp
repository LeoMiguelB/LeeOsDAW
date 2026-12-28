#include "engine/AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>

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
    pluginScratchL_.assign(static_cast<std::size_t>(kDefaultMaxBlockSize), 0.0f);
    pluginScratchR_.assign(static_cast<std::size_t>(kDefaultMaxBlockSize), 0.0f);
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
    if (static_cast<int>(pluginScratchL_.size()) < maxBlockSize_)
    {
        pluginScratchL_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
        pluginScratchR_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
    }
}

void AudioEngine::pushChannelPluginEvent(int channelIndex, const PluginEvent& ev) noexcept
{
    if (channelIndex < 0 || channelIndex >= kMaxChannels)
        return;
    const auto cIdx = static_cast<std::size_t>(channelIndex);
    int& count = channelPluginEventCounts_[cIdx];
    if (count < static_cast<int>(channelPluginEvents_[cIdx].size()))
        channelPluginEvents_[cIdx][static_cast<std::size_t>(count++)] = ev;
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
        case AudioCommandType::SwapNoteSchedule:
        {
            const auto* newSched = static_cast<const CompiledNoteSchedule*>(cmd.ptrValue);
            const auto* oldSched = activeNoteSchedule_.exchange(newSched, std::memory_order_acq_rel);
            if (oldSched != nullptr)
                trashQueue_.tryPush(RetiredPtr{RetiredKind::NoteSchedule, oldSched});
            break;
        }
        case AudioCommandType::SetChannelInstrumentPlugin:
        {
            if (cmd.channelIndex >= 0 && cmd.channelIndex < kMaxChannels)
            {
                auto& st = voicePool_.channelState(cmd.channelIndex);
                IPluginNode* oldPlugin = st.instrumentPlugin;
                st.instrumentPlugin = static_cast<IPluginNode*>(const_cast<void*>(cmd.ptrValue));
                st.active = true;
                numActiveChannels_ = std::max(numActiveChannels_, cmd.channelIndex + 1);
                if (oldPlugin != nullptr && oldPlugin != st.instrumentPlugin)
                    trashQueue_.tryPush(RetiredPtr{RetiredKind::PluginNodePtr, oldPlugin});
            }
            break;
        }
        case AudioCommandType::SetPluginParam:
        {
            if (auto* plugin = static_cast<IPluginNode*>(const_cast<void*>(cmd.ptrValue)))
                plugin->setParamNormalized(static_cast<uint32_t>(cmd.intValue), cmd.floatValue1);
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
    const CompiledNoteSchedule* noteSchedule = activeNoteSchedule_.load(std::memory_order_acquire);
    int offset = 0;
    while (offset < numSamples)
    {
        const int chunkSamples = std::min(maxChunk, numSamples - offset);
        plan->clearScratchBuffers(chunkSamples);
        std::fill(channelPluginEventCounts_.begin(), channelPluginEventCounts_.end(), 0);

        const int numSteps = clock_.advanceBlock(chunkSamples, stepEvents_.data(), static_cast<int>(stepEvents_.size()));

        // 1. Evaluate 16-step bitmasks for channels NOT using Piano Roll notes
        for (int s = 0; s < numSteps; ++s)
        {
            const int stepIdx = stepEvents_[static_cast<std::size_t>(s)].stepIndex;
            const int sampOff = stepEvents_[static_cast<std::size_t>(s)].sampleOffset;
            if (stepIdx < 0 || stepIdx >= kMaxSteps)
                continue;
            const uint64_t bit = (1ULL << stepIdx);
            for (int ch = 0; ch < numActiveChannels_; ++ch)
            {
                if (noteSchedule != nullptr && noteSchedule->channelUsesPianoRoll[static_cast<std::size_t>(ch)])
                    continue;
                const auto& st = voicePool_.channelState(ch);
                if (!st.active || (st.stepMask & bit) == 0ULL)
                    continue;

                if (st.instrumentPlugin != nullptr)
                {
                    pushChannelPluginEvent(ch, PluginEvent{PluginEventKind::NoteOn, sampOff, 60, 1.0f, 0, 0.0f, 0});
                }
                else
                {
                    voicePool_.triggerVoice(ch, 60, 1.0f, sampOff);
                }
            }
        }

        // 2. Evaluate 960 PPQN Piano Roll schedule for channels with Piano Roll notes
        if (noteSchedule != nullptr && clock_.isPlaying() && !noteSchedule->events.empty())
        {
            const double tps = clock_.ticksPerSample();
            const double patTicks = static_cast<double>(noteSchedule->patternLengthTicks);
            const double startTotal = clock_.lastBlockStartTotalTicks();
            const double endTotal = clock_.lastBlockEndTotalTicks();

            if (tps > 0.0 && patTicks > 0.0 && endTotal > startTotal)
            {
                const int64_t firstLoop = static_cast<int64_t>(std::floor(startTotal / patTicks));
                const int64_t lastLoop = static_cast<int64_t>(std::floor((endTotal - 1e-9) / patTicks));
                for (int64_t loopIdx = firstLoop; loopIdx <= lastLoop; ++loopIdx)
                {
                    const double loopOrigin = static_cast<double>(loopIdx) * patTicks;
                    for (const auto& ev : noteSchedule->events)
                    {
                        const double absTick = loopOrigin + static_cast<double>(ev.tick);
                        if (absTick < startTotal - 1e-9 || absTick >= endTotal - 1e-9)
                            continue;
                        if (ev.channelIndex < 0 || ev.channelIndex >= numActiveChannels_)
                            continue;

                        const int sampOff = std::clamp<int>(
                            static_cast<int>(std::ceil(((absTick - startTotal) / tps) - 1e-7)),
                            0,
                            chunkSamples - 1);
                        const auto& st = voicePool_.channelState(ev.channelIndex);
                        if (!st.active)
                            continue;

                        if (st.instrumentPlugin != nullptr)
                        {
                            PluginEvent pe;
                            pe.sampleOffset = sampOff;
                            pe.midiNote = ev.midiNote;
                            pe.velocity = ev.velocity;
                            if (ev.kind == ScheduledEventKind::NoteOn)
                                pe.kind = PluginEventKind::NoteOn;
                            else if (ev.kind == ScheduledEventKind::NoteOff)
                                pe.kind = PluginEventKind::NoteOff;
                            else
                            {
                                pe.kind = PluginEventKind::PitchSlide;
                                pe.slideDurationSamples = std::max(1, static_cast<int>(std::round(static_cast<double>(ev.slideDurationTicks) / tps)));
                            }
                            pushChannelPluginEvent(ev.channelIndex, pe);
                        }
                        else
                        {
                            if (ev.kind == ScheduledEventKind::NoteOn)
                                voicePool_.triggerVoice(ev.channelIndex, ev.midiNote, ev.velocity, sampOff);
                            else if (ev.kind == ScheduledEventKind::NoteOff)
                                voicePool_.releaseVoice(ev.channelIndex, ev.midiNote, sampOff);
                            else if (ev.kind == ScheduledEventKind::SlideTarget)
                            {
                                const int durSamples = std::max(1, static_cast<int>(std::round(static_cast<double>(ev.slideDurationTicks) / tps)));
                                voicePool_.triggerSlide(ev.channelIndex, ev.midiNote, durSamples, sampOff);
                            }
                        }
                    }
                }
            }
        }

        // 3. Evaluate live MIDI / QWERTY events
        if (offset == 0 && numMidiEvents > 0)
        {
            for (int i = 0; i < numMidiEvents; ++i)
            {
                const auto& me = midiEvents_[static_cast<std::size_t>(i)];
                const int ch = (me.channelIndex >= 0) ? me.channelIndex : armedChannel_;
                if (ch < 0 || ch >= numActiveChannels_)
                    continue;
                const auto& st = voicePool_.channelState(ch);
                if (!st.active)
                    continue;

                const int sampOff = std::clamp(me.sampleOffset, 0, chunkSamples - 1);
                if (st.instrumentPlugin != nullptr)
                {
                    PluginEvent pe;
                    pe.kind = (me.isNoteOn && me.velocity > 0.0f) ? PluginEventKind::NoteOn : PluginEventKind::NoteOff;
                    pe.sampleOffset = sampOff;
                    pe.midiNote = me.midiNote;
                    pe.velocity = me.velocity;
                    pushChannelPluginEvent(ch, pe);
                }
                else
                {
                    if (me.isNoteOn && me.velocity > 0.0f)
                        voicePool_.triggerVoice(ch, me.midiNote, me.velocity, sampOff);
                }
            }
        }

        const bool anyChSolo = voicePool_.anyChannelSoloed();
        for (int ch = 0; ch < numActiveChannels_; ++ch)
        {
            const auto& st = voicePool_.channelState(ch);
            if (!st.active)
                continue;

            const int target = std::clamp(st.targetInsert, 0, kNumMixerInserts);
            if (st.instrumentPlugin != nullptr)
            {
                std::fill_n(pluginScratchL_.data(), chunkSamples, 0.0f);
                std::fill_n(pluginScratchR_.data(), chunkSamples, 0.0f);
                const auto cIdx = static_cast<std::size_t>(ch);
                PluginEventSlice slice{channelPluginEvents_[cIdx].data(), channelPluginEventCounts_[cIdx]};
                if (!st.instrumentPlugin->isBypassed())
                    st.instrumentPlugin->processBlock(pluginScratchL_.data(), pluginScratchR_.data(), chunkSamples, slice);

                const bool audible = !st.mute && (!anyChSolo || st.solo);
                if (audible)
                {
                    const PanGains pg = ConstantPowerPan::compute(st.pan);
                    float* dstL = plan->nodeInputL(target);
                    float* dstR = plan->nodeInputR(target);
                    for (int s = 0; s < chunkSamples; ++s)
                    {
                        dstL[s] += pluginScratchL_[static_cast<std::size_t>(s)] * st.gainLinear * pg.left;
                        dstR[s] += pluginScratchR_[static_cast<std::size_t>(s)] * st.gainLinear * pg.right;
                    }
                }
            }
            else
            {
                voicePool_.renderChannelBlock(
                    ch,
                    plan->nodeInputL(target),
                    plan->nodeInputR(target),
                    chunkSamples,
                    anyChSolo);
            }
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
