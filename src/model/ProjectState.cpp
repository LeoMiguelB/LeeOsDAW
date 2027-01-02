#include "model/ProjectState.h"
#include "engine/Logger.h"
#include "engine/OutOfProcessPluginNode.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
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

std::string toLowerCopy(std::string_view sv)
{
    std::string out(sv);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string pluginFormatToString(PluginFormat fmt)
{
    switch (fmt)
    {
    case PluginFormat::Clap: return "clap";
    case PluginFormat::Vst3: return "vst3";
    case PluginFormat::Lv2:  return "lv2";
    case PluginFormat::Test: return "test";
    }
    return "test";
}

std::string formatDb(float db)
{
    if (db <= -59.95f)
        return "-inf dB";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+.1f dB", static_cast<double>(db));
    return buf;
}

std::string formatPan(float pan)
{
    if (std::abs(pan) < 0.005f)
        return "C";
    const int pct = static_cast<int>(std::lround(std::abs(pan) * 100.0f));
    return (pan < 0.0f ? "L " : "R ") + std::to_string(pct) + "%";
}

std::string formatBpm(double bpm)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", bpm);
    return buf;
}

std::string formatBars(int64_t ticks)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(ticks) / static_cast<double>(kTicksPerBar));
    return buf;
}

std::string formatMidiNoteName(int midiNote)
{
    static constexpr const char* kNames[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int clamped = std::clamp(midiNote, 0, 127);
    return std::string(kNames[clamped % 12]) + std::to_string((clamped / 12) - 1);
}

std::string formatTargetLabel(const std::vector<ChannelModel>& channels, const CommandTarget& target)
{
    if (target.kind == TargetKind::Master)
        return "MASTER";
    if (target.kind == TargetKind::MixerInsert)
        return "INS " + std::to_string(std::clamp(target.index, 1, kNumMixerInserts));
    if (target.index >= 0 && target.index < static_cast<int>(channels.size()))
    {
        return "Ch " + std::to_string(target.index + 1)
             + " (" + channels[static_cast<std::size_t>(target.index)].name + ")";
    }
    return "Ch " + std::to_string(target.index + 1);
}

} // namespace

ProjectState::ProjectState(AudioEngine& engine, SampleLoader& loader, bool createDefaultChannels)
    : engine_(engine)
    , loader_(loader)
    , sampleLibraryIndex_(std::make_unique<SampleLibraryIndex>())
{
    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        mixerNodes_[static_cast<std::size_t>(i)].nodeId = i;
        mixerNodes_[static_cast<std::size_t>(i)].ownLatencySamples = 0;
        mixerNodes_[static_cast<std::size_t>(i)].gainLinear = 1.0f;
        mixerNodes_[static_cast<std::size_t>(i)].pan = 0.0f;
        mixerNodes_[static_cast<std::size_t>(i)].mute = false;
        mixerNodes_[static_cast<std::size_t>(i)].solo = false;
    }

    mixerEdges_.reserve(kNumMixerInserts);
    for (int ins = 1; ins <= kNumMixerInserts; ++ins)
    {
        mixerEdges_.push_back(MixerEdgeSpec{ins, kMasterNodeId});
    }

    if (createDefaultChannels)
    {
        auto makeCh = [](std::string name, bool cutSelf, int targetInsert) {
            ChannelModel m;
            m.name = std::move(name);
            m.cutSelf = cutSelf;
            m.targetInsert = targetInsert;
            return m;
        };
        channels_.push_back(makeCh("Kick", false, 1));
        channels_.push_back(makeCh("Snare", false, 2));
        channels_.push_back(makeCh("Hat", false, 3));
        channels_.push_back(makeCh("808", true, 4));

        for (int ch = 0; ch < static_cast<int>(channels_.size()); ++ch)
        {
            pushChannelParams(ch);
            pushChannelSteps(ch);
        }
    }

    patterns_.resize(1);
    patterns_[0].name = "Pattern 1";
    patterns_[0].lengthSteps = patternLength_;
    syncActivePatternFromChannels();

    rebuildAndPushPlan();
}

ProjectState::~ProjectState()
{
    exportCancelRequested_.store(true, std::memory_order_release);
    if (exportThread_.joinable())
        exportThread_.join();
    if (closeEditorCallback_)
        closeEditorCallback_(nullptr);
    engine_.clearActivePlanForTeardown();
    sandboxManager_.shutdownAll();
}

void ProjectState::setPluginEditorAttachedFromWindow(bool attached)
{
    pluginEditorAttached_ = attached;
    lastError_.clear();
    lastStatusMessage_ = pluginEditorAttached_
        ? "Plugin editor mode: attached (overlay)"
        : "Plugin editor mode: detached";
}

void ProjectState::pushChannelParams(int ch)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return;

    const auto& model = channels_[static_cast<std::size_t>(ch)];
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

    if (model.kind == ChannelKind::AudioClip && !model.linkedAudioSamplePath.empty())
    {
        bool changed = false;
        for (auto& clip : playlist_.clipsMutable())
        {
            if (clip.kind == PlaylistClipKind::Audio && clip.samplePath == model.linkedAudioSamplePath)
            {
                if (clip.targetInsert != model.targetInsert
                    || clip.gainDb != model.gainDb
                    || clip.pan != model.pan
                    || clip.muted != model.mute)
                {
                    clip.targetInsert = model.targetInsert;
                    clip.gainDb = model.gainDb;
                    clip.pan = model.pan;
                    clip.muted = model.mute;
                    changed = true;
                }
            }
        }
        if (changed)
            rebuildAndPushPlaylistPlan();
    }
}

void ProjectState::pushChannelSteps(int ch)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return;
    if (channels_[static_cast<std::size_t>(ch)].kind == ChannelKind::AudioClip)
        return;

    auto& channel = channels_[static_cast<std::size_t>(ch)];
    channel.stepMask = channel.pianoRoll.deriveStepMask(patternLength_);

    AudioCommand cmd;
    cmd.type = AudioCommandType::SetChannelSteps;
    cmd.channelIndex = ch;
    cmd.stepMask = channel.stepMask;
    engine_.commandQueue().tryPush(cmd);

    if (activePatternIndex_ >= 0 && activePatternIndex_ < static_cast<int>(patterns_.size()))
    {
        patterns_[static_cast<std::size_t>(activePatternIndex_)].channelSteps[static_cast<std::size_t>(ch)] = channel.stepMask;
        patterns_[static_cast<std::size_t>(activePatternIndex_)].channelPianoRolls[static_cast<std::size_t>(ch)].setNotes(
            channel.pianoRoll.notes());
    }
    rebuildAndPushNoteSchedule();
}

void ProjectState::syncActivePatternFromChannels()
{
    if (patterns_.empty())
        patterns_.resize(1);
    activePatternIndex_ = std::clamp(activePatternIndex_, 0, static_cast<int>(patterns_.size()) - 1);
    auto& pat = patterns_[static_cast<std::size_t>(activePatternIndex_)];
    pat.lengthSteps = patternLength_;
    for (std::size_t i = 0; i < channels_.size() && i < kMaxChannels; ++i)
    {
        channels_[i].stepMask = channels_[i].pianoRoll.deriveStepMask(patternLength_);
        pat.channelSteps[i] = channels_[i].stepMask;
        pat.channelPianoRolls[i].setNotes(channels_[i].pianoRoll.notes());
    }
}

void ProjectState::syncChannelsFromActivePattern()
{
    if (patterns_.empty())
        return;
    activePatternIndex_ = std::clamp(activePatternIndex_, 0, static_cast<int>(patterns_.size()) - 1);
    const auto& pat = patterns_[static_cast<std::size_t>(activePatternIndex_)];
    patternLength_ = std::max(1, pat.lengthSteps);

    AudioCommand acLen;
    acLen.type = AudioCommandType::SetPatternLength;
    acLen.intValue = patternLength_;
    engine_.commandQueue().tryPush(acLen);

    for (std::size_t i = 0; i < channels_.size() && i < kMaxChannels; ++i)
    {
        channels_[i].pianoRoll.setNotes(pat.channelPianoRolls[i].notes());
        if (channels_[i].pianoRoll.empty() && pat.channelSteps[i] != 0ULL)
            channels_[i].pianoRoll.migrateLegacyStepMask(pat.channelSteps[i], patternLength_);
        channels_[i].stepMask = channels_[i].pianoRoll.deriveStepMask(patternLength_);
        AudioCommand ac;
        ac.type = AudioCommandType::SetChannelSteps;
        ac.channelIndex = static_cast<int>(i);
        ac.stepMask = channels_[i].stepMask;
        engine_.commandQueue().tryPush(ac);
    }
    rebuildAndPushNoteSchedule();
}

void ProjectState::syncMixerNodeFxSpecs(int nodeId)
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return;
    auto& nodeSpec = mixerNodes_[static_cast<std::size_t>(nodeId)];
    const auto& slots = mixerFxSlots_[static_cast<std::size_t>(nodeId)];
    nodeSpec.fxSlots.fill(nullptr);
    nodeSpec.fxSlotCount = 0;
    for (const auto& s : slots)
    {
        if (nodeSpec.fxSlotCount >= kMaxFxSlotsPerInsert)
            break;
        nodeSpec.fxSlots[static_cast<std::size_t>(nodeSpec.fxSlotCount++)] = s.plugin;
    }
}

bool ProjectState::stepAt(int ch, int step) const noexcept
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return false;
    if (step < 0)
        return false;
    return channels_[static_cast<std::size_t>(ch)].pianoRoll.hasStepHit(step);
}

bool ProjectState::isUndoableCommand(const ProjectCommand& cmd) const noexcept
{
    return !std::holds_alternative<cmd::MoveCursor>(cmd)
        && !std::holds_alternative<cmd::TogglePlay>(cmd)
        && !std::holds_alternative<cmd::FocusPane>(cmd)
        && !std::holds_alternative<cmd::TriggerLiveNote>(cmd)
        && !std::holds_alternative<cmd::AllNotesOff>(cmd)
        && !std::holds_alternative<cmd::Quit>(cmd)
        && !std::holds_alternative<cmd::WriteAndQuit>(cmd)
        && !std::holds_alternative<cmd::ShowStatusMessage>(cmd)
        && !std::holds_alternative<cmd::Undo>(cmd)
        && !std::holds_alternative<cmd::Redo>(cmd)
        && !std::holds_alternative<cmd::SaveProject>(cmd)
        && !std::holds_alternative<cmd::LoadProject>(cmd)
        && !std::holds_alternative<cmd::ScanPlugins>(cmd)
        && !std::holds_alternative<cmd::OpenPluginEditor>(cmd)
        && !std::holds_alternative<cmd::TogglePianoRoll>(cmd)
        && !std::holds_alternative<cmd::ToggleBrowser>(cmd)
        && !std::holds_alternative<cmd::TogglePlaylist>(cmd)
        && !std::holds_alternative<cmd::TogglePlaylistStretchMode>(cmd)
        && !std::holds_alternative<cmd::SetTransportMode>(cmd)
        && !std::holds_alternative<cmd::ArmMixerInsert>(cmd)
        && !std::holds_alternative<cmd::ToggleRecording>(cmd)
        && !std::holds_alternative<cmd::ExportAudio>(cmd)
        && !std::holds_alternative<cmd::OpenFuzzyPalette>(cmd)
        && !std::holds_alternative<cmd::SetSandboxMode>(cmd)
        && !std::holds_alternative<cmd::SetPluginEditorAttached>(cmd)
        && !std::holds_alternative<cmd::ReloadPlugin>(cmd)
        && !std::holds_alternative<cmd::TogglePause>(cmd)
        && !std::holds_alternative<cmd::SetGridSnap>(cmd)
        && !std::holds_alternative<cmd::ResizePane>(cmd)
        && !std::holds_alternative<cmd::ToggleStepView>(cmd)
        && !std::holds_alternative<cmd::OpenChannelPianoRoll>(cmd)
        && !std::holds_alternative<cmd::OpenSamplePicker>(cmd)
        && !std::holds_alternative<cmd::OpenFileDialog>(cmd)
        && !std::holds_alternative<cmd::OpenPathsManager>(cmd)
        && !std::holds_alternative<cmd::OpenHelp>(cmd)
        && !std::holds_alternative<cmd::OpenDirectoryPicker>(cmd)
        && !std::holds_alternative<cmd::AddPluginPath>(cmd)
        && !std::holds_alternative<cmd::RemovePluginPath>(cmd)
        && !std::holds_alternative<cmd::TogglePluginPath>(cmd)
        && !std::holds_alternative<cmd::ListPluginPaths>(cmd)
        && !std::holds_alternative<cmd::ClearPluginBlacklist>(cmd)
        && !std::holds_alternative<cmd::AddLibraryRoot>(cmd)
        && !std::holds_alternative<cmd::RemoveLibraryRoot>(cmd)
        && !std::holds_alternative<cmd::ListLibraryRoots>(cmd)
        && !std::holds_alternative<cmd::AuditionSample>(cmd)
        && !std::holds_alternative<cmd::StopAudition>(cmd)
        && !std::holds_alternative<cmd::SetPlayheadTick>(cmd)
        && !std::holds_alternative<cmd::CyclePattern>(cmd)
        && !std::holds_alternative<cmd::CreateNewPattern>(cmd)
        && !std::holds_alternative<cmd::DeleteChannel>(cmd)
        && !std::holds_alternative<cmd::CloneChannel>(cmd)
        && !std::holds_alternative<cmd::MoveChannel>(cmd)
        && !std::holds_alternative<cmd::BeginUndoTransaction>(cmd)
        && !std::holds_alternative<cmd::CommitUndoTransaction>(cmd)
        && !std::holds_alternative<cmd::CancelUndoTransaction>(cmd)
        && !std::holds_alternative<cmd::ViewportZoom>(cmd)
        && !std::holds_alternative<cmd::SetGhostNotes>(cmd)
        && !std::holds_alternative<cmd::TogglePlayQwerty>(cmd)
        && !std::holds_alternative<cmd::ConfigureQwertyPiano>(cmd)
        && !std::holds_alternative<cmd::ToggleMidiRecording>(cmd)
        && !std::holds_alternative<cmd::ToggleMetronome>(cmd)
        && !std::holds_alternative<cmd::SetMetronomeEnabled>(cmd)
        && !std::holds_alternative<cmd::SetMetronomeCountIn>(cmd)
        && !std::holds_alternative<cmd::SetAutoSaveEnabled>(cmd)
        && !std::holds_alternative<cmd::SetAutoSaveInterval>(cmd)
        && !std::holds_alternative<cmd::ShowAutoSaveStatus>(cmd)
        && !std::holds_alternative<cmd::ListAutoSaves>(cmd)
        && !std::holds_alternative<cmd::RecoverAutoSave>(cmd);
}

void ProjectState::beginUndoTransaction()
{
    if (!inUndoTransaction_)
    {
        pendingTransactionSnapshot_ = captureSnapshot();
        inUndoTransaction_ = true;
        transactionMutated_ = false;
        transactionCmdIndex_.reset();
    }
}

void ProjectState::commitUndoTransaction()
{
    if (!inUndoTransaction_)
        return;

    const bool mutated = transactionMutated_;
    auto snap = std::move(pendingTransactionSnapshot_);
    inUndoTransaction_ = false;
    transactionMutated_ = false;
    transactionCmdIndex_.reset();
    pendingTransactionSnapshot_.reset();

    if (mutated && snap.has_value())
    {
        undoStack_.pushUndo(std::move(*snap));
        markDirty();
    }
}

void ProjectState::cancelUndoTransaction()
{
    if (!inUndoTransaction_)
        return;

    const bool mutated = transactionMutated_;
    auto snap = std::move(pendingTransactionSnapshot_);
    inUndoTransaction_ = false;
    transactionMutated_ = false;
    transactionCmdIndex_.reset();
    pendingTransactionSnapshot_.reset();

    if (mutated && snap.has_value())
        restoreSnapshot(*snap);
}

