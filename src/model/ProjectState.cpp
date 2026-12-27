#include "model/ProjectState.h"

#include <algorithm>
#include <utility>

namespace leeos
{

namespace
{

template <class... Ts>
struct Overloaded : Ts...
{
    using Ts::operator()...;
};
template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

} // namespace

ProjectState::ProjectState(AudioEngine& engine, SampleLoader& loader, bool createDefaultChannels)
    : engine_(engine)
    , loader_(loader)
{
    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        mixerNodes_[i].nodeId = i;
        mixerNodes_[i].ownLatencySamples = 0;
        mixerNodes_[i].gainLinear = 1.0f;
        mixerNodes_[i].pan = 0.0f;
        mixerNodes_[i].mute = false;
        mixerNodes_[i].solo = false;
    }

    mixerEdges_.reserve(kNumMixerInserts);
    for (int ins = 1; ins <= kNumMixerInserts; ++ins)
    {
        mixerEdges_.push_back(MixerEdgeSpec{ins, kMasterNodeId});
    }

    if (createDefaultChannels)
    {
        channels_.push_back(ChannelModel{"Kick", "", 0, nullptr, 0.0f, 0.0f, 0, false, false, false, 1});
        channels_.push_back(ChannelModel{"Snare", "", 0, nullptr, 0.0f, 0.0f, 0, false, false, false, 2});
        channels_.push_back(ChannelModel{"Hat", "", 0, nullptr, 0.0f, 0.0f, 0, false, false, false, 3});
        channels_.push_back(ChannelModel{"808", "", 0, nullptr, 0.0f, 0.0f, 0, false, false, true, 4});

        for (int ch = 0; ch < static_cast<int>(channels_.size()); ++ch)
        {
            pushChannelParams(ch);
            pushChannelSteps(ch);
        }
    }

    rebuildAndPushPlan();
}

ProjectState::~ProjectState()
{
    engine_.clearActivePlanForTeardown();
}

void ProjectState::pushChannelParams(int ch)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return;

    const auto& model = channels_[ch];
    AudioCommand cmd;
    cmd.type = AudioCommandType::SetChannelParams;
    cmd.channelIndex = ch;
    cmd.floatValue1 = dbToLinear(model.gainDb);
    cmd.floatValue2 = model.pan;
    cmd.intValue = std::clamp(model.targetInsert, 0, kNumMixerInserts);
    cmd.doubleValue = static_cast<double>(model.pitchSemitones);
    cmd.boolValue1 = model.mute;
    cmd.boolValue2 = model.solo;
    cmd.boolValue3 = model.cutSelf;
    engine_.commandQueue().tryPush(cmd);
}

void ProjectState::pushChannelSteps(int ch)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return;

    AudioCommand cmd;
    cmd.type = AudioCommandType::SetChannelSteps;
    cmd.channelIndex = ch;
    cmd.stepMask = channels_[ch].stepMask;
    engine_.commandQueue().tryPush(cmd);
}

bool ProjectState::stepAt(int ch, int step) const noexcept
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return false;
    if (step < 0 || step >= kMaxSteps)
        return false;
    return (channels_[ch].stepMask & (uint64_t{1} << step)) != 0;
}

