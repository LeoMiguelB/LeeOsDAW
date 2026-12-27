#include "ModalInputRouter.h"
#include "CommandParser.h"
#include "../engine/EngineConstants.h"

#include <algorithm>
#include <cctype>

namespace leeos
{
namespace
{

int mapQwertyToMidiNote(char ch) noexcept
{
    const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    switch (lower)
    {
    // Lower row: C4 (60) .. C5 (72)
    case 'z': return 60;
    case 's': return 61;
    case 'x': return 62;
    case 'd': return 63;
    case 'c': return 64;
    case 'v': return 65;
    case 'g': return 66;
    case 'b': return 67;
    case 'h': return 68;
    case 'n': return 69;
    case 'j': return 70;
    case 'm': return 71;
    case ',': return 72;

    // Upper row: C5 (72) .. C6 (84)
    case 'q': return 72;
    case '2': return 73;
    case 'w': return 74;
    case '3': return 75;
    case 'e': return 76;
    case 'r': return 77;
    case '5': return 78;
    case 't': return 79;
    case '6': return 80;
    case 'y': return 81;
    case '7': return 82;
    case 'u': return 83;
    case 'i': return 84;

    default: return -1;
    }
}

} // namespace

void ModalInputRouter::clampCursor(const GridContext& ctx) noexcept
{
    const int maxCh = std::max(1, ctx.numChannels) - 1;
    const int maxStep = std::max(1, ctx.patternLength) - 1;
    cursor_.channel = std::clamp(cursor_.channel, 0, maxCh);
    cursor_.step = std::clamp(cursor_.step, 0, maxStep);
    cursor_.mixerStrip = std::clamp(cursor_.mixerStrip, 0, kNumMixerInserts);
}

void ModalInputRouter::syncFocusAndCursor(FocusedPane pane, CursorPos cursor, const GridContext& ctx) noexcept
{
    focusedPane_ = pane;
    cursor_ = cursor;
    clampCursor(ctx);
    if (visual_.active)
    {
        visual_.endChannel = cursor_.channel;
        visual_.endStep = cursor_.step;
    }
}

int ModalInputRouter::consumeCountOrDefault(int def) noexcept
{
    const int count = (pendingCount_ > 0) ? pendingCount_ : def;
    clearPendingCount();
    return count;
}

void ModalInputRouter::clearPendingCount() noexcept
{
    pendingCount_ = 0;
    pendingCountStr_.clear();
}

CommandTarget ModalInputRouter::currentTarget() const noexcept
{
    if (focusedPane_ == FocusedPane::ChannelRack)
    {
        return CommandTarget{TargetKind::Channel, cursor_.channel};
    }
    if (cursor_.mixerStrip == 0)
    {
        return CommandTarget{TargetKind::Master, 0};
    }
    return CommandTarget{TargetKind::MixerInsert, cursor_.mixerStrip};
}

std::vector<ProjectCommand> ModalInputRouter::handleKey(const KeyInput& key, const GridContext& ctx)
{
    clampCursor(ctx);

    if (key.isKeyUp)
    {
        if (mode_ == InputMode::PlayQwerty)
        {
            return handlePlayQwerty(key);
        }
        return {};
    }

    if (key.isEscape)
    {
        std::vector<ProjectCommand> cmds;
        if (mode_ == InputMode::PlayQwerty)
        {
            cmds.push_back(cmd::AllNotesOff{});
        }
        mode_ = InputMode::Normal;
        clearPendingCount();
        ctrlWPending_ = false;
        visual_.active = false;
        commandBuffer_.clear();
        return cmds;
    }

    switch (mode_)
    {
    case InputMode::Normal:     return handleNormal(key, ctx);
    case InputMode::InsertStep: return handleInsertStep(key, ctx);
    case InputMode::Visual:     return handleVisual(key, ctx);
    case InputMode::PlayQwerty: return handlePlayQwerty(key);
    case InputMode::CommandBar: return handleCommandBar(key);
    }

    return {};
}

std::vector<ProjectCommand> ModalInputRouter::handleNormal(const KeyInput& key, const GridContext& ctx)
{
    std::vector<ProjectCommand> cmds;

    if (ctrlWPending_)
    {
        ctrlWPending_ = false;
        clearPendingCount();
        if (key.ch == 'h')
        {
            focusedPane_ = FocusedPane::ChannelRack;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == 'l')
        {
            focusedPane_ = FocusedPane::Mixer;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == 'w')
        {
            focusedPane_ = (focusedPane_ == FocusedPane::ChannelRack) ? FocusedPane::Mixer : FocusedPane::ChannelRack;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        return cmds;
    }

    if (key.ctrl && (key.ch == 'w' || key.ch == 'W'))
    {
        ctrlWPending_ = true;
        return cmds;
    }

    if (key.isSpace)
    {
        clearPendingCount();
        cmds.push_back(cmd::TogglePlay{});
        return cmds;
    }

    // Count accumulation
    if (!key.ctrl && key.ch >= '1' && key.ch <= '9')
    {
        if (pendingCount_ < 9999)
        {
            pendingCount_ = std::min(9999, pendingCount_ * 10 + (key.ch - '0'));
            pendingCountStr_.push_back(key.ch);
        }
        return cmds;
    }
    if (!key.ctrl && key.ch == '0' && pendingCount_ > 0)
    {
        if (pendingCount_ < 9999)
        {
            pendingCount_ = std::min(9999, pendingCount_ * 10);
            pendingCountStr_.push_back('0');
        }
        return cmds;
    }

    // Mode entry
    if (key.ch == 'i')
    {
        clearPendingCount();
        mode_ = InputMode::InsertStep;
        return cmds;
    }
    if (key.ch == 'P' || (key.shift && key.ch == 'p'))
    {
        clearPendingCount();
        mode_ = InputMode::PlayQwerty;
        return cmds;
    }
    if (key.ch == 'v')
    {
        clearPendingCount();
        mode_ = InputMode::Visual;
        visual_.active = true;
        visual_.anchorChannel = cursor_.channel;
        visual_.anchorStep = cursor_.step;
        visual_.endChannel = cursor_.channel;
        visual_.endStep = cursor_.step;
        return cmds;
    }
    if (key.ch == ':')
    {
        clearPendingCount();
        mode_ = InputMode::CommandBar;
        commandBuffer_.clear();
        return cmds;
    }

    // Motions
    if (key.ch == 'h' || key.ch == 'l')
    {
        const int count = consumeCountOrDefault(1);
        const int dir = (key.ch == 'l') ? 1 : -1;
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.step += dir * count;
        }
        else
        {
            cursor_.mixerStrip += dir * count;
        }
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip});
        return cmds;
    }

    if (key.ch == 'j' || key.ch == 'k')
    {
        const int count = consumeCountOrDefault(1);
        const int dir = (key.ch == 'j') ? 1 : -1;
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.channel += dir * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip});
        }
        else
        {
            const float delta = (key.ch == 'k' ? 0.5f : -0.5f) * static_cast<float>(count);
            cmds.push_back(cmd::NudgeFaderDb{currentTarget(), delta});
        }
        return cmds;
    }

    // Step edits
    if (key.isEnter)
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cmds.push_back(cmd::ToggleStep{cursor_.channel, cursor_.step});
        }
        return cmds;
    }

    if (key.ch == 'x')
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cmds.push_back(cmd::SetStep{cursor_.channel, cursor_.step, false});
        }
        return cmds;
    }

    if (key.ch == 'p')
    {
        const int count = consumeCountOrDefault(1);
        if (focusedPane_ == FocusedPane::ChannelRack && yankBuffer_.numChannels > 0 && yankBuffer_.numSteps > 0)
        {
            cmds.push_back(cmd::PasteSteps{cursor_.channel, cursor_.step, count, yankBuffer_});
        }
        return cmds;
    }

    // Mute / Solo / CutSelf
    if (key.ch == 'm')
    {
        clearPendingCount();
        cmds.push_back(cmd::ToggleMute{currentTarget()});
        return cmds;
    }
    if (key.ch == 's')
    {
        clearPendingCount();
        cmds.push_back(cmd::ToggleSolo{currentTarget()});
        return cmds;
    }
    if (key.ch == 'c')
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cmds.push_back(cmd::SetCutSelf{cursor_.channel, CutSelfAction::Toggle});
        }
        return cmds;
    }

    // Fader / Pan / Insert routing nudges
    if (key.ch == '-' || key.ch == '=' || key.ch == '+')
    {
        const int count = consumeCountOrDefault(1);
        const float sign = (key.ch == '-') ? -1.0f : 1.0f;
        cmds.push_back(cmd::NudgeFaderDb{currentTarget(), sign * 0.5f * static_cast<float>(count)});
        return cmds;
    }
    if (key.ch == '[' || key.ch == ']')
    {
        const int count = consumeCountOrDefault(1);
        const float sign = (key.ch == '[') ? -1.0f : 1.0f;
        cmds.push_back(cmd::NudgePan{currentTarget(), sign * 0.05f * static_cast<float>(count)});
        return cmds;
    }
    if (key.ch == '<' || key.ch == '>')
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cmds.push_back(cmd::CycleChannelInsert{cursor_.channel, (key.ch == '>') ? 1 : -1});
        }
        return cmds;
    }

    clearPendingCount();
    return cmds;
}