void ProjectState::applyCommand(const ProjectCommand& cmd)
{
    if (!std::holds_alternative<cmd::MoveCursor>(cmd) && !std::holds_alternative<cmd::FocusPane>(cmd))
        lastError_.clear();

    if (isUndoableCommand(cmd))
    {
        ++stateRevision_;
        if (inUndoTransaction_)
        {
            const size_t cmdIdx = cmd.index();
            if (transactionCmdIndex_.has_value() && *transactionCmdIndex_ != cmdIdx)
            {
                commitUndoTransaction();
                undoStack_.pushUndo(captureSnapshot());
                markDirty();
            }
            else
            {
                transactionCmdIndex_ = cmdIdx;
                transactionMutated_ = true;
            }
        }
        else
        {
            undoStack_.pushUndo(captureSnapshot());
            markDirty();
        }
    }

    std::visit(Overloaded{
        [this](const cmd::MoveCursor& c)
        {
            if ((c.pane == FocusedPane::ChannelRack || c.pane == FocusedPane::PianoRoll) && !channels_.empty())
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
            if (c.step < 0)
                return;
            channels_[static_cast<std::size_t>(c.channel)].pianoRoll.toggleStepHit(c.step);
            pushChannelSteps(c.channel);
        },
        [this](const cmd::SetStep& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            if (c.step < 0)
                return;
            channels_[static_cast<std::size_t>(c.channel)].pianoRoll.setStepHit(c.step, c.active);
            pushChannelSteps(c.channel);
        },
        [this](const cmd::ClearStepsRange& c)
        {
            if (channels_.empty())
                return;
            const int minCh = std::clamp(std::min(c.minChannel, c.maxChannel), 0, static_cast<int>(channels_.size()) - 1);
            const int maxCh = std::clamp(std::max(c.minChannel, c.maxChannel), 0, static_cast<int>(channels_.size()) - 1);
            const int minSt = std::max(0, std::min(c.minStep, c.maxStep));
            const int maxSt = std::max(0, std::max(c.minStep, c.maxStep));

            for (int ch = minCh; ch <= maxCh; ++ch)
            {
                auto& pr = channels_[static_cast<std::size_t>(ch)].pianoRoll;
                for (int st = minSt; st <= maxSt; ++st)
                    pr.setStepHit(st, false);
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
                        channels_[static_cast<std::size_t>(dstCh)].pianoRoll.setStepHit(dstStep, val);
                        dirty[static_cast<std::size_t>(dstCh)] = true;
                    }
                }
            }

            for (int ch = 0; ch < numCh; ++ch)
            {
                if (dirty[static_cast<std::size_t>(ch)])
                    pushChannelSteps(ch);
            }
        },
        [this](const cmd::FillChannelSteps& c)
        {
            if (channels_.empty())
            {
                lastError_ = "No channels to fill";
                lastStatusMessage_ = lastError_;
                return;
            }
            if (c.every < 0)
            {
                lastError_ = "Fill interval must be >= 0";
                lastStatusMessage_ = lastError_;
                return;
            }

            const int numCh = static_cast<int>(channels_.size());
            int minCh = 0;
            int maxCh = 0;
            if (c.useFocusedChannel)
            {
                minCh = maxCh = std::clamp(focusedCursor_.channel, 0, numCh - 1);
            }
            else
            {
                minCh = std::clamp(std::min(c.minChannel, c.maxChannel), 0, numCh - 1);
                maxCh = std::clamp(std::max(c.minChannel, c.maxChannel), 0, numCh - 1);
            }

            const int lastStep = std::max(0, patternLength_ - 1);
            const int minSt = std::clamp(c.minStep, 0, lastStep);
            const int maxSt = (c.maxStep < c.minStep) ? lastStep : std::clamp(c.maxStep, minSt, lastStep);

            const int every = c.every;
            int offset = 0;
            if (every > 0)
            {
                offset = c.offset % every;
                if (offset < 0)
                    offset += every;
            }

            for (int ch = minCh; ch <= maxCh; ++ch)
            {
                auto& pr = channels_[static_cast<std::size_t>(ch)].pianoRoll;
                if (every == 0)
                {
                    if (minSt == 0 && maxSt == lastStep)
                    {
                        pr.clear();
                    }
                    else
                    {
                        const int64_t t0 = static_cast<int64_t>(minSt) * static_cast<int64_t>(kTicksPerSixteenth);
                        const int64_t t1 = static_cast<int64_t>(maxSt + 1) * static_cast<int64_t>(kTicksPerSixteenth) - 1;
                        pr.deleteRange(t0, t1, 0, 127);
                    }
                }
                else
                {
                    for (int st = minSt; st <= maxSt; ++st)
                    {
                        const bool hit = (((st - minSt) % every) == offset);
                        if (!hit)
                        {
                            if (c.mode == StepFillMode::Replace)
                                pr.setStepHit(st, false);
                        }
                        else
                        {
                            switch (c.mode)
                            {
                            case StepFillMode::Replace:
                            case StepFillMode::Add:
                                pr.setStepHit(st, true);
                                break;
                            case StepFillMode::Toggle:
                                pr.toggleStepHit(st);
                                break;
                            }
                        }
                    }
                }
                pushChannelSteps(ch);
            }

            const std::string label = formatTargetLabel(
                channels_, CommandTarget{TargetKind::Channel, minCh});
            if (every == 0)
            {
                lastStatusMessage_ = label + " Steps cleared ("
                    + std::to_string(minSt + 1) + ".." + std::to_string(maxSt + 1) + ")";
                Logger::instance().logInfo("edit", "Cleared channel notes/steps: " + lastStatusMessage_);
            }
            else
            {
                std::string msg = label + " Fill every " + std::to_string(every) + " step"
                    + (every == 1 ? "" : "s");
                if (offset != 0)
                    msg += " (offset " + std::to_string(offset) + ")";
                if (c.mode == StepFillMode::Add)
                    msg += " [add]";
                else if (c.mode == StepFillMode::Toggle)
                    msg += " [toggle]";
                if (maxCh > minCh)
                    msg += " (Ch " + std::to_string(minCh + 1) + ".." + std::to_string(maxCh + 1) + ")";
                lastStatusMessage_ = msg;
            }
        },
        [this](const cmd::SetChannelInsert& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            const int ins = std::clamp(c.targetInsert, 0, kNumMixerInserts);
            channels_[static_cast<std::size_t>(c.channel)].targetInsert = ins;
            pushChannelParams(c.channel);
            lastStatusMessage_ = formatTargetLabel(channels_, CommandTarget{TargetKind::Channel, c.channel})
                + " Route -> " + (ins == 0 ? "MASTER" : ("INS " + std::to_string(ins)));
        },
        [this](const cmd::CycleChannelInsert& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            int next = (channels_[static_cast<std::size_t>(c.channel)].targetInsert + c.delta) % kNumMixerNodes;
            if (next < 0)
                next += kNumMixerNodes;
            channels_[static_cast<std::size_t>(c.channel)].targetInsert = next;
            pushChannelParams(c.channel);
            lastStatusMessage_ = formatTargetLabel(channels_, CommandTarget{TargetKind::Channel, c.channel})
                + " Route -> " + (next == 0 ? "MASTER" : ("INS " + std::to_string(next)));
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
                    channels_[static_cast<std::size_t>(c.target.index)].gainDb = clampedDb;
                    pushChannelParams(c.target.index);
                    lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Vol: " + formatDb(clampedDb);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const float linear = dbToLinear(clampedDb);
                mixerNodes_[static_cast<std::size_t>(nodeIdx)].gainLinear = linear;
                engine_.stripControls()[static_cast<std::size_t>(nodeIdx)].targetGainLinear.store(linear, std::memory_order_relaxed);
                lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Vol: " + formatDb(clampedDb);
            }
        },
        [this](const cmd::NudgeFaderDb& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    auto& ch = channels_[static_cast<std::size_t>(c.target.index)];
                    ch.gainDb = std::clamp(ch.gainDb + c.deltaDb, -60.0f, 6.0f);
                    pushChannelParams(c.target.index);
                    lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Vol: " + formatDb(ch.gainDb);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const float curLinear = mixerNodes_[static_cast<std::size_t>(nodeIdx)].gainLinear;
                const float curDb = (curLinear <= 0.001f) ? -60.0f : 20.0f * std::log10(curLinear);
                const float newDb = std::clamp(curDb + c.deltaDb, -60.0f, 6.0f);
                const float linear = dbToLinear(newDb);
                mixerNodes_[static_cast<std::size_t>(nodeIdx)].gainLinear = linear;
                engine_.stripControls()[static_cast<std::size_t>(nodeIdx)].targetGainLinear.store(linear, std::memory_order_relaxed);
                lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Vol: " + formatDb(newDb);
            }
        },
        [this](const cmd::SetPan& c)
        {
            const float clampedPan = std::clamp(c.pan, -1.0f, 1.0f);
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    channels_[static_cast<std::size_t>(c.target.index)].pan = clampedPan;
                    pushChannelParams(c.target.index);
                    lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Pan: " + formatPan(clampedPan);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                mixerNodes_[static_cast<std::size_t>(nodeIdx)].pan = clampedPan;
                engine_.stripControls()[static_cast<std::size_t>(nodeIdx)].targetPan.store(clampedPan, std::memory_order_relaxed);
                lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Pan: " + formatPan(clampedPan);
            }
        },
        [this](const cmd::NudgePan& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    auto& ch = channels_[static_cast<std::size_t>(c.target.index)];
                    ch.pan = std::clamp(ch.pan + c.deltaPan, -1.0f, 1.0f);
                    pushChannelParams(c.target.index);
                    lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Pan: " + formatPan(ch.pan);
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const float newPan = std::clamp(mixerNodes_[static_cast<std::size_t>(nodeIdx)].pan + c.deltaPan, -1.0f, 1.0f);
                mixerNodes_[static_cast<std::size_t>(nodeIdx)].pan = newPan;
                engine_.stripControls()[static_cast<std::size_t>(nodeIdx)].targetPan.store(newPan, std::memory_order_relaxed);
                lastStatusMessage_ = formatTargetLabel(channels_, c.target) + " Pan: " + formatPan(newPan);
            }
        },
        [this](const cmd::ToggleMute& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    auto& ch = channels_[static_cast<std::size_t>(c.target.index)];
                    ch.mute = !ch.mute;
                    pushChannelParams(c.target.index);
                    lastStatusMessage_ = formatTargetLabel(channels_, c.target) + (ch.mute ? " Mute: ON" : " Mute: OFF");
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const bool muted = !mixerNodes_[static_cast<std::size_t>(nodeIdx)].mute;
                mixerNodes_[static_cast<std::size_t>(nodeIdx)].mute = muted;
                engine_.stripControls()[static_cast<std::size_t>(nodeIdx)].mute.store(muted, std::memory_order_relaxed);
                lastStatusMessage_ = formatTargetLabel(channels_, c.target) + (muted ? " Mute: ON" : " Mute: OFF");
            }
        },
        [this](const cmd::ToggleSolo& c)
        {
            if (c.target.kind == TargetKind::Channel)
            {
                if (c.target.index >= 0 && c.target.index < static_cast<int>(channels_.size()))
                {
                    auto& ch = channels_[static_cast<std::size_t>(c.target.index)];
                    ch.solo = !ch.solo;
                    pushChannelParams(c.target.index);
                    lastStatusMessage_ = formatTargetLabel(channels_, c.target) + (ch.solo ? " Solo: ON" : " Solo: OFF");
                }
            }
            else
            {
                const int nodeIdx = (c.target.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : std::clamp(c.target.index, 1, kNumMixerInserts);
                const bool soloed = !mixerNodes_[static_cast<std::size_t>(nodeIdx)].solo;
                mixerNodes_[static_cast<std::size_t>(nodeIdx)].solo = soloed;
                engine_.stripControls()[static_cast<std::size_t>(nodeIdx)].solo.store(soloed, std::memory_order_relaxed);
                lastStatusMessage_ = formatTargetLabel(channels_, c.target) + (soloed ? " Solo: ON" : " Solo: OFF");
            }
        },
        [this](const cmd::SetCutSelf& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            auto& ch = channels_[static_cast<std::size_t>(c.channel)];
            switch (c.action)
            {
            case CutSelfAction::Off:    ch.cutSelf = false; break;
            case CutSelfAction::On:     ch.cutSelf = true; break;
            case CutSelfAction::Toggle: ch.cutSelf = !ch.cutSelf; break;
            }
            pushChannelParams(c.channel);
            lastStatusMessage_ = formatTargetLabel(channels_, CommandTarget{TargetKind::Channel, c.channel})
                + (ch.cutSelf ? " Cut Self: ON" : " Cut Self: OFF");
        },
        [this](const cmd::SetBpm& c)
        {
            const double oldBpm = bpm_;
            bpm_ = std::clamp(c.bpm, 20.0, 999.0);
            AudioCommand ac;
            ac.type = AudioCommandType::SetBpm;
            ac.doubleValue = bpm_;
            engine_.commandQueue().tryPush(ac);

            if (bpm_ != oldBpm && oldBpm > 0.0)
            {
                bool anyClipChanged = false;
                for (auto& clip : playlist_.clipsMutable())
                {
                    if (clip.kind != PlaylistClipKind::Audio || clip.stretchEnabled)
                        continue;

                    int64_t newDuration = clip.durationTicks;
                    if (clip.sample != nullptr && clip.sample->sampleRate > 0.0 && !clip.durationManuallyEdited)
                    {
                        const int64_t remainingFrames = std::max<int64_t>(
                            1,
                            static_cast<int64_t>(clip.sample->numFrames) - clip.sourceOffsetSamples);
                        const double remainingSeconds = static_cast<double>(remainingFrames) / clip.sample->sampleRate;
                        newDuration = std::max<int64_t>(
                            240,
                            static_cast<int64_t>(std::llround(remainingSeconds * (bpm_ / 60.0) * kPpqn)));
                    }
                    else
                    {
                        newDuration = std::max<int64_t>(
                            kNoneSnapMicroStepTicks,
                            static_cast<int64_t>(std::llround(static_cast<double>(clip.durationTicks) * (bpm_ / oldBpm))));
                    }

                    if (newDuration != clip.durationTicks)
                    {
                        clip.durationTicks = newDuration;
                        anyClipChanged = true;
                    }
                }
                if (anyClipChanged)
                    rebuildAndPushPlaylistPlan();
            }

            lastStatusMessage_ = "BPM: " + formatBpm(bpm_);
        },
        [this](const cmd::SetPatternLength& c)
        {
            patternLength_ = std::max(1, c.steps);
            AudioCommand ac;
            ac.type = AudioCommandType::SetPatternLength;
            ac.intValue = patternLength_;
            engine_.commandQueue().tryPush(ac);
            rebuildAndPushNoteSchedule();
            lastStatusMessage_ = "Pattern Length: " + std::to_string(patternLength_) + " steps";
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
            const bool starting = !isPlaying_;
            if (starting && !explicitTransportMode_)
            {
                TransportMode desired = transportMode_;
                if (focusedPane_ == FocusedPane::Playlist)
                    desired = TransportMode::Song;
                else if (focusedPane_ == FocusedPane::ChannelRack || focusedPane_ == FocusedPane::PianoRoll)
                    desired = TransportMode::Pattern;

                if (desired != transportMode_)
                {
                    transportMode_ = desired;
                    AudioCommand mc;
                    mc.type = AudioCommandType::SetTransportMode;
                    mc.intValue = (desired == TransportMode::Song) ? 1 : 0;
                    mc.boolValue1 = true; // Preserve playhead tick on window-aware auto-switch
                    engine_.commandQueue().tryPush(mc);
                }
            }
            if (!starting)
                finalizeAllRecordedNotes(currentPatternTickForRecording());
            isPlaying_ = starting;
            AudioCommand ac;
            ac.type = AudioCommandType::SetTransportPlaying;
            ac.boolValue1 = isPlaying_;
            ac.boolValue2 = !isPlaying_; // Stop rewinds to tick 0; Play starts from current tick.
            if (isPlaying_)
            {
                AudioCommand ci;
                ci.type = AudioCommandType::SetCountInBars;
                ci.intValue = metronomeEnabled_ ? metronomeCountInBars_ : 0;
                engine_.commandQueue().tryPush(ci);
            }
            engine_.commandQueue().tryPush(ac);
            const int effectiveCountIn = (isPlaying_ && metronomeEnabled_) ? metronomeCountInBars_ : 0;
            Logger::instance().logInfo(
                "transport",
                std::string(isPlaying_ ? "play" : "stop")
                    + " mode=" + (transportMode_ == TransportMode::Song ? "SONG" : "PAT")
                    + " metronome=" + (metronomeEnabled_ ? "on" : "off")
                    + " countInBars=" + std::to_string(effectiveCountIn));
            lastStatusMessage_ = isPlaying_
                ? (transportMode_ == TransportMode::Song ? "Playing (SONG)" : "Playing (PAT)")
                : "Stopped (rewound to 1:1:1)";
        },
        [this](const cmd::TogglePause&)
        {
            const bool starting = !isPlaying_;
            if (starting && !explicitTransportMode_)
            {
                TransportMode desired = transportMode_;
                if (focusedPane_ == FocusedPane::Playlist)
                    desired = TransportMode::Song;
                else if (focusedPane_ == FocusedPane::ChannelRack || focusedPane_ == FocusedPane::PianoRoll)
                    desired = TransportMode::Pattern;

                if (desired != transportMode_)
                {
                    transportMode_ = desired;
                    AudioCommand mc;
                    mc.type = AudioCommandType::SetTransportMode;
                    mc.intValue = (desired == TransportMode::Song) ? 1 : 0;
                    mc.boolValue1 = true; // Preserve playhead tick on window-aware auto-switch
                    engine_.commandQueue().tryPush(mc);
                }
            }
            if (!starting)
                finalizeAllRecordedNotes(currentPatternTickForRecording());
            isPlaying_ = starting;
            AudioCommand ac;
            ac.type = AudioCommandType::SetTransportPlaying;
            ac.boolValue1 = isPlaying_;
            ac.boolValue2 = false; // Pause preserves playhead tick for in-place resume.
            if (isPlaying_)
            {
                AudioCommand ci;
                ci.type = AudioCommandType::SetCountInBars;
                ci.intValue = metronomeEnabled_ ? metronomeCountInBars_ : 0;
                engine_.commandQueue().tryPush(ci);
            }
            engine_.commandQueue().tryPush(ac);
            const int effectiveCountIn = (isPlaying_ && metronomeEnabled_) ? metronomeCountInBars_ : 0;
            Logger::instance().logInfo(
                "transport",
                std::string(isPlaying_ ? "resume" : "pause")
                    + " mode=" + (transportMode_ == TransportMode::Song ? "SONG" : "PAT")
                    + " metronome=" + (metronomeEnabled_ ? "on" : "off")
                    + " countInBars=" + std::to_string(effectiveCountIn));
            lastStatusMessage_ = isPlaying_ ? "Resumed" : "Paused";
        },
        [this](const cmd::FocusPane& c)
        {
            if (c.pane != focusedPane_)
                explicitTransportMode_ = false;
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

            if (c.midiNote >= 0 && c.midiNote < 128)
                heldLiveNotes_.set(static_cast<std::size_t>(c.midiNote), c.isNoteOn);

            if (c.channel >= 0 && c.channel < static_cast<int>(channels_.size())
                && c.midiNote >= 0 && c.midiNote <= 127)
            {
                if (c.isNoteOn && midiRecording_ && isPlaying_)
                {
                    const int barsRem = engine_.telemetry().countInBarsRemaining.load(std::memory_order_relaxed);
                    const double remTicks = engine_.telemetry().countInRemainingTicks.load(std::memory_order_relaxed);
                    const bool inPickupWindow = (barsRem > 0) && (remTicks <= kCountInPickupWindowTicks);
                    if (barsRem == 0 || inPickupWindow)
                    {
                        const int64_t patLenTicks =
                            static_cast<int64_t>(std::max(1, patternLength_)) * static_cast<int64_t>(kTicksPerSixteenth);
                        int64_t startTick = currentPatternTickForRecording();
                        const int64_t q = gridSnapQuantizeTicks(pianoRollSnap_);
                        if (q > 0)
                        {
                            startTick = ((startTick + q / 2) / q) * q;
                            if (startTick >= patLenTicks)
                                startTick = 0;
                        }
                        const int key = (c.channel << 8) | (c.midiNote & 0x7F);
                        activeRecordedNotes_[key] = ActiveRecordedNote{
                            startTick,
                            std::clamp(c.velocity, 0.05f, 1.0f)};
                        if (inPickupWindow)
                        {
                            Logger::instance().logInfo(
                                "midirec",
                                "Count-in pickup capture ch=" + std::to_string(c.channel)
                                    + " note=" + std::to_string(c.midiNote)
                                    + " remainingTicks=" + std::to_string(static_cast<int64_t>(std::llround(remTicks)))
                                    + " startTick=" + std::to_string(startTick));
                        }
                    }
                    else
                    {
                        Logger::instance().logInfo(
                            "midirec",
                            "Count-in drop (outside pickup window) ch=" + std::to_string(c.channel)
                                + " note=" + std::to_string(c.midiNote)
                                + " remainingTicks=" + std::to_string(static_cast<int64_t>(std::llround(remTicks))));
                    }
                }
                else if (!c.isNoteOn && !activeRecordedNotes_.empty())
                {
                    finalizeRecordedNote(c.channel, c.midiNote, currentPatternTickForRecording());
                }
            }
        },
        [this](const cmd::AllNotesOff&)
        {
            heldLiveNotes_.reset();
            finalizeAllRecordedNotes(currentPatternTickForRecording());
            AudioCommand ac;
            ac.type = AudioCommandType::AllNotesOff;
            engine_.commandQueue().tryPush(ac);
        },
        [this](const cmd::Quit& c)
        {
            if (c.force || !dirty_)
            {
                exitConfirmationRequested_ = false;
                pendingQuitAfterSave_ = false;
                quitRequested_ = true;
            }
            else
            {
                exitConfirmationRequested_ = true;
                quitRequested_ = false;
            }
        },
        [this](const cmd::WriteAndQuit&)
        {
            exitConfirmationRequested_ = false;
            if (currentProjectPath_.empty())
            {
                pendingQuitAfterSave_ = true;
                FileDialogRequest req;
                req.kind = FileDialogRequest::Kind::SaveProject;
                fileDialogRequest_ = req;
                lastStatusMessage_ = "Opening Save Project dialog...";
                return;
            }
            const auto res = saveToFile(currentProjectPath_);
            if (res.ok)
            {
                pendingQuitAfterSave_ = false;
                quitRequested_ = true;
                lastStatusMessage_ = "Saved project: " + currentProjectPath_;
                Logger::instance().logInfo("project", "Saved project: " + currentProjectPath_);
            }
            else
            {
                pendingQuitAfterSave_ = false;
                quitRequested_ = false;
                lastError_ = res.error;
                lastStatusMessage_ = res.error;
                Logger::instance().logError("project", "Failed to save project '" + currentProjectPath_ + "': " + res.error);
            }
        },
        [this](const cmd::ShowStatusMessage& c)
        {
            lastStatusMessage_ = c.message;
            if (c.isError)
                lastError_ = c.message;
        },
        // Phase 2 Commands
        [this](const cmd::Undo&)
        {
            if (!undo())
                lastStatusMessage_ = "Nothing to undo";
        },
        [this](const cmd::Redo&)
        {
            if (!redo())
                lastStatusMessage_ = "Nothing to redo";
        },
        [this](const cmd::SaveProject& c)
        {
            if (c.forceDialog || (c.path.empty() && currentProjectPath_.empty()))
            {
                FileDialogRequest req;
                req.kind = FileDialogRequest::Kind::SaveProject;
                fileDialogRequest_ = req;
                lastStatusMessage_ = "Opening Save Project dialog...";
                return;
            }
            const auto res = saveToFile(c.path);
            if (res.ok)
            {
                lastStatusMessage_ = "Saved project: " + currentProjectPath_;
                Logger::instance().logInfo("project", "Saved project: " + currentProjectPath_);
                if (pendingQuitAfterSave_)
                {
                    pendingQuitAfterSave_ = false;
                    quitRequested_ = true;
                }
            }
            else
            {
                pendingQuitAfterSave_ = false;
                lastError_ = res.error;
                lastStatusMessage_ = res.error;
                Logger::instance().logError("project", "Failed to save project '" + c.path + "': " + res.error);
            }
        },
        [this](const cmd::LoadProject& c)
        {
            if (c.forceDialog || c.path.empty())
            {
                FileDialogRequest req;
                req.kind = FileDialogRequest::Kind::OpenProject;
                fileDialogRequest_ = req;
                lastStatusMessage_ = "Opening Open Project dialog...";
                return;
            }
            const auto res = loadFromFile(c.path);
            if (res.ok())
            {
                Logger::instance().logInfo("project", "Loaded project: " + c.path);
                for (const auto& w : res.warnings)
                    Logger::instance().logWarn("project", w);
                if (!res.warnings.empty())
                    lastStatusMessage_ = "Loaded with warnings: " + res.warnings.front();
                else
                    lastStatusMessage_ = "Loaded project: " + c.path;
            }
            else
            {
                lastError_ = res.error;
                lastStatusMessage_ = res.error;
                Logger::instance().logError("project", "Failed to load project '" + c.path + "': " + res.error);
            }
        },
        [this](const cmd::ScanPlugins& c)
        {
            if (!pluginScanCallback_)
            {
                lastStatusMessage_ = "No plugin scanner configured";
                return;
            }
            if (!c.directory.empty())
            {
                (void)pathsManager_.addPluginPath(c.directory);
                lastStatusMessage_ = pluginScanCallback_(c.directory);
                return;
            }
            const auto enabled = pathsManager_.enabledPluginPaths();
            if (enabled.empty())
            {
                lastStatusMessage_ = pluginScanCallback_({});
                return;
            }
            std::string lastMsg;
            for (const auto& dir : enabled)
                lastMsg = pluginScanCallback_(dir);
            lastStatusMessage_ = "Scanned " + std::to_string(enabled.size()) + " enabled path(s): " + lastMsg;
        },
        [this](const cmd::LoadInstrumentPlugin& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
            {
                lastError_ = "Invalid channel index";
                lastStatusMessage_ = lastError_;
                return;
            }
            if (!pluginFactory_)
            {
                lastError_ = "No plugin factory configured";
                lastStatusMessage_ = lastError_;
                return;
            }
            std::string err;
            auto plugin = pluginFactory_(c.query, true, err);
            if (!plugin)
            {
                lastError_ = err.empty() ? ("Plugin not found: " + c.query) : err;
                lastStatusMessage_ = lastError_;
                Logger::instance().logError("plugin", "Instrument lookup failed for '" + c.query + "': " + lastError_);
                return;
            }
            setChannelInstrumentPlugin(c.channel, std::move(plugin));
        },
        [this](const cmd::AppendFxPlugin& c)
        {
            const int nodeId = (c.target.kind == TargetKind::Master) ? kMasterNodeId : c.target.index;
            if (!pluginFactory_)
            {
                lastError_ = "No plugin factory configured";
                lastStatusMessage_ = lastError_;
                return;
            }
            std::string err;
            auto plugin = pluginFactory_(c.query, false, err);
            if (!plugin)
            {
                lastError_ = err.empty() ? ("FX plugin not found: " + c.query) : err;
                lastStatusMessage_ = lastError_;
                Logger::instance().logError("plugin", "FX lookup failed for '" + c.query + "': " + lastError_);
                return;
            }
            appendMixerFxPlugin(nodeId, std::move(plugin));
        },
        [this](const cmd::ToggleFxBypass& c)
        {
            const int nodeId = (c.target.kind == TargetKind::Master) ? kMasterNodeId : c.target.index;
            toggleMixerFxBypass(nodeId, c.slot);
        },
        [this](const cmd::RemoveFxPlugin& c)
        {
            const int nodeId = (c.target.kind == TargetKind::Master) ? kMasterNodeId : c.target.index;
            removeMixerFxPlugin(nodeId, c.slot);
        },
        [this](const cmd::SetPluginParam& c)
        {
            setPluginParamNormalized(c.target, c.slot, c.paramQuery, c.valueNormalized);
        },
        [this](const cmd::OpenPluginEditor& c)
        {
            IPluginNode* plugin = resolvePlugin(c.target, c.slot);
            if (plugin == nullptr)
            {
                lastStatusMessage_ = "No plugin on focused target";
                return;
            }
            if (openEditorCallback_)
            {
                Logger::instance().logInfo("plugin", "Opening plugin editor: " + plugin->descriptor().name);
                openEditorCallback_(plugin, plugin->descriptor().name);
            }
            else
                lastStatusMessage_ = "Plugin editor host unavailable in headless mode";
        },
        [this](const cmd::TogglePianoRoll&)
        {
            pianoRollVisible_ = !pianoRollVisible_;
            if (pianoRollVisible_)
                focusedPane_ = FocusedPane::PianoRoll;
            else if (focusedPane_ == FocusedPane::PianoRoll)
                focusedPane_ = FocusedPane::ChannelRack;
        },
        [this](const cmd::ToggleBrowser& c)
        {
            if (!c.directory.empty())
            {
                browserDirectory_ = c.directory;
                browserVisible_ = true;
                focusedPane_ = FocusedPane::Browser;
            }
            else
            {
                browserVisible_ = !browserVisible_;
                if (browserVisible_)
                    focusedPane_ = FocusedPane::Browser;
                else if (focusedPane_ == FocusedPane::Browser)
                    focusedPane_ = FocusedPane::ChannelRack;
            }
        },
        [this](const cmd::OpenFuzzyPalette& c)
        {
            fuzzyPaletteFilter_ = c.filter;
            fuzzyPaletteRequested_ = true;
        },
        // Piano Roll commands
        [this](const cmd::TogglePianoRollNote& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            channels_[static_cast<std::size_t>(c.channel)].pianoRoll.toggleNoteAt(
                c.tick, c.midiNote, c.durationTicks, c.velocity);
            rebuildAndPushNoteSchedule();
        },
        [this](const cmd::ToggleNoteSlide& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            auto& clip = channels_[static_cast<std::size_t>(c.channel)].pianoRoll;
            if (clip.toggleSlideAt(c.tick, c.midiNote))
            {
                rebuildAndPushNoteSchedule();
                if (const auto* n = clip.findNoteAt(c.tick, c.midiNote))
                {
                    lastStatusMessage_ = "Ch " + std::to_string(c.channel + 1)
                        + " Note " + formatMidiNoteName(c.midiNote)
                        + (n->isSlide ? " Slide: ON" : " Slide: OFF");
                }
            }
        },
        [this](const cmd::ResizeNote& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            auto& clip = channels_[static_cast<std::size_t>(c.channel)].pianoRoll;
            if (clip.resizeNoteAt(c.tick, c.midiNote, c.deltaTicks))
            {
                rebuildAndPushNoteSchedule();
                if (const auto* n = clip.findNoteAt(c.tick, c.midiNote))
                {
                    lastStatusMessage_ = "Ch " + std::to_string(c.channel + 1)
                        + " Note " + formatMidiNoteName(c.midiNote)
                        + " Len: " + std::to_string(n->durationTicks) + " ticks";
                }
            }
        },
        [this](const cmd::NudgeNoteVelocity& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            auto& clip = channels_[static_cast<std::size_t>(c.channel)].pianoRoll;
            if (clip.nudgeVelocityAt(c.tick, c.midiNote, c.delta))
            {
                rebuildAndPushNoteSchedule();
                if (const auto* n = clip.findNoteAt(c.tick, c.midiNote))
                {
                    const int pct = static_cast<int>(std::lround(std::clamp(n->velocity, 0.0f, 1.0f) * 100.0f));
                    lastStatusMessage_ = "Ch " + std::to_string(c.channel + 1)
                        + " Note " + formatMidiNoteName(c.midiNote)
                        + " Vel: " + std::to_string(pct) + "%";
                }
            }
        },
        [this](const cmd::DeletePianoRollRange& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            channels_[static_cast<std::size_t>(c.channel)].pianoRoll.deleteRange(
                c.minTick, c.maxTick, c.minMidiNote, c.maxMidiNote);
            rebuildAndPushNoteSchedule();
        },
        [this](const cmd::PastePianoRollNotes& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            channels_[static_cast<std::size_t>(c.channel)].pianoRoll.paste(
                c.buffer, c.targetTick, c.targetMidiNote, c.repeatCount);
            rebuildAndPushNoteSchedule();
        },
        [this](const cmd::TransposePianoRollRange& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            channels_[static_cast<std::size_t>(c.channel)].pianoRoll.transposeRange(
                c.minTick, c.maxTick, c.minMidiNote, c.maxMidiNote, c.semitones);
            rebuildAndPushNoteSchedule();
        },
        [this](const cmd::QuantizePianoRollRange& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            channels_[static_cast<std::size_t>(c.channel)].pianoRoll.quantizeRange(
                c.minTick, c.maxTick, c.minMidiNote, c.maxMidiNote, c.gridTicks);
            rebuildAndPushNoteSchedule();
        },
        // Phase 3 Commands
        [this](const cmd::SelectPattern& c)
        {
            selectPattern(c.patternIndex, c.name);
        },
        [this](const cmd::CyclePattern& c)
        {
            cyclePattern(c.delta);
        },
        [this](const cmd::CreateNewPattern& c)
        {
            createNewPattern(c.name);
        },
        [this](const cmd::DeleteChannel& c)
        {
            const int target = c.useFocusedChannel ? focusedCursor_.channel : c.channelIndex;
            deleteChannel(target);
        },
        [this](const cmd::CloneChannel& c)
        {
            const int target = c.useFocusedChannel ? focusedCursor_.channel : c.channelIndex;
            cloneChannel(target);
        },
        [this](const cmd::MoveChannel& c)
        {
            moveChannel(c.fromIndex, c.toIndex);
        },
        [this](const cmd::ClonePattern& c)
        {
            syncActivePatternFromChannels();
            const int src = c.useActiveSource
                ? activePatternIndex_
                : c.sourceIndex;
            if (src < 0 || src >= static_cast<int>(patterns_.size())
                || patterns_[static_cast<std::size_t>(src)].tombstone)
            {
                lastError_ = "Invalid source pattern";
                lastStatusMessage_ = lastError_;
                return;
            }
            int freeSlot = -1;
            for (int i = 0; i < static_cast<int>(patterns_.size()); ++i)
            {
                if (patterns_[static_cast<std::size_t>(i)].tombstone)
                {
                    freeSlot = i;
                    break;
                }
            }
            if (freeSlot < 0)
            {
                if (static_cast<int>(patterns_.size()) >= kMaxPatterns)
                {
                    lastError_ = "Pattern bank full (64 slots)";
                    lastStatusMessage_ = lastError_;
                    return;
                }
                freeSlot = static_cast<int>(patterns_.size());
                patterns_.push_back(PatternData{});
            }
            PatternData copy = patterns_[static_cast<std::size_t>(src)];
            copy.tombstone = false;
            if (!c.name.empty())
                copy.name = c.name;
            else if (!copy.name.empty())
                copy.name += " copy";
            else
                copy.name = "Pattern " + std::to_string(freeSlot + 1);
            patterns_[static_cast<std::size_t>(freeSlot)] = std::move(copy);
            selectPattern(freeSlot, "");
            lastStatusMessage_ = "Cloned pattern " + std::to_string(src + 1)
                + " -> " + std::to_string(freeSlot + 1) + ": "
                + patterns_[static_cast<std::size_t>(freeSlot)].name;
        },
        [this](const cmd::DeletePattern& c)
        {
            const int idx = c.patternIndex;
            if (idx < 0 || idx >= static_cast<int>(patterns_.size())
                || patterns_[static_cast<std::size_t>(idx)].tombstone)
            {
                lastError_ = "Invalid pattern index";
                lastStatusMessage_ = lastError_;
                return;
            }
            int liveCount = 0;
            for (int i = 0; i < static_cast<int>(patterns_.size()); ++i)
            {
                if (!patterns_[static_cast<std::size_t>(i)].tombstone)
                    ++liveCount;
            }
            if (liveCount <= 1)
            {
                lastError_ = "Cannot delete the last remaining pattern";
                lastStatusMessage_ = lastError_;
                return;
            }
            syncActivePatternFromChannels();
            const bool wasActive = (idx == activePatternIndex_);
            {
                PatternData& pd = patterns_[static_cast<std::size_t>(idx)];
                pd = PatternData{};
                pd.tombstone = true;
                pd.name = "Pattern " + std::to_string(idx + 1);
            }
            auto& clips = playlist_.clipsMutable();
            std::erase_if(clips, [idx](const PlaylistClip& cl) {
                return cl.kind == PlaylistClipKind::Pattern && cl.patternIndex == idx;
            });
            if (wasActive)
            {
                // Switch directly (NOT selectPattern): its sync-out would write
                // the deleted pattern's live data into the fallback slot.
                const int fallback = static_cast<int>(std::find_if(patterns_.begin(), patterns_.end(),
                    [](const PatternData& p) { return !p.tombstone; }) - patterns_.begin());
                activePatternIndex_ = fallback;
                syncChannelsFromActivePattern();
            }
            rebuildAndPushPlaylistPlan();
            lastStatusMessage_ = "Deleted pattern " + std::to_string(idx + 1);
        },
        [this](const cmd::RenamePattern& c)
        {
            const int idx = c.useActivePattern ? activePatternIndex_ : c.patternIndex;
            if (idx < 0 || idx >= static_cast<int>(patterns_.size())
                || patterns_[static_cast<std::size_t>(idx)].tombstone)
            {
                lastError_ = "Invalid pattern index";
                lastStatusMessage_ = lastError_;
                return;
            }
            std::string trimmed = c.name;
            while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front())))
                trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.back())))
                trimmed.pop_back();
            if (trimmed.empty())
            {
                lastError_ = "Pattern name must not be empty";
                lastStatusMessage_ = lastError_;
                return;
            }
            patterns_[static_cast<std::size_t>(idx)].name = trimmed;
            lastStatusMessage_ = "Renamed Pattern " + std::to_string(idx + 1) + ": " + trimmed;
        },
        [this](const cmd::SetTransportMode& c)
        {
            const TransportMode next = c.toggle
                ? (transportMode_ == TransportMode::Pattern ? TransportMode::Song : TransportMode::Pattern)
                : c.mode;
            explicitTransportMode_ = true;
            setTransportMode(next);
        },
        [this](const cmd::TogglePlaylist&)
        {
            playlistVisible_ = !playlistVisible_;
            if (playlistVisible_)
                focusedPane_ = FocusedPane::Playlist;
            else if (focusedPane_ == FocusedPane::Playlist)
                focusedPane_ = FocusedPane::ChannelRack;
        },
        [this](const cmd::TogglePlaylistClip& c)
        {
            if (auto* existing = playlist_.findClipAt(c.trackIndex, c.startTick))
            {
                playlist_.removeClipById(existing->id);
            }
            else
            {
                PlaylistClip clip;
                clip.kind = PlaylistClipKind::Pattern;
                clip.trackIndex = c.trackIndex;
                clip.startTick = c.startTick;
                clip.patternIndex = (c.patternIndex >= 0) ? c.patternIndex : activePatternIndex_;
                if (clip.patternIndex >= static_cast<int>(patterns_.size()))
                    selectPattern(clip.patternIndex);
                const auto& pat = patterns_[static_cast<std::size_t>(clip.patternIndex)];
                if (c.durationTicks <= 0)
                    clip.durationTicks = std::max<int64_t>(kTicksPerSixteenth, static_cast<int64_t>(std::max(1, pat.lengthSteps)) * static_cast<int64_t>(kTicksPerSixteenth));
                else
                    clip.durationTicks = c.durationTicks;
                clip.label = pat.name;
                playlist_.addClip(std::move(clip));
            }
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::AddAudioClip& c)
        {
            PlaylistClip clip;
            clip.kind = PlaylistClipKind::Audio;
            clip.trackIndex = c.trackIndex;
            clip.startTick = c.startTick;
            clip.durationTicks = kTicksPerBar;
            clip.samplePath = c.samplePath;
            clip.targetInsert = std::clamp(c.targetInsert, 0, kNumMixerInserts);
            clip.label = std::filesystem::path(c.samplePath).filename().string();

            // FL-style synced [AUDIO] Channel Rack row (1 per unique audio source path)
            int audioChIdx = -1;
            for (int i = 0; i < static_cast<int>(channels_.size()); ++i)
            {
                if (channels_[static_cast<std::size_t>(i)].kind == ChannelKind::AudioClip
                    && channels_[static_cast<std::size_t>(i)].linkedAudioSamplePath == c.samplePath)
                {
                    audioChIdx = i;
                    break;
                }
            }
            if (audioChIdx >= 0)
            {
                const auto& existingCh = channels_[static_cast<std::size_t>(audioChIdx)];
                clip.targetInsert = existingCh.targetInsert;
                clip.gainDb = existingCh.gainDb;
                clip.pan = existingCh.pan;
                clip.muted = existingCh.mute;
            }
            else if (channels_.size() < kMaxChannels)
            {
                ChannelModel audioCh;
                audioCh.kind = ChannelKind::AudioClip;
                audioCh.name = std::filesystem::path(c.samplePath).stem().string();
                audioCh.samplePath = c.samplePath;
                audioCh.linkedAudioSamplePath = c.samplePath;
                audioCh.targetInsert = clip.targetInsert;
                audioCh.gainDb = clip.gainDb;
                audioCh.pan = clip.pan;
                audioCh.mute = clip.muted;
                audioChIdx = static_cast<int>(channels_.size());
                channels_.push_back(std::move(audioCh));

                AudioCommand acCount;
                acCount.type = AudioCommandType::SetActiveChannelCount;
                acCount.intValue = static_cast<int>(channels_.size());
                engine_.commandQueue().tryPush(acCount);
                rebuildAndPushPlan();
            }

            const auto cachedIt = sampleCacheByPath_.find(c.samplePath);
            if (cachedIt != sampleCacheByPath_.end() && cachedIt->second != nullptr)
            {
                const SampleData* rawPtr = cachedIt->second.get();
                const SamplePreviewInfo info = SampleLoader::buildPreviewInfo(c.samplePath, *rawPtr);
                clip.sample = rawPtr;
                clip.durationTicks = std::max<int64_t>(240, static_cast<int64_t>(std::round(info.durationSeconds * (bpm_ / 60.0) * kPpqn)));
                clip.waveformPeaks = info.waveformPeaks;
                clip.hasWaveformPeaks = true;
                clip.pendingDecode = false;
                const uint32_t clipId = playlist_.addClip(std::move(clip));
                if (audioChIdx >= 0 && channels_[static_cast<std::size_t>(audioChIdx)].linkedAudioClipId == 0)
                    channels_[static_cast<std::size_t>(audioChIdx)].linkedAudioClipId = clipId;
                rebuildAndPushPlaylistPlan();
                return;
            }

            clip.pendingDecode = true;
            clip.hasWaveformPeaks = false;
            const uint32_t clipId = playlist_.addClip(std::move(clip));
            if (audioChIdx >= 0 && channels_[static_cast<std::size_t>(audioChIdx)].linkedAudioClipId == 0)
                channels_[static_cast<std::size_t>(audioChIdx)].linkedAudioClipId = clipId;
            loader_.loadAudioClipAsync(clipId, c.samplePath);
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::MovePlaylistClip& c)
        {
            if (playlist_.moveClip(c.clipId, c.newTrack, c.newStartTick))
            {
                lastStatusMessage_ = "Moved clip #" + std::to_string(c.clipId)
                    + " -> Trk " + std::to_string(std::clamp(c.newTrack, 0, kMaxPlaylistTracks - 1) + 1)
                    + " Bar " + std::to_string(std::max<int64_t>(0, c.newStartTick) / kTicksPerBar + 1);
                rebuildAndPushPlaylistPlan();
            }
        },
        [this](const cmd::AddAutomationClip& c)
        {
            PlaylistClip clip;
            clip.kind = PlaylistClipKind::Automation;
            clip.trackIndex = c.trackIndex;
            clip.startTick = c.startTick;
            clip.durationTicks = c.durationTicks;
            clip.autoTargetKind = c.targetKind;
            clip.autoTargetNodeId = c.targetNodeId;
            clip.autoPoints = {{0, c.startValue}, {c.durationTicks, c.endValue}};
            clip.label = std::string(c.targetKind == AutomationTargetKind::MixerPan ? "Auto Pan INS" : "Auto INS")
                + std::to_string(c.targetNodeId);
            playlist_.addClip(std::move(clip));
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::SetClipStretch& c)
        {
            PlaylistClip* clip = c.useCursorClip
                ? playlist_.findClipAt(focusedCursor_.playlistTrack, focusedCursor_.playlistTick)
                : playlist_.findClipById(c.clipId);
            if (clip == nullptr || clip->kind != PlaylistClipKind::Audio)
            {
                lastError_ = c.useCursorClip
                    ? "No Audio clip under Playlist cursor"
                    : ("Audio clip not found: " + std::to_string(c.clipId));
                lastStatusMessage_ = lastError_;
                return;
            }
            clip->stretchEnabled = c.enabled;
            clip->stretchRatio = std::clamp(c.stretchRatio, 0.25f, 4.0f);
            clip->pitchSemitones = std::clamp(c.pitchSemitones, -24.0f, 24.0f);
            clip->originalBpm = std::max(0.0, c.originalBpm);
            if (clip->sample != nullptr && clip->sample->sampleRate > 0.0 && clip->sample->numFrames > 0)
            {
                const int64_t remainingFrames = std::max<int64_t>(
                    1,
                    static_cast<int64_t>(clip->sample->numFrames) - clip->sourceOffsetSamples);
                const double naturalSeconds = static_cast<double>(remainingFrames) / clip->sample->sampleRate;
                if (clip->stretchEnabled)
                {
                    if (clip->originalBpm <= 0.0 && bpm_ > 0.0)
                        clip->originalBpm = bpm_;
                    const double baseBpm = (clip->originalBpm > 0.0) ? clip->originalBpm : bpm_;
                    if (baseBpm > 0.0)
                    {
                        const double naturalTicksAtBaseBpm =
                            std::max(1.0, naturalSeconds * (baseBpm / 60.0) * kPpqn);
                        clip->durationTicks = std::max<int64_t>(
                            kNoneSnapMicroStepTicks,
                            static_cast<int64_t>(std::llround(naturalTicksAtBaseBpm * static_cast<double>(clip->stretchRatio))));
                    }
                }
                else if (bpm_ > 0.0)
                {
                    clip->durationTicks = std::max<int64_t>(
                        kNoneSnapMicroStepTicks,
                        static_cast<int64_t>(std::llround(naturalSeconds * (bpm_ / 60.0) * kPpqn)));
                }
            }
            lastStatusMessage_ = "Updated stretch on clip #" + std::to_string(clip->id);
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::SetClipRoute& c)
        {
            PlaylistClip* clip = c.useCursorClip
                ? playlist_.findClipAt(focusedCursor_.playlistTrack, focusedCursor_.playlistTick)
                : playlist_.findClipById(c.clipId);
            if (clip == nullptr || clip->kind != PlaylistClipKind::Audio)
            {
                lastError_ = c.useCursorClip
                    ? "No Audio clip under Playlist cursor"
                    : ("Audio clip not found: " + std::to_string(c.clipId));
                lastStatusMessage_ = lastError_;
                return;
            }
            clip->targetInsert = std::clamp(c.targetInsert, kMasterNodeId, kNumMixerInserts);
            const std::string srcPath = clip->samplePath;
            const int newInsert = clip->targetInsert;
            for (auto& ch : channels_)
            {
                if (ch.kind == ChannelKind::AudioClip && ch.linkedAudioSamplePath == srcPath)
                    ch.targetInsert = newInsert;
            }
            for (auto& sib : playlist_.clipsMutable())
            {
                if (sib.kind == PlaylistClipKind::Audio && sib.samplePath == srcPath)
                    sib.targetInsert = newInsert;
            }
            const std::string dest = (newInsert == kMasterNodeId)
                ? "Master"
                : ("INS " + std::to_string(newInsert));
            lastStatusMessage_ = "Routed clip #" + std::to_string(clip->id) + " -> " + dest;
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::SetClipGain& c)
        {
            PlaylistClip* clip = c.useCursorClip
                ? playlist_.findClipAt(focusedCursor_.playlistTrack, focusedCursor_.playlistTick)
                : playlist_.findClipById(c.clipId);
            if (clip == nullptr || clip->kind != PlaylistClipKind::Audio)
            {
                lastError_ = c.useCursorClip
                    ? "No Audio clip under Playlist cursor"
                    : ("Audio clip not found: " + std::to_string(c.clipId));
                lastStatusMessage_ = lastError_;
                return;
            }
            clip->gainDb = std::clamp(c.gainDb, -60.0f, 12.0f);
            const std::string srcPath = clip->samplePath;
            const float newGain = clip->gainDb;
            for (auto& ch : channels_)
            {
                if (ch.kind == ChannelKind::AudioClip && ch.linkedAudioSamplePath == srcPath)
                    ch.gainDb = newGain;
            }
            for (auto& sib : playlist_.clipsMutable())
            {
                if (sib.kind == PlaylistClipKind::Audio && sib.samplePath == srcPath)
                    sib.gainDb = newGain;
            }
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Clip #%u gain: %.1f dB", clip->id, newGain);
            lastStatusMessage_ = buf;
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::SetAutomationPoints& c)
        {
            auto* clip = playlist_.findClipById(c.clipId);
            if (clip == nullptr || clip->kind != PlaylistClipKind::Automation)
            {
                lastError_ = "Automation clip not found: " + std::to_string(c.clipId);
                lastStatusMessage_ = lastError_;
                return;
            }
            clip->autoPoints = AutomationClipGeometry::normalizePoints(c.points, clip->durationTicks);
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::CreateAutomationClipForStrip& c)
        {
            const int nodeId = std::clamp(c.targetNodeId, kMasterNodeId, kNumMixerInserts);
            const auto& spec = mixerNodes_[static_cast<std::size_t>(nodeId)];
            const float gainDb = (spec.gainLinear <= 0.001f)
                ? -60.0f
                : std::clamp(20.0f * std::log10(spec.gainLinear), -60.0f, 6.0f);
            const float normVal = (c.targetKind == AutomationTargetKind::MixerPan)
                ? std::clamp((spec.pan + 1.0f) * 0.5f, 0.0f, 1.0f)
                : std::clamp((gainDb + 60.0f) / 66.0f, 0.0f, 1.0f);

            const int64_t startTick = (c.startTick >= 0)
                ? (c.startTick / kTicksPerBar) * kTicksPerBar
                : (playlistVisible_
                    ? (std::max<int64_t>(0, focusedCursor_.playlistTick) / kTicksPerBar) * kTicksPerBar
                    : int64_t{0});
            const int64_t durTicks = int64_t{4} * kTicksPerBar;
            const int64_t endTick = startTick + durTicks;

            int trackIdx = kMaxPlaylistTracks - 1;
            for (int t = 0; t < kMaxPlaylistTracks; ++t)
            {
                bool overlaps = false;
                for (const auto& existing : playlist_.clips())
                {
                    if (existing.trackIndex == t
                        && existing.startTick < endTick
                        && (existing.startTick + existing.durationTicks) > startTick)
                    {
                        overlaps = true;
                        break;
                    }
                }
                if (!overlaps)
                {
                    trackIdx = t;
                    break;
                }
            }

            PlaylistClip clip;
            clip.kind = PlaylistClipKind::Automation;
            clip.trackIndex = trackIdx;
            clip.startTick = startTick;
            clip.durationTicks = durTicks;
            clip.autoTargetKind = c.targetKind;
            clip.autoTargetNodeId = nodeId;
            clip.autoPoints = {
                AutomationPoint{0, normVal},
                AutomationPoint{durTicks, normVal}
            };
            const std::string targetName = (nodeId == kMasterNodeId) ? "Master" : ("INS " + std::to_string(nodeId));
            clip.label = targetName + (c.targetKind == AutomationTargetKind::MixerPan ? " Pan" : " Gain");
            playlist_.addClip(std::move(clip));
            playlistVisible_ = true;
            lastStatusMessage_ = "Created 4-bar automation clip: " + targetName
                + (c.targetKind == AutomationTargetKind::MixerPan ? " Pan" : " Gain")
                + " on Trk " + std::to_string(trackIdx + 1);
            rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::MutePlaylistClip& c)
        {
            if (playlist_.toggleMuteAt(c.trackIndex, c.tick))
                rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::SlicePlaylistClip& c)
        {
            if (playlist_.sliceClipAt(c.trackIndex, c.sliceTick, bpm_, engine_.sampleRate()))
            {
                rebuildAndPushPlaylistPlan();
                if (!isPlaying_)
                {
                    AudioCommand ac;
                    ac.type = AudioCommandType::SetPlayheadTick;
                    ac.doubleValue = static_cast<double>(std::max<int64_t>(0, c.sliceTick));
                    ac.boolValue1 = false;
                    engine_.commandQueue().tryPush(ac);
                }
            }
        },
        [this](const cmd::ResizePlaylistClip& c)
        {
            if (playlistStretchMode_)
            {
                if (auto* clip = playlist_.findClipAt(c.trackIndex, c.tick);
                    clip != nullptr && clip->kind == PlaylistClipKind::Audio)
                {
                    if (PlaylistModel::stretchAudioClipToDuration(*clip, clip->durationTicks + c.deltaTicks, bpm_))
                    {
                        rebuildAndPushPlaylistPlan();
                        char buf[96];
                        std::snprintf(buf, sizeof(buf), "Trk %d Stretch: %.2fx (%s bars)%s",
                                      c.trackIndex + 1,
                                      clip->stretchRatio,
                                      formatBars(clip->durationTicks).c_str(),
                                      clip->originalBpm > 0.0 ? " [BPM-LOCK]" : "");
                        lastStatusMessage_ = buf;
                    }
                    return;
                }
            }
            if (playlist_.resizeClipAt(c.trackIndex, c.tick, c.deltaTicks))
            {
                rebuildAndPushPlaylistPlan();
                if (const auto* clip = playlist_.findClipAt(c.trackIndex, c.tick))
                {
                    lastStatusMessage_ = "Trk " + std::to_string(c.trackIndex + 1)
                        + " Clip Len: " + formatBars(clip->durationTicks) + " bars";
                }
            }
        },
        [this](const cmd::TogglePlaylistStretchMode&)
        {
            playlistStretchMode_ = !playlistStretchMode_;
            lastStatusMessage_ = playlistStretchMode_
                ? "Playlist Stretch Mode: ON (>/< and drag stretch Audio clips)"
                : "Playlist Stretch Mode: OFF (>/< and drag trim clips)";
        },
        [this](const cmd::StretchPlaylistClip& c)
        {
            auto* clip = playlist_.findClipAt(c.trackIndex, c.tick);
            if (clip == nullptr || clip->kind != PlaylistClipKind::Audio)
            {
                lastStatusMessage_ = "Place cursor on an Audio clip to stretch";
                return;
            }
            if (PlaylistModel::stretchAudioClipToDuration(*clip, clip->durationTicks + c.deltaTicks, bpm_))
            {
                rebuildAndPushPlaylistPlan();
                char buf[96];
                std::snprintf(buf, sizeof(buf), "Trk %d Stretch: %.2fx (%s bars)",
                              c.trackIndex + 1,
                              clip->stretchRatio,
                              formatBars(clip->durationTicks).c_str());
                lastStatusMessage_ = buf;
            }
        },
        [this](const cmd::FitAudioClipBars& c)
        {
            auto* clip = playlist_.findClipAt(focusedCursor_.playlistTrack, focusedCursor_.playlistTick);
            if (clip == nullptr || clip->kind != PlaylistClipKind::Audio)
            {
                lastError_ = "Place Playlist cursor on an Audio clip before :fit";
                lastStatusMessage_ = lastError_;
                return;
            }
            const int64_t targetTicks = std::max<int64_t>(
                240,
                static_cast<int64_t>(std::llround(c.targetBars * static_cast<double>(kTicksPerBar))));
            if (PlaylistModel::stretchAudioClipToDuration(*clip, targetTicks, bpm_))
            {
                rebuildAndPushPlaylistPlan();
                char buf[96];
                std::snprintf(buf, sizeof(buf), "Fit Audio clip to %s bars (%.2fx)",
                              formatBars(clip->durationTicks).c_str(),
                              clip->stretchRatio);
                lastStatusMessage_ = buf;
            }
        },
        [this](const cmd::ResizeOrStretchPlaylistClipById& c)
        {
            auto* clip = playlist_.findClipById(c.clipId);
            if (clip == nullptr)
                return;
            if (c.stretch && clip->kind == PlaylistClipKind::Audio)
            {
                if (PlaylistModel::stretchAudioClipToDuration(*clip, c.newDurationTicks, bpm_))
                {
                    rebuildAndPushPlaylistPlan();
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "Clip #%u Stretch: %.2fx (%s bars)",
                                  clip->id,
                                  clip->stretchRatio,
                                  formatBars(clip->durationTicks).c_str());
                    lastStatusMessage_ = buf;
                }
            }
            else
            {
                clip->durationTicks = std::max<int64_t>(kNoneSnapMicroStepTicks, c.newDurationTicks);
                clip->durationManuallyEdited = true;
                rebuildAndPushPlaylistPlan();
                lastStatusMessage_ = "Clip #" + std::to_string(clip->id)
                    + " Len: " + formatBars(clip->durationTicks) + " bars";
            }
        },
        [this](const cmd::DeletePlaylistRange& c)
        {
            if (playlist_.deleteRange(c.minTrack, c.maxTrack, c.minTick, c.maxTick) > 0)
                rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::PastePlaylistClips& c)
        {
            if (playlist_.paste(c.buffer, c.targetTrack, c.targetTick, c.repeatCount) > 0)
                rebuildAndPushPlaylistPlan();
        },
        [this](const cmd::AddMixerSend& c)
        {
            addMixerSend(c.fromNode, c.toNode, c.gainDb, c.tapPoint);
        },
        [this](const cmd::RemoveMixerSend& c)
        {
            removeMixerSend(c.fromNode, c.toNode);
        },
        [this](const cmd::ArmMixerInsert& c)
        {
            engine_.recorder().armInsert(c.insertNodeId);
            lastStatusMessage_ = (c.insertNodeId > 0)
                ? ("Armed INS " + std::to_string(c.insertNodeId) + " for recording")
                : "Disarmed recording";
        },
        [this](const cmd::ToggleRecording& c)
        {
            if (engine_.recorder().isRecording())
            {
                const auto rec = stopRecordingAndImportClip();
                lastStatusMessage_ = "Recorded " + std::to_string(rec.framesWritten) + " frames -> " + rec.path;
                Logger::instance().logInfo("recording",
                    "Stopped recording: frames=" + std::to_string(rec.framesWritten)
                    + " overruns=" + std::to_string(rec.overruns)
                    + " path=" + rec.path);
            }
            else
            {
                if (engine_.recorder().armedInsert() <= 0)
                {
                    lastError_ = "Arm a mixer insert first (:arm ins1 or right-click strip)";
                    lastStatusMessage_ = lastError_;
                    return;
                }

                std::string path = c.outputPath;
                if (path.empty())
                {
                    const std::filesystem::path recDir = pathsManager_.resolvedRecordingsDir(currentProjectPath_);
                    std::error_code ec;
                    std::filesystem::create_directories(recDir, ec);
                    const std::time_t now = std::time(nullptr);
                    std::tm tmBuf{};
                    localtime_r(&now, &tmBuf);
                    char stamp[64];
                    std::snprintf(stamp, sizeof(stamp), "take_%04d%02d%02d_%02d%02d%02d.wav",
                                  tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
                    path = (recDir / stamp).string();
                }

                if (startRecording(path, true))
                {
                    lastStatusMessage_ = "Recording -> " + path;
                    Logger::instance().logInfo("recording", "Started recording -> " + path);
                }
                else
                {
                    lastError_ = "Failed to start recording";
                    lastStatusMessage_ = lastError_;
                    Logger::instance().logError("recording", "Failed to start recording -> " + path);
                }
            }
        },
        [this](const cmd::ExportAudio& c)
        {
            if (c.forceDialog || c.outputPath.empty())
            {
                FileDialogRequest req;
                req.kind = FileDialogRequest::Kind::SaveExportWav;
                req.exportFormat = c.format;
                fileDialogRequest_ = req;
                lastStatusMessage_ = "Opening Export WAV dialog...";
                return;
            }
            std::string outPath = c.outputPath;
            if (!pathsManager_.exportDir().empty() && std::filesystem::path(outPath).parent_path().empty())
            {
                const std::filesystem::path expDir(pathsManager_.exportDir());
                std::error_code ec;
                std::filesystem::create_directories(expDir, ec);
                outPath = (expDir / outPath).string();
            }
            if (startExportAsync(outPath, c.format))
            {
                lastStatusMessage_ = "Exporting -> " + outPath;
                Logger::instance().logInfo("export", "Started async WAV export: path=" + outPath);
            }
            else
            {
                lastStatusMessage_ = lastError_.empty() ? "Export already in progress" : lastError_;
            }
        },
        [this](const cmd::SetSandboxMode& c)
        {
            sandboxManager_.setMode(c.mode);
            lastStatusMessage_ = std::string("Sandbox mode: ") + sandboxModeName(c.mode);
            Logger::instance().logInfo("plugin", lastStatusMessage_);
        },
        [this](const cmd::SetPluginEditorAttached& c)
        {
            switch (c.action)
            {
                case cmd::EditorAttachAction::Attach: pluginEditorAttached_ = true; break;
                case cmd::EditorAttachAction::Detach: pluginEditorAttached_ = false; break;
                case cmd::EditorAttachAction::Toggle: pluginEditorAttached_ = !pluginEditorAttached_; break;
            }
            lastError_.clear();
            lastStatusMessage_ = pluginEditorAttached_
                ? "Plugin editor mode: attached (overlay)"
                : "Plugin editor mode: detached";
            Logger::instance().logInfo("plugin", lastStatusMessage_);
            if (editorAttachedChangedCallback_)
                editorAttachedChangedCallback_(pluginEditorAttached_);
        },
        [this](const cmd::ReloadPlugin& c)
        {
            (void)reloadPlugin(c.target, c.slot, c.useFocusedTarget);
        },
        [this](const cmd::SetGridSnap& c)
        {
            const bool isPl = (c.targetPane == 2) || (c.targetPane == 0 && focusedPane_ == FocusedPane::Playlist);
            GridSnap& slotSnap = isPl ? playlistSnap_ : pianoRollSnap_;
            slotSnap = c.cycle ? nextGridSnap(slotSnap) : c.snap;
            lastStatusMessage_ = std::string(isPl ? "Playlist Snap: " : "Piano Roll Snap: ") + gridSnapLabel(slotSnap);
        },
        [this](const cmd::RenameChannel& c)
        {
            const int ch = c.useFocusedChannel ? focusedCursor_.channel : c.channel;
            if (ch < 0 || ch >= static_cast<int>(channels_.size()))
            {
                lastError_ = "Invalid channel index";
                lastStatusMessage_ = lastError_;
                return;
            }
            std::string trimmed = c.name;
            while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front())))
                trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.back())))
                trimmed.pop_back();
            if (trimmed.empty())
            {
                lastError_ = "Channel name must not be empty";
                lastStatusMessage_ = lastError_;
                return;
            }
            channels_[static_cast<std::size_t>(ch)].name = trimmed;
            lastStatusMessage_ = "Renamed Ch " + std::to_string(ch + 1) + ": " + trimmed;
        },
        [this](const cmd::ClearPianoRollChannel& c)
        {
            const int ch = c.useFocusedChannel ? focusedCursor_.channel : c.channel;
            if (ch < 0 || ch >= static_cast<int>(channels_.size()))
            {
                lastError_ = "Invalid channel index";
                lastStatusMessage_ = lastError_;
                return;
            }
            channels_[static_cast<std::size_t>(ch)].pianoRoll.clear();
            channels_[static_cast<std::size_t>(ch)].stepMask = 0ULL;
            rebuildAndPushNoteSchedule();
            const std::string label = formatTargetLabel(channels_, CommandTarget{TargetKind::Channel, ch});
            lastStatusMessage_ = label + " Piano Roll cleared";
            Logger::instance().logInfo("edit", "Cleared Piano Roll on " + label);
        },
        [this](const cmd::SetChannelPitch& c)
        {
            const int ch = c.useFocusedChannel ? focusedCursor_.channel : c.channel;
            if (ch < 0 || ch >= static_cast<int>(channels_.size()))
            {
                lastError_ = "Invalid channel index";
                lastStatusMessage_ = lastError_;
                return;
            }
            const int semis = std::clamp(c.semitones, -48, 48);
            channels_[static_cast<std::size_t>(ch)].pitchSemitones = semis;
            pushChannelParams(ch);
            lastStatusMessage_ = formatTargetLabel(channels_, CommandTarget{TargetKind::Channel, ch})
                + " Pitch: " + std::to_string(semis) + " st";
        },
        [this](const cmd::ResizePianoRollRange& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            const int affected = channels_[static_cast<std::size_t>(c.channel)].pianoRoll.resizeRange(
                c.minTick, c.maxTick, c.minMidiNote, c.maxMidiNote, c.deltaTicks, 1);
            if (affected > 0)
            {
                rebuildAndPushNoteSchedule();
                lastStatusMessage_ = "Resized " + std::to_string(affected) + " note(s) by "
                    + (c.deltaTicks >= 0 ? "+" : "") + std::to_string(c.deltaTicks) + "t";
            }
        },
        [this](const cmd::ResizePlaylistRange& c)
        {
            const int affected = playlist_.resizeRange(
                c.minTrack, c.maxTrack, c.minTick, c.maxTick, c.deltaTicks, 240);
            if (affected > 0)
            {
                rebuildAndPushPlaylistPlan();
                lastStatusMessage_ = "Resized " + std::to_string(affected) + " clip(s) by "
                    + (c.deltaTicks >= 0 ? "+" : "") + std::to_string(c.deltaTicks) + "t";
            }
        },
        [this](const cmd::ResizePane&)
        {
            // Layout resizing is applied by WorkspaceComponent::paneLayout_.
        },
        [this](const cmd::ToggleStepView&)
        {
            stepViewOverride_ = !stepViewOverride_;
            lastStatusMessage_ = stepViewOverride_
                ? "Channel Rack: Step Grid"
                : "Channel Rack: Auto Piano Roll Preview";
        },
        [this](const cmd::OpenChannelPianoRoll& c)
        {
            if (c.channel >= 0 && c.channel < static_cast<int>(channels_.size()))
            {
                focusedCursor_.channel = c.channel;
                AudioCommand ac;
                ac.type = AudioCommandType::SetArmedChannel;
                ac.channelIndex = c.channel;
                engine_.commandQueue().tryPush(ac);
            }
            pianoRollVisible_ = true;
            focusedPane_ = FocusedPane::PianoRoll;
        },
        [this](const cmd::OpenSamplePicker& c)
        {
            const int ch = c.useFocusedChannel ? focusedCursor_.channel : c.targetChannel;
            const int clamped = channels_.empty() ? 0 : std::clamp(ch, 0, static_cast<int>(channels_.size()) - 1);
            const bool forPlaylist = c.forPlaylist;
            const int plTrk = std::clamp(c.playlistTrack, 0, kMaxPlaylistTracks - 1);
            const int64_t plTick = std::max<int64_t>(0, c.playlistTick);
            if (c.openOsDialog)
                fileDialogRequest_ = FileDialogRequest{
                    FileDialogRequest::Kind::OpenAudio, clamped, false, forPlaylist, plTrk, plTick, ExportFormat::Wav32Float};
            else
                samplePickerRequest_ = SamplePickerRequest{clamped, false, forPlaylist, plTrk, plTick};
        },
        [this](const cmd::OpenFileDialog& c)
        {
            const int clamped = channels_.empty() ? 0 : std::clamp(c.targetChannel, 0, static_cast<int>(channels_.size()) - 1);
            fileDialogRequest_ = FileDialogRequest{
                c.pickDirectory ? FileDialogRequest::Kind::OpenDirectory : FileDialogRequest::Kind::OpenAudio,
                clamped,
                c.pickDirectory,
                c.forPlaylist,
                std::clamp(c.playlistTrack, 0, kMaxPlaylistTracks - 1),
                std::max<int64_t>(0, c.playlistTick),
                ExportFormat::Wav32Float};
        },
        [this](const cmd::AddLibraryRoot& c)
        {
            addLibraryRoot(c.directory);
        },
        [this](const cmd::RemoveLibraryRoot& c)
        {
            removeLibraryRoot(c.index);
        },
        [this](const cmd::ListLibraryRoots&)
        {
            if (libraryRoots_.empty())
            {
                lastStatusMessage_ = "No library roots configured (use :roots add <dir> or Ctrl-b)";
            }
            else
            {
                std::string msg = "Roots: ";
                for (std::size_t i = 0; i < libraryRoots_.size(); ++i)
                {
                    if (i > 0) msg += " | ";
                    msg += "[" + std::to_string(i + 1) + "] " + libraryRoots_[i];
                }
                lastStatusMessage_ = std::move(msg);
            }
        },
        [this](const cmd::OpenPathsManager& c)
        {
            pathsManagerRequest_ = PathsManagerRequest{c.initialTab};
        },
        [this](const cmd::OpenHelp& c)
        {
            helpRequest_ = HelpRequest{c.pageIndex};
        },
        [this](const cmd::OpenDirectoryPicker& c)
        {
            directoryPickerRequest_ = DirectoryPickerRequest{
                static_cast<DirectoryPickPurpose>(c.purpose), c.initialDir};
        },
        [this](const cmd::AddPluginPath& c)
        {
            const auto res = pathsManager_.addPluginPath(c.directory);
            lastStatusMessage_ = res.message;
            if (!res.ok) lastError_ = res.message;
        },
        [this](const cmd::RemovePluginPath& c)
        {
            const auto res = pathsManager_.removePluginPath(c.index);
            lastStatusMessage_ = res.message;
            if (!res.ok) lastError_ = res.message;
        },
        [this](const cmd::TogglePluginPath& c)
        {
            const auto res = pathsManager_.togglePluginPath(c.index);
            lastStatusMessage_ = res.message;
            if (!res.ok) lastError_ = res.message;
        },
        [this](const cmd::ListPluginPaths&)
        {
            const auto& paths = pathsManager_.pluginPaths();
            if (paths.empty())
            {
                lastStatusMessage_ = "No plugin search paths configured";
                return;
            }
            std::string msg = "Plugin paths: ";
            for (std::size_t i = 0; i < paths.size(); ++i)
            {
                if (i > 0) msg += " | ";
                msg += "[" + std::to_string(i + 1) + "] "
                    + (paths[i].enabled ? "[x] " : "[ ] ")
                    + paths[i].path
                    + (paths[i].isDefault ? " (DEF)" : "");
            }
            lastStatusMessage_ = std::move(msg);
        },
        [this](const cmd::ClearPluginBlacklist&)
        {
            if (clearBlacklistCallback_)
            {
                clearBlacklistCallback_();
                lastStatusMessage_ = "Cleared plugin blacklist";
            }
            else
            {
                lastStatusMessage_ = "No plugin catalog configured";
            }
        },
        [this](const cmd::TogglePlayQwerty&)
        {
            // Mode transition is handled by ModalInputRouter / WorkspaceComponent.
        },
        [this](const cmd::ConfigureQwertyPiano&)
        {
            // QWERTY piano settings are held by ModalInputRouter / WorkspaceComponent.
        },
        [this](const cmd::ToggleMidiRecording& c)
        {
            const bool next = c.setState.has_value() ? *c.setState : !midiRecording_;
            if (midiRecording_ && !next)
                finalizeAllRecordedNotes(currentPatternTickForRecording());
            midiRecording_ = next;
            lastStatusMessage_ = midiRecording_ ? "MIDI Record: ON" : "MIDI Record: OFF";
            Logger::instance().logInfo("midirec", lastStatusMessage_);
        },
        [this](const cmd::AuditionSample& c)
        {
            requestSamplePreview(c.path, true);
        },
        [this](const cmd::StopAudition&)
        {
            stopAudition();
        },
        [this](const cmd::LoadSampleNewChannel& c)
        {
            if (static_cast<int>(channels_.size()) >= kMaxChannels)
            {
                lastError_ = "Maximum channel count (32) reached";
                lastStatusMessage_ = lastError_;
                return;
            }
            std::string stem = std::filesystem::path(c.path).stem().string();
            if (stem.empty())
                stem = "Sample";

            ChannelModel m;
            m.name = std::move(stem);
            m.targetInsert = kMasterNodeId;
            const int newIdx = static_cast<int>(channels_.size());
            channels_.push_back(std::move(m));
            pushChannelParams(newIdx);
            pushChannelSteps(newIdx);
            syncActivePatternFromChannels();
            loader_.loadAsync(newIdx, c.path);
            lastStatusMessage_ = "Created Ch " + std::to_string(newIdx + 1) + " (" + channels_.back().name + ")";
        },
        [this](const cmd::SetPlayheadTick& c)
        {
            const int64_t targetTick = std::max<int64_t>(0, c.tick);
            AudioCommand ac;
            ac.type = AudioCommandType::SetPlayheadTick;
            ac.doubleValue = static_cast<double>(targetTick);
            ac.boolValue1 = c.startPlaying;
            engine_.commandQueue().tryPush(ac);
            if (c.startPlaying)
                isPlaying_ = true;
            const int bar = static_cast<int>(targetTick / kTicksPerBar) + 1;
            const int beat = static_cast<int>((targetTick % kTicksPerBar) / kPpqn) + 1;
            lastStatusMessage_ = (c.startPlaying ? "Play from " : "Seek ")
                + std::to_string(bar) + ":" + std::to_string(beat);
        },
        [this](const cmd::BeginUndoTransaction&)
        {
            beginUndoTransaction();
        },
        [this](const cmd::CommitUndoTransaction&)
        {
            commitUndoTransaction();
        },
        [this](const cmd::CancelUndoTransaction&)
        {
            cancelUndoTransaction();
        },
        [](const cmd::ViewportZoom&)
        {
            // Handled at UI/viewport layer; no project state mutation.
        },
        [this](const cmd::ReorderMixerFx& c)
        {
            const int nodeId = (c.target.kind == TargetKind::Master) ? kMasterNodeId : c.target.index;
            reorderMixerFxPlugin(nodeId, c.fromSlot, c.toSlot);
        },
        [this](const cmd::MovePianoRollNote& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            if (channels_[static_cast<std::size_t>(c.channel)].pianoRoll.moveNoteById(c.noteId, c.newStartTick, c.newMidiNote))
            {
                rebuildAndPushNoteSchedule();
                lastStatusMessage_ = "Moved note to " + formatMidiNoteName(c.newMidiNote);
            }
        },
        [this](const cmd::NudgePianoRollVelocityRange& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            const int affected = channels_[static_cast<std::size_t>(c.channel)].pianoRoll.nudgeVelocityRange(
                c.minTick, c.maxTick, c.minMidiNote, c.maxMidiNote, c.delta);
            if (affected > 0)
            {
                rebuildAndPushNoteSchedule();
                lastStatusMessage_ = "Velocity nudged on " + std::to_string(affected) + " note(s)";
            }
        },
        [this](const cmd::DeleteNoteAtCursor& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            auto& ch = channels_[static_cast<std::size_t>(c.channel)];
            if (auto* note = ch.pianoRoll.findNoteAt(c.tick, c.midiNote))
            {
                ch.pianoRoll.removeNoteById(note->id);
                rebuildAndPushNoteSchedule();
            }
        },
        [this](const cmd::DeleteClipAtCursor& c)
        {
            if (auto* clip = playlist_.findClipAt(c.trackIndex, c.tick))
            {
                playlist_.removeClipById(clip->id);
                rebuildAndPushPlaylistPlan();
            }
        },
        [this](const cmd::SetGhostNotes& c)
        {
            if (c.action == CutSelfAction::On)
                ghostNotesEnabled_ = true;
            else if (c.action == CutSelfAction::Off)
                ghostNotesEnabled_ = false;
            else
                ghostNotesEnabled_ = !ghostNotesEnabled_;
            lastStatusMessage_ = ghostNotesEnabled_ ? "Ghost notes: ON" : "Ghost notes: OFF";
        },
        [this](const cmd::ToggleMetronome&)
        {
            metronomeEnabled_ = !metronomeEnabled_;
            AudioCommand ac;
            ac.type = AudioCommandType::SetMetronomeEnabled;
            ac.boolValue1 = metronomeEnabled_;
            engine_.commandQueue().tryPush(ac);
            {
                AudioCommand ci;
                ci.type = AudioCommandType::SetCountInBars;
                ci.intValue = metronomeEnabled_ ? metronomeCountInBars_ : 0;
                engine_.commandQueue().tryPush(ci);
            }
            lastStatusMessage_ = metronomeEnabled_ ? "Metronome: ON" : "Metronome: OFF";
        },
        [this](const cmd::SetMetronomeEnabled& c)
        {
            metronomeEnabled_ = c.enabled;
            AudioCommand ac;
            ac.type = AudioCommandType::SetMetronomeEnabled;
            ac.boolValue1 = metronomeEnabled_;
            engine_.commandQueue().tryPush(ac);
            {
                AudioCommand ci;
                ci.type = AudioCommandType::SetCountInBars;
                ci.intValue = metronomeEnabled_ ? metronomeCountInBars_ : 0;
                engine_.commandQueue().tryPush(ci);
            }
            lastStatusMessage_ = metronomeEnabled_ ? "Metronome: ON" : "Metronome: OFF";
        },
        [this](const cmd::SetMetronomeCountIn& c)
        {
            metronomeCountInBars_ = std::clamp(c.bars, 0, 8);
            {
                AudioCommand ci;
                ci.type = AudioCommandType::SetCountInBars;
                ci.intValue = metronomeEnabled_ ? metronomeCountInBars_ : 0;
                engine_.commandQueue().tryPush(ci);
            }
            lastStatusMessage_ = "Metronome count-in: " + std::to_string(metronomeCountInBars_) + " bars";
        },
        [this](const cmd::SetAutoSaveEnabled& c)
        {
            const bool persisted = autoSave_.setEnabled(c.enabled, true);
            lastStatusMessage_ = c.enabled
                ? ("Auto-save: ON (" + std::to_string(autoSave_.config().intervalSeconds) + "s)")
                : "Auto-save: OFF";
            if (!persisted && !autoSave_.configJsonPath().empty())
            {
                lastError_ = "Failed to persist autosave config";
                lastStatusMessage_ = lastError_;
            }
        },
        [this](const cmd::SetAutoSaveInterval& c)
        {
            const bool persisted = autoSave_.setIntervalSeconds(c.seconds, true);
            lastStatusMessage_ = "Auto-save interval: " + std::to_string(autoSave_.config().intervalSeconds) + "s";
            if (!persisted && !autoSave_.configJsonPath().empty())
            {
                lastError_ = "Failed to persist autosave config";
                lastStatusMessage_ = lastError_;
            }
        },
        [this](const cmd::ShowAutoSaveStatus&)
        {
            const auto& cfg = autoSave_.config();
            const auto snaps = autoSave_.listSnapshots();
            lastStatusMessage_ = std::string("Auto-save: ") + (cfg.enabled ? "ON" : "OFF")
                + " | interval=" + std::to_string(cfg.intervalSeconds) + "s"
                + " | cap=" + std::to_string(cfg.maxSnapshots)
                + " | snapshots=" + std::to_string(snaps.size());
        },
        [this](const cmd::ListAutoSaves&)
        {
            const auto snaps = autoSave_.listSnapshots();
            if (snaps.empty())
            {
                lastStatusMessage_ = "No autosave snapshots found";
                return;
            }
            std::string summary = "Autosaves (" + std::to_string(snaps.size()) + "): ";
            const size_t limit = std::min<size_t>(snaps.size(), 5);
            for (size_t i = 0; i < limit; ++i)
            {
                if (i > 0)
                    summary += ", ";
                summary += std::to_string(i + 1) + ":" + snaps[i].filename;
            }
            lastStatusMessage_ = summary;
        },
        [this](const cmd::RecoverAutoSave& c)
        {
            const auto snaps = autoSave_.listSnapshots();
            if (snaps.empty())
            {
                lastError_ = "No autosave snapshots available";
                lastStatusMessage_ = lastError_;
                return;
            }
            if (c.index < 1 || static_cast<size_t>(c.index) > snaps.size())
            {
                lastError_ = "Autosave index out of range (1.." + std::to_string(snaps.size()) + ")";
                lastStatusMessage_ = lastError_;
                return;
            }
            const auto& entry = snaps[static_cast<size_t>(c.index - 1)];
            const auto res = loadFromFile(entry.path.string());
            if (!res.ok())
            {
                lastError_ = res.error;
                lastStatusMessage_ = res.error;
                return;
            }
            // Clear currentProjectPath_ so a subsequent :w prompts Save As
            // instead of overwriting the rolling snapshot in autosaves/.
            currentProjectPath_.clear();
            lastStatusMessage_ = "Recovered autosave: " + entry.filename + " (use :w <path> to save)";
            Logger::instance().logInfo("project", "Recovered autosave: " + entry.path.string());
        },
        [this](const cmd::SetNoteVelocity& c)
        {
            if (c.channel < 0 || c.channel >= static_cast<int>(channels_.size()))
                return;
            auto& pr = channels_[static_cast<std::size_t>(c.channel)].pianoRoll;
            if (pr.setNoteVelocityById(c.noteId, c.velocity))
            {
                rebuildAndPushNoteSchedule();
                pushChannelSteps(c.channel);
            }
        }
    }, cmd);
}