void ProjectState::applyCommand(const ProjectCommand& cmd)
{
    std::visit(Overloaded{
        [this](const cmd::MoveCursor& c)
        {
            if (c.pane == FocusedPane::ChannelRack && !channels_.empty())
            {
                const int ch = std::clamp(c.channel, 0, static_cast<int>(channels_.size()) - 1);
                AudioCommand ac;
                ac.type = AudioCommandType::SetArmedChannel;
                ac.channelIndex = ch;
                engine_.commandQueue().tryPush(ac);
            }
        },
        [this](const cmd::ToggleStep& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            if (c.step < 0 || c.step >= kMaxSteps)
                return;
            channels_[c.channel].stepMask ^= (uint64_t{1} << c.step);
            pushChannelSteps(c.channel);
        },
        [this](const cmd::SetStep& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            if (c.step < 0 || c.step >= kMaxSteps)
                return;
            const uint64_t bit = uint64_t{1} << c.step;
            if (c.active)
                channels_[c.channel].stepMask |= bit;
            else
                channels_[c.channel].stepMask &= ~bit;
            pushChannelSteps(c.channel);
        },
        [this](const cmd::ClearStepsRange& c)
        {
            if (channels_.empty())
                return;
            const int minCh = std::clamp(std::min(c.minChannel, c.maxChannel), 0, static_cast<int>(channels_.size()) - 1);
            const int maxCh = std::clamp(std::max(c.minChannel, c.maxChannel), 0, static_cast<int>(channels_.size()) - 1);
            const int minSt = std::clamp(std::min(c.minStep, c.maxStep), 0, kMaxSteps - 1);
            const int maxSt = std::clamp(std::max(c.minStep, c.maxStep), 0, kMaxSteps - 1);

            uint64_t clearMask = 0;
            for (int st = minSt; st <= maxSt; ++st)
                clearMask |= (uint64_t{1} << st);

            for (int ch = minCh; ch <= maxCh; ++ch)
            {
                channels_[ch].stepMask &= ~clearMask;
                pushChannelSteps(ch);
            }
        },
        [this](const cmd::PasteSteps& c)
        {
            if (channels_.empty() || c.buffer.numChannels <= 0 || c.buffer.numSteps <= 0)
                return;

            const int repeats = std::max(1, c.repeatCount);
            const int numCh = static_cast<int>(channels_.size());
            std::vector<bool> dirty(channels_.size(), false);

            for (int r = 0; r < repeats; ++r)
            {
                const int baseStep = c.startStep + r * c.buffer.numSteps;
                for (int dc = 0; dc < c.buffer.numChannels; ++dc)
                {
                    const int dstCh = c.startChannel + dc;
                    if (dstCh < 0 || dstCh >= numCh)
                        continue;

                    for (int ds = 0; ds < c.buffer.numSteps; ++ds)
                    {
                        const int dstStep = baseStep + ds;
                        if (dstStep < 0 || dstStep >= patternLength_)
                            continue;

                        const size_t idx = static_cast<size_t>(dc * c.buffer.numSteps + ds);
                        const bool val = (idx < c.buffer.steps.size()) ? c.buffer.steps[idx] : false;
                        const uint64_t bit = uint64_t{1} << dstStep;
                        if (val)
                            channels_[dstCh].stepMask |= bit;
                        else
                            channels_[dstCh].stepMask &= ~bit;
                        dirty[dstCh] = true;
                    }
                }
            }

            for (int ch = 0; ch < numCh; ++ch)
            {
                if (dirty[ch])
                    pushChannelSteps(ch);
            }
        },
        [this](const cmd::SetChannelInsert& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            channels_[c.channel].targetInsert = std::clamp(c.targetInsert, 0, kNumMixerInserts);
            pushChannelParams(c.channel);
        },
        [this](const cmd::CycleChannelInsert& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            int next = (channels_[c.channel].targetInsert + c.delta) % kNumMixerNodes;
            if (next < 0)
                next += kNumMixerNodes;
            channels_[c.channel].targetInsert = next;
            pushChannelParams(c.channel);
        },
        [this](const cmd::RouteMixerNode& c)
        {
            if (c.fromNode < 1 || c.fromNode > kNumMixerInserts || c.toNode < 0 || c.toNode > kNumMixerInserts)
            {
                lastError_ = "Invalid mixer node index";
                lastStatusMessage_ = lastError_;
                return;
            }

            auto backupEdges = mixerEdges_;
            std::erase_if(mixerEdges_, [from = c.fromNode](const MixerEdgeSpec& e) {
                return e.fromNode == from;
            });
            mixerEdges_.push_back(MixerEdgeSpec{c.fromNode, c.toNode});

            if (!rebuildAndPushPlan())
            {
                mixerEdges_ = std::move(backupEdges);
            }
        },
        [this](const cmd::SetFaderDb& c)
        {
            const float clampedDb = std::clamp(c.gainDb, -60.0f, 6.0f);
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    channels_[c.target.index].gainDb = clampedDb;
                    pushChannelParams(c.target.index);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const float linear = dbToLinear(clampedDb);
                mixerNodes_[nodeIdx].gainLinear = linear;
                engine_.stripControls()[nodeIdx].targetGainLinear.store(linear, std::memory_order_relaxed);
            }
        },
        [this](const cmd::NudgeFaderDb& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    channels_[c.target.index].gainDb = std::clamp(channels_[c.target.index].gainDb + c.deltaDb, -60.0f, 6.0f);
                    pushChannelParams(c.target.index);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const float curLinear = mixerNodes_[nodeIdx].gainLinear;
                const float curDb = (curLinear <= 0.001f) ? -60.0f : 20.0f * std::log10(curLinear);
                const float newDb = std::clamp(curDb + c.deltaDb, -60.0f, 6.0f);
                const float linear = dbToLinear(newDb);
                mixerNodes_[nodeIdx].gainLinear = linear;
                engine_.stripControls()[nodeIdx].targetGainLinear.store(linear, std::memory_order_relaxed);
            }
        },
        [this](const cmd::SetPan& c)
        {
            const float clampedPan = std::clamp(c.pan, -1.0f, 1.0f);
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    channels_[c.target.index].pan = clampedPan;
                    pushChannelParams(c.target.index);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                mixerNodes_[nodeIdx].pan = clampedPan;
                engine_.stripControls()[nodeIdx].targetPan.store(clampedPan, std::memory_order_relaxed);
            }
        },
        [this](const cmd::NudgePan& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    channels_[c.target.index].pan = std::clamp(channels_[c.target.index].pan + c.deltaPan, -1.0f, 1.0f);
                    pushChannelParams(c.target.index);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const float newPan = std::clamp(mixerNodes_[nodeIdx].pan + c.deltaPan, -1.0f, 1.0f);
                mixerNodes_[nodeIdx].pan = newPan;
                engine_.stripControls()[nodeIdx].targetPan.store(newPan, std::memory_order_relaxed);
            }
        },
        [this](const cmd::ToggleMute& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    channels_[c.target.index].mute = !channels_[c.target.index].mute;
                    pushChannelParams(c.target.index);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                mixerNodes_[nodeIdx].mute = !mixerNodes_[nodeIdx].mute;
                engine_.stripControls()[nodeIdx].mute.store(mixerNodes_[nodeIdx].mute, std::memory_order_relaxed);
            }
        },
        [this](const cmd::ToggleSolo& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    channels_[c.target.index].solo = !channels_[c.target.index].solo;
                    pushChannelParams(c.target.index);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                mixerNodes_[nodeIdx].solo = !mixerNodes_[nodeIdx].solo;
                engine_.stripControls()[nodeIdx].solo.store(mixerNodes_[nodeIdx].solo, std::memory_order_relaxed);
            }
        },
        [this](const cmd::SetCutSelf& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            switch (c.action)
            {
            case CutSelfAction::Off:    channels_[c.channel].cutSelf = false; break;
            case CutSelfAction::On:     channels_[c.channel].cutSelf = true; break;
            case CutSelfAction::Toggle: channels_[c.channel].cutSelf = !channels_[c.channel].cutSelf; break;
            }
            pushChannelParams(c.channel);
        },
        [this](const cmd::SetBpm& c)
        {
            bpm_ = std::clamp(c.bpm, 20.0, 999.0);
            AudioCommand ac;
            ac.type = AudioCommandType::SetBpm;
            ac.doubleValue = bpm_;
            engine_.commandQueue().tryPush(ac);
        },
        [this](const cmd::SetPatternLength& c)
        {
            patternLength_ = std::clamp(c.steps, 1, kMaxSteps);
            AudioCommand ac;
            ac.type = AudioCommandType::SetPatternLength;
            ac.intValue = patternLength_;
            engine_.commandQueue().tryPush(ac);
        },
        [this](const cmd::AddChannel& c)
        {
            if (static_cast<int>(channels_.size()) >= kMaxChannels)
            {
                lastError_ = "Maximum channel count reached";
                lastStatusMessage_ = lastError_;
                return;
            }
            const int idx = static_cast<int>(channels_.size());
            ChannelModel model;
            model.name = c.name.empty() ? ("Ch " + std::to_string(idx + 1)) : c.name;
            model.targetInsert = std::min(idx + 1, kNumMixerInserts);
            channels_.push_back(std::move(model));
            pushChannelParams(idx);
            pushChannelSteps(idx);
        },
        [this](const cmd::LoadSample& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
            {
                lastError_ = "Invalid channel index";
                lastStatusMessage_ = lastError_;
                return;
            }
            loader_.loadAsync(c.channel, c.path);
        },
        [this](const cmd::TogglePlay&)
        {
            isPlaying_ = !isPlaying_;
            AudioCommand ac;
            ac.type = AudioCommandType::SetTransportPlaying;
            ac.boolValue1 = isPlaying_;
            ac.boolValue2 = false;
            engine_.commandQueue().tryPush(ac);
        },
        [this](const cmd::FocusPane& c)
        {
            focusedPane_ = c.pane;
        },
        [this](const cmd::TriggerLiveNote& c)
        {
            AudioCommand ac;
            ac.type = AudioCommandType::TriggerLiveNote;
            ac.channelIndex = c.channel;
            ac.intValue = c.midiNote;
            ac.floatValue1 = c.velocity;
            ac.boolValue1 = c.isNoteOn;
            engine_.commandQueue().tryPush(ac);
        },
        [this](const cmd::AllNotesOff&)
        {
            AudioCommand ac;
            ac.type = AudioCommandType::AllNotesOff;
            engine_.commandQueue().tryPush(ac);
        },
        [this](const cmd::Quit&)
        {
            quitRequested_ = true;
        },
        [this](const cmd::ShowStatusMessage& c)
        {
            lastStatusMessage_ = c.message;
            if (c.isError)
                lastError_ = c.message;
        }
    }, cmd);
}

