#include "engine/AudioEngine.h"
#include "engine/Metronome.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace leeos
{

AudioEngine::AudioEngine()
    : logger_(&Logger::instance())
{
    for (auto& ctrl : stripControls_)
    {
        ctrl.prepare(sampleRate_, 7.0);
        ctrl.resetSmoothers(1.0f, 0.0f);
    }
    clock_.prepare(sampleRate_);
    voicePool_.prepare(sampleRate_);
    exprVolumeSmoother_.prepare(sampleRate_, 12.0);
    exprVolumeSmoother_.reset(1.0f);
    exprAxisBSmoother_.prepare(sampleRate_, 12.0);
    exprAxisBSmoother_.reset(0.0f);
    exprAxisCSmoother_.prepare(sampleRate_, 12.0);
    exprAxisCSmoother_.reset(0.0f);
    auditionFadeStep_ = 1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.002));
    telemetry_.reset();
    auditionFadeStep_ = 1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.002));
    pluginScratchL_.assign(static_cast<std::size_t>(kDefaultMaxBlockSize), 0.0f);
    pluginScratchR_.assign(static_cast<std::size_t>(kDefaultMaxBlockSize), 0.0f);
}

void AudioEngine::prepareToPlay(double sampleRate, int maxBlockSize)
{
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
    maxBlockSize_ = std::max(maxBlockSize, kDefaultMaxBlockSize);

    clock_.prepare(sampleRate_);
    voicePool_.prepare(sampleRate_);
    auditionFadeStep_ = 1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.002));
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