HealthPollSummary ProjectState::pollPluginHealth()
{
    auto summary = sandboxManager_.pollHealth();
    for (OutOfProcessPluginNode* crashed : summary.crashedNodes)
    {
        if (closeEditorCallback_)
            closeEditorCallback_(crashed);
        const std::string alert = "Plugin '" + crashed->descriptor().name +
                                  "' CRASHED — press gr or :reload";
        lastError_ = alert;
        lastStatusMessage_ = alert;
    }
    for (OutOfProcessPluginNode* closed : summary.editorClosedNodes)
    {
        if (externalEditorClosedCallback_)
            externalEditorClosedCallback_(closed);
    }
    return summary;
}

bool ProjectState::reloadPlugin(const CommandTarget& target, int slot, bool useFocusedTarget)
{
    CommandTarget resolvedTarget = target;
    int resolvedSlot = slot;
    if (useFocusedTarget)
    {
        if (focusedPane_ == FocusedPane::Mixer)
        {
            resolvedTarget = (focusedCursor_.mixerStrip == 0)
                ? CommandTarget{TargetKind::Master, 0}
                : CommandTarget{TargetKind::MixerInsert, std::clamp(focusedCursor_.mixerStrip, 1, kNumMixerInserts)};
            resolvedSlot = std::clamp(focusedCursor_.fxSlot, 0, kMaxFxSlotsPerInsert - 1);
            if (resolvePlugin(resolvedTarget, resolvedSlot) == nullptr)
            {
                // Default to first crashed slot (or slot 0) on focused mixer strip.
                const int nodeId = (resolvedTarget.kind == TargetKind::Master)
                    ? kMasterNodeId
                    : resolvedTarget.index;
                const auto& slots = mixerFxSlots_[static_cast<std::size_t>(nodeId)];
                for (size_t i = 0; i < slots.size(); ++i)
                {
                    if (slots[i].plugin != nullptr &&
                        slots[i].plugin->healthState() == PluginHealthState::Crashed)
                    {
                        resolvedSlot = static_cast<int>(i);
                        break;
                    }
                }
            }
        }
        else
        {
            resolvedTarget = CommandTarget{TargetKind::Channel, std::clamp(focusedCursor_.channel, 0, std::max(0, channelCount() - 1))};
            resolvedSlot = 0;
        }
    }

    IPluginNode* raw = resolvePlugin(resolvedTarget, resolvedSlot);
    if (raw == nullptr)
    {
        lastError_ = "No plugin loaded on target";
        lastStatusMessage_ = lastError_;
        return false;
    }

    auto* oop = dynamic_cast<OutOfProcessPluginNode*>(raw);
    if (oop == nullptr)
    {
        lastStatusMessage_ = "Plugin is running in-process (no sandbox worker to reload)";
        return false;
    }

    std::string err;
    if (!sandboxManager_.reloadNode(oop, engine_.sampleRate(), engine_.maxBlockSize(), err))
    {
        lastError_ = err.empty() ? ("Failed to reload " + oop->descriptor().name) : err;
        lastStatusMessage_ = lastError_;
        return false;
    }

    lastError_.clear();
    lastStatusMessage_ = "Reloaded plugin: " + oop->descriptor().name;
    return rebuildAndPushPlan();
}