void ProjectState::pollSampleLoader()
{
    auto results = loader_.drainCompleted();
    for (auto& res : results)
    {
        if (res.ok())
        {
            if (res.channelIndex >= 0 && res.channelIndex < static_cast<int>(channels_.size()))
            {
                const SampleData* rawPtr = res.data.get();
                liveSamples_.push_back(std::move(res.data));
                channels_[res.channelIndex].samplePath = res.path;
                channels_[res.channelIndex].activeSample = rawPtr;

                AudioCommand ac;
                ac.type = AudioCommandType::SetChannelSample;
                ac.channelIndex = res.channelIndex;
                ac.ptrValue = rawPtr;
                engine_.commandQueue().tryPush(ac);
            }
        }
        else
        {
            lastError_ = res.error;
            lastStatusMessage_ = res.error;
        }
    }
}

size_t ProjectState::reapTrashQueue()
{
    size_t reaped = 0;
    RetiredPtr retired;
    while (engine_.trashQueue().tryPop(retired))
    {
        if (retired.ptr == nullptr)
            continue;

        if (retired.kind == RetiredKind::CompiledPlan)
        {
            const auto it = std::find_if(livePlans_.begin(), livePlans_.end(), [&](const auto& p) {
                return p.get() == retired.ptr;
            });
            if (it != livePlans_.end())
            {
                livePlans_.erase(it);
                ++reaped;
            }
        }
        else if (retired.kind == RetiredKind::SampleDataPtr)
        {
            const auto it = std::find_if(liveSamples_.begin(), liveSamples_.end(), [&](const auto& s) {
                return s.get() == retired.ptr;
            });
            if (it != liveSamples_.end())
            {
                liveSamples_.erase(it);
                ++reaped;
            }
        }
    }
    return reaped;
}