std::vector<ProjectCommand> ModalInputRouter::handleInsertStep(const KeyInput& key, const GridContext& ctx)
{
    std::vector<ProjectCommand> cmds;

    if (key.ch == 'h' || key.ch == 'l')
    {
        cursor_.step += (key.ch == 'l') ? 1 : -1;
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip});
        return cmds;
    }
    if (key.ch == 'j' || key.ch == 'k')
    {
        cursor_.channel += (key.ch == 'j') ? 1 : -1;
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip});
        return cmds;
    }

    if (key.isSpace || key.isEnter)
    {
        cmds.push_back(cmd::ToggleStep{cursor_.channel, cursor_.step});
        const int len = std::max(1, ctx.patternLength);
        cursor_.step = (cursor_.step + 1) % len;
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip});
        return cmds;
    }

    if (key.ch == 'x')
    {
        cmds.push_back(cmd::SetStep{cursor_.channel, cursor_.step, false});
        return cmds;
    }

    return cmds;
}

std::vector<ProjectCommand> ModalInputRouter::handleVisual(const KeyInput& key, const GridContext& ctx)
{
    std::vector<ProjectCommand> cmds;

    if (ctrlWPending_)
    {
        ctrlWPending_ = false;
        clearPendingCount();
        if (key.ch == 'h')
        {
            focusedPane_ = FocusedPane::ChannelRack;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == 'l')
        {
            focusedPane_ = FocusedPane::Mixer;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == 'w')
        {
            focusedPane_ = (focusedPane_ == FocusedPane::ChannelRack) ? FocusedPane::Mixer : FocusedPane::ChannelRack;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        return cmds;
    }

    if (key.ctrl && (key.ch == 'w' || key.ch == 'W'))
    {
        ctrlWPending_ = true;
        return cmds;
    }

    if (key.isSpace)
    {
        clearPendingCount();
        cmds.push_back(cmd::TogglePlay{});
        return cmds;
    }

    if (!key.ctrl && key.ch >= '1' && key.ch <= '9')
    {
        if (pendingCount_ < 9999)
        {
            pendingCount_ = std::min(9999, pendingCount_ * 10 + (key.ch - '0'));
            pendingCountStr_.push_back(key.ch);
        }
        return cmds;
    }
    if (!key.ctrl && key.ch == '0' && pendingCount_ > 0)
    {
        if (pendingCount_ < 9999)
        {
            pendingCount_ = std::min(9999, pendingCount_ * 10);
            pendingCountStr_.push_back('0');
        }
        return cmds;
    }

    if (key.ch == 'h' || key.ch == 'l' || key.ch == 'j' || key.ch == 'k')
    {
        const int count = consumeCountOrDefault(1);
        if (key.ch == 'h') cursor_.step -= count;
        if (key.ch == 'l') cursor_.step += count;
        if (key.ch == 'j') cursor_.channel += count;
        if (key.ch == 'k') cursor_.channel -= count;
        clampCursor(ctx);
        visual_.endChannel = cursor_.channel;
        visual_.endStep = cursor_.step;
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip});
        return cmds;
    }

    const int minCh = std::min(visual_.anchorChannel, visual_.endChannel);
    const int maxCh = std::max(visual_.anchorChannel, visual_.endChannel);
    const int minSt = std::min(visual_.anchorStep, visual_.endStep);
    const int maxSt = std::max(visual_.anchorStep, visual_.endStep);

    if (key.ch == 'y')
    {
        clearPendingCount();
        yankBuffer_.numChannels = maxCh - minCh + 1;
        yankBuffer_.numSteps = maxSt - minSt + 1;
        yankBuffer_.steps.assign(static_cast<size_t>(yankBuffer_.numChannels * yankBuffer_.numSteps), false);

        for (int ch = minCh; ch <= maxCh; ++ch)
        {
            for (int st = minSt; st <= maxSt; ++st)
            {
                const bool val = ctx.readStep ? ctx.readStep(ch, st) : false;
                yankBuffer_.steps[static_cast<size_t>((ch - minCh) * yankBuffer_.numSteps + (st - minSt))] = val;
            }
        }
        visual_.active = false;
        mode_ = InputMode::Normal;
        return cmds;
    }

    if (key.ch == 'd' || key.ch == 'x')
    {
        clearPendingCount();
        cmds.push_back(cmd::ClearStepsRange{minCh, maxCh, minSt, maxSt});
        visual_.active = false;
        mode_ = InputMode::Normal;
        return cmds;
    }

    clearPendingCount();
    return cmds;
}

