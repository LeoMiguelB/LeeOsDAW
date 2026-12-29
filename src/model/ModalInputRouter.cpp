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
    const int64_t snap = std::max<int64_t>(1, ctx.gridSnapTicks);
    const int64_t maxTick = std::max<int64_t>(0, static_cast<int64_t>(std::max(1, ctx.patternLength)) * kTicksPerSixteenth - snap);

    cursor_.channel = std::clamp(cursor_.channel, 0, maxCh);
    cursor_.step = std::clamp(cursor_.step, 0, maxStep);
    cursor_.mixerStrip = std::clamp(cursor_.mixerStrip, 0, kNumMixerInserts);
    cursor_.noteTick = std::clamp(cursor_.noteTick, int64_t{0}, maxTick);
    cursor_.midiNote = std::clamp(cursor_.midiNote, 0, 127);
    cursor_.browserIndex = (ctx.browserItemCount > 0)
        ? std::clamp(cursor_.browserIndex, 0, ctx.browserItemCount - 1)
        : 0;
    cursor_.fxSlot = std::clamp(cursor_.fxSlot, 0, kMaxFxSlotsPerInsert - 1);
    cursor_.playlistTrack = std::clamp(cursor_.playlistTrack, 0, kMaxPlaylistTracks - 1);
    cursor_.playlistTick = std::clamp(cursor_.playlistTick, int64_t{0}, kTicksPerBar * 256);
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
        visual_.endTick = cursor_.noteTick;
        visual_.endMidiNote = cursor_.midiNote;
        visual_.endPlaylistTrack = cursor_.playlistTrack;
        visual_.endPlaylistTick = cursor_.playlistTick;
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
    if (focusedPane_ == FocusedPane::ChannelRack || focusedPane_ == FocusedPane::PianoRoll)
    {
        return CommandTarget{TargetKind::Channel, cursor_.channel};
    }
    if (cursor_.mixerStrip == 0)
    {
        return CommandTarget{TargetKind::Master, 0};
    }
    return CommandTarget{TargetKind::MixerInsert, cursor_.mixerStrip};
}

void ModalInputRouter::cycleFocusPane(char dirKey, const GridContext& ctx) noexcept
{
    std::vector<FocusedPane> order;
    if (ctx.browserVisible)
        order.push_back(FocusedPane::Browser);
    order.push_back(FocusedPane::ChannelRack);
    if (ctx.pianoRollVisible)
        order.push_back(FocusedPane::PianoRoll);
    if (ctx.playlistVisible)
        order.push_back(FocusedPane::Playlist);
    order.push_back(FocusedPane::Mixer);

    if (dirKey == 'w')
    {
        auto it = std::find(order.begin(), order.end(), focusedPane_);
        if (it == order.end())
            focusedPane_ = order.front();
        else
        {
            const std::size_t idx = static_cast<std::size_t>(std::distance(order.begin(), it));
            focusedPane_ = order[(idx + 1) % order.size()];
        }
        return;
    }

    if (dirKey == 'h')
    {
        if (!ctx.browserVisible && !ctx.pianoRollVisible && !ctx.playlistVisible)
        {
            focusedPane_ = FocusedPane::ChannelRack;
            return;
        }
        auto it = std::find(order.begin(), order.end(), focusedPane_);
        if (it != order.end() && it != order.begin())
            focusedPane_ = *(it - 1);
        else
            focusedPane_ = order.front();
        return;
    }

    if (dirKey == 'l')
    {
        if (!ctx.browserVisible && !ctx.pianoRollVisible && !ctx.playlistVisible)
        {
            focusedPane_ = FocusedPane::Mixer;
            return;
        }
        auto it = std::find(order.begin(), order.end(), focusedPane_);
        if (it != order.end() && (it + 1) != order.end())
            focusedPane_ = *(it + 1);
        else
            focusedPane_ = order.back();
        return;
    }

    if (dirKey == 'j' && ctx.pianoRollVisible)
    {
        focusedPane_ = FocusedPane::PianoRoll;
        return;
    }
    if (dirKey == 'k')
    {
        focusedPane_ = FocusedPane::ChannelRack;
        return;
    }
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
        gPrefixPending_ = false;
        visual_.active = false;
        commandBuffer_.clear();
        fuzzyQuery_.clear();
        return cmds;
    }

    switch (mode_)
    {
    case InputMode::Normal:       return handleNormal(key, ctx);
    case InputMode::InsertStep:   return handleInsertStep(key, ctx);
    case InputMode::Visual:       return handleVisual(key, ctx);
    case InputMode::PlayQwerty:   return handlePlayQwerty(key);
    case InputMode::CommandBar:   return handleCommandBar(key);
    case InputMode::FuzzyPalette: return handleFuzzyPalette(key);
    }

    return {};
}