bool ProjectState::rebuildAndPushPlan()
{
    auto result = MixerDag::compile(mixerNodes_, mixerEdges_, engine_.maxBlockSize(), engine_.sampleRate());
    if (!result.ok())
    {
        lastError_ = result.error.empty() ? "DAG compilation failed" : result.error;
        lastStatusMessage_ = lastError_;
        return false;
    }

    CompiledAudioPlan* rawPtr = result.plan.get();
    livePlans_.push_back(std::move(result.plan));

    AudioCommand ac;
    ac.type = AudioCommandType::SwapPlan;
    ac.ptrValue = rawPtr;
    engine_.commandQueue().tryPush(ac);
    return true;
}

bool ProjectState::setNodeLatencyForTest(int nodeId, int latencySamples)
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return false;
    mixerNodes_[nodeId].ownLatencySamples = std::max(0, latencySamples);
    return rebuildAndPushPlan();
}

bool ProjectState::addMixerEdge(int fromNode, int toNode)
{
    if (fromNode < 1 || fromNode > kNumMixerInserts || toNode < 0 || toNode > kNumMixerInserts)
        return false;

    auto backupEdges = mixerEdges_;
    mixerEdges_.push_back(MixerEdgeSpec{fromNode, toNode});
    if (!rebuildAndPushPlan())
    {
        mixerEdges_ = std::move(backupEdges);
        return false;
    }
    return true;
}

} // namespace leeos