void ProjectState::refreshPluginStateCaches()
{
    for (const auto& p : livePlugins_)
    {
        if (auto* oop = dynamic_cast<OutOfProcessPluginNode*>(p.get()))
            oop->refreshStateCache();
    }
}

bool ProjectState::setChannelInstrumentPlugin(int ch, std::shared_ptr<IPluginNode> plugin)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return false;

    auto& model = channels_[static_cast<std::size_t>(ch)];
    if (model.instrumentPlugin != nullptr && model.instrumentPlugin != plugin.get() && closeEditorCallback_)
        closeEditorCallback_(model.instrumentPlugin);

    IPluginNode* rawPtr = nullptr;

    if (plugin)
    {
        plugin->prepare(engine_.sampleRate(), engine_.maxBlockSize());
        rawPtr = plugin.get();
        model.instrumentPlugin = rawPtr;
        model.instrumentPluginId = plugin->descriptor().id;
        model.instrumentPluginName = plugin->descriptor().name;
        model.instrumentPluginPath = plugin->descriptor().path;
        model.instrumentPluginFormat = pluginFormatToString(plugin->descriptor().format);
        livePlugins_.push_back(std::move(plugin));
        lastStatusMessage_ = "Loaded instrument: " + model.instrumentPluginName;
        Logger::instance().logInfo("plugin",
            "Loaded instrument ch=" + std::to_string(ch)
            + " name='" + model.instrumentPluginName
            + "' format=" + model.instrumentPluginFormat);
    }
    else
    {
        Logger::instance().logInfo("plugin", "Unloaded instrument ch=" + std::to_string(ch));
        model.instrumentPlugin = nullptr;
        model.instrumentPluginId.clear();
        model.instrumentPluginName.clear();
        model.instrumentPluginPath.clear();
        model.instrumentPluginFormat.clear();
    }

    AudioCommand ac;
    ac.type = AudioCommandType::SetChannelInstrumentPlugin;
    ac.channelIndex = ch;
    ac.ptrValue = rawPtr;
    engine_.commandQueue().tryPush(ac);
    markDirty();
    return true;
}