std::vector<ProjectCommand> ModalInputRouter::handleNormal(const KeyInput& key, const GridContext& ctx)
{
    std::vector<ProjectCommand> cmds;

    if (ctrlWPending_)
    {
        ctrlWPending_ = false;
        const int count = consumeCountOrDefault(1);
        if (key.ch == 'h' || key.ch == 'j' || key.ch == 'k' || key.ch == 'l' || key.ch == 'w')
        {
            cycleFocusPane(key.ch, ctx);
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == '>')
            cmds.push_back(cmd::ResizePane{PaneResizeAction::Widen, focusedPane_, count});
        else if (key.ch == '<')
            cmds.push_back(cmd::ResizePane{PaneResizeAction::Narrow, focusedPane_, count});
        else if (key.ch == '+' || key.ch == '=')
            cmds.push_back(cmd::ResizePane{key.ch == '+' ? PaneResizeAction::GrowHeight : PaneResizeAction::Equalize, focusedPane_, count});
        else if (key.ch == '-')
            cmds.push_back(cmd::ResizePane{PaneResizeAction::ShrinkHeight, focusedPane_, count});
        return cmds;
    }

    if (gPrefixPending_)
    {
        gPrefixPending_ = false;
        clearPendingCount();
        if (key.ch == 'p')
        {
            cmds.push_back(cmd::TogglePianoRoll{});
            if (!ctx.pianoRollVisible)
                focusedPane_ = FocusedPane::PianoRoll;
            else if (focusedPane_ == FocusedPane::PianoRoll)
                focusedPane_ = FocusedPane::ChannelRack;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == 'b')
        {
            cmds.push_back(cmd::ToggleBrowser{});
            if (!ctx.browserVisible)
                focusedPane_ = FocusedPane::Browser;
            else if (focusedPane_ == FocusedPane::Browser)
                focusedPane_ = FocusedPane::ChannelRack;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == 'o')
        {
            cmds.push_back(cmd::OpenPluginEditor{currentTarget(), cursor_.fxSlot});
        }
        else if (key.ch == 'r')
        {
            cmds.push_back(cmd::ReloadPlugin{currentTarget(), cursor_.fxSlot, true});
        }
        else if (key.ch == 's')
        {
            cmds.push_back(cmd::SetGridSnap{GridSnap::Sixteenth, true, 0});
        }
        else if (key.ch == 'v')
        {
            cmds.push_back(cmd::ToggleStepView{});
        }
        else if (key.ch == 'a')
        {
            cmds.push_back(cmd::TogglePlaylist{});
            if (!ctx.playlistVisible)
                focusedPane_ = FocusedPane::Playlist;
            else if (focusedPane_ == FocusedPane::Playlist)
                focusedPane_ = FocusedPane::ChannelRack;
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        return cmds;
    }

    if (key.ctrl && (key.ch == 'w' || key.ch == 'W'))
    {
        ctrlWPending_ = true;
        return cmds;
    }

    if (key.ctrl && (key.ch == 't' || key.ch == 'T'))
    {
        clearPendingCount();
        cmds.push_back(cmd::SetTransportMode{TransportMode::Pattern, true});
        return cmds;
    }

    if (key.ctrl && (key.ch == 'r' || key.ch == 'R'))
    {
        clearPendingCount();
        cmds.push_back(cmd::Redo{});
        return cmds;
    }

    if (key.isSpace)
    {
        clearPendingCount();
        if (key.ctrl)
            cmds.push_back(cmd::TogglePause{});
        else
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

    const int64_t jumpSnap = std::max<int64_t>(1, ctx.gridSnapTicks);
    const int64_t jumpPlSnap = std::max<int64_t>(1, ctx.playlistSnapTicks);
    if (!key.ctrl && ((key.ch == '0' && pendingCount_ == 0) || key.ch == '^'))
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack) cursor_.step = 0;
        else if (focusedPane_ == FocusedPane::PianoRoll) cursor_.noteTick = 0;
        else if (focusedPane_ == FocusedPane::Playlist) cursor_.playlistTick = 0;
        else if (focusedPane_ == FocusedPane::Mixer) cursor_.mixerStrip = 0;
        else if (focusedPane_ == FocusedPane::Browser) cursor_.browserIndex = 0;
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        return cmds;
    }
    if (!key.ctrl && key.ch == '$')
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
            cursor_.step = std::max(0, ctx.patternLength - 1);
        else if (focusedPane_ == FocusedPane::PianoRoll)
            cursor_.noteTick = std::max<int64_t>(0, static_cast<int64_t>(std::max(1, ctx.patternLength)) * kTicksPerSixteenth - jumpSnap);
        else if (focusedPane_ == FocusedPane::Playlist)
        {
            const int64_t endBase = std::max<int64_t>(ctx.songEndTick, jumpPlSnap);
            cursor_.playlistTick = std::max<int64_t>(0, ((endBase - 1) / jumpPlSnap) * jumpPlSnap);
        }
        else if (focusedPane_ == FocusedPane::Mixer)
            cursor_.mixerStrip = kNumMixerInserts;
        else if (focusedPane_ == FocusedPane::Browser)
            cursor_.browserIndex = std::max(0, ctx.browserItemCount - 1);
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        return cmds;
    }

    if (!key.ctrl && (key.ch == 'R' || (key.shift && key.ch == 'r')) &&
        (focusedPane_ == FocusedPane::ChannelRack || focusedPane_ == FocusedPane::PianoRoll))
    {
        clearPendingCount();
        mode_ = InputMode::CommandBar;
        commandBuffer_ = "rename " + std::to_string(cursor_.channel + 1) + " ";
        return cmds;
    }

    // Global Normal bindings: Undo, g-prefix, Fuzzy Palette
    if (!key.ctrl && key.ch == 'u')
    {
        clearPendingCount();
        cmds.push_back(cmd::Undo{});
        return cmds;
    }
    if (!key.ctrl && key.ch == 'g')
    {
        clearPendingCount();
        gPrefixPending_ = true;
        return cmds;
    }
    if (!key.ctrl && key.ch == '/')
    {
        clearPendingCount();
        mode_ = InputMode::FuzzyPalette;
        fuzzyQuery_.clear();
        cmds.push_back(cmd::OpenFuzzyPalette{});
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
        visual_.anchorTick = cursor_.noteTick;
        visual_.endTick = cursor_.noteTick;
        visual_.anchorMidiNote = cursor_.midiNote;
        visual_.endMidiNote = cursor_.midiNote;
        visual_.anchorPlaylistTrack = cursor_.playlistTrack;
        visual_.endPlaylistTrack = cursor_.playlistTrack;
        visual_.anchorPlaylistTick = cursor_.playlistTick;
        visual_.endPlaylistTick = cursor_.playlistTick;
        return cmds;
    }
    if (key.ch == ':')
    {
        clearPendingCount();
        mode_ = InputMode::CommandBar;
        commandBuffer_.clear();
        return cmds;
    }

    const int64_t snap = std::max<int64_t>(1, ctx.gridSnapTicks);
    const int64_t plSnap = std::max<int64_t>(1, ctx.playlistSnapTicks);

    // Motions
    if (key.ch == 'h' || key.ch == 'l')
    {
        const int count = consumeCountOrDefault(1);
        const int dir = (key.ch == 'l') ? 1 : -1;
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.step += dir * count;
        }
        else if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.noteTick += static_cast<int64_t>(dir) * static_cast<int64_t>(count) * snap;
        }
        else if (focusedPane_ == FocusedPane::Playlist)
        {
            cursor_.playlistTick += static_cast<int64_t>(dir) * static_cast<int64_t>(count) * plSnap;
        }
        else if (focusedPane_ == FocusedPane::Mixer)
        {
            cursor_.mixerStrip += dir * count;
        }
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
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
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::PianoRoll)
        {
            // k moves pitch UP (+semitone), j moves pitch DOWN (-semitone)
            cursor_.midiNote += (key.ch == 'k' ? 1 : -1) * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::Playlist)
        {
            cursor_.playlistTrack += dir * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::Browser)
        {
            cursor_.browserIndex += dir * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else
        {
            const float delta = (key.ch == 'k' ? 0.5f : -0.5f) * static_cast<float>(count);
            cmds.push_back(cmd::NudgeFaderDb{currentTarget(), delta});
        }
        return cmds;
    }

    // Playlist specific Normal operators
    if (focusedPane_ == FocusedPane::Playlist)
    {
        if (key.isEnter)
        {
            clearPendingCount();
            cmds.push_back(cmd::TogglePlaylistClip{cursor_.playlistTrack, cursor_.playlistTick, plSnap, -1});
            return cmds;
        }
        if (key.ch == 'x')
        {
            clearPendingCount();
            cmds.push_back(cmd::DeletePlaylistRange{cursor_.playlistTrack, cursor_.playlistTrack, cursor_.playlistTick, cursor_.playlistTick});
            return cmds;
        }
        if (key.ch == 'm')
        {
            clearPendingCount();
            cmds.push_back(cmd::MutePlaylistClip{cursor_.playlistTrack, cursor_.playlistTick});
            return cmds;
        }
        if (key.ch == 'S' || (key.shift && key.ch == 's'))
        {
            clearPendingCount();
            cmds.push_back(cmd::SlicePlaylistClip{cursor_.playlistTrack, cursor_.playlistTick});
            return cmds;
        }
        if (key.ch == '<' || key.ch == '>')
        {
            const int count = consumeCountOrDefault(1);
            const int64_t delta = (key.ch == '>' ? 1 : -1) * static_cast<int64_t>(count) * plSnap;
            cmds.push_back(cmd::ResizePlaylistClip{cursor_.playlistTrack, cursor_.playlistTick, delta});
            return cmds;
        }
        if (key.ch == 'p')
        {
            const int count = consumeCountOrDefault(1);
            if (!plYankBuffer_.clips.empty())
                cmds.push_back(cmd::PastePlaylistClips{cursor_.playlistTrack, cursor_.playlistTick, count, plYankBuffer_});
            return cmds;
        }
    }

    // Piano Roll specific Normal operators
    if (focusedPane_ == FocusedPane::PianoRoll)
    {
        if (key.isEnter)
        {
            clearPendingCount();
            cmds.push_back(cmd::TogglePianoRollNote{cursor_.channel, cursor_.noteTick, cursor_.midiNote, snap, 0.85f});
            return cmds;
        }
        if (key.ch == 'S' || (key.shift && key.ch == 's'))
        {
            clearPendingCount();
            cmds.push_back(cmd::ToggleNoteSlide{cursor_.channel, cursor_.noteTick, cursor_.midiNote});
            return cmds;
        }
        if (key.ch == '<' || key.ch == '>')
        {
            const int count = consumeCountOrDefault(1);
            const int64_t delta = (key.ch == '>' ? 1 : -1) * static_cast<int64_t>(count) * snap;
            cmds.push_back(cmd::ResizeNote{cursor_.channel, cursor_.noteTick, cursor_.midiNote, delta});
            return cmds;
        }
        if (key.ch == '-' || key.ch == '=' || key.ch == '+')
        {
            const int count = consumeCountOrDefault(1);
            const float delta = (key.ch == '-' ? -0.05f : 0.05f) * static_cast<float>(count);
            cmds.push_back(cmd::NudgeNoteVelocity{cursor_.channel, cursor_.noteTick, cursor_.midiNote, delta});
            return cmds;
        }
        if (key.ch == 'x')
        {
            clearPendingCount();
            cmds.push_back(cmd::DeletePianoRollRange{cursor_.channel, cursor_.noteTick, cursor_.noteTick, cursor_.midiNote, cursor_.midiNote});
            return cmds;
        }
        if (key.ch == 'p')
        {
            const int count = consumeCountOrDefault(1);
            if (!prYankBuffer_.notes.empty())
            {
                cmds.push_back(cmd::PastePianoRollNotes{cursor_.channel, cursor_.noteTick, cursor_.midiNote, count, prYankBuffer_});
            }
            return cmds;
        }
    }

    // Step edits (Channel Rack)
    if (key.isEnter)
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            if (ctx.channelShowsPianoRollPreview && ctx.channelShowsPianoRollPreview(cursor_.channel))
            {
                focusedPane_ = FocusedPane::PianoRoll;
                cmds.push_back(cmd::OpenChannelPianoRoll{cursor_.channel});
                cmds.push_back(cmd::FocusPane{FocusedPane::PianoRoll});
            }
            else
            {
                cmds.push_back(cmd::ToggleStep{cursor_.channel, cursor_.step});
            }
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
    const int64_t snap = std::max<int64_t>(1, ctx.gridSnapTicks);

    if (focusedPane_ == FocusedPane::PianoRoll)
    {
        if (key.ch == 'h' || key.ch == 'l')
        {
            cursor_.noteTick += (key.ch == 'l' ? snap : -snap);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == 'j' || key.ch == 'k')
        {
            cursor_.midiNote += (key.ch == 'k' ? 1 : -1);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.isSpace || key.isEnter)
        {
            cmds.push_back(cmd::TogglePianoRollNote{cursor_.channel, cursor_.noteTick, cursor_.midiNote, snap, 0.85f});
            const int64_t patTicks = static_cast<int64_t>(std::max(1, ctx.patternLength)) * kTicksPerSixteenth;
            cursor_.noteTick = (cursor_.noteTick + snap) % patTicks;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == 'x')
        {
            cmds.push_back(cmd::DeletePianoRollRange{cursor_.channel, cursor_.noteTick, cursor_.noteTick, cursor_.midiNote, cursor_.midiNote});
            return cmds;
        }
        return cmds;
    }

    if (key.ch == 'h' || key.ch == 'l')
    {
        cursor_.step += (key.ch == 'l') ? 1 : -1;
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        return cmds;
    }
    if (key.ch == 'j' || key.ch == 'k')
    {
        cursor_.channel += (key.ch == 'j') ? 1 : -1;
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        return cmds;
    }

    if (key.isSpace || key.isEnter)
    {
        cmds.push_back(cmd::ToggleStep{cursor_.channel, cursor_.step});
        const int len = std::max(1, ctx.patternLength);
        cursor_.step = (cursor_.step + 1) % len;
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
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
        const int count = consumeCountOrDefault(1);
        if (key.ch == 'h' || key.ch == 'j' || key.ch == 'k' || key.ch == 'l' || key.ch == 'w')
        {
            cycleFocusPane(key.ch, ctx);
            cmds.push_back(cmd::FocusPane{focusedPane_});
        }
        else if (key.ch == '>')
            cmds.push_back(cmd::ResizePane{PaneResizeAction::Widen, focusedPane_, count});
        else if (key.ch == '<')
            cmds.push_back(cmd::ResizePane{PaneResizeAction::Narrow, focusedPane_, count});
        else if (key.ch == '+' || key.ch == '=')
            cmds.push_back(cmd::ResizePane{key.ch == '+' ? PaneResizeAction::GrowHeight : PaneResizeAction::Equalize, focusedPane_, count});
        else if (key.ch == '-')
            cmds.push_back(cmd::ResizePane{PaneResizeAction::ShrinkHeight, focusedPane_, count});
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
        if (key.ctrl)
            cmds.push_back(cmd::TogglePause{});
        else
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

    const int64_t snap = std::max<int64_t>(1, ctx.gridSnapTicks);
    const int64_t plSnap = std::max<int64_t>(1, ctx.playlistSnapTicks);

    if (!key.ctrl && ((key.ch == '0' && pendingCount_ == 0) || key.ch == '^'))
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.step = 0;
            clampCursor(ctx);
            visual_.endStep = cursor_.step;
        }
        else if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.noteTick = 0;
            clampCursor(ctx);
            visual_.endTick = cursor_.noteTick;
        }
        else if (focusedPane_ == FocusedPane::Playlist)
        {
            cursor_.playlistTick = 0;
            clampCursor(ctx);
            visual_.endPlaylistTick = cursor_.playlistTick;
        }
        else if (focusedPane_ == FocusedPane::Mixer)
            cursor_.mixerStrip = 0;
        else if (focusedPane_ == FocusedPane::Browser)
            cursor_.browserIndex = 0;
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        return cmds;
    }
    if (!key.ctrl && key.ch == '$')
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.step = std::max(0, ctx.patternLength - 1);
            clampCursor(ctx);
            visual_.endStep = cursor_.step;
        }
        else if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.noteTick = std::max<int64_t>(0, static_cast<int64_t>(std::max(1, ctx.patternLength)) * kTicksPerSixteenth - snap);
            clampCursor(ctx);
            visual_.endTick = cursor_.noteTick;
        }
        else if (focusedPane_ == FocusedPane::Playlist)
        {
            const int64_t endBase = std::max<int64_t>(ctx.songEndTick, plSnap);
            cursor_.playlistTick = std::max<int64_t>(0, ((endBase - 1) / plSnap) * plSnap);
            clampCursor(ctx);
            visual_.endPlaylistTick = cursor_.playlistTick;
        }
        else if (focusedPane_ == FocusedPane::Mixer)
            cursor_.mixerStrip = kNumMixerInserts;
        else if (focusedPane_ == FocusedPane::Browser)
            cursor_.browserIndex = std::max(0, ctx.browserItemCount - 1);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        return cmds;
    }

    // Playlist Visual Block
    if (focusedPane_ == FocusedPane::Playlist)
    {
        const int minTr = std::min(visual_.anchorPlaylistTrack, visual_.endPlaylistTrack);
        const int maxTr = std::max(visual_.anchorPlaylistTrack, visual_.endPlaylistTrack);
        const int64_t minT = std::min(visual_.anchorPlaylistTick, visual_.endPlaylistTick);
        const int64_t maxT = std::max(visual_.anchorPlaylistTick, visual_.endPlaylistTick);

        if (key.ch == 'h' || key.ch == 'l' || key.ch == 'j' || key.ch == 'k')
        {
            const int count = consumeCountOrDefault(1);
            if (key.ch == 'h') cursor_.playlistTick -= static_cast<int64_t>(count) * plSnap;
            if (key.ch == 'l') cursor_.playlistTick += static_cast<int64_t>(count) * plSnap;
            if (key.ch == 'j') cursor_.playlistTrack += count;
            if (key.ch == 'k') cursor_.playlistTrack -= count;
            clampCursor(ctx);
            visual_.endPlaylistTrack = cursor_.playlistTrack;
            visual_.endPlaylistTick = cursor_.playlistTick;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == 'y')
        {
            clearPendingCount();
            if (ctx.yankPlaylistClips)
                plYankBuffer_ = ctx.yankPlaylistClips(minTr, maxTr, minT, maxT);
            visual_.active = false;
            mode_ = InputMode::Normal;
            return cmds;
        }
        if (key.ch == 'd' || key.ch == 'x')
        {
            clearPendingCount();
            cmds.push_back(cmd::DeletePlaylistRange{minTr, maxTr, minT, maxT});
            visual_.active = false;
            mode_ = InputMode::Normal;
            return cmds;
        }
        if (key.ch == '>' || key.ch == '<')
        {
            const int count = consumeCountOrDefault(1);
            const int64_t delta = (key.ch == '>' ? 1 : -1) * static_cast<int64_t>(count) * plSnap;
            cmds.push_back(cmd::ResizePlaylistRange{minTr, maxTr, minT, maxT, delta});
            return cmds;
        }
        clearPendingCount();
        return cmds;
    }

    // Piano Roll Visual Block
    if (focusedPane_ == FocusedPane::PianoRoll)
    {
        const int64_t minT = std::min(visual_.anchorTick, visual_.endTick);
        const int64_t maxT = std::max(visual_.anchorTick, visual_.endTick);
        const int minN = std::min(visual_.anchorMidiNote, visual_.endMidiNote);
        const int maxN = std::max(visual_.anchorMidiNote, visual_.endMidiNote);

        if (key.ctrl && (key.ch == 'k' || key.ch == 'K' || key.ch == 'j' || key.ch == 'J'))
        {
            clearPendingCount();
            const int semi = (key.ch == 'k' || key.ch == 'K') ? 12 : -12;
            cmds.push_back(cmd::TransposePianoRollRange{cursor_.channel, minT, maxT, minN, maxN, semi});
            visual_.active = false;
            mode_ = InputMode::Normal;
            return cmds;
        }
        if (key.ch == 'K' || key.ch == 'J')
        {
            clearPendingCount();
            const int semi = (key.ch == 'K') ? 1 : -1;
            cmds.push_back(cmd::TransposePianoRollRange{cursor_.channel, minT, maxT, minN, maxN, semi});
            visual_.active = false;
            mode_ = InputMode::Normal;
            return cmds;
        }
        if (key.ch == 'Q' || (key.shift && key.ch == 'q'))
        {
            clearPendingCount();
            cmds.push_back(cmd::QuantizePianoRollRange{cursor_.channel, minT, maxT, minN, maxN, snap});
            visual_.active = false;
            mode_ = InputMode::Normal;
            return cmds;
        }
        if (key.ch == 'h' || key.ch == 'l' || key.ch == 'j' || key.ch == 'k')
        {
            const int count = consumeCountOrDefault(1);
            if (key.ch == 'h') cursor_.noteTick -= static_cast<int64_t>(count) * snap;
            if (key.ch == 'l') cursor_.noteTick += static_cast<int64_t>(count) * snap;
            if (key.ch == 'k') cursor_.midiNote += count;
            if (key.ch == 'j') cursor_.midiNote -= count;
            clampCursor(ctx);
            visual_.endTick = cursor_.noteTick;
            visual_.endMidiNote = cursor_.midiNote;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == 'y')
        {
            clearPendingCount();
            if (ctx.yankPianoRollNotes)
                prYankBuffer_ = ctx.yankPianoRollNotes(cursor_.channel, minT, maxT, minN, maxN);
            visual_.active = false;
            mode_ = InputMode::Normal;
            return cmds;
        }
        if (key.ch == 'd' || key.ch == 'x')
        {
            clearPendingCount();
            cmds.push_back(cmd::DeletePianoRollRange{cursor_.channel, minT, maxT, minN, maxN});
            visual_.active = false;
            mode_ = InputMode::Normal;
            return cmds;
        }
        if (key.ch == '>' || key.ch == '<')
        {
            const int count = consumeCountOrDefault(1);
            const int64_t delta = (key.ch == '>' ? 1 : -1) * static_cast<int64_t>(count) * snap;
            cmds.push_back(cmd::ResizePianoRollRange{cursor_.channel, minT, maxT, minN, maxN, delta});
            return cmds;
        }

        clearPendingCount();
        return cmds;
    }

    // Channel Rack Visual Block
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
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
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
        if (key.ctrl)
            cmds.push_back(cmd::TogglePause{});
        else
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

std::vector<ProjectCommand> ModalInputRouter::handleFuzzyPalette(const KeyInput& key)
{
    std::vector<ProjectCommand> cmds;
    if (key.isBackspace)
    {
        if (!fuzzyQuery_.empty())
            fuzzyQuery_.pop_back();
        return cmds;
    }
    if (key.isEnter)
    {
        fuzzyQuery_.clear();
        mode_ = InputMode::Normal;
        return cmds;
    }
    if (!key.ctrl && key.ch >= 32 && key.ch < 127)
    {
        fuzzyQuery_.push_back(key.ch);
    }
    return cmds;
}

} // namespace leeos