std::vector<ProjectCommand> ModalInputRouter::handlePlayQwerty(const KeyInput& key)
{
    std::vector<ProjectCommand> cmds;
    if (key.isSpace && !key.isKeyUp)
    {
        cmds.push_back(cmd::TogglePlay{});
        return cmds;
    }

    const int midiNote = mapQwertyToMidiNote(key.ch);
    if (midiNote >= 0)
    {
        cmds.push_back(cmd::TriggerLiveNote{cursor_.channel, midiNote, 1.0f, !key.isKeyUp});
    }
    return cmds;
}

std::vector<ProjectCommand> ModalInputRouter::handleCommandBar(const KeyInput& key)
{
    std::vector<ProjectCommand> cmds;

    if (key.isBackspace)
    {
        if (!commandBuffer_.empty())
        {
            commandBuffer_.pop_back();
        }
        return cmds;
    }

    if (key.isEnter)
    {
        const ParseResult res = CommandParser::parse(commandBuffer_);
        commandBuffer_.clear();
        mode_ = InputMode::Normal;
        if (res.ok())
        {
            lastStatusMessage_.clear();
            cmds.push_back(*res.command);
        }
        else
        {
            lastStatusMessage_ = res.error;
            cmds.push_back(cmd::ShowStatusMessage{res.error, true});
        }
        return cmds;
    }

    if (key.ch >= 32 && key.ch < 127)
    {
        commandBuffer_.push_back(key.ch);
    }

    return cmds;
}

} // namespace leeos