bool ProjectState::appendMixerFxPlugin(int nodeId, std::shared_ptr<IPluginNode> plugin)
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes || !plugin)
        return false;

    auto& slots = mixerFxSlots_[static_cast<std::size_t>(nodeId)];
    if (static_cast<int>(slots.size()) >= kMaxFxSlotsPerInsert)
    {
        lastError_ = "Maximum FX slots (8) reached on mixer node";
        lastStatusMessage_ = lastError_;
        return false;
    }

    plugin->prepare(engine_.sampleRate(), engine_.maxBlockSize());
    FxSlotModel slot;
    slot.plugin = plugin.get();
    slot.pluginId = plugin->descriptor().id;
    slot.pluginName = plugin->descriptor().name;
    slot.pluginPath = plugin->descriptor().path;
    slot.format = pluginFormatToString(plugin->descriptor().format);
    slot.bypassed = plugin->isBypassed();

    livePlugins_.push_back(std::move(plugin));
    slots.push_back(std::move(slot));
    syncMixerNodeFxSpecs(nodeId);
    lastStatusMessage_ = "Added FX: " + slots.back().pluginName;
    Logger::instance().logInfo("plugin",
        "Added FX node=" + std::to_string(nodeId)
        + " slot=" + std::to_string(slots.size() - 1)
        + " name='" + slots.back().pluginName + "'");
    const bool ok = rebuildAndPushPlan();
    if (ok)
        markDirty();
    return ok;
}

bool ProjectState::toggleMixerFxBypass(int nodeId, int slot)
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return false;
    auto& slots = mixerFxSlots_[static_cast<std::size_t>(nodeId)];
    if (slot < 0 || slot >= static_cast<int>(slots.size()))
    {
        lastError_ = "Invalid FX slot index";
        lastStatusMessage_ = lastError_;
        return false;
    }

    auto& fx = slots[static_cast<std::size_t>(slot)];
    fx.bypassed = !fx.bypassed;
    if (fx.plugin != nullptr)
        fx.plugin->setBypassed(fx.bypassed);

    lastStatusMessage_ = fx.pluginName + (fx.bypassed ? " bypassed" : " active");
    Logger::instance().logInfo("plugin",
        "Toggled FX bypass node=" + std::to_string(nodeId)
        + " slot=" + std::to_string(slot)
        + " name='" + fx.pluginName
        + "' bypassed=" + (fx.bypassed ? "true" : "false"));
    const bool ok = rebuildAndPushPlan();
    if (ok)
        markDirty();
    return ok;
}

bool ProjectState::removeMixerFxPlugin(int nodeId, int slot)
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return false;
    auto& slots = mixerFxSlots_[static_cast<std::size_t>(nodeId)];
    if (slot < 0 || slot >= static_cast<int>(slots.size()))
    {
        lastError_ = "Invalid FX slot index";
        lastStatusMessage_ = lastError_;
        return false;
    }

    if (slots[static_cast<std::size_t>(slot)].plugin != nullptr && closeEditorCallback_)
        closeEditorCallback_(slots[static_cast<std::size_t>(slot)].plugin);

    const std::string removedName = slots[static_cast<std::size_t>(slot)].pluginName;
    slots.erase(slots.begin() + slot);
    syncMixerNodeFxSpecs(nodeId);
    lastStatusMessage_ = "Removed FX: " + removedName;
    Logger::instance().logInfo("plugin",
        "Removed FX node=" + std::to_string(nodeId)
        + " slot=" + std::to_string(slot)
        + " name='" + removedName + "'");
    const bool ok = rebuildAndPushPlan();
    if (ok)
        markDirty();
    return ok;
}

bool ProjectState::reorderMixerFxPlugin(int nodeId, int fromSlot, int toSlot)
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return false;
    auto& slots = mixerFxSlots_[static_cast<std::size_t>(nodeId)];
    const int n = static_cast<int>(slots.size());
    if (fromSlot < 0 || fromSlot >= n || toSlot < 0 || toSlot >= n || fromSlot == toSlot)
        return false;

    std::swap(slots[static_cast<std::size_t>(fromSlot)], slots[static_cast<std::size_t>(toSlot)]);
    syncMixerNodeFxSpecs(nodeId);
    lastStatusMessage_ = "Moved FX slot " + std::to_string(fromSlot + 1)
        + " -> " + std::to_string(toSlot + 1);
    Logger::instance().logInfo("plugin",
        "Reordered FX node=" + std::to_string(nodeId)
        + " from=" + std::to_string(fromSlot)
        + " to=" + std::to_string(toSlot));
    const bool ok = rebuildAndPushPlan();
    if (ok)
        markDirty();
    return ok;
}

IPluginNode* ProjectState::resolvePlugin(const CommandTarget& target, int slot) const noexcept
{
    if (target.kind == TargetKind::Channel)
    {
        if (target.index >= 0 && target.index < static_cast<int>(channels_.size()))
            return channels_[static_cast<std::size_t>(target.index)].instrumentPlugin;
        return nullptr;
    }

    const int nodeId = (target.kind == TargetKind::Master)
        ? kMasterNodeId
        : std::clamp(target.index, 1, kNumMixerInserts);
    const auto& slots = mixerFxSlots_[static_cast<std::size_t>(nodeId)];
    if (slot >= 0 && slot < static_cast<int>(slots.size()))
        return slots[static_cast<std::size_t>(slot)].plugin;
    return nullptr;
}

bool ProjectState::setPluginParamNormalized(const CommandTarget& target,
                                            int slot,
                                            const std::string& paramQuery,
                                            float value)
{
    IPluginNode* plugin = resolvePlugin(target, slot);
    if (plugin == nullptr)
    {
        lastError_ = "No plugin loaded on target";
        lastStatusMessage_ = lastError_;
        return false;
    }

    const int count = plugin->paramCount();
    int matchedIdx = -1;

    int parsedIdx = -1;
    const auto [ptr, ec] = std::from_chars(paramQuery.data(), paramQuery.data() + paramQuery.size(), parsedIdx);
    if (ec == std::errc{} && ptr == paramQuery.data() + paramQuery.size())
    {
        if (parsedIdx >= 0 && parsedIdx < count)
            matchedIdx = parsedIdx;
    }
    else
    {
        const std::string qLower = toLowerCopy(paramQuery);
        for (int i = 0; i < count; ++i)
        {
            const std::string pName = toLowerCopy(plugin->paramInfo(i).name);
            if (pName == qLower || pName.find(qLower) != std::string::npos)
            {
                matchedIdx = i;
                break;
            }
        }
    }

    if (matchedIdx < 0)
    {
        lastError_ = "Parameter not found: " + paramQuery;
        lastStatusMessage_ = lastError_;
        return false;
    }

    const auto info = plugin->paramInfo(matchedIdx);
    const float clamped = std::clamp(value, 0.0f, 1.0f);

    AudioCommand ac;
    ac.type = AudioCommandType::SetPluginParam;
    ac.ptrValue = plugin;
    ac.intValue = static_cast<int>(info.id);
    ac.floatValue1 = clamped;
    engine_.commandQueue().tryPush(ac);

    // Also update plugin's atomic directly so UI reads immediately match
    plugin->setParamNormalized(info.id, clamped);
    const int pct = static_cast<int>(std::lround(clamped * 100.0f));
    const std::string pctStr = std::to_string(pct) + "%";
    const auto updatedInfo = plugin->paramInfo(matchedIdx);
    lastStatusMessage_ = info.name + ": "
        + (updatedInfo.formattedValue.empty() ? pctStr : updatedInfo.formattedValue)
        + " (" + pctStr + ")";
    markDirty();
    return true;
}