void AudioEngine::processBlockWithInput(const float* inL, const float* inR, float* outL, float* outR, int numSamples) noexcept LEEOS_NONBLOCKING
{
    if (inL != nullptr && numSamples > 0)
    {
        // Count-in pre-roll is never captured into a take: trim input samples
        // before the pre-roll end tick. Clocks state here reflects blocks up
        // to the previous processBlock (commands drain inside processBlock),
        // so at most the single in-flight block at play-press latency can
        // precede pre-roll entry.
        int skipSamples = 0;
        if (clock_.isInCountIn())
        {
            const double tps = clock_.ticksPerSample();
            if (tps > 0.0)
            {
                const double samplesToEnd = (clock_.countInEndTick() - clock_.totalTicks()) / tps;
                skipSamples = std::clamp<int>(
                    static_cast<int>(std::ceil(samplesToEnd - 1e-7)), 0, numSamples);
            }
        }
        if (skipSamples < numSamples)
            recorder_.pushAudioInput(inL + skipSamples, inR != nullptr ? inR + skipSamples : nullptr,
                                     numSamples - skipSamples);
    }
    processBlock(outL, outR, numSamples);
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
            {
                if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::CompiledPlan, oldPlan}) && logger_ != nullptr)
                    logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::CompiledPlan), 0});
            }
            break;
        }
        case AudioCommandType::SwapNoteSchedule:
        {
            const auto* newSched = static_cast<const CompiledNoteSchedule*>(cmd.ptrValue);
            const auto* oldSched = activeNoteSchedule_.exchange(newSched, std::memory_order_acq_rel);
            if (oldSched != nullptr)
            {
                if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::NoteSchedule, oldSched}) && logger_ != nullptr)
                    logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::NoteSchedule), 0});
            }
            break;
        }
        case AudioCommandType::SwapPlaylistPlan:
        {
            auto* newPl = static_cast<CompiledPlaylistPlan*>(const_cast<void*>(cmd.ptrValue));
            auto* oldPl = activePlaylistPlan_.exchange(newPl, std::memory_order_acq_rel);
            if (oldPl != nullptr)
            {
                if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::PlaylistPlan, oldPl}) && logger_ != nullptr)
                    logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::PlaylistPlan), 0});
            }
            break;
        }
        case AudioCommandType::SetTransportMode:
        {
            const auto mode = (cmd.intValue != 0) ? TransportMode::Song : TransportMode::Pattern;
            transportMode_.store(mode, std::memory_order_relaxed);
            if (!cmd.boolValue1)
                clock_.reset();
            voicePool_.allNotesOff();
            if (auto* plan = activePlaylistPlan_.load(std::memory_order_acquire); plan != nullptr)
            {
                for (auto& ac : plan->audioClips)
                {
                    ac.wasPlaying = false;
                    ac.lastLoopIdx = -1;
                }
            }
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
                {
                    if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::PluginNodePtr, oldPlugin}) && logger_ != nullptr)
                        logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::PluginNodePtr), 0});
                }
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
        case AudioCommandType::SetActiveChannelCount:
        {
            const int newCount = std::clamp(cmd.intValue, 0, kMaxChannels);
            if (newCount < numActiveChannels_)
            {
                for (int ch = newCount; ch < numActiveChannels_; ++ch)
                {
                    auto& st = voicePool_.channelState(ch);
                    const SampleData* oldSample = st.sample;
                    IPluginNode* oldPlugin = st.instrumentPlugin;

                    st.active = false;
                    st.stepMask = 0;
                    st.sample = nullptr;
                    st.instrumentPlugin = nullptr;
                    voicePool_.stopChannelVoices(ch);
                    channelPluginEventCounts_[static_cast<std::size_t>(ch)] = 0;

                    if (oldSample != nullptr)
                    {
                        if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::SampleDataPtr, oldSample}) && logger_ != nullptr)
                            logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::SampleDataPtr), 0});
                    }
                    if (oldPlugin != nullptr)
                    {
                        if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::PluginNodePtr, oldPlugin}) && logger_ != nullptr)
                            logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::PluginNodePtr), 0});
                    }
                }
            }
            numActiveChannels_ = newCount;
            armedChannel_ = (newCount > 0) ? std::clamp(armedChannel_, 0, newCount - 1) : 0;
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
                const SampleData* newSample = static_cast<const SampleData*>(cmd.ptrValue);
                const SampleData* oldSample = voicePool_.channelState(cmd.channelIndex).sample;
                voicePool_.setChannelSample(cmd.channelIndex, newSample);
                voicePool_.channelState(cmd.channelIndex).active = true;
                numActiveChannels_ = std::max(numActiveChannels_, cmd.channelIndex + 1);
                if (oldSample != nullptr && oldSample != newSample)
                {
                    if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::SampleDataPtr, oldSample}) && logger_ != nullptr)
                        logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::SampleDataPtr), 0});
                }
            }
            break;
        }
        case AudioCommandType::AuditionSample:
        {
            const auto* newSample = static_cast<const SampleData*>(cmd.ptrValue);
            if (newSample == nullptr || newSample->numFrames <= 0)
                break;
            const float gain = (cmd.floatValue1 > 0.0f) ? cmd.floatValue1 : 1.0f;
            if (auditionSample_ == nullptr)
            {
                auditionSample_ = newSample;
                auditionReadPos_ = 0.0;
                auditionGain_ = gain;
                auditionFadingOut_ = false;
                auditionFadeGain_ = 1.0f;
            }
            else
            {
                if (pendingAuditionSample_ != nullptr)
                {
                    if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::AuditionSamplePtr, pendingAuditionSample_}) && logger_ != nullptr)
                        logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::AuditionSamplePtr), 0});
                }
                pendingAuditionSample_ = newSample;
                pendingAuditionGain_ = gain;
                auditionFadingOut_ = true;
            }
            break;
        }
        case AudioCommandType::StopAudition:
        {
            if (pendingAuditionSample_ != nullptr)
            {
                if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::AuditionSamplePtr, pendingAuditionSample_}) && logger_ != nullptr)
                    logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::AuditionSamplePtr), 0});
                pendingAuditionSample_ = nullptr;
            }
            if (auditionSample_ != nullptr)
                auditionFadingOut_ = true;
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
            // Reset (stop-rewind / restart) happens before setPlaying so a
            // count-in armed on the clock shifts origin from tick 0 rather
            // than being cleared by the reset that follows it.
            if (cmd.boolValue2)
            {
                clock_.reset();
                if (auto* pl = activePlaylistPlan_.load(std::memory_order_acquire))
                {
                    for (auto& ac : pl->audioClips)
                    {
                        ac.wasPlaying = false;
                        ac.lastLoopIdx = -1;
                    }
                }
            }
            if (cmd.boolValue2 && cmd.boolValue1)
            {
                // Restart-from-zero while already playing: force a fresh
                // stopped->playing transition so count-in re-arms at tick 0.
                clock_.setPlaying(false);
                clock_.setPlaying(true);
            }
            else
            {
                clock_.setPlaying(cmd.boolValue1);
            }
            if (!cmd.boolValue1)
                voicePool_.allNotesOff();
            break;
        }
        case AudioCommandType::SetPlayheadTick:
        {
            voicePool_.allNotesOff();
            if (auto* pl = activePlaylistPlan_.load(std::memory_order_acquire))
            {
                for (auto& ac : pl->audioClips)
                {
                    ac.wasPlaying = false;
                    ac.lastLoopIdx = -1;
                }
            }
            const int64_t targetTick = std::max<int64_t>(0, static_cast<int64_t>(std::llround(cmd.doubleValue)));
            clock_.seekToTick(targetTick);
            if (cmd.boolValue1)
                clock_.setPlaying(true);

            telemetry_.playheadTick.store(clock_.currentTick(), std::memory_order_relaxed);
            telemetry_.songTick.store(clock_.totalTicks(), std::memory_order_relaxed);
            telemetry_.currentStep.store(clock_.currentStep(), std::memory_order_relaxed);
            telemetry_.currentBar.store(clock_.currentBar(), std::memory_order_relaxed);
            telemetry_.currentBeat.store(clock_.currentBeat(), std::memory_order_relaxed);
            telemetry_.isPlaying.store(clock_.isPlaying(), std::memory_order_relaxed);
            telemetry_.countInBarsRemaining.store(clock_.countInBarsRemaining(), std::memory_order_relaxed);
            telemetry_.countInRemainingTicks.store(clock_.countInRemainingTicks(), std::memory_order_relaxed);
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
            if (numMidiEvents < maxMidiEvents)
            {
                midiEvents_[numMidiEvents++] = MidiNoteEvent{
                    ch,
                    cmd.intValue,
                    cmd.boolValue1 ? cmd.floatValue1 : 0.0f,
                    cmd.boolValue1,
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
        case AudioCommandType::SetMetronomeEnabled:
        {
            metronomeEnabled_ = cmd.boolValue1;
            break;
        }
        case AudioCommandType::SetCountInBars:
        {
            clock_.setCountInBars(cmd.intValue);
            break;
        }
        case AudioCommandType::SetExpressionState:
        {
            expressionActive_ = cmd.boolValue1;
            if (expressionActive_)
            {
                exprVolumeSmoother_.setTarget(std::clamp(cmd.floatValue1, 0.0f, 4.0f));
                exprAxisBSmoother_.setTarget(std::clamp(cmd.floatValue2, -1.0f, 1.0f));
                exprAxisCSmoother_.setTarget(std::clamp(static_cast<float>(cmd.doubleValue), 0.0f, 1.0f));
            }
            else
            {
                exprVolumeSmoother_.setTarget(1.0f);
                exprAxisBSmoother_.setTarget(0.0f);
                exprAxisCSmoother_.setTarget(0.0f);
            }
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
        renderAuditionBlock(outL, outR, numSamples);
        const int numSteps = clock_.advanceBlock(numSamples, stepEvents_.data(), static_cast<int>(stepEvents_.size()));
        renderMetronomeClicks(outL, outR, numSteps, numSamples);

        if (expressionActive_ || exprVolumeSmoother_.isSmoothing()
            || exprAxisBSmoother_.isSmoothing() || exprAxisCSmoother_.isSmoothing())
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float exprGain = exprVolumeSmoother_.next();
                const float exprPan = exprAxisBSmoother_.next();
                (void)exprAxisCSmoother_.next();
                const float gainL = exprGain * std::min(1.0f, 1.0f - exprPan);
                const float gainR = exprGain * std::min(1.0f, 1.0f + exprPan);
                outL[i] *= gainL;
                outR[i] *= gainR;
            }
        }

        telemetry_.playheadTick.store(clock_.currentTick(), std::memory_order_relaxed);
        telemetry_.songTick.store(clock_.totalTicks(), std::memory_order_relaxed);
        telemetry_.currentStep.store(clock_.currentStep(), std::memory_order_relaxed);
        telemetry_.currentBar.store(clock_.currentBar(), std::memory_order_relaxed);
        telemetry_.currentBeat.store(clock_.currentBeat(), std::memory_order_relaxed);
        telemetry_.isPlaying.store(clock_.isPlaying(), std::memory_order_relaxed);
        telemetry_.countInBarsRemaining.store(clock_.countInBarsRemaining(), std::memory_order_relaxed);
        telemetry_.countInRemainingTicks.store(clock_.countInRemainingTicks(), std::memory_order_relaxed);
        const float audProg = (auditionSample_ != nullptr && auditionSample_->numFrames > 0)
            ? std::clamp(static_cast<float>(auditionReadPos_ / static_cast<double>(auditionSample_->numFrames)), 0.0f, 1.0f)
            : -1.0f;
        telemetry_.auditionProgress.store(audProg, std::memory_order_relaxed);
        return;
    }

    const int maxChunk = std::max(1, std::min(plan->maxBlockSize, kDefaultMaxBlockSize));
    const CompiledNoteSchedule* noteSchedule = activeNoteSchedule_.load(std::memory_order_acquire);
    CompiledPlaylistPlan* playlistPlan = activePlaylistPlan_.load(std::memory_order_acquire);
    const TransportMode mode = transportMode_.load(std::memory_order_relaxed);
    int offset = 0;
    while (offset < numSamples)
    {
        const int chunkSamples = std::min(maxChunk, numSamples - offset);
        plan->clearScratchBuffers(chunkSamples);
        std::fill(channelPluginEventCounts_.begin(), channelPluginEventCounts_.end(), 0);

        const int numSteps = clock_.advanceBlock(chunkSamples, stepEvents_.data(), static_cast<int>(stepEvents_.size()));

        if (mode == TransportMode::Song && playlistPlan != nullptr && clock_.isPlaying())
        {
            const double tps = clock_.ticksPerSample();
            const double songTicks = static_cast<double>(std::max<int64_t>(kTicksPerBar, playlistPlan->songLengthTicks));
            const double startTotal = clock_.lastBlockStartTotalTicks();
            const double endTotal = clock_.lastBlockEndTotalTicks();

            if (tps > 0.0 && endTotal > startTotal)
            {
                // 1. Evaluate flattened Song Pattern clip events
                if (!playlistPlan->songNoteEvents.empty())
                {
                    const int64_t firstLoop = static_cast<int64_t>(std::floor(startTotal / songTicks));
                    const int64_t lastLoop = static_cast<int64_t>(std::floor((endTotal - 1e-9) / songTicks));
                    for (int64_t loopIdx = firstLoop; loopIdx <= lastLoop; ++loopIdx)
                    {
                        const double loopOrigin = static_cast<double>(loopIdx) * songTicks;
                        for (const auto& ev : playlistPlan->songNoteEvents)
                        {
                            const double absTick = loopOrigin + static_cast<double>(ev.tick);
                            if (absTick < startTotal - 1e-9 || absTick >= endTotal - 1e-9)
                                continue;
                            if (absTick < clock_.countInEndTick() - 1e-9)
                                continue; // count-in pre-roll: pattern/song events start at countInEndTick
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

                // 2. Evaluate Automation lanes at block midpoint
                const double midTickWrapped = std::fmod(0.5 * (startTotal + endTotal), songTicks);
                const int64_t songTickNow = static_cast<int64_t>(midTickWrapped);
                for (const auto& lane : playlistPlan->automationLanes)
                {
                    if (songTickNow < lane.startTick || songTickNow > lane.endTick)
                        continue;
                    if (endTotal <= clock_.countInEndTick() + 1e-9)
                        continue; // automation frozen during count-in pre-roll
                    const float norm = lane.evaluateAt(songTickNow);
                    if (lane.targetKind == AutomationTargetKind::MixerGainDb)
                    {
                        const int nId = std::clamp(lane.targetNodeId, 0, kNumMixerInserts);
                        const float db = -60.0f + norm * 66.0f; // [-60, +6] dB
                        const float lin = (db <= -60.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
                        stripControls_[static_cast<std::size_t>(nId)].targetGainLinear.store(lin, std::memory_order_relaxed);
                    }
                    else if (lane.targetKind == AutomationTargetKind::MixerPan)
                    {
                        const int nId = std::clamp(lane.targetNodeId, 0, kNumMixerInserts);
                        const float panVal = norm * 2.0f - 1.0f;
                        stripControls_[static_cast<std::size_t>(nId)].targetPan.store(panVal, std::memory_order_relaxed);
                    }
                    else if (lane.targetKind == AutomationTargetKind::PluginParam && lane.targetPlugin != nullptr)
                    {
                        lane.targetPlugin->setParamNormalized(lane.paramId, norm);
                    }
                }

                // 3. Render active in-RAM Audio clips (standard or real-time STFT Stretch)
                const int64_t firstLoop = static_cast<int64_t>(std::floor(startTotal / songTicks));
                const int64_t lastLoop = static_cast<int64_t>(std::floor((endTotal - 1e-9) / songTicks));
                const double currentBpm = clock_.bpm();

                for (auto& ac : playlistPlan->audioClips)
                {
                    if (ac.sample == nullptr || ac.sample->numFrames <= 0)
                        continue;

                    bool playedInBlock = false;
                    for (int64_t loopIdx = firstLoop; loopIdx <= lastLoop; ++loopIdx)
                    {
                        const double loopOrigin = static_cast<double>(loopIdx) * songTicks;
                        const double absClipStart = std::max(loopOrigin + static_cast<double>(ac.startTick),
                                                             clock_.countInEndTick());
                        const double absClipEnd = loopOrigin + static_cast<double>(ac.endTick);
                        if (endTotal <= absClipStart + 1e-9 || startTotal >= absClipEnd - 1e-9)
                            continue;

                        const int startOff = (startTotal < absClipStart)
                            ? std::clamp<int>(static_cast<int>(std::ceil(((absClipStart - startTotal) / tps) - 1e-7)), 0, chunkSamples)
                            : 0;
                        const int endOff = (endTotal > absClipEnd)
                            ? std::clamp<int>(static_cast<int>(std::floor(((absClipEnd - startTotal) / tps) + 1e-7)), startOff, chunkSamples)
                            : chunkSamples;
                        const int renderN = endOff - startOff;
                        if (renderN <= 0)
                            continue;

                        const int target = std::clamp(ac.targetInsert, 0, kNumMixerInserts);
                        float* dstL = plan->nodeInputL(target) + startOff;
                        float* dstR = plan->nodeInputR(target) + startOff;
                        const PanGains pg = ConstantPowerPan::compute(ac.pan);

                        if (ac.stretchEnabled && ac.stretcher != nullptr)
                        {
                            const double srRatio = (ac.sample->sampleRate > 0.0 && sampleRate_ > 0.0)
                                ? (ac.sample->sampleRate / sampleRate_)
                                : 1.0;
                            double effStretch = static_cast<double>(ac.stretchRatio);
                            if (ac.originalBpm > 0.0 && currentBpm > 0.0)
                                effStretch = std::clamp((ac.originalBpm / currentBpm) * static_cast<double>(ac.stretchRatio), 0.25, 4.0);

                            if (!ac.wasPlaying || ac.lastLoopIdx != loopIdx)
                            {
                                const double startFrame = static_cast<double>(ac.sourceOffsetSamples)
                                    + std::max(0.0, (startTotal - absClipStart) / tps) * srRatio / effStretch;
                                ac.stretcher->primeFromSample(*ac.sample, startFrame, effStretch, ac.pitchSemitones);
                                ac.wasPlaying = true;
                                ac.lastLoopIdx = loopIdx;
                            }
                            ac.stretcher->renderAdd(*ac.sample, effStretch, ac.pitchSemitones, ac.gainLinear,
                                                    pg.left, pg.right, dstL, dstR, renderN);
                        }
                        else
                        {
                            const double step = ac.sample->sampleRate / sampleRate_;
                            if (!ac.wasPlaying || ac.lastLoopIdx != loopIdx)
                            {
                                ac.readPos = static_cast<double>(ac.sourceOffsetSamples)
                                    + std::max(0.0, (startTotal - absClipStart) / tps) * step;
                                ac.wasPlaying = true;
                                ac.lastLoopIdx = loopIdx;
                            }
                            const auto& srcL = ac.sample->left;
                            const auto& srcR = ac.sample->right.empty() ? ac.sample->left : ac.sample->right;
                            const int maxFrames = ac.sample->numFrames;
                            for (int s = 0; s < renderN; ++s)
                            {
                                const int idx0 = static_cast<int>(ac.readPos);
                                if (idx0 >= 0 && idx0 < maxFrames)
                                {
                                    const float frac = static_cast<float>(ac.readPos - static_cast<double>(idx0));
                                    const int idx1 = std::min(idx0 + 1, maxFrames - 1);
                                    const float l = srcL[static_cast<std::size_t>(idx0)]
                                        + frac * (srcL[static_cast<std::size_t>(idx1)] - srcL[static_cast<std::size_t>(idx0)]);
                                    const float r = srcR[static_cast<std::size_t>(idx0)]
                                        + frac * (srcR[static_cast<std::size_t>(idx1)] - srcR[static_cast<std::size_t>(idx0)]);
                                    dstL[s] += l * ac.gainLinear * pg.left;
                                    dstR[s] += r * ac.gainLinear * pg.right;
                                }
                                ac.readPos += step;
                            }
                        }
                        playedInBlock = true;
                    }

                    if (!playedInBlock)
                    {
                        ac.wasPlaying = false;
                        ac.lastLoopIdx = -1;
                    }
                }
            }
        }
        else
        {
            // Pattern mode: unified 960 PPQN CompiledNoteSchedule is the sole trigger source
            // (Channel Rack step hits are stored as isStepOneShot notes in PianoRollClip; zero double-triggering).
            (void)numSteps;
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
                            if (absTick < clock_.countInEndTick() - 1e-9)
                                continue; // count-in pre-roll: pattern/song events start at countInEndTick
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
        renderAuditionBlock(outL + offset, outR + offset, chunkSamples);
        renderMetronomeClicks(outL + offset, outR + offset, numSteps, chunkSamples);

        if (expressionActive_ || exprVolumeSmoother_.isSmoothing()
            || exprAxisBSmoother_.isSmoothing() || exprAxisCSmoother_.isSmoothing())
        {
            for (int i = 0; i < chunkSamples; ++i)
            {
                const float exprGain = exprVolumeSmoother_.next();
                const float exprPan = exprAxisBSmoother_.next();
                (void)exprAxisCSmoother_.next();
                const float gainL = exprGain * std::min(1.0f, 1.0f - exprPan);
                const float gainR = exprGain * std::min(1.0f, 1.0f + exprPan);
                outL[offset + i] *= gainL;
                outR[offset + i] *= gainR;
            }
        }

        bool hadNonFinite = false;
        for (int i = 0; i < chunkSamples; ++i)
        {
            if (!std::isfinite(outL[offset + i]))
            {
                outL[offset + i] = 0.0f;
                hadNonFinite = true;
            }
            if (!std::isfinite(outR[offset + i]))
            {
                outR[offset + i] = 0.0f;
                hadNonFinite = true;
            }
        }
        if (hadNonFinite && logger_ != nullptr)
            logger_->pushRtEvent(RtDiagEvent{RtDiagKind::NonFiniteOutput, chunkSamples, 0});

        offset += chunkSamples;
    }

    const uint64_t overruns = recorder_.overrunCount();
    if (overruns > lastLoggedRecOverruns_)
    {
        const uint64_t delta = overruns - lastLoggedRecOverruns_;
        lastLoggedRecOverruns_ = overruns;
        if (logger_ != nullptr)
            logger_->pushRtEvent(RtDiagEvent{RtDiagKind::RecordingOverrun, static_cast<int32_t>(delta), 0});
    }

    telemetry_.playheadTick.store(clock_.currentTick(), std::memory_order_relaxed);
    telemetry_.songTick.store(clock_.totalTicks(), std::memory_order_relaxed);
    telemetry_.currentStep.store(clock_.currentStep(), std::memory_order_relaxed);
    telemetry_.currentBar.store(clock_.currentBar(), std::memory_order_relaxed);
    telemetry_.currentBeat.store(clock_.currentBeat(), std::memory_order_relaxed);
    telemetry_.isPlaying.store(clock_.isPlaying(), std::memory_order_relaxed);
    telemetry_.countInBarsRemaining.store(clock_.countInBarsRemaining(), std::memory_order_relaxed);
    telemetry_.countInRemainingTicks.store(clock_.countInRemainingTicks(), std::memory_order_relaxed);
    const float audProg = (auditionSample_ != nullptr && auditionSample_->numFrames > 0)
        ? std::clamp(static_cast<float>(auditionReadPos_ / static_cast<double>(auditionSample_->numFrames)), 0.0f, 1.0f)
        : -1.0f;
    telemetry_.auditionProgress.store(audProg, std::memory_order_relaxed);
}

void AudioEngine::renderMetronomeClicks(float* outL, float* outR, int numEvents, int availableSamples) noexcept LEEOS_NONBLOCKING
{
    if (!metronomeEnabled_ || !clock_.isPlaying() || outL == nullptr || outR == nullptr || availableSamples <= 0)
        return;
    const int count = std::min(numEvents, static_cast<int>(stepEvents_.size()));
    for (int i = 0; i < count; ++i)
    {
        const auto& ev = stepEvents_[static_cast<std::size_t>(i)];
        if (ev.stepIndex < 0 || (ev.stepIndex % 4) != 0)
            continue;
        if (ev.sampleOffset < 0 || ev.sampleOffset >= availableSamples)
            continue;
        const bool accented = (ev.stepIndex % 16) == 0;
        synthesizeMetronomeClick(outL + ev.sampleOffset, outR + ev.sampleOffset,
                                 availableSamples - ev.sampleOffset, sampleRate_, accented, 0.5f);
    }
}

void AudioEngine::renderAuditionBlock(float* outL, float* outR, int numSamples) noexcept LEEOS_NONBLOCKING
{
    if (auditionSample_ == nullptr || outL == nullptr || outR == nullptr || numSamples <= 0)
        return;

    for (int s = 0; s < numSamples; ++s)
    {
        if (auditionSample_ == nullptr)
            break;

        const int maxFrames = auditionSample_->numFrames;
        const auto& srcL = auditionSample_->left;
        const auto& srcR = auditionSample_->right.empty() ? auditionSample_->left : auditionSample_->right;
        const int idx0 = static_cast<int>(auditionReadPos_);

        bool finishVoice = (maxFrames <= 0 || srcL.empty() || idx0 >= maxFrames);
        if (!finishVoice)
        {
            const float frac = static_cast<float>(auditionReadPos_ - static_cast<double>(idx0));
            const int idx1 = std::min(idx0 + 1, maxFrames - 1);
            const float l = srcL[static_cast<std::size_t>(idx0)]
                + frac * (srcL[static_cast<std::size_t>(idx1)] - srcL[static_cast<std::size_t>(idx0)]);
            const float r = srcR[static_cast<std::size_t>(idx0)]
                + frac * (srcR[static_cast<std::size_t>(idx1)] - srcR[static_cast<std::size_t>(idx0)]);
            const float gain = auditionGain_ * auditionFadeGain_;
            outL[s] += l * gain;
            outR[s] += r * gain;

            const double stepRatio = (auditionSample_->sampleRate > 0.0 && sampleRate_ > 0.0)
                ? (auditionSample_->sampleRate / sampleRate_)
                : 1.0;
            auditionReadPos_ += stepRatio;

            if (auditionFadingOut_)
            {
                auditionFadeGain_ -= auditionFadeStep_;
                if (auditionFadeGain_ <= 0.0f)
                {
                    auditionFadeGain_ = 0.0f;
                    finishVoice = true;
                }
            }
            if (auditionReadPos_ >= static_cast<double>(maxFrames))
                finishVoice = true;
        }

        if (finishVoice)
        {
            if (!trashQueue_.tryPush(RetiredPtr{RetiredKind::AuditionSamplePtr, auditionSample_}) && logger_ != nullptr)
                logger_->pushRtEvent(RtDiagEvent{RtDiagKind::TrashQueueFull, static_cast<int32_t>(RetiredKind::AuditionSamplePtr), 0});

            if (pendingAuditionSample_ != nullptr)
            {
                auditionSample_ = pendingAuditionSample_;
                pendingAuditionSample_ = nullptr;
                auditionReadPos_ = 0.0;
                auditionGain_ = pendingAuditionGain_;
                auditionFadingOut_ = false;
                auditionFadeGain_ = 1.0f;
            }
            else
            {
                auditionSample_ = nullptr;
                auditionReadPos_ = 0.0;
                auditionFadingOut_ = false;
                auditionFadeGain_ = 1.0f;
            }
        }
    }
}

} // namespace leeos