void ProjectState::pollSampleLoader()
{
    bool audioClipRowUpdated = false;
    auto results = loader_.drainCompleted();
    for (auto& res : results)
    {
        if (res.ok())
        {
            if (res.channelIndex >= 0 && res.channelIndex < static_cast<int>(channels_.size()))
            {
                const SampleData* rawPtr = res.data.get();
                sampleCacheByPath_[res.path] = res.data;
                liveSamples_.push_back(std::move(res.data));
                auto& ch = channels_[static_cast<std::size_t>(res.channelIndex)];
                ch.samplePath = res.path;
                ch.activeSample = rawPtr;

                AudioCommand ac;
                ac.type = AudioCommandType::SetChannelSample;
                ac.channelIndex = res.channelIndex;
                ac.ptrValue = rawPtr;
                engine_.commandQueue().tryPush(ac);

                if (ch.kind == ChannelKind::AudioClip && rawPtr != nullptr)
                {
                    const std::string oldPath = ch.linkedAudioSamplePath;
                    ch.linkedAudioSamplePath = res.path;
                    std::string stem = std::filesystem::path(res.path).stem().string();
                    if (stem.empty())
                        stem = "Audio";
                    ch.name = stem;

                    const auto newPeaks = computeWindowedWaveformPeaks(*rawPtr, 0, rawPtr->numFrames);
                    const double durationSeconds = (rawPtr->sampleRate > 0.0)
                        ? static_cast<double>(rawPtr->numFrames) / rawPtr->sampleRate
                        : 0.0;
                    const int64_t newDurationTicks = std::max<int64_t>(
                        240,
                        static_cast<int64_t>(std::round(durationSeconds * (bpm_ / 60.0) * kPpqn)));

                    for (const auto& c : playlist_.clips())
                    {
                        const bool matchesOldPath = !oldPath.empty() && c.samplePath == oldPath;
                        const bool matchesClipId = ch.linkedAudioClipId > 0 && c.id == ch.linkedAudioClipId;
                        if (c.kind == PlaylistClipKind::Audio && (matchesOldPath || matchesClipId))
                        {
                            if (PlaylistClip* clip = playlist_.findClipById(c.id); clip != nullptr)
                            {
                                clip->samplePath = res.path;
                                clip->sample = rawPtr;
                                clip->label = ch.name;
                                clip->sourceOffsetSamples = 0;
                                clip->waveformPeaks = newPeaks;
                                clip->hasWaveformPeaks = true;
                                clip->pendingDecode = false;
                                if (!clip->durationManuallyEdited && !clip->stretchEnabled)
                                    clip->durationTicks = newDurationTicks;
                                audioClipRowUpdated = true;
                            }
                        }
                    }
                }
            }
        }
        else
        {
            lastError_ = res.error;
            lastStatusMessage_ = res.error;
            Logger::instance().logError("sample", "Failed to load sample '" + res.path + "': " + res.error);
        }
    }
    if (audioClipRowUpdated)
        rebuildAndPushPlaylistPlan();

    auto previews = loader_.drainCompletedPreviews();
    for (auto& p : previews)
    {
        if (p.requestId != latestPreviewRequestId_)
            continue;
        if (!p.ok())
        {
            latestPreviewInfo_.reset();
            latestPreviewSample_.reset();
            autoAuditionPending_ = false;
            lastError_ = p.error;
            continue;
        }
        latestPreviewInfo_ = std::move(p.info);
        latestPreviewSample_ = std::move(p.data);
        if (autoAuditionPending_)
        {
            autoAuditionPending_ = false;
            auditionSampleData(latestPreviewSample_);
        }
    }

    auto audioClips = loader_.drainCompletedAudioClips();
    bool playlistDirty = false;
    for (auto& res : audioClips)
    {
        PlaylistClip* clip = playlist_.findClipById(res.clipId);
        if (clip == nullptr)
            continue;

        if (res.ok())
        {
            const SampleData* rawPtr = res.data.get();
            sampleCacheByPath_[res.path] = res.data;
            liveSamples_.push_back(std::move(res.data));
            clip->sample = rawPtr;
            clip->waveformPeaks = res.waveformPeaks;
            clip->hasWaveformPeaks = true;
            clip->pendingDecode = false;
            if (!clip->durationManuallyEdited)
            {
                clip->durationTicks = std::max<int64_t>(
                    240,
                    static_cast<int64_t>(std::round(res.durationSeconds * (bpm_ / 60.0) * kPpqn)));
            }
            playlistDirty = true;
        }
        else
        {
            playlist_.removeClipById(res.clipId);
            lastError_ = res.error;
            lastStatusMessage_ = res.error;
            Logger::instance().logError("sample", "Failed to load audio clip '" + res.path + "': " + res.error);
            playlistDirty = true;
        }
    }
    if (playlistDirty)
        rebuildAndPushPlaylistPlan();
}

void ProjectState::setLibraryRootsFilePath(const std::filesystem::path& path)
{
    rootsFilePath_ = path;
    loadLibraryRootsFromDisk();
    sampleLibraryIndex_->rebuildAsync(libraryRoots_);
}

void ProjectState::setPathsFilePath(const std::filesystem::path& pathsJsonPath,
                                    const std::filesystem::path& legacyBrowserRootsPath,
                                    const std::vector<std::string>& defaultPluginPaths)
{
    pathsManager_.configure(pathsJsonPath, legacyBrowserRootsPath, defaultPluginPaths);
    if (!pathsManager_.sampleRoots().empty())
    {
        libraryRoots_ = pathsManager_.sampleRoots();
        sampleLibraryIndex_->rebuildAsync(libraryRoots_);
    }
}

void ProjectState::replaceSampleIndexExecutor(std::unique_ptr<ISampleIndexExecutor> executor)
{
    sampleLibraryIndex_ = std::make_unique<SampleLibraryIndex>(std::move(executor));
}

bool ProjectState::loadLibraryRootsFromDisk()
{
    if (rootsFilePath_.empty())
        return false;

    const juce::File file(rootsFilePath_.string());
    if (!file.existsAsFile())
        return false;

    const juce::var parsed = juce::JSON::parse(file.loadFileAsString());
    auto* arr = parsed.getArray();
    if (arr == nullptr)
        return false;

    libraryRoots_.clear();
    for (const auto& item : *arr)
    {
        const std::string dir = item.toString().toStdString();
        if (!dir.empty() && std::filesystem::is_directory(dir) && libraryRoots_.size() < 9)
            libraryRoots_.push_back(dir);
    }
    return true;
}

bool ProjectState::saveLibraryRootsToDisk() const
{
    if (rootsFilePath_.empty())
        return false;

    std::error_code ec;
    const auto parent = rootsFilePath_.parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, ec);

    juce::Array<juce::var> arr;
    for (const auto& r : libraryRoots_)
        arr.add(juce::String(r));

    const juce::File file(rootsFilePath_.string());
    return file.replaceWithText(juce::JSON::toString(juce::var(arr), true));
}

bool ProjectState::addLibraryRoot(const std::string& dir)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(fs::path(dir), ec))
    {
        lastError_ = "Not a directory: " + dir;
        lastStatusMessage_ = lastError_;
        return false;
    }

    const fs::path canon = fs::canonical(fs::path(dir), ec);
    const std::string normalized = ec ? dir : canon.string();

    for (const auto& existing : libraryRoots_)
    {
        std::error_code rec;
        const fs::path existingCanon = fs::canonical(fs::path(existing), rec);
        if ((rec ? existing : existingCanon.string()) == normalized)
        {
            lastStatusMessage_ = "Root already added: " + normalized;
            return true;
        }
    }

    if (libraryRoots_.size() >= 9)
    {
        lastError_ = "Maximum library roots (9) reached";
        lastStatusMessage_ = lastError_;
        return false;
    }

    libraryRoots_.push_back(normalized);
    saveLibraryRootsToDisk();
    sampleLibraryIndex_->rebuildAsync(libraryRoots_);
    lastStatusMessage_ = "Added root [" + std::to_string(libraryRoots_.size()) + "]: " + normalized;
    return true;
}

bool ProjectState::removeLibraryRoot(int index)
{
    if (index < 0 || index >= static_cast<int>(libraryRoots_.size()))
    {
        lastError_ = "Invalid root index";
        lastStatusMessage_ = lastError_;
        return false;
    }

    const std::string removed = libraryRoots_[static_cast<std::size_t>(index)];
    libraryRoots_.erase(libraryRoots_.begin() + index);
    saveLibraryRootsToDisk();
    sampleLibraryIndex_->rebuildAsync(libraryRoots_);
    lastStatusMessage_ = "Removed root: " + removed;
    return true;
}

bool ProjectState::pollLibraryIndex()
{
    return sampleLibraryIndex_->pollCompleted();
}

uint64_t ProjectState::requestSamplePreview(const std::string& path, bool auditionWhenReady)
{
    ++latestPreviewRequestId_;
    if (path.empty())
    {
        latestPreviewInfo_.reset();
        latestPreviewSample_.reset();
        autoAuditionPending_ = false;
        return latestPreviewRequestId_;
    }
    autoAuditionPending_ = auditionWhenReady;
    loader_.loadPreviewAsync(latestPreviewRequestId_, path);
    return latestPreviewRequestId_;
}

void ProjectState::auditionCurrentPreview()
{
    if (latestPreviewSample_ != nullptr)
        auditionSampleData(latestPreviewSample_);
}

void ProjectState::auditionSampleData(std::shared_ptr<const SampleData> data)
{
    if (!data || data->numFrames <= 0)
        return;

    const SampleData* rawPtr = data.get();
    liveAuditionSamples_.push_back(std::move(data));

    AudioCommand ac;
    ac.type = AudioCommandType::AuditionSample;
    ac.floatValue1 = 1.0f;
    ac.ptrValue = rawPtr;
    if (!engine_.commandQueue().tryPush(ac))
        liveAuditionSamples_.pop_back();
}

void ProjectState::stopAudition()
{
    autoAuditionPending_ = false;
    AudioCommand ac;
    ac.type = AudioCommandType::StopAudition;
    engine_.commandQueue().tryPush(ac);
}

void ProjectState::clearLatestPreview() noexcept
{
    ++latestPreviewRequestId_;
    autoAuditionPending_ = false;
    latestPreviewInfo_.reset();
    latestPreviewSample_.reset();
}

bool ProjectState::isSampleReferenced(const SampleData* ptr) const noexcept
{
    if (ptr == nullptr)
        return false;
    for (const auto& ch : channels_)
    {
        if (ch.activeSample == ptr)
            return true;
    }
    for (const auto& clip : playlist_.clips())
    {
        if (clip.kind == PlaylistClipKind::Audio && clip.sample == ptr)
            return true;
    }
    return false;
}

void ProjectState::pruneUnusedRetiredSamples()
{
    std::erase_if(liveSamples_, [&](const std::shared_ptr<const SampleData>& s) {
        return !s || !isSampleReferenced(s.get());
    });
}

void ProjectState::pruneUnusedRetiredPlugins()
{
    auto isReferenced = [this](const IPluginNode* ptr) -> bool {
        for (const auto& ch : channels_)
        {
            if (ch.instrumentPlugin == ptr)
                return true;
        }
        for (const auto& slots : mixerFxSlots_)
        {
            for (const auto& fx : slots)
            {
                if (fx.plugin == ptr)
                    return true;
            }
        }
        for (const auto& plan : livePlans_)
        {
            if (!plan)
                continue;
            for (int n = 0; n < kNumMixerNodes; ++n)
            {
                const int cnt = plan->nodeFxCounts[static_cast<std::size_t>(n)];
                for (int s = 0; s < cnt; ++s)
                {
                    if (plan->nodeFxSlots[static_cast<std::size_t>(n)][static_cast<std::size_t>(s)] == ptr)
                        return true;
                }
            }
        }
        return false;
    };

    std::erase_if(livePlugins_, [&](const std::shared_ptr<IPluginNode>& p) {
        return !p || !isReferenced(p.get());
    });
}

size_t ProjectState::reapTrashQueue()
{
    size_t reaped = 0;
    bool planOrPluginRetired = false;
    bool sampleRetired = false;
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
                planOrPluginRetired = true;
            }
        }
        else if (retired.kind == RetiredKind::SampleDataPtr)
        {
            const auto* sPtr = static_cast<const SampleData*>(retired.ptr);
            if (!isSampleReferenced(sPtr))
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
            sampleRetired = true;
        }
        else if (retired.kind == RetiredKind::AuditionSamplePtr)
        {
            const auto it = std::find_if(liveAuditionSamples_.begin(), liveAuditionSamples_.end(), [&](const auto& s) {
                return s.get() == retired.ptr;
            });
            if (it != liveAuditionSamples_.end())
            {
                liveAuditionSamples_.erase(it);
                ++reaped;
            }
        }
        else if (retired.kind == RetiredKind::NoteSchedule)
        {
            const auto it = std::find_if(liveSchedules_.begin(), liveSchedules_.end(), [&](const auto& s) {
                return s.get() == retired.ptr;
            });
            if (it != liveSchedules_.end())
            {
                liveSchedules_.erase(it);
                ++reaped;
            }
        }
        else if (retired.kind == RetiredKind::PlaylistPlan)
        {
            const auto it = std::find_if(livePlaylistPlans_.begin(), livePlaylistPlans_.end(), [&](const auto& p) {
                return p.get() == retired.ptr;
            });
            if (it != livePlaylistPlans_.end())
            {
                livePlaylistPlans_.erase(it);
                ++reaped;
            }
        }
        else if (retired.kind == RetiredKind::PluginNodePtr)
        {
            // Defer deletion to pruneUnusedRetiredPlugins() so plugins moved to another
            // channel/FX slot (e.g. via MoveChannel/DeleteChannel) are never freed while still referenced.
            planOrPluginRetired = true;
        }
    }

    if (planOrPluginRetired)
    {
        const size_t before = livePlugins_.size();
        pruneUnusedRetiredPlugins();
        reaped += (before > livePlugins_.size()) ? (before - livePlugins_.size()) : 0;
    }

    if (sampleRetired)
    {
        const size_t before = liveSamples_.size();
        pruneUnusedRetiredSamples();
        reaped += (before > liveSamples_.size()) ? (before - liveSamples_.size()) : 0;
    }

    return reaped;
}

bool ProjectState::rebuildAndPushPlan()
{
    for (int i = 0; i < kNumMixerNodes; ++i)
        syncMixerNodeFxSpecs(i);

    auto result = MixerDag::compile(mixerNodes_, mixerEdges_, engine_.maxBlockSize(), engine_.sampleRate());
    if (!result.ok())
    {
        lastError_ = result.error.empty() ? "DAG compilation failed" : result.error;
        lastStatusMessage_ = lastError_;
        Logger::instance().logWarn("mixer", "DAG compilation rejected: " + lastError_);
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

void ProjectState::rebuildAndPushNoteSchedule()
{
    syncActivePatternFromChannels();

    std::vector<PianoRollClip> clips;
    clips.reserve(channels_.size());
    for (const auto& ch : channels_)
        clips.push_back(ch.pianoRoll);

    auto sched = compileNoteSchedule(clips, patternLength_);
    const CompiledNoteSchedule* rawPtr = sched.get();
    liveSchedules_.push_back(std::move(sched));

    AudioCommand ac;
    ac.type = AudioCommandType::SwapNoteSchedule;
    ac.ptrValue = rawPtr;
    engine_.commandQueue().tryPush(ac);

    if (!playlist_.clips().empty())
        rebuildAndPushPlaylistPlan();
}

void ProjectState::rebuildAndPushPlaylistPlan()
{
    syncActivePatternFromChannels();
    auto plan = compilePlaylistPlan(playlist_, patterns_, channelCount(), engine_.sampleRate());
    CompiledPlaylistPlan* rawPtr = plan.get();
    livePlaylistPlans_.push_back(std::move(plan));

    AudioCommand ac;
    ac.type = AudioCommandType::SwapPlaylistPlan;
    ac.ptrValue = rawPtr;
    engine_.commandQueue().tryPush(ac);
}

bool ProjectState::addMixerSend(int fromNode, int toNode, float gainDb, SendTapPoint tapPoint)
{
    if (fromNode < 1 || fromNode > kNumMixerInserts || toNode < 0 || toNode > kNumMixerInserts)
    {
        lastError_ = "Invalid send node index";
        lastStatusMessage_ = lastError_;
        return false;
    }

    auto backupEdges = mixerEdges_;
    std::erase_if(mixerEdges_, [=](const MixerEdgeSpec& e) {
        return e.fromNode == fromNode && e.toNode == toNode && e.tapPoint == tapPoint;
    });
    const float gainLin = (tapPoint == SendTapPoint::Sidechain) ? 1.0f : dbToLinear(std::clamp(gainDb, -60.0f, 6.0f));
    mixerEdges_.push_back(MixerEdgeSpec{fromNode, toNode, gainLin, tapPoint});

    if (!rebuildAndPushPlan())
    {
        mixerEdges_ = std::move(backupEdges);
        return false;
    }
    markDirty();
    return true;
}

bool ProjectState::removeMixerSend(int fromNode, int toNode)
{
    if (fromNode < 1 || fromNode > kNumMixerInserts || toNode < 0 || toNode > kNumMixerInserts)
    {
        lastError_ = "Invalid send node index";
        lastStatusMessage_ = lastError_;
        return false;
    }

    const bool hasEdge = std::any_of(mixerEdges_.begin(), mixerEdges_.end(), [=](const MixerEdgeSpec& e) {
        return e.fromNode == fromNode && e.toNode == toNode;
    });
    if (!hasEdge)
    {
        const std::string dst = (toNode == kMasterNodeId) ? "Master" : ("INS " + std::to_string(toNode));
        lastError_ = "No send/route from INS " + std::to_string(fromNode) + " to " + dst;
        lastStatusMessage_ = lastError_;
        return false;
    }

    auto backupEdges = mixerEdges_;
    std::erase_if(mixerEdges_, [=](const MixerEdgeSpec& e) {
        return e.fromNode == fromNode && e.toNode == toNode;
    });

    const bool hasAudioOutput = std::any_of(mixerEdges_.begin(), mixerEdges_.end(), [=](const MixerEdgeSpec& e) {
        return e.fromNode == fromNode && e.tapPoint != SendTapPoint::Sidechain;
    });

    if (!hasAudioOutput)
    {
        if (toNode == kMasterNodeId)
        {
            mixerEdges_ = std::move(backupEdges);
            lastError_ = "Cannot remove sole route to Master";
            lastStatusMessage_ = lastError_;
            return false;
        }
        mixerEdges_.push_back(MixerEdgeSpec{fromNode, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    }

    if (!rebuildAndPushPlan())
    {
        mixerEdges_ = std::move(backupEdges);
        return false;
    }
    const std::string dst = (toNode == kMasterNodeId) ? "Master" : ("INS " + std::to_string(toNode));
    lastStatusMessage_ = "Removed send INS " + std::to_string(fromNode) + " -> " + dst;
    markDirty();
    return true;
}

void ProjectState::selectPattern(int patternIndex, const std::string& name)
{
    const int idx = std::clamp(patternIndex, 0, kMaxPatterns - 1);
    syncActivePatternFromChannels();
    while (static_cast<int>(patterns_.size()) <= idx)
    {
        PatternData pd;
        pd.name = "Pattern " + std::to_string(patterns_.size() + 1);
        pd.lengthSteps = patternLength_;
        patterns_.push_back(std::move(pd));
    }
    if (patterns_[static_cast<std::size_t>(idx)].tombstone)
    {
        // Revive a deleted slot as a fresh empty pattern.
        PatternData fresh;
        fresh.name = "Pattern " + std::to_string(idx + 1);
        fresh.lengthSteps = patternLength_;
        patterns_[static_cast<std::size_t>(idx)] = std::move(fresh);
    }
    activePatternIndex_ = idx;
    if (!name.empty())
        patterns_[static_cast<std::size_t>(idx)].name = name;
    syncChannelsFromActivePattern();
    lastStatusMessage_ = "Selected " + patterns_[static_cast<std::size_t>(idx)].name;
}

int ProjectState::livePatternCount() const noexcept
{
    int count = 0;
    for (const auto& p : patterns_)
    {
        if (!p.tombstone)
            ++count;
    }
    return count;
}

bool ProjectState::cyclePattern(int delta)
{
    std::vector<int> liveIndices;
    liveIndices.reserve(patterns_.size());
    int currentPos = -1;
    for (int i = 0; i < static_cast<int>(patterns_.size()); ++i)
    {
        if (!patterns_[static_cast<std::size_t>(i)].tombstone)
        {
            if (i == activePatternIndex_)
                currentPos = static_cast<int>(liveIndices.size());
            liveIndices.push_back(i);
        }
    }

    if (liveIndices.size() <= 1 || delta == 0)
        return false;

    if (currentPos < 0)
        currentPos = 0;

    const int n = static_cast<int>(liveIndices.size());
    const int wrapped = ((currentPos + delta) % n + n) % n;
    const int nextPat = liveIndices[static_cast<std::size_t>(wrapped)];
    if (nextPat == activePatternIndex_)
        return false;

    syncActivePatternFromChannels();
    activePatternIndex_ = nextPat;
    syncChannelsFromActivePattern();
    lastStatusMessage_ = "Pattern " + std::to_string(nextPat + 1) + ": "
        + patterns_[static_cast<std::size_t>(nextPat)].name;
    return true;
}

bool ProjectState::createNewPattern(const std::string& name)
{
    int freeSlot = -1;
    for (int i = 0; i < static_cast<int>(patterns_.size()); ++i)
    {
        if (patterns_[static_cast<std::size_t>(i)].tombstone)
        {
            freeSlot = i;
            break;
        }
    }
    if (freeSlot < 0 && static_cast<int>(patterns_.size()) >= kMaxPatterns)
    {
        lastError_ = "Pattern bank full (64 slots)";
        lastStatusMessage_ = lastError_;
        return false;
    }

    undoStack_.pushUndo(captureSnapshot());
    ++stateRevision_;
    syncActivePatternFromChannels();

    if (freeSlot < 0)
    {
        freeSlot = static_cast<int>(patterns_.size());
        patterns_.push_back(PatternData{});
    }

    PatternData fresh;
    fresh.tombstone = false;
    fresh.lengthSteps = patternLength_;
    fresh.name = name.empty() ? ("Pattern " + std::to_string(freeSlot + 1)) : name;
    patterns_[static_cast<std::size_t>(freeSlot)] = std::move(fresh);

    activePatternIndex_ = freeSlot;
    syncChannelsFromActivePattern();
    lastStatusMessage_ = "Created " + patterns_[static_cast<std::size_t>(freeSlot)].name;
    markDirty();
    return true;
}

void ProjectState::pushAllChannelsToEngine()
{
    for (int i = 0; i < static_cast<int>(channels_.size()); ++i)
    {
        const auto& cm = channels_[static_cast<std::size_t>(i)];
        pushChannelParams(i);
        pushChannelSteps(i);

        AudioCommand acSample;
        acSample.type = AudioCommandType::SetChannelSample;
        acSample.channelIndex = i;
        acSample.ptrValue = cm.activeSample;
        engine_.commandQueue().tryPush(acSample);

        AudioCommand acInst;
        acInst.type = AudioCommandType::SetChannelInstrumentPlugin;
        acInst.channelIndex = i;
        acInst.ptrValue = cm.instrumentPlugin;
        engine_.commandQueue().tryPush(acInst);
    }

    AudioCommand acCount;
    acCount.type = AudioCommandType::SetActiveChannelCount;
    acCount.intValue = static_cast<int>(channels_.size());
    engine_.commandQueue().tryPush(acCount);
}

bool ProjectState::deleteChannel(int ch)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
    {
        lastError_ = "Channel index out of range";
        lastStatusMessage_ = lastError_;
        return false;
    }
    const bool isAudioClipCh = (channels_[static_cast<std::size_t>(ch)].kind == ChannelKind::AudioClip);
    if (!isAudioClipCh && channels_.size() <= 1)
    {
        lastError_ = "Cannot delete the last remaining channel";
        lastStatusMessage_ = lastError_;
        return false;
    }

    undoStack_.pushUndo(captureSnapshot());
    ++stateRevision_;
    syncActivePatternFromChannels();

    const std::string removedName = channels_[static_cast<std::size_t>(ch)].name;
    const std::string removedAudioPath = isAudioClipCh
        ? channels_[static_cast<std::size_t>(ch)].linkedAudioSamplePath
        : std::string{};
    channels_.erase(channels_.begin() + ch);

    for (auto& pat : patterns_)
    {
        for (int i = ch; i < kMaxChannels - 1; ++i)
        {
            pat.channelSteps[static_cast<std::size_t>(i)] = pat.channelSteps[static_cast<std::size_t>(i + 1)];
            pat.channelPianoRolls[static_cast<std::size_t>(i)].setNotes(
                pat.channelPianoRolls[static_cast<std::size_t>(i + 1)].notes());
        }
        pat.channelSteps[static_cast<std::size_t>(kMaxChannels - 1)] = 0;
        pat.channelPianoRolls[static_cast<std::size_t>(kMaxChannels - 1)].setNotes({});
    }

    auto& clips = playlist_.clipsMutable();
    std::erase_if(clips, [ch, isAudioClipCh, &removedAudioPath](const PlaylistClip& cl) {
        if (cl.kind == PlaylistClipKind::Automation && cl.autoTargetIsChannel && cl.autoTargetNodeId == ch)
            return true;
        if (isAudioClipCh && cl.kind == PlaylistClipKind::Audio && !removedAudioPath.empty() && cl.samplePath == removedAudioPath)
            return true;
        return false;
    });
    for (auto& cl : clips)
    {
        if (cl.kind == PlaylistClipKind::Automation && cl.autoTargetIsChannel && cl.autoTargetNodeId > ch)
            --cl.autoTargetNodeId;
    }

    if (focusedCursor_.channel >= static_cast<int>(channels_.size()))
        focusedCursor_.channel = static_cast<int>(channels_.size()) - 1;

    pushAllChannelsToEngine();
    rebuildAndPushNoteSchedule();
    rebuildAndPushPlaylistPlan();
    lastStatusMessage_ = "Deleted channel " + std::to_string(ch + 1) + " (" + removedName + ")";
    markDirty();
    return true;
}

bool ProjectState::cloneChannel(int ch)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
    {
        lastError_ = "Channel index out of range";
        lastStatusMessage_ = lastError_;
        return false;
    }
    if (static_cast<int>(channels_.size()) >= kMaxChannels)
    {
        lastError_ = "Maximum channel count reached (32)";
        lastStatusMessage_ = lastError_;
        return false;
    }

    undoStack_.pushUndo(captureSnapshot());
    ++stateRevision_;
    syncActivePatternFromChannels();

    const int insertPos = ch + 1;
    const ChannelModel& src = channels_[static_cast<std::size_t>(ch)];
    ChannelModel copy = src;
    copy.name = src.name + " copy";
    copy.instrumentPlugin = nullptr;
    copy.instrumentPluginId.clear();
    copy.instrumentPluginName.clear();
    copy.instrumentPluginPath.clear();
    copy.instrumentPluginFormat.clear();

    if (src.instrumentPlugin != nullptr && pluginFactory_)
    {
        const std::string query = !src.instrumentPluginId.empty() ? src.instrumentPluginId : src.instrumentPluginName;
        std::string err;
        auto clonedPlugin = pluginFactory_(query, true, err);
        if (clonedPlugin)
        {
            clonedPlugin->prepare(engine_.sampleRate(), engine_.maxBlockSize());
            clonedPlugin->setBypassed(src.instrumentPlugin->isBypassed());
            const auto stateBytes = src.instrumentPlugin->saveStateBytes();
            if (!stateBytes.empty())
                clonedPlugin->loadStateBytes(stateBytes);
            copy.instrumentPlugin = clonedPlugin.get();
            copy.instrumentPluginId = clonedPlugin->descriptor().id;
            copy.instrumentPluginName = clonedPlugin->descriptor().name;
            copy.instrumentPluginPath = clonedPlugin->descriptor().path;
            copy.instrumentPluginFormat = pluginFormatToString(clonedPlugin->descriptor().format);
            livePlugins_.push_back(std::move(clonedPlugin));
        }
        else
        {
            lastError_ = "Cloned channel without instrument plugin: " + err;
        }
    }

    channels_.insert(channels_.begin() + insertPos, std::move(copy));

    for (auto& pat : patterns_)
    {
        for (int i = kMaxChannels - 1; i > insertPos; --i)
        {
            pat.channelSteps[static_cast<std::size_t>(i)] = pat.channelSteps[static_cast<std::size_t>(i - 1)];
            pat.channelPianoRolls[static_cast<std::size_t>(i)].setNotes(
                pat.channelPianoRolls[static_cast<std::size_t>(i - 1)].notes());
        }
        pat.channelSteps[static_cast<std::size_t>(insertPos)] = pat.channelSteps[static_cast<std::size_t>(ch)];
        pat.channelPianoRolls[static_cast<std::size_t>(insertPos)].setNotes(
            pat.channelPianoRolls[static_cast<std::size_t>(ch)].notes());
    }

    for (auto& cl : playlist_.clipsMutable())
    {
        if (cl.kind == PlaylistClipKind::Automation && cl.autoTargetIsChannel && cl.autoTargetNodeId >= insertPos)
            ++cl.autoTargetNodeId;
    }

    pushAllChannelsToEngine();
    rebuildAndPushNoteSchedule();
    rebuildAndPushPlaylistPlan();
    lastStatusMessage_ = "Cloned channel " + std::to_string(ch + 1) + " -> " + std::to_string(insertPos + 1);
    markDirty();
    return true;
}

bool ProjectState::moveChannel(int fromIndex, int toIndex)
{
    const int n = static_cast<int>(channels_.size());
    if (fromIndex < 0 || fromIndex >= n || toIndex < 0 || toIndex >= n)
    {
        lastError_ = "Channel index out of range";
        lastStatusMessage_ = lastError_;
        return false;
    }
    if (fromIndex == toIndex)
        return false;

    undoStack_.pushUndo(captureSnapshot());
    ++stateRevision_;
    syncActivePatternFromChannels();

    ChannelModel moved = std::move(channels_[static_cast<std::size_t>(fromIndex)]);
    channels_.erase(channels_.begin() + fromIndex);
    channels_.insert(channels_.begin() + toIndex, std::move(moved));

    for (auto& pat : patterns_)
    {
        if (fromIndex < toIndex)
        {
            const uint64_t savedSteps = pat.channelSteps[static_cast<std::size_t>(fromIndex)];
            auto savedNotes = pat.channelPianoRolls[static_cast<std::size_t>(fromIndex)].notes();
            for (int i = fromIndex; i < toIndex; ++i)
            {
                pat.channelSteps[static_cast<std::size_t>(i)] = pat.channelSteps[static_cast<std::size_t>(i + 1)];
                pat.channelPianoRolls[static_cast<std::size_t>(i)].setNotes(
                    pat.channelPianoRolls[static_cast<std::size_t>(i + 1)].notes());
            }
            pat.channelSteps[static_cast<std::size_t>(toIndex)] = savedSteps;
            pat.channelPianoRolls[static_cast<std::size_t>(toIndex)].setNotes(std::move(savedNotes));
        }
        else
        {
            const uint64_t savedSteps = pat.channelSteps[static_cast<std::size_t>(fromIndex)];
            auto savedNotes = pat.channelPianoRolls[static_cast<std::size_t>(fromIndex)].notes();
            for (int i = fromIndex; i > toIndex; --i)
            {
                pat.channelSteps[static_cast<std::size_t>(i)] = pat.channelSteps[static_cast<std::size_t>(i - 1)];
                pat.channelPianoRolls[static_cast<std::size_t>(i)].setNotes(
                    pat.channelPianoRolls[static_cast<std::size_t>(i - 1)].notes());
            }
            pat.channelSteps[static_cast<std::size_t>(toIndex)] = savedSteps;
            pat.channelPianoRolls[static_cast<std::size_t>(toIndex)].setNotes(std::move(savedNotes));
        }
    }

    for (auto& cl : playlist_.clipsMutable())
    {
        if (cl.kind != PlaylistClipKind::Automation || !cl.autoTargetIsChannel)
            continue;
        if (cl.autoTargetNodeId == fromIndex)
            cl.autoTargetNodeId = toIndex;
        else if (fromIndex < toIndex && cl.autoTargetNodeId > fromIndex && cl.autoTargetNodeId <= toIndex)
            --cl.autoTargetNodeId;
        else if (fromIndex > toIndex && cl.autoTargetNodeId >= toIndex && cl.autoTargetNodeId < fromIndex)
            ++cl.autoTargetNodeId;
    }

    pushAllChannelsToEngine();
    rebuildAndPushNoteSchedule();
    rebuildAndPushPlaylistPlan();
    lastStatusMessage_ = "Moved channel " + std::to_string(fromIndex + 1) + " -> " + std::to_string(toIndex + 1);
    markDirty();
    return true;
}

void ProjectState::setTransportMode(TransportMode mode)
{
    transportMode_ = mode;
    explicitTransportMode_ = true;
    if (mode == TransportMode::Song)
        rebuildAndPushPlaylistPlan();

    AudioCommand ac;
    ac.type = AudioCommandType::SetTransportMode;
    ac.intValue = (mode == TransportMode::Song) ? 1 : 0;
    engine_.commandQueue().tryPush(ac);
    lastStatusMessage_ = (mode == TransportMode::Song) ? "Transport: SONG" : "Transport: PATTERN";
}

bool ProjectState::startRecording(const std::string& outputPath, bool spawnWriterThread)
{
    if (engine_.recorder().armedInsert() <= 0)
        engine_.recorder().armInsert(1);
    const int64_t startTick = static_cast<int64_t>(engine_.telemetry().playheadTick.load(std::memory_order_relaxed));
    return engine_.recorder().startRecording(outputPath, engine_.sampleRate(), startTick, spawnWriterThread);
}

CompletedRecording ProjectState::stopRecordingAndImportClip()
{
    auto rec = engine_.recorder().stopRecording();
    if (rec.framesWritten > 0 && !rec.path.empty())
    {
        auto decoded = loader_.decodeFileSync(rec.path);
        if (decoded.ok())
        {
            const SampleData* rawPtr = decoded.data.get();
            sampleCacheByPath_[rec.path] = decoded.data;
            liveSamples_.push_back(std::move(decoded.data));

            PlaylistClip clip;
            clip.kind = PlaylistClipKind::Audio;
            clip.trackIndex = std::clamp(rec.armedInsert - 1, 0, kMaxPlaylistTracks - 1);
            clip.startTick = rec.startTick;
            const double sec = static_cast<double>(rawPtr->numFrames) / std::max(1.0, rawPtr->sampleRate);
            const SamplePreviewInfo info = SampleLoader::buildPreviewInfo(rec.path, *rawPtr);
            clip.durationTicks = std::max<int64_t>(240, static_cast<int64_t>(std::round(sec * (bpm_ / 60.0) * kPpqn)));
            clip.samplePath = rec.path;
            clip.sample = rawPtr;
            clip.waveformPeaks = info.waveformPeaks;
            clip.hasWaveformPeaks = true;
            clip.pendingDecode = false;
            clip.targetInsert = std::clamp(rec.armedInsert, 1, kNumMixerInserts);
            clip.label = std::filesystem::path(rec.path).filename().string();
            playlist_.addClip(std::move(clip));
            rebuildAndPushPlaylistPlan();
            markDirty();
            ++stateRevision_;
        }
    }
    return rec;
}

ExportResult ProjectState::exportToWav(const std::string& path,
                                       ExportFormat format,
                                       const ExportProgressCallback& onProgress,
                                       const std::atomic<bool>* cancelFlag)
{
    // Clone current snapshot into an isolated offline AudioEngine + ProjectState
    // so live playback is never disturbed and the bounce is 100% deterministic.
    AudioEngine offlineEngine;
    offlineEngine.prepareToPlay(engine_.sampleRate(), 512);
    SampleLoader offlineLoader(std::make_unique<ManualSampleExecutor>());
    ProjectState offlineState(offlineEngine, offlineLoader, false);
    offlineState.setPluginFactory(pluginFactory_);
    offlineState.offlineBounceMode_ = true;
    offlineState.sampleCacheByPath_ = sampleCacheByPath_;
    for (const auto& kv : sampleCacheByPath_)
        offlineState.liveSamples_.push_back(kv.second);

    const auto snap = captureSnapshot();
    offlineState.restoreSnapshot(snap);
    offlineLoader.pumpExecutor();
    offlineState.pollSampleLoader();

    const int64_t renderTicks = (transportMode_ == TransportMode::Song)
        ? playlist_.songEndTick()
        : static_cast<int64_t>(patternLength_) * static_cast<int64_t>(kTicksPerSixteenth);

    const double seconds = (static_cast<double>(renderTicks) / kPpqn) * (60.0 / std::max(20.0, bpm_));
    const int totalFrames = std::max(1, static_cast<int>(std::ceil(seconds * offlineEngine.sampleRate())));

    // Start offline transport
    AudioCommand playCmd;
    playCmd.type = AudioCommandType::SetTransportPlaying;
    playCmd.boolValue1 = true;
    playCmd.boolValue2 = true;
    offlineEngine.commandQueue().tryPush(playCmd);

    // Compute PDC tail from latest compiled plan
    int pdcTail = 0;
    if (!offlineState.livePlans_.empty() && offlineState.livePlans_.back() != nullptr)
        pdcTail = offlineState.livePlans_.back()->totalMasterLatencySamples;

    ExportOptions opts;
    opts.outputPath = path;
    opts.format = format;
    opts.sampleRate = offlineEngine.sampleRate();
    opts.blockSize = 512;
    opts.totalFrames = totalFrames;
    opts.tailFrames = pdcTail;

    // Give sandboxed workers a generous synchronous deadline during offline bounce
    // and fail export explicitly if any plugin worker crashes mid-bounce.
    for (const auto& p : offlineState.livePlugins_)
    {
        if (p != nullptr)
            p->setOfflineBounceMode(true);
    }

    ExportResult bounceRes = OfflineExporter::bounceEngine(offlineEngine, opts, onProgress, cancelFlag);

    if (bounceRes.cancelled)
        return bounceRes;

    for (const auto& p : offlineState.livePlugins_)
    {
        if (p != nullptr && p->healthState() == PluginHealthState::Crashed)
        {
            return {false, "Export failed: plugin '" + p->descriptor().name + "' crashed during offline bounce", 0};
        }
    }
    return bounceRes;
}

bool ProjectState::startExportAsync(const std::string& path, ExportFormat format)
{
    if (exportActive_.load(std::memory_order_acquire))
    {
        lastError_ = "Export already in progress";
        return false;
    }

    if (exportThread_.joinable())
        exportThread_.join();

    // Capture everything needed on the caller thread so the worker never races with UI edits.
    const double sampleRate = engine_.sampleRate();
    const auto snap = captureSnapshot();
    const auto cacheCopy = sampleCacheByPath_;
    const auto factoryCopy = pluginFactory_;
    const TransportMode modeCopy = transportMode_;
    const int patternLenCopy = patternLength_;
    const int64_t songEndTickCopy = playlist_.songEndTick();
    const double bpmCopy = bpm_;

    {
        std::lock_guard<std::mutex> lock(exportMutex_);
        exportOutputPath_ = path;
        exportFormat_ = format;
        pendingExportResult_ = {};
    }
    exportFramesDone_.store(0, std::memory_order_relaxed);
    exportTotalFrames_.store(0, std::memory_order_relaxed);
    exportPhase_.store(static_cast<int>(ExportPhase::Rendering), std::memory_order_relaxed);
    exportCancelRequested_.store(false, std::memory_order_release);
    exportDone_.store(false, std::memory_order_release);
    exportActive_.store(true, std::memory_order_release);

    exportThread_ = std::thread([this, path, format, sampleRate, snap, cacheCopy, factoryCopy,
                                 modeCopy, patternLenCopy, songEndTickCopy, bpmCopy]() {
        AudioEngine offlineEngine;
        offlineEngine.prepareToPlay(sampleRate, 512);
        SampleLoader offlineLoader(std::make_unique<ManualSampleExecutor>());
        ProjectState offlineState(offlineEngine, offlineLoader, false);
        offlineState.setPluginFactory(factoryCopy);
        offlineState.sampleCacheByPath_ = cacheCopy;
        for (const auto& kv : cacheCopy)
            offlineState.liveSamples_.push_back(kv.second);

        offlineState.restoreSnapshot(snap);
        offlineLoader.pumpExecutor();
        offlineState.pollSampleLoader();

        const int64_t renderTicks = (modeCopy == TransportMode::Song)
            ? songEndTickCopy
            : static_cast<int64_t>(patternLenCopy) * static_cast<int64_t>(kTicksPerSixteenth);

        const double seconds = (static_cast<double>(renderTicks) / kPpqn) * (60.0 / std::max(20.0, bpmCopy));
        const int totalFrames = std::max(1, static_cast<int>(std::ceil(seconds * offlineEngine.sampleRate())));

        AudioCommand playCmd;
        playCmd.type = AudioCommandType::SetTransportPlaying;
        playCmd.boolValue1 = true;
        playCmd.boolValue2 = true;
        offlineEngine.commandQueue().tryPush(playCmd);

        int pdcTail = 0;
        if (!offlineState.livePlans_.empty() && offlineState.livePlans_.back() != nullptr)
            pdcTail = offlineState.livePlans_.back()->totalMasterLatencySamples;

        ExportOptions opts;
        opts.outputPath = path;
        opts.format = format;
        opts.sampleRate = offlineEngine.sampleRate();
        opts.blockSize = 512;
        opts.totalFrames = totalFrames;
        opts.tailFrames = pdcTail;

        exportTotalFrames_.store(totalFrames + pdcTail, std::memory_order_relaxed);

        for (const auto& p : offlineState.livePlugins_)
        {
            if (p != nullptr)
                p->setOfflineBounceMode(true);
        }

        ExportResult bounceRes = OfflineExporter::bounceEngine(
            offlineEngine,
            opts,
            [this](const ExportProgress& prog) {
                exportFramesDone_.store(prog.framesDone, std::memory_order_relaxed);
                exportTotalFrames_.store(prog.totalFrames, std::memory_order_relaxed);
                exportPhase_.store(static_cast<int>(prog.phase), std::memory_order_relaxed);
            },
            &exportCancelRequested_);

        if (!bounceRes.cancelled)
        {
            for (const auto& p : offlineState.livePlugins_)
            {
                if (p != nullptr && p->healthState() == PluginHealthState::Crashed)
                {
                    bounceRes = {false, "Export failed: plugin '" + p->descriptor().name + "' crashed during offline bounce", 0};
                    break;
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(exportMutex_);
            pendingExportResult_ = std::move(bounceRes);
        }
        exportDone_.store(true, std::memory_order_release);
    });

    return true;
}

void ProjectState::cancelExport()
{
    if (!exportActive_.load(std::memory_order_acquire))
        return;
    exportCancelRequested_.store(true, std::memory_order_release);
}

bool ProjectState::pollExport()
{
    if (!exportDone_.load(std::memory_order_acquire))
        return false;

    if (exportThread_.joinable())
        exportThread_.join();

    ExportResult res;
    std::string outPath;
    {
        std::lock_guard<std::mutex> lock(exportMutex_);
        res = std::move(pendingExportResult_);
        outPath = exportOutputPath_;
        pendingExportResult_ = {};
    }

    exportDone_.store(false, std::memory_order_release);
    exportActive_.store(false, std::memory_order_release);

    if (res.cancelled)
    {
        lastError_.clear();
        lastStatusMessage_ = "Export cancelled: " + outPath;
        Logger::instance().logInfo("export", "Export cancelled for '" + outPath + "'");
    }
    else if (res.ok)
    {
        lastError_.clear();
        lastStatusMessage_ = "Exported " + std::to_string(res.framesWritten) + " frames -> " + outPath;
        Logger::instance().logInfo("export",
            "Exported WAV: frames=" + std::to_string(res.framesWritten)
            + " path=" + outPath);
    }
    else
    {
        lastError_ = res.error;
        lastStatusMessage_ = res.error;
        Logger::instance().logError("export",
            "Export failed for '" + outPath + "': " + res.error);
    }
    return true;
}

ProjectState::ExportSnapshot ProjectState::exportSnapshot() const
{
    ExportSnapshot snap;
    snap.active = exportActive_.load(std::memory_order_acquire);
    snap.cancelled = exportCancelRequested_.load(std::memory_order_acquire);
    snap.framesDone = exportFramesDone_.load(std::memory_order_relaxed);
    snap.totalFrames = exportTotalFrames_.load(std::memory_order_relaxed);
    snap.phase = static_cast<ExportPhase>(exportPhase_.load(std::memory_order_relaxed));
    if (snap.totalFrames > 0)
        snap.fraction = std::clamp(static_cast<float>(snap.framesDone) / static_cast<float>(snap.totalFrames), 0.0f, 1.0f);
    std::lock_guard<std::mutex> lock(exportMutex_);
    snap.outputPath = exportOutputPath_;
    snap.format = exportFormat_;
    return snap;
}

bool ProjectState::setNodeLatencyForTest(int nodeId, int latencySamples)
{
    if (nodeId < 0 || nodeId >= kNumMixerNodes)
        return false;
    mixerNodes_[static_cast<std::size_t>(nodeId)].ownLatencySamples = std::max(0, latencySamples);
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
    markDirty();
    return true;
}

ProjectSnapshot ProjectState::captureSnapshot() const
{
    ProjectSnapshot snap;
    snap.schemaVersion = ProjectSerializer::kCurrentSchemaVersion;
    snap.bpm = bpm_;
    snap.patternLength = patternLength_;
    snap.mixerEdges = mixerEdges_;
    snap.transportMode = transportMode_;
    snap.activePatternIndex = activePatternIndex_;
    snap.patterns = patterns_;
    if (activePatternIndex_ >= 0 && activePatternIndex_ < static_cast<int>(snap.patterns.size()))
    {
        auto& activePat = snap.patterns[static_cast<std::size_t>(activePatternIndex_)];
        activePat.lengthSteps = patternLength_;
        for (std::size_t i = 0; i < channels_.size() && i < kMaxChannels; ++i)
        {
            activePat.channelSteps[i] = channels_[i].stepMask;
            activePat.channelPianoRolls[i].setNotes(channels_[i].pianoRoll.notes());
        }
    }
    snap.playlistClips = playlist_.clips();

    snap.channels.reserve(channels_.size());
    for (const auto& ch : channels_)
    {
        ChannelSnapshot cs;
        cs.name = ch.name;
        cs.samplePath = ch.samplePath;
        cs.stepMask = ch.stepMask;
        cs.notes = ch.pianoRoll.notes();
        cs.gainDb = ch.gainDb;
        cs.pan = ch.pan;
        cs.pitchSemitones = ch.pitchSemitones;
        cs.mute = ch.mute;
        cs.solo = ch.solo;
        cs.cutSelf = ch.cutSelf;
        cs.targetInsert = ch.targetInsert;
        cs.kind = ch.kind;
        cs.linkedAudioSamplePath = ch.linkedAudioSamplePath;
        cs.linkedAudioClipId = ch.linkedAudioClipId;
        if (ch.instrumentPlugin != nullptr)
        {
            PluginSnapshot ps;
            ps.pluginId = ch.instrumentPluginId;
            ps.pluginName = ch.instrumentPluginName;
            ps.pluginPath = ch.instrumentPluginPath;
            ps.format = ch.instrumentPluginFormat;
            ps.bypassed = ch.instrumentPlugin->isBypassed();
            ps.stateBytes = ch.instrumentPlugin->saveStateBytes();
            cs.instrumentPlugin = std::move(ps);
        }
        snap.channels.push_back(std::move(cs));
    }

    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        MixerNodeSnapshot ns;
        ns.nodeId = i;
        ns.ownLatencySamples = mixerNodes_[idx].ownLatencySamples;
        ns.gainLinear = mixerNodes_[idx].gainLinear;
        ns.pan = mixerNodes_[idx].pan;
        ns.mute = mixerNodes_[idx].mute;
        ns.solo = mixerNodes_[idx].solo;
        for (const auto& fx : mixerFxSlots_[idx])
        {
            PluginSnapshot ps;
            ps.pluginId = fx.pluginId;
            ps.pluginName = fx.pluginName;
            ps.pluginPath = fx.pluginPath;
            ps.format = fx.format;
            ps.bypassed = fx.bypassed;
            if (fx.plugin != nullptr)
                ps.stateBytes = fx.plugin->saveStateBytes();
            ns.fxSlots.push_back(std::move(ps));
        }
        snap.mixerNodes[idx] = std::move(ns);
    }

    return snap;
}

bool ProjectState::restoreSnapshot(const ProjectSnapshot& snapshot)
{
    if (closeEditorCallback_)
        closeEditorCallback_(nullptr);

    bpm_ = std::clamp(snapshot.bpm, 20.0, 999.0);
    patternLength_ = std::max(1, snapshot.patternLength);
    mixerEdges_ = snapshot.mixerEdges;

    {
        AudioCommand ac;
        ac.type = AudioCommandType::SetBpm;
        ac.doubleValue = bpm_;
        engine_.commandQueue().tryPush(ac);
    }
    {
        AudioCommand ac;
        ac.type = AudioCommandType::SetPatternLength;
        ac.intValue = patternLength_;
        engine_.commandQueue().tryPush(ac);
    }

    // Clear old channels beyond new count in engine
    const int oldChCount = static_cast<int>(channels_.size());
    const int newChCount = static_cast<int>(snapshot.channels.size());
    for (int ch = newChCount; ch < oldChCount; ++ch)
    {
        AudioCommand ac;
        ac.type = AudioCommandType::SetChannelSteps;
        ac.channelIndex = ch;
        ac.stepMask = 0;
        engine_.commandQueue().tryPush(ac);

        AudioCommand acInst;
        acInst.type = AudioCommandType::SetChannelInstrumentPlugin;
        acInst.channelIndex = ch;
        acInst.ptrValue = nullptr;
        engine_.commandQueue().tryPush(acInst);
    }

    std::vector<ChannelModel> newChannels;
    newChannels.reserve(snapshot.channels.size());
    for (int i = 0; i < newChCount; ++i)
    {
        const auto& cs = snapshot.channels[static_cast<std::size_t>(i)];
        ChannelModel cm;
        cm.name = cs.name;
        cm.samplePath = cs.samplePath;
        cm.pianoRoll.setNotes(cs.notes);
        cm.pianoRoll.migrateLegacyStepMask(cs.stepMask, patternLength_);
        cm.stepMask = cm.pianoRoll.deriveStepMask(patternLength_);
        cm.gainDb = cs.gainDb;
        cm.pan = cs.pan;
        cm.pitchSemitones = cs.pitchSemitones;
        cm.mute = cs.mute;
        cm.solo = cs.solo;
        cm.kind = cs.kind;
        cm.linkedAudioSamplePath = cs.linkedAudioSamplePath;
        cm.linkedAudioClipId = cs.linkedAudioClipId;
        cm.cutSelf = cs.cutSelf;
        cm.targetInsert = cs.targetInsert;

        // Reuse cached sample if available, else trigger async load if file exists
        if (!cs.samplePath.empty())
        {
            auto it = sampleCacheByPath_.find(cs.samplePath);
            if (it != sampleCacheByPath_.end() && it->second != nullptr)
            {
                cm.activeSample = it->second.get();
            }
            else if (std::filesystem::exists(cs.samplePath))
            {
                loader_.loadAsync(i, cs.samplePath);
            }
        }

        // Reuse or instantiate instrument plugin
        if (cs.instrumentPlugin.has_value())
        {
            const auto& ps = *cs.instrumentPlugin;
            if (i < oldChCount && channels_[static_cast<std::size_t>(i)].instrumentPlugin != nullptr
                && channels_[static_cast<std::size_t>(i)].instrumentPluginId == ps.pluginId)
            {
                cm.instrumentPlugin = channels_[static_cast<std::size_t>(i)].instrumentPlugin;
                cm.instrumentPluginId = ps.pluginId;
                cm.instrumentPluginName = ps.pluginName;
                cm.instrumentPluginPath = ps.pluginPath;
                cm.instrumentPluginFormat = ps.format;
                cm.instrumentPlugin->setBypassed(ps.bypassed);
                if (!ps.stateBytes.empty())
                    cm.instrumentPlugin->loadStateBytes(ps.stateBytes);
            }
            else if (pluginFactory_)
            {
                std::string err;
                auto p = pluginFactory_(ps.pluginId.empty() ? ps.pluginName : ps.pluginId, true, err);
                if (p)
                {
                    if (offlineBounceMode_)
                        p->setOfflineBounceMode(true);
                    p->prepare(engine_.sampleRate(), engine_.maxBlockSize());
                    p->setBypassed(ps.bypassed);
                    if (!ps.stateBytes.empty())
                        p->loadStateBytes(ps.stateBytes);
                    cm.instrumentPlugin = p.get();
                    cm.instrumentPluginId = p->descriptor().id;
                    cm.instrumentPluginName = p->descriptor().name;
                    cm.instrumentPluginPath = p->descriptor().path;
                    cm.instrumentPluginFormat = pluginFormatToString(p->descriptor().format);
                    livePlugins_.push_back(std::move(p));
                }
            }
        }

        newChannels.push_back(std::move(cm));
    }

    channels_ = std::move(newChannels);

    for (int i = 0; i < static_cast<int>(channels_.size()); ++i)
    {
        const auto& cm = channels_[static_cast<std::size_t>(i)];
        pushChannelParams(i);
        pushChannelSteps(i);

        AudioCommand acSample;
        acSample.type = AudioCommandType::SetChannelSample;
        acSample.channelIndex = i;
        acSample.ptrValue = cm.activeSample;
        engine_.commandQueue().tryPush(acSample);

        AudioCommand acInst;
        acInst.type = AudioCommandType::SetChannelInstrumentPlugin;
        acInst.channelIndex = i;
        acInst.ptrValue = cm.instrumentPlugin;
        engine_.commandQueue().tryPush(acInst);
    }

    AudioCommand acCount;
    acCount.type = AudioCommandType::SetActiveChannelCount;
    acCount.intValue = static_cast<int>(channels_.size());
    engine_.commandQueue().tryPush(acCount);

    // Restore mixer nodes and FX slots
    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        const auto idx = static_cast<std::size_t>(i);
        const auto& ns = snapshot.mixerNodes[idx];
        mixerNodes_[idx].nodeId = i;
        mixerNodes_[idx].ownLatencySamples = ns.ownLatencySamples;
        mixerNodes_[idx].gainLinear = ns.gainLinear;
        mixerNodes_[idx].pan = ns.pan;
        mixerNodes_[idx].mute = ns.mute;
        mixerNodes_[idx].solo = ns.solo;

        engine_.stripControls()[idx].targetGainLinear.store(ns.gainLinear, std::memory_order_relaxed);
        engine_.stripControls()[idx].targetPan.store(ns.pan, std::memory_order_relaxed);
        engine_.stripControls()[idx].mute.store(ns.mute, std::memory_order_relaxed);
        engine_.stripControls()[idx].solo.store(ns.solo, std::memory_order_relaxed);

        std::vector<FxSlotModel> newSlots;
        const auto& oldSlots = mixerFxSlots_[idx];
        for (std::size_t s = 0; s < ns.fxSlots.size() && s < static_cast<std::size_t>(kMaxFxSlotsPerInsert); ++s)
        {
            const auto& ps = ns.fxSlots[s];
            if (s < oldSlots.size() && oldSlots[s].plugin != nullptr && oldSlots[s].pluginId == ps.pluginId)
            {
                FxSlotModel fm = oldSlots[s];
                fm.bypassed = ps.bypassed;
                fm.plugin->setBypassed(ps.bypassed);
                if (!ps.stateBytes.empty())
                    fm.plugin->loadStateBytes(ps.stateBytes);
                newSlots.push_back(std::move(fm));
            }
            else if (pluginFactory_)
            {
                std::string err;
                auto p = pluginFactory_(ps.pluginId.empty() ? ps.pluginName : ps.pluginId, false, err);
                if (p)
                {
                    if (offlineBounceMode_)
                        p->setOfflineBounceMode(true);
                    p->prepare(engine_.sampleRate(), engine_.maxBlockSize());
                    p->setBypassed(ps.bypassed);
                    if (!ps.stateBytes.empty())
                        p->loadStateBytes(ps.stateBytes);
                    FxSlotModel fm;
                    fm.plugin = p.get();
                    fm.pluginId = p->descriptor().id;
                    fm.pluginName = p->descriptor().name;
                    fm.pluginPath = p->descriptor().path;
                    fm.format = pluginFormatToString(p->descriptor().format);
                    fm.bypassed = ps.bypassed;
                    livePlugins_.push_back(std::move(p));
                    newSlots.push_back(std::move(fm));
                }
            }
        }
        mixerFxSlots_[idx] = std::move(newSlots);
    }

    // Restore Phase 3 multi-pattern bank, Playlist clips, and transport mode
    patterns_ = snapshot.patterns;
    if (patterns_.empty())
    {
        PatternData p1;
        p1.name = "Pattern 1";
        p1.lengthSteps = patternLength_;
        patterns_.push_back(std::move(p1));
        syncActivePatternFromChannels();
    }
    activePatternIndex_ = std::clamp(snapshot.activePatternIndex, 0, static_cast<int>(patterns_.size()) - 1);
    if (patterns_[static_cast<std::size_t>(activePatternIndex_)].tombstone)
    {
        // Defensive: a hand-edited file may point at a deleted slot; revive it fresh.
        patterns_[static_cast<std::size_t>(activePatternIndex_)] = PatternData{};
        patterns_[static_cast<std::size_t>(activePatternIndex_)].name =
            "Pattern " + std::to_string(activePatternIndex_ + 1);
        patterns_[static_cast<std::size_t>(activePatternIndex_)].lengthSteps = patternLength_;
    }

    std::vector<PlaylistClip> restoredClips = snapshot.playlistClips;
    for (auto& cl : restoredClips)
    {
        if (cl.kind == PlaylistClipKind::Audio && !cl.samplePath.empty())
        {
            auto it = sampleCacheByPath_.find(cl.samplePath);
            if (it != sampleCacheByPath_.end() && it->second != nullptr)
            {
                cl.sample = it->second.get();
                if (!cl.hasWaveformPeaks)
                {
                    cl.waveformPeaks = SampleLoader::buildPreviewInfo(cl.samplePath, *it->second).waveformPeaks;
                    cl.hasWaveformPeaks = true;
                }
                cl.pendingDecode = false;
            }
            else if (std::filesystem::exists(cl.samplePath))
            {
                auto decoded = loader_.decodeFileSync(cl.samplePath);
                if (decoded.ok())
                {
                    cl.sample = decoded.data.get();
                    if (!cl.hasWaveformPeaks)
                    {
                        cl.waveformPeaks = SampleLoader::buildPreviewInfo(cl.samplePath, *decoded.data).waveformPeaks;
                        cl.hasWaveformPeaks = true;
                    }
                    cl.pendingDecode = false;
                    sampleCacheByPath_[cl.samplePath] = decoded.data;
                    liveSamples_.push_back(std::move(decoded.data));
                }
            }
        }
    }
    playlist_.setClips(std::move(restoredClips));

    transportMode_ = snapshot.transportMode;
    explicitTransportMode_ = true;
    {
        AudioCommand acMode;
        acMode.type = AudioCommandType::SetTransportMode;
        acMode.intValue = (transportMode_ == TransportMode::Song) ? 1 : 0;
        engine_.commandQueue().tryPush(acMode);
    }

    rebuildAndPushNoteSchedule();
    rebuildAndPushPlaylistPlan();
    return rebuildAndPushPlan();
}

bool ProjectState::undo()
{
    auto prev = undoStack_.undo(captureSnapshot());
    if (!prev.has_value())
        return false;
    restoreSnapshot(*prev);
    ++stateRevision_;
    lastStatusMessage_ = "Undo";
    markDirty();
    return true;
}

bool ProjectState::redo()
{
    auto next = undoStack_.redo(captureSnapshot());
    if (!next.has_value())
        return false;
    restoreSnapshot(*next);
    ++stateRevision_;
    lastStatusMessage_ = "Redo";
    markDirty();
    return true;
}

SerializeResult ProjectState::saveToFile(const std::string& path)
{
    const std::string targetPath = path.empty() ? currentProjectPath_ : path;
    if (targetPath.empty())
    {
        return {false, "No project path specified (use :w <path>)", {}};
    }
    refreshPluginStateCaches();
    const std::string resolvedPath = ProjectSerializer::resolveProjectFilePath(targetPath, /*forSave=*/true);
    const auto res = ProjectSerializer::saveToFile(captureSnapshot(), resolvedPath);
    if (res.ok)
    {
        currentProjectPath_ = resolvedPath;
        dirty_ = false;
        lastAutoSavedRevision_ = stateRevision_;
    }
    return res;
}

DeserializeResult ProjectState::loadFromFile(const std::string& path)
{
    const std::string resolvedPath = ProjectSerializer::resolveProjectFilePath(path, /*forSave=*/false);
    auto res = ProjectSerializer::loadFromFile(resolvedPath);
    if (!res.ok())
        return res;

    // Collect warnings for missing sample files
    for (const auto& ch : res.snapshot->channels)
    {
        if (!ch.samplePath.empty() && !std::filesystem::exists(ch.samplePath))
            res.warnings.push_back("Missing sample: " + ch.samplePath);
    }
    for (const auto& cl : res.snapshot->playlistClips)
    {
        if (!cl.samplePath.empty() && !std::filesystem::exists(cl.samplePath))
            res.warnings.push_back("Missing sample: " + cl.samplePath);
    }

    undoStack_.clear();
    restoreSnapshot(*res.snapshot);
    currentProjectPath_ = resolvedPath;
    dirty_ = false;
    lastAutoSavedRevision_ = stateRevision_;
    autoSave_.resetTimer();
    return res;
}

void ProjectState::configureAutoSave(const std::filesystem::path& configJsonPath,
                                     const std::filesystem::path& autosavesDir)
{
    autoSave_.configure(configJsonPath, autosavesDir);
}

bool ProjectState::writeAutoSaveSnapshot(std::string* outPath, std::string* outError)
{
    if (autoSave_.autosavesDir().empty())
    {
        if (outError != nullptr)
            *outError = "Autosaves directory is not configured";
        return false;
    }

    const int64_t wallNow = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const std::filesystem::path targetPath = autoSave_.makeSnapshotPath(currentProjectPath_, wallNow);

    refreshPluginStateCaches();
    const auto res = ProjectSerializer::writeRawSnapshotFile(captureSnapshot(), targetPath.string());
    if (!res.ok)
    {
        if (outError != nullptr)
            *outError = res.error;
        Logger::instance().logError("autosave", "Failed to write snapshot '" + targetPath.string() + "': " + res.error);
        return false;
    }

    lastAutoSavedRevision_ = stateRevision_;
    autoSave_.markSnapshotWritten();
    autoSave_.pruneOldSnapshots();

    if (outPath != nullptr)
        *outPath = targetPath.string();
    Logger::instance().logInfo("autosave", "Wrote phantom snapshot: " + targetPath.string());
    return true;
}

bool ProjectState::pollAutoSave()
{
    if (autoSave_.autosavesDir().empty())
        return false;

    const bool isDirty = isDirtySinceAutoSave();
    const bool isBusy = isRecording() || isExporting();
    if (autoSave_.evaluateTick(isDirty, isBusy) != AutoSaveTickResult::Due)
        return false;

    return writeAutoSaveSnapshot();
}

int64_t ProjectState::currentPatternTickForRecording() const noexcept
{
    const int64_t patLenTicks =
        static_cast<int64_t>(std::max(1, patternLength_)) * static_cast<int64_t>(kTicksPerSixteenth);
    const int64_t rawTick =
        static_cast<int64_t>(std::llround(engine_.telemetry().playheadTick.load(std::memory_order_relaxed)));
    int64_t tick = rawTick % patLenTicks;
    if (tick < 0)
        tick += patLenTicks;
    return tick;
}

void ProjectState::finalizeRecordedNote(int channel, int midiNote, int64_t endTick)
{
    const int key = (channel << 8) | (midiNote & 0x7F);
    const auto it = activeRecordedNotes_.find(key);
    if (it == activeRecordedNotes_.end())
        return;

    const ActiveRecordedNote rec = it->second;
    activeRecordedNotes_.erase(it);

    if (channel < 0 || channel >= static_cast<int>(channels_.size()))
        return;

    const int64_t patLenTicks =
        static_cast<int64_t>(std::max(1, patternLength_)) * static_cast<int64_t>(kTicksPerSixteenth);
    const int64_t minTicks = (pianoRollSnap_ == GridSnap::None)
        ? kNoneSnapMicroStepTicks
        : std::min<int64_t>(gridSnapTicks(pianoRollSnap_), static_cast<int64_t>(kTicksPerSixteenth));

    const bool stillInCountIn =
        engine_.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) > 0;
    // If transport wrapped around the pattern loop while holding the note, close at pattern end.
    // A staccato pickup note released while still in count-in uses minTicks instead of wrapping.
    int64_t dur = 0;
    if (stillInCountIn && endTick <= rec.startTick)
        dur = minTicks;
    else if (endTick <= rec.startTick)
        dur = std::max<int64_t>(minTicks, patLenTicks - rec.startTick);
    else
        dur = std::max<int64_t>(minTicks, endTick - rec.startTick);
    dur = std::min<int64_t>(dur, std::max<int64_t>(1, patLenTicks - rec.startTick));

    undoStack_.pushUndo(captureSnapshot());
    channels_[static_cast<std::size_t>(channel)].pianoRoll.addNote(
        rec.startTick, dur, midiNote, rec.velocity, false, false);
    rebuildAndPushNoteSchedule();
}

void ProjectState::finalizeAllRecordedNotes(int64_t endTick)
{
    if (activeRecordedNotes_.empty())
        return;

    const int64_t patLenTicks =
        static_cast<int64_t>(std::max(1, patternLength_)) * static_cast<int64_t>(kTicksPerSixteenth);
    const int64_t minTicks = (pianoRollSnap_ == GridSnap::None)
        ? kNoneSnapMicroStepTicks
        : std::min<int64_t>(gridSnapTicks(pianoRollSnap_), static_cast<int64_t>(kTicksPerSixteenth));
    const bool stillInCountIn =
        engine_.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) > 0;

    bool anyAdded = false;
    ProjectSnapshot preSnap = captureSnapshot();
    for (const auto& [key, rec] : activeRecordedNotes_)
    {
        const int channel = key >> 8;
        const int midiNote = key & 0x7F;
        if (channel < 0 || channel >= static_cast<int>(channels_.size()))
            continue;

        int64_t dur = 0;
        if (stillInCountIn && endTick <= rec.startTick)
            dur = minTicks;
        else if (endTick <= rec.startTick)
            dur = std::max<int64_t>(minTicks, patLenTicks - rec.startTick);
        else
            dur = std::max<int64_t>(minTicks, endTick - rec.startTick);
        dur = std::min<int64_t>(dur, std::max<int64_t>(1, patLenTicks - rec.startTick));

        channels_[static_cast<std::size_t>(channel)].pianoRoll.addNote(
            rec.startTick, dur, midiNote, rec.velocity, false, false);
        anyAdded = true;
    }
    activeRecordedNotes_.clear();

    if (anyAdded)
    {
        undoStack_.pushUndo(std::move(preSnap));
        rebuildAndPushNoteSchedule();
    }
}

} // namespace leeos
