#include "ModalInputRouter.h"
#include "CommandParser.h"
#include "../engine/EngineConstants.h"
#include "../engine/Logger.h"

#include <algorithm>
#include <cctype>

namespace leeos
{
namespace
{

int hexDigitValue(char c) noexcept
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::string decodePercentEscapes(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        if (input[i] == '%' && i + 2 < input.size())
        {
            const int hi = hexDigitValue(input[i + 1]);
            const int lo = hexDigitValue(input[i + 2]);
            if (hi >= 0 && lo >= 0)
            {
                const char decoded = static_cast<char>((hi << 4) | lo);
                if (decoded != '\0' && decoded != '\r' && decoded != '\n')
                    out.push_back(decoded);
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

std::string_view trimAsciiWhitespace(std::string_view sv) noexcept
{
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())))
        sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())))
        sv.remove_suffix(1);
    return sv;
}

void deletePreviousWord(std::string& s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.pop_back();
    if (!s.empty() && (s.back() == '/' || s.back() == '\\'))
    {
        while (!s.empty() && (s.back() == '/' || s.back() == '\\'))
            s.pop_back();
        return;
    }
    while (!s.empty() && !std::isspace(static_cast<unsigned char>(s.back()))
           && s.back() != '/' && s.back() != '\\')
    {
        s.pop_back();
    }
}

bool shouldQuoteCommandArg(const std::string& commandBuffer) noexcept
{
    if (commandBuffer.empty())
        return false;
    if (!std::isspace(static_cast<unsigned char>(commandBuffer.back())))
        return false;
    int quotes = 0;
    for (char c : commandBuffer)
    {
        if (c == '"')
            ++quotes;
    }
    return (quotes % 2) == 0;
}

} // namespace

std::string sanitizeClipboardText(std::string_view raw, bool quoteIfSpaces)
{
    std::string_view firstLine;
    std::size_t pos = 0;
    while (pos < raw.size())
    {
        std::size_t end = raw.find_first_of("\r\n", pos);
        if (end == std::string_view::npos)
            end = raw.size();
        const std::string_view line = trimAsciiWhitespace(raw.substr(pos, end - pos));
        if (!line.empty())
        {
            firstLine = line;
            break;
        }
        pos = end + 1;
    }

    if (firstLine.empty())
        return {};

    // Strip matching surrounding quotes.
    if (firstLine.size() >= 2
        && ((firstLine.front() == '"' && firstLine.back() == '"')
            || (firstLine.front() == '\'' && firstLine.back() == '\'')))
    {
        firstLine = trimAsciiWhitespace(firstLine.substr(1, firstLine.size() - 2));
    }

    std::string cleaned;
    if (firstLine.rfind("file://localhost/", 0) == 0)
        cleaned = decodePercentEscapes(firstLine.substr(16));
    else if (firstLine.rfind("file://", 0) == 0)
        cleaned = decodePercentEscapes(firstLine.substr(7));
    else
        cleaned.assign(firstLine);

    if (cleaned.size() >= 2
        && ((cleaned.front() == '"' && cleaned.back() == '"')
            || (cleaned.front() == '\'' && cleaned.back() == '\'')))
    {
        cleaned = std::string(trimAsciiWhitespace(std::string_view(cleaned).substr(1, cleaned.size() - 2)));
    }

    if (quoteIfSpaces && !cleaned.empty())
    {
        const bool hasSpace = std::any_of(cleaned.begin(), cleaned.end(), [](char c) {
            return std::isspace(static_cast<unsigned char>(c)) != 0;
        });
        if (hasSpace)
            cleaned = "\"" + cleaned + "\"";
    }

    return cleaned;
}

void ModalInputRouter::pasteText(std::string_view rawText)
{
    if (mode_ == InputMode::CommandBar)
    {
        const bool quote = shouldQuoteCommandArg(commandBuffer_);
        commandBuffer_ += sanitizeClipboardText(rawText, quote);
    }
    else if (mode_ == InputMode::FuzzyPalette)
    {
        fuzzyQuery_ += sanitizeClipboardText(rawText, false);
    }
    else if (mode_ == InputMode::SamplePicker)
    {
        samplePickerQuery_ += sanitizeClipboardText(rawText, false);
    }
}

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

void ModalInputRouter::resnapCursorToGrid(FocusedPane pane, GridSnap newSnap, const GridContext& ctx) noexcept
{
    if (newSnap == GridSnap::None)
        return;

    if (pane == FocusedPane::Playlist)
    {
        cursor_.playlistTick = snapTickToNearest(cursor_.playlistTick, newSnap);
        clampCursor(ctx);
        if (visual_.active)
            visual_.endPlaylistTick = cursor_.playlistTick;
    }
    else if (pane == FocusedPane::PianoRoll)
    {
        cursor_.noteTick = snapTickToNearest(cursor_.noteTick, newSnap);
        clampCursor(ctx);
        if (visual_.active)
            visual_.endTick = cursor_.noteTick;
    }
}

std::optional<cmd::ViewportZoom> ModalInputRouter::handleZoomPrefixOrCtrl(const KeyInput& key, int count)
{
    if (focusedPane_ != FocusedPane::Playlist && focusedPane_ != FocusedPane::PianoRoll)
        return std::nullopt;

    if (key.ctrl)
    {
        if (key.ch == '=' || key.ch == '+')
            return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::ZoomIn, count};
        if (key.ch == '-')
            return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::ZoomOut, count};
        if (key.ch == '0')
            return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::Reset, 1};
        return std::nullopt;
    }

    if (key.ch == 'i') return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::ZoomIn, count};
    if (key.ch == 'o') return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::ZoomOut, count};
    if (key.ch == '0') return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::Reset, 1};
    if (key.ch == 'f') return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::Fit, 1};
    if (key.ch == 'z') return cmd::ViewportZoom{focusedPane_, ViewportZoomAction::CenterOnCursor, 1};
    return std::nullopt;
}

void ModalInputRouter::updateGrabStatusText()
{
    char buf[128];
    const double bars = static_cast<double>(std::max<int64_t>(0, grabCurrentEndTick_ - grabCurrentStartTick_))
                        / static_cast<double>(kTicksPerBar);
    if (grabKind_ == GrabKind::StretchEnd)
    {
        std::snprintf(buf, sizeof(buf), "[GRAB STRETCH %.2fx \xC2\xB7 %.1fb]", grabCurrentStretchRatio_, bars);
    }
    else if (grabKind_ == GrabKind::ResizeEnd)
    {
        std::snprintf(buf, sizeof(buf), "[GRAB RESIZE %.1fb]", bars);
    }
    else
    {
        const int barNum = static_cast<int>(std::max<int64_t>(0, grabCurrentStartTick_) / kTicksPerBar) + 1;
        std::snprintf(buf, sizeof(buf), "[GRAB MOVE Trk %d \xC2\xB7 Bar %d]", grabCurrentTrack_ + 1, barNum);
    }
    grabStatusText_ = buf;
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

    if (dirKey == 'j' || dirKey == 'k')
    {
        std::vector<FocusedPane> centerStack;
        centerStack.push_back(FocusedPane::ChannelRack);
        if (ctx.pianoRollVisible)
            centerStack.push_back(FocusedPane::PianoRoll);
        if (ctx.playlistVisible)
            centerStack.push_back(FocusedPane::Playlist);

        auto it = std::find(centerStack.begin(), centerStack.end(), focusedPane_);
        if (it == centerStack.end())
        {
            focusedPane_ = (dirKey == 'j') ? centerStack.back() : centerStack.front();
            return;
        }
        if (dirKey == 'j' && (it + 1) != centerStack.end())
            focusedPane_ = *(it + 1);
        else if (dirKey == 'k' && it != centerStack.begin())
            focusedPane_ = *(it - 1);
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
        if (mode_ == InputMode::Help)
        {
            closeHelp();
            clearPendingCount();
            ctrlWPending_ = false;
            gPrefixPending_ = false;
            zPrefixPending_ = false;
            bracketPrefix_ = 0;
            return {};
        }
        std::vector<ProjectCommand> cmds;
        if (mode_ == InputMode::PlayQwerty)
        {
            activeQwertyNotes_.clear();
            expression_.forceRelease();
            cmds.push_back(cmd::AllNotesOff{});
        }
        else if (mode_ == InputMode::SamplePicker)
        {
            cmds.push_back(cmd::StopAudition{});
        }
        else if (mode_ == InputMode::PlaylistGrab)
        {
            cursor_ = grabPreCursor_;
            grabStatusText_.clear();
            cmds.push_back(cmd::CancelUndoTransaction{});
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        mode_ = InputMode::Normal;
        clearPendingCount();
        ctrlWPending_ = false;
        gPrefixPending_ = false;
        zPrefixPending_ = false;
        bracketPrefix_ = 0;
        visual_.active = false;
        commandBuffer_.clear();
        historyCursor_ = -1;
        commandDraft_.clear();
        fuzzyQuery_.clear();
        samplePickerQuery_.clear();
        return cmds;
    }

    if (key.isFunction1)
    {
        std::vector<ProjectCommand> cmds;
        if (mode_ == InputMode::Help)
        {
            closeHelp();
        }
        else
        {
            openHelp();
            cmds.push_back(cmd::OpenHelp{0});
        }
        return cmds;
    }

    // FL Studio-style Ctrl+T toggles QWERTY Piano (PLAY) mode from any non-text-input mode.
    if (key.ctrl && (key.ch == 't' || key.ch == 'T')
        && mode_ != InputMode::CommandBar && mode_ != InputMode::FuzzyPalette
        && mode_ != InputMode::SamplePicker && mode_ != InputMode::PathsManager
        && mode_ != InputMode::Help)
    {
        std::vector<ProjectCommand> cmds;
        togglePlayQwerty(cmds);
        return cmds;
    }

    KeyInput effectiveKey = key;
    if (mode_ != InputMode::CommandBar && mode_ != InputMode::FuzzyPalette
        && mode_ != InputMode::SamplePicker && mode_ != InputMode::PathsManager
        && mode_ != InputMode::Help && mode_ != InputMode::PlayQwerty)
    {
        if (effectiveKey.isLeft) { effectiveKey.ch = 'h'; effectiveKey.isLeft = false; }
        else if (effectiveKey.isRight) { effectiveKey.ch = 'l'; effectiveKey.isRight = false; }
        else if (effectiveKey.isUp) { effectiveKey.ch = 'k'; effectiveKey.isUp = false; }
        else if (effectiveKey.isDown) { effectiveKey.ch = 'j'; effectiveKey.isDown = false; }
    }

    switch (mode_)
    {
    case InputMode::Normal:       return handleNormal(effectiveKey, ctx);
    case InputMode::InsertStep:   return handleInsertStep(effectiveKey, ctx);
    case InputMode::Visual:       return handleVisual(effectiveKey, ctx);
    case InputMode::PlaylistGrab: return handlePlaylistGrab(effectiveKey, ctx);
    case InputMode::PlayQwerty:   return handlePlayQwerty(effectiveKey);
    case InputMode::CommandBar:   return handleCommandBar(effectiveKey);
    case InputMode::FuzzyPalette: return handleFuzzyPalette(effectiveKey);
    case InputMode::SamplePicker: return handleSamplePicker(effectiveKey);
    case InputMode::PathsManager: return {};
    case InputMode::Help:         return {};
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

    if (zPrefixPending_)
    {
        zPrefixPending_ = false;
        const int count = consumeCountOrDefault(1);
        if (auto zcmd = handleZoomPrefixOrCtrl(key, count))
            cmds.push_back(*zcmd);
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
        else if (key.ch == 'f')
        {
            mode_ = InputMode::SamplePicker;
            samplePickerQuery_.clear();
            const bool forPlaylist = (focusedPane_ == FocusedPane::Playlist);
            cmds.push_back(cmd::OpenSamplePicker{cursor_.channel, false, false, forPlaylist, cursor_.playlistTrack, cursor_.playlistTick});
        }
        else if (key.ch == 'n')
        {
            cmds.push_back(cmd::CreateNewPattern{});
        }
        else if (key.ch == 'F' && focusedPane_ == FocusedPane::ChannelRack)
        {
            if (ctx.channelShowsPianoRollPreview && ctx.channelShowsPianoRollPreview(cursor_.channel))
            {
                cmds.push_back(cmd::ShowStatusMessage{
                    "Row shows Piano Roll preview — press gv for Step View before filling steps", false});
            }
            else
            {
                // gF: FL-style "Fill each 2 steps" preset on the focused channel.
                cmds.push_back(cmd::FillChannelSteps{cursor_.channel, cursor_.channel, false, 2, 0,
                                                     StepFillMode::Replace, 0, -1});
            }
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
        else if (key.ch == 'g')
        {
            if (focusedPane_ == FocusedPane::ChannelRack) cursor_.channel = 0;
            else if (focusedPane_ == FocusedPane::Playlist) cursor_.playlistTrack = 0;
            else if (focusedPane_ == FocusedPane::PianoRoll) cursor_.midiNote = 127;
            else if (focusedPane_ == FocusedPane::Browser) cursor_.browserIndex = 0;
            else if (focusedPane_ == FocusedPane::Mixer) cursor_.fxSlot = 0;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::Mixer && !key.ctrl && key.ch >= '1' && key.ch <= '8')
        {
            cursor_.fxSlot = key.ch - '1';
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (key.ch == 'G' || (key.shift && key.ch == 'g'))
        {
            cmds.push_back(cmd::SetGhostNotes{CutSelfAction::Toggle});
        }
        else if (key.isSpace)
        {
            int64_t seekTick = 0;
            if (focusedPane_ == FocusedPane::Playlist)
                seekTick = cursor_.playlistTick;
            else if (focusedPane_ == FocusedPane::PianoRoll)
                seekTick = cursor_.noteTick;
            else if (focusedPane_ == FocusedPane::ChannelRack)
                seekTick = static_cast<int64_t>(cursor_.step) * static_cast<int64_t>(kTicksPerSixteenth);
            cmds.push_back(cmd::SetPlayheadTick{seekTick, true});
        }
        return cmds;
    }

    if (bracketPrefix_ != 0)
    {
        const char p = bracketPrefix_;
        bracketPrefix_ = 0;
        const int count = consumeCountOrDefault(1);
        if (key.ch == 'p')
        {
            cmds.push_back(cmd::CyclePattern{(p == ']') ? count : -count});
            return cmds;
        }
        if (key.ch == 'c' && focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.channel += (p == ']') ? count : -count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == ']' || key.ch == '[')
        {
            const float sign = (key.ch == '[') ? -1.0f : 1.0f;
            cmds.push_back(cmd::NudgePan{currentTarget(), sign * 0.05f * static_cast<float>(count)});
            return cmds;
        }
        return cmds;
    }

    if (key.ctrl && (key.ch == 'w' || key.ch == 'W'))
    {
        ctrlWPending_ = true;
        return cmds;
    }

    // Toggle 2D pointer expression capture inside PLAY mode: Ctrl+E
    if (key.ctrl && (key.ch == 'e' || key.ch == 'E'))
    {
        const bool active = expression_.toggleCaptured();
        lastStatusMessage_ = active ? "Expression Capture: ON (Esc to release)" : "Expression Capture: OFF";
        return cmds;
    }

    // Toggle SPRING / LATCH release mode inside PLAY mode: Ctrl+L
    if (key.ctrl && (key.ch == 'l' || key.ch == 'L'))
    {
        expression_.toggleReleaseMode();
        lastStatusMessage_ = std::string("Expression Release: ")
            + expressionReleaseModeName(expression_.releaseMode());
        return cmds;
    }

    if (key.ctrl && (key.ch == 'r' || key.ch == 'R'))
    {
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack || focusedPane_ == FocusedPane::PianoRoll)
            cmds.push_back(cmd::ToggleMidiRecording{});
        else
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

    // Universal Ctrl-=/+/- /0 zoom shortcuts on timeline panes
    if (key.ctrl && (key.ch == '=' || key.ch == '+' || key.ch == '-' || key.ch == '0'))
    {
        const int count = consumeCountOrDefault(1);
        if (auto zcmd = handleZoomPrefixOrCtrl(key, count))
        {
            cmds.push_back(*zcmd);
            return cmds;
        }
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

    if (!key.ctrl && (key.ch == 'G' || (key.shift && key.ch == 'g')))
    {
        const bool hasCount = (pendingCount_ > 0);
        const int targetIdx = hasCount ? (pendingCount_ - 1) : -1;
        clearPendingCount();
        if (focusedPane_ == FocusedPane::ChannelRack)
            cursor_.channel = hasCount ? targetIdx : std::max(0, ctx.numChannels - 1);
        else if (focusedPane_ == FocusedPane::Playlist)
            cursor_.playlistTrack = hasCount ? targetIdx : (kMaxPlaylistTracks - 1);
        else if (focusedPane_ == FocusedPane::PianoRoll)
            cursor_.midiNote = hasCount ? targetIdx : 0;
        else if (focusedPane_ == FocusedPane::Browser)
            cursor_.browserIndex = hasCount ? targetIdx : std::max(0, ctx.browserItemCount - 1);
        else if (focusedPane_ == FocusedPane::Mixer)
            cursor_.fxSlot = hasCount ? targetIdx : (kMaxFxSlotsPerInsert - 1);
        clampCursor(ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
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
        if (focusedPane_ == FocusedPane::ChannelRack
            && ctx.channelShowsPianoRollPreview && ctx.channelShowsPianoRollPreview(cursor_.channel))
        {
            cmds.push_back(cmd::ShowStatusMessage{
                "Row shows Piano Roll preview — press Enter for Piano Roll or gv for Step View", false});
            return cmds;
        }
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
    if (!key.ctrl && key.ch == '?')
    {
        clearPendingCount();
        openHelp();
        cmds.push_back(cmd::OpenHelp{0});
        return cmds;
    }
    if (key.ch == ':')
    {
        clearPendingCount();
        mode_ = InputMode::CommandBar;
        commandBuffer_.clear();
        historyCursor_ = -1;
        commandDraft_.clear();
        return cmds;
    }

    const int64_t snap = std::max<int64_t>(1, ctx.gridSnapTicks);
    const int64_t plSnap = std::max<int64_t>(1, ctx.playlistSnapTicks);

    // Cycle persistent movement speed multiplier: 1x -> 4x -> 8x -> 12x -> 24x -> 1x
    if (!key.ctrl && !key.shift && !key.alt && key.ch == 'f')
    {
        clearPendingCount();
        cycleSpeedMultiplier();
        return cmds;
    }

    // Cycle persistent movement speed multiplier: 1x -> 4x -> 8x -> 12x -> 24x -> 1x
    if (!key.ctrl && !key.shift && !key.alt && key.ch == 'f')
    {
        clearPendingCount();
        cycleSpeedMultiplier();
        return cmds;
    }

    // Motions
    if (key.ch == 'h' || key.ch == 'l')
    {
        const int count = consumeCountOrDefault(1);
        const int spd = effectiveSpeedMultiplier(key);
        const int dir = (key.ch == 'l') ? 1 : -1;
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.step += dir * count;
        }
        else if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.noteTick += static_cast<int64_t>(dir) * static_cast<int64_t>(count) * static_cast<int64_t>(spd) * snap;
        }
        else if (focusedPane_ == FocusedPane::Playlist)
        {
            cursor_.playlistTick += static_cast<int64_t>(dir) * static_cast<int64_t>(count) * static_cast<int64_t>(spd) * plSnap;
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
            const int spd = effectiveSpeedMultiplier(key);
            const float delta = (key.ch == 'k' ? 0.5f : -0.5f) * static_cast<float>(count * spd);
            cmds.push_back(cmd::NudgeFaderDb{currentTarget(), delta});
        }
        return cmds;
    }

    // z-prefix zoom commands (zi/zo/z0/zf/zz)
    if (!key.ctrl && key.ch == 'z' && (focusedPane_ == FocusedPane::Playlist || focusedPane_ == FocusedPane::PianoRoll))
    {
        zPrefixPending_ = true;
        return cmds;
    }

    // Counted Ctrl-d / Ctrl-u coarse vertical / level jumps
    if (key.ctrl && (key.ch == 'd' || key.ch == 'u'))
    {
        const int count = consumeCountOrDefault(1);
        const int dir = (key.ch == 'd') ? 1 : -1;
        if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.midiNote -= dir * 12 * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::Browser)
        {
            const int halfPage = std::max(1, ctx.browserVisibleRows / 2);
            cursor_.browserIndex += dir * halfPage * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::ChannelRack)
        {
            const int halfPage = std::max(1, ctx.channelRackVisibleRows / 2);
            cursor_.channel += dir * halfPage * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::Mixer)
        {
            cmds.push_back(cmd::NudgeFaderDb{currentTarget(), static_cast<float>(-dir) * 6.0f * static_cast<float>(count)});
        }
        return cmds;
    }

    // Counted H / L mid-tier horizontal jumps
    if (!key.ctrl && (key.ch == 'H' || key.ch == 'L'))
    {
        const int count = consumeCountOrDefault(1);
        const int dir = (key.ch == 'L') ? 1 : -1;
        if (focusedPane_ == FocusedPane::Playlist)
        {
            cursor_.playlistTick = std::max<int64_t>(0, cursor_.playlistTick + static_cast<int64_t>(dir) * count * kTicksPerBar);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.noteTick = std::max<int64_t>(0, cursor_.noteTick + static_cast<int64_t>(dir) * count * kPpqn);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.step += dir * 16 * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
    }

    // Mixer specific Normal FX slot & level/pan shortcuts
    if (focusedPane_ == FocusedPane::Mixer)
    {
        if (!key.ctrl && !key.shift && key.ch == 'a')
        {
            clearPendingCount();
            cmds.push_back(cmd::OpenFuzzyPalette{FuzzyPaletteFilter::EffectsOnly});
            return cmds;
        }
        if (key.isEnter)
        {
            clearPendingCount();
            const bool occupied = ctx.isMixerFxSlotOccupied
                ? ctx.isMixerFxSlotOccupied(cursor_.mixerStrip, cursor_.fxSlot)
                : false;
            if (occupied)
                cmds.push_back(cmd::OpenPluginEditor{currentTarget(), cursor_.fxSlot});
            else
                cmds.push_back(cmd::OpenFuzzyPalette{FuzzyPaletteFilter::EffectsOnly});
            return cmds;
        }
        if (!key.ctrl && key.ch == 'r')
        {
            clearPendingCount();
            cmds.push_back(cmd::SetFaderDb{currentTarget(), 0.0f});
            return cmds;
        }
        if (!key.ctrl && key.ch == 'M')
        {
            clearPendingCount();
            cmds.push_back(cmd::SetFaderDb{currentTarget(), -60.0f});
            return cmds;
        }
        if (!key.ctrl && (key.ch == '<' || key.ch == '>'))
        {
            const int count = consumeCountOrDefault(1);
            const float delta = (key.ch == '>' ? 0.25f : -0.25f) * static_cast<float>(count);
            cmds.push_back(cmd::NudgePan{currentTarget(), delta});
            return cmds;
        }
        if (!key.ctrl && key.ch == 'C')
        {
            clearPendingCount();
            cmds.push_back(cmd::SetPan{currentTarget(), 0.0f});
            return cmds;
        }
        if (key.ctrl && (key.ch == 'j' || key.ch == 'k'))
        {
            clearPendingCount();
            cursor_.fxSlot += (key.ch == 'j') ? 1 : -1;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (!key.ctrl && key.ch == 'b')
        {
            clearPendingCount();
            cmds.push_back(cmd::ToggleFxBypass{currentTarget(), cursor_.fxSlot});
            return cmds;
        }
        if (!key.ctrl && key.ch == 'x')
        {
            clearPendingCount();
            cmds.push_back(cmd::RemoveFxPlugin{currentTarget(), cursor_.fxSlot});
            return cmds;
        }
        if (!key.ctrl && (key.ch == 'J' || key.ch == 'K'))
        {
            clearPendingCount();
            const int toSlot = std::clamp(cursor_.fxSlot + (key.ch == 'J' ? 1 : -1), 0, kMaxFxSlotsPerInsert - 1);
            if (toSlot != cursor_.fxSlot)
            {
                cmds.push_back(cmd::ReorderMixerFx{currentTarget(), cursor_.fxSlot, toSlot});
                cursor_.fxSlot = toSlot;
                cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                               cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            }
            return cmds;
        }
    }

    // Word motions (w/b/e musical tokens, W/B fixed grid chunks).
    // Placed after Mixer block so Mixer bare 'b' stays ToggleFxBypass.
    if (!key.ctrl && (key.ch == 'w' || key.ch == 'b' || key.ch == 'e' || key.ch == 'W' || key.ch == 'B'))
    {
        const int count = consumeCountOrDefault(1);
        applyWordMotion(key.ch, count, ctx);
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        return cmds;
    }

    // Channel Rack shortcut: 'a' opens Instrument plugin picker
    if (focusedPane_ == FocusedPane::ChannelRack && !key.ctrl && !key.shift && key.ch == 'a')
    {
        clearPendingCount();
        cmds.push_back(cmd::OpenFuzzyPalette{FuzzyPaletteFilter::InstrumentsOnly});
        return cmds;
    }

    // Playlist specific Normal operators
    if (focusedPane_ == FocusedPane::Playlist)
    {
        if (key.isEnter)
        {
            clearPendingCount();
            cmds.push_back(cmd::TogglePlaylistClip{cursor_.playlistTrack, cursor_.playlistTick, 0, -1});
            return cmds;
        }
        if (key.ch == 'x')
        {
            clearPendingCount();
            cmds.push_back(cmd::DeleteClipAtCursor{cursor_.playlistTrack, cursor_.playlistTick});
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
        if (key.ch == 'T' || (key.shift && key.ch == 't'))
        {
            clearPendingCount();
            cmds.push_back(cmd::TogglePlaylistStretchMode{});
            return cmds;
        }
        if (!key.ctrl && (key.ch == 't' || key.ch == 'r' || key.ch == 'M'))
        {
            clearPendingCount();
            if (ctx.findPlaylistClipAt)
            {
                if (auto target = ctx.findPlaylistClipAt(cursor_.playlistTrack, cursor_.playlistTick))
                {
                    if (key.ch == 't' && target->kind != PlaylistClipKind::Audio)
                    {
                        lastStatusMessage_ = "Grab-Stretch requires an Audio clip";
                        return cmds;
                    }
                    grabTarget_ = *target;
                    grabPreCursor_ = cursor_;
                    grabCurrentTrack_ = target->trackIndex;
                    grabCurrentStartTick_ = target->startTick;
                    grabCurrentEndTick_ = target->startTick + target->durationTicks;
                    grabCurrentStretchRatio_ = target->stretchRatio > 0.0f ? target->stretchRatio : 1.0f;
                    if (key.ch == 't')
                    {
                        grabKind_ = GrabKind::StretchEnd;
                        cursor_.playlistTick = grabCurrentEndTick_;
                    }
                    else if (key.ch == 'r')
                    {
                        grabKind_ = GrabKind::ResizeEnd;
                        cursor_.playlistTick = grabCurrentEndTick_;
                    }
                    else
                    {
                        grabKind_ = GrabKind::Move;
                    }
                    mode_ = InputMode::PlaylistGrab;
                    updateGrabStatusText();
                    cmds.push_back(cmd::BeginUndoTransaction{});
                    cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                                   cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
                    return cmds;
                }
            }
            return cmds;
        }
        if (key.ch == '{' || key.ch == '}')
        {
            const int count = consumeCountOrDefault(1);
            const int64_t delta = (key.ch == '}' ? 1 : -1) * static_cast<int64_t>(count) * plSnap;
            cmds.push_back(cmd::StretchPlaylistClip{cursor_.playlistTrack, cursor_.playlistTick, delta});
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
            cmds.push_back(cmd::DeleteNoteAtCursor{cursor_.channel, cursor_.noteTick, cursor_.midiNote});
            return cmds;
        }
        if (!key.ctrl && (key.ch == 'K' || key.ch == 'J'))
        {
            const int count = consumeCountOrDefault(1);
            const int semi = (key.ch == 'K') ? count : -count;
            cmds.push_back(cmd::TransposePianoRollRange{cursor_.channel, cursor_.noteTick, cursor_.noteTick,
                                                        cursor_.midiNote, cursor_.midiNote, semi});
            cursor_.midiNote = std::clamp(cursor_.midiNote + semi, 0, 127);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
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

    // FL-style fill presets: F = every 2 steps (hats), <count>F = every <count> steps.
    if (!key.ctrl && (key.ch == 'F' || (key.shift && key.ch == 'f')) &&
        focusedPane_ == FocusedPane::ChannelRack)
    {
        if (ctx.channelShowsPianoRollPreview && ctx.channelShowsPianoRollPreview(cursor_.channel))
        {
            clearPendingCount();
            cmds.push_back(cmd::ShowStatusMessage{
                "Row shows Piano Roll preview — press gv for Step View before filling steps", false});
            return cmds;
        }
        const int every = consumeCountOrDefault(2);
        cmds.push_back(cmd::FillChannelSteps{cursor_.channel, cursor_.channel, false, every, 0,
                                             StepFillMode::Replace, 0, -1});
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
    if (!key.ctrl && (key.ch == '[' || key.ch == ']'))
    {
        bracketPrefix_ = key.ch;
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
            cmds.push_back(cmd::DeleteNoteAtCursor{cursor_.channel, cursor_.noteTick, cursor_.midiNote});
            return cmds;
        }
        return cmds;
    }

    if (focusedPane_ == FocusedPane::Playlist)
    {
        const int64_t plSnap = std::max<int64_t>(kNoneSnapMicroStepTicks, ctx.playlistSnapTicks);
        if (key.ch == 'h' || key.ch == 'l')
        {
            cursor_.playlistTick += (key.ch == 'l' ? plSnap : -plSnap);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == 'j' || key.ch == 'k')
        {
            cursor_.playlistTrack += (key.ch == 'j' ? 1 : -1);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.isSpace || key.isEnter)
        {
            cmds.push_back(cmd::TogglePlaylistClip{cursor_.playlistTrack, cursor_.playlistTick, 0, -1});
            cursor_.playlistTick += plSnap;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == 'x')
        {
            cmds.push_back(cmd::DeleteClipAtCursor{cursor_.playlistTrack, cursor_.playlistTick});
            return cmds;
        }
        return cmds;
    }

    if (focusedPane_ != FocusedPane::ChannelRack)
        return cmds;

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

void ModalInputRouter::applyWordMotion(char key, int count, const GridContext& ctx)
{
    const int reps = std::max(1, count);
    const int64_t snap = std::max<int64_t>(1, ctx.gridSnapTicks);
    const int64_t plSnap = std::max<int64_t>(1, ctx.playlistSnapTicks);
    const int maxStep = std::max(0, ctx.patternLength - 1);
    const int64_t patEndTick = std::max<int64_t>(
        0,
        static_cast<int64_t>(std::max(1, ctx.patternLength)) * kTicksPerSixteenth - snap);

    for (int r = 0; r < reps; ++r)
    {
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            if (key == 'W')
            {
                cursor_.step += 4;
            }
            else if (key == 'B')
            {
                cursor_.step -= 4;
            }
            else if (key == 'w')
            {
                int next = -1;
                if (ctx.readStep)
                {
                    for (int s = cursor_.step + 1; s <= maxStep; ++s)
                    {
                        if (ctx.readStep(cursor_.channel, s))
                        {
                            next = s;
                            break;
                        }
                    }
                }
                cursor_.step = (next >= 0) ? next : ((cursor_.step / 4) + 1) * 4;
            }
            else if (key == 'b')
            {
                int prev = -1;
                if (ctx.readStep)
                {
                    for (int s = cursor_.step - 1; s >= 0; --s)
                    {
                        if (ctx.readStep(cursor_.channel, s))
                        {
                            prev = s;
                            break;
                        }
                    }
                }
                cursor_.step = (prev >= 0)
                    ? prev
                    : ((cursor_.step <= 0) ? 0 : ((cursor_.step - 1) / 4) * 4);
            }
            else if (key == 'e')
            {
                int target = -1;
                if (ctx.readStep)
                {
                    const bool curOn = ctx.readStep(cursor_.channel, cursor_.step);
                    const bool nextOn = (cursor_.step + 1 <= maxStep) && ctx.readStep(cursor_.channel, cursor_.step + 1);
                    if (curOn && nextOn)
                    {
                        int s = cursor_.step + 1;
                        while (s + 1 <= maxStep && ctx.readStep(cursor_.channel, s + 1))
                            ++s;
                        target = s;
                    }
                    else
                    {
                        int s = cursor_.step + 1;
                        while (s <= maxStep && !ctx.readStep(cursor_.channel, s))
                            ++s;
                        if (s <= maxStep)
                        {
                            while (s + 1 <= maxStep && ctx.readStep(cursor_.channel, s + 1))
                                ++s;
                            target = s;
                        }
                    }
                }
                if (target >= 0)
                {
                    cursor_.step = target;
                }
                else
                {
                    const int curBeatEnd = std::min(maxStep, ((cursor_.step / 4) + 1) * 4 - 1);
                    if (cursor_.step < curBeatEnd)
                        cursor_.step = curBeatEnd;
                    else
                        cursor_.step = std::min(maxStep, ((cursor_.step / 4) + 2) * 4 - 1);
                }
            }
        }
        else if (focusedPane_ == FocusedPane::PianoRoll)
        {
            if (key == 'W')
            {
                cursor_.noteTick += kTicksPerBar;
            }
            else if (key == 'B')
            {
                cursor_.noteTick -= kTicksPerBar;
            }
            else if (key == 'w')
            {
                if (auto tok = ctx.findPianoRollToken ? ctx.findPianoRollToken(cursor_.channel, cursor_.noteTick, +1, false) : std::nullopt)
                {
                    cursor_.noteTick = tok->first;
                    cursor_.midiNote = tok->second;
                }
                else
                {
                    cursor_.noteTick = std::min(patEndTick, ((cursor_.noteTick / kTicksPerBar) + 1) * kTicksPerBar);
                }
            }
            else if (key == 'b')
            {
                if (auto tok = ctx.findPianoRollToken ? ctx.findPianoRollToken(cursor_.channel, cursor_.noteTick, -1, false) : std::nullopt)
                {
                    cursor_.noteTick = tok->first;
                    cursor_.midiNote = tok->second;
                }
                else
                {
                    cursor_.noteTick = (cursor_.noteTick <= 0) ? 0 : ((cursor_.noteTick - 1) / kTicksPerBar) * kTicksPerBar;
                }
            }
            else if (key == 'e')
            {
                if (auto tok = ctx.findPianoRollToken ? ctx.findPianoRollToken(cursor_.channel, cursor_.noteTick, +1, true) : std::nullopt)
                {
                    cursor_.noteTick = tok->first;
                    cursor_.midiNote = tok->second;
                }
                else
                {
                    const int64_t curBarEnd = std::min(patEndTick, ((cursor_.noteTick / kTicksPerBar) + 1) * kTicksPerBar - snap);
                    if (cursor_.noteTick < curBarEnd)
                        cursor_.noteTick = curBarEnd;
                    else
                        cursor_.noteTick = std::min(patEndTick, ((cursor_.noteTick / kTicksPerBar) + 2) * kTicksPerBar - snap);
                }
            }
        }
        else if (focusedPane_ == FocusedPane::Playlist)
        {
            if (key == 'W')
            {
                cursor_.playlistTick += 4 * kTicksPerBar;
            }
            else if (key == 'B')
            {
                cursor_.playlistTick -= 4 * kTicksPerBar;
            }
            else if (key == 'w')
            {
                if (auto tok = ctx.findPlaylistClipToken ? ctx.findPlaylistClipToken(cursor_.playlistTrack, cursor_.playlistTick, +1, false) : std::nullopt)
                    cursor_.playlistTick = *tok;
                else
                    cursor_.playlistTick = ((cursor_.playlistTick / kTicksPerBar) + 1) * kTicksPerBar;
            }
            else if (key == 'b')
            {
                if (auto tok = ctx.findPlaylistClipToken ? ctx.findPlaylistClipToken(cursor_.playlistTrack, cursor_.playlistTick, -1, false) : std::nullopt)
                    cursor_.playlistTick = *tok;
                else
                    cursor_.playlistTick = (cursor_.playlistTick <= 0) ? 0 : ((cursor_.playlistTick - 1) / kTicksPerBar) * kTicksPerBar;
            }
            else if (key == 'e')
            {
                if (auto tok = ctx.findPlaylistClipToken ? ctx.findPlaylistClipToken(cursor_.playlistTrack, cursor_.playlistTick, +1, true) : std::nullopt)
                {
                    cursor_.playlistTick = *tok;
                }
                else
                {
                    const int64_t curBarEnd = ((cursor_.playlistTick / kTicksPerBar) + 1) * kTicksPerBar - plSnap;
                    if (cursor_.playlistTick < curBarEnd)
                        cursor_.playlistTick = curBarEnd;
                    else
                        cursor_.playlistTick = ((cursor_.playlistTick / kTicksPerBar) + 2) * kTicksPerBar - plSnap;
                }
            }
        }
        else if (focusedPane_ == FocusedPane::Browser)
        {
            if (key == 'w' || key == 'W')
                cursor_.browserIndex += 5;
            else if (key == 'b' || key == 'B')
                cursor_.browserIndex -= 5;
        }
        else if (focusedPane_ == FocusedPane::Mixer)
        {
            if (key == 'w' || key == 'W')
                cursor_.mixerStrip += 4;
            else if (key == 'B')
                cursor_.mixerStrip -= 4;
        }
        clampCursor(ctx);
    }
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

    if (zPrefixPending_)
    {
        zPrefixPending_ = false;
        const int count = consumeCountOrDefault(1);
        if (auto zcmd = handleZoomPrefixOrCtrl(key, count))
            cmds.push_back(*zcmd);
        return cmds;
    }

    if (gPrefixPending_)
    {
        gPrefixPending_ = false;
        clearPendingCount();
        if (key.ch == 's')
        {
            const int targetPane = (focusedPane_ == FocusedPane::PianoRoll) ? 1
                                 : (focusedPane_ == FocusedPane::Playlist) ? 2 : 0;
            cmds.push_back(cmd::SetGridSnap{GridSnap::Sixteenth, true, targetPane});
        }
        else if (key.ch == 'g')
        {
            if (focusedPane_ == FocusedPane::ChannelRack)
            {
                cursor_.channel = 0;
                clampCursor(ctx);
                visual_.endChannel = cursor_.channel;
            }
            else if (focusedPane_ == FocusedPane::Playlist)
            {
                cursor_.playlistTrack = 0;
                clampCursor(ctx);
                visual_.endPlaylistTrack = cursor_.playlistTrack;
            }
            else if (focusedPane_ == FocusedPane::PianoRoll)
            {
                cursor_.midiNote = 127;
                clampCursor(ctx);
                visual_.endMidiNote = cursor_.midiNote;
            }
            else if (focusedPane_ == FocusedPane::Browser)
            {
                cursor_.browserIndex = 0;
                clampCursor(ctx);
            }
            else if (focusedPane_ == FocusedPane::Mixer)
            {
                cursor_.fxSlot = 0;
                clampCursor(ctx);
            }
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        return cmds;
    }

    if (!key.ctrl && key.ch == 'g')
    {
        gPrefixPending_ = true;
        return cmds;
    }

    if (!key.ctrl && key.ch == 'z' && (focusedPane_ == FocusedPane::Playlist || focusedPane_ == FocusedPane::PianoRoll))
    {
        zPrefixPending_ = true;
        return cmds;
    }

    if (key.ctrl && (key.ch == '=' || key.ch == '+' || key.ch == '-' || key.ch == '0'))
    {
        const int count = consumeCountOrDefault(1);
        if (auto zcmd = handleZoomPrefixOrCtrl(key, count))
        {
            cmds.push_back(*zcmd);
            return cmds;
        }
    }

    if (key.ctrl && (key.ch == 'd' || key.ch == 'u'))
    {
        const int count = consumeCountOrDefault(1);
        const int dir = (key.ch == 'd') ? 1 : -1;
        if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.midiNote -= dir * 12 * count;
            clampCursor(ctx);
            visual_.endMidiNote = cursor_.midiNote;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::ChannelRack)
        {
            const int halfPage = std::max(1, ctx.channelRackVisibleRows / 2);
            cursor_.channel += dir * halfPage * count;
            clampCursor(ctx);
            visual_.endChannel = cursor_.channel;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::Browser)
        {
            const int halfPage = std::max(1, ctx.browserVisibleRows / 2);
            cursor_.browserIndex += dir * halfPage * count;
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
        }
        else if (focusedPane_ == FocusedPane::Mixer)
        {
            cmds.push_back(cmd::NudgeFaderDb{currentTarget(), static_cast<float>(-dir) * 6.0f * static_cast<float>(count)});
        }
        return cmds;
    }

    if (!key.ctrl && (key.ch == 'H' || key.ch == 'L'))
    {
        const int count = consumeCountOrDefault(1);
        const int dir = (key.ch == 'L') ? 1 : -1;
        if (focusedPane_ == FocusedPane::Playlist)
        {
            cursor_.playlistTick = std::max<int64_t>(0, cursor_.playlistTick + static_cast<int64_t>(dir) * count * kTicksPerBar);
            clampCursor(ctx);
            visual_.endPlaylistTick = cursor_.playlistTick;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (focusedPane_ == FocusedPane::PianoRoll)
        {
            cursor_.noteTick = std::max<int64_t>(0, cursor_.noteTick + static_cast<int64_t>(dir) * count * kPpqn);
            clampCursor(ctx);
            visual_.endTick = cursor_.noteTick;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (focusedPane_ == FocusedPane::ChannelRack)
        {
            cursor_.step += dir * 16 * count;
            clampCursor(ctx);
            visual_.endStep = cursor_.step;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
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

    // Cycle persistent movement speed multiplier: 1x -> 4x -> 8x -> 12x -> 24x -> 1x
    if (!key.ctrl && !key.shift && !key.alt && key.ch == 'f')
    {
        clearPendingCount();
        cycleSpeedMultiplier();
        return cmds;
    }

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

    if (!key.ctrl && (key.ch == 'w' || key.ch == 'b' || key.ch == 'e' || key.ch == 'W' || key.ch == 'B'))
    {
        if (!(focusedPane_ == FocusedPane::Mixer && key.ch == 'b'))
        {
            const int count = consumeCountOrDefault(1);
            applyWordMotion(key.ch, count, ctx);
            visual_.endChannel = cursor_.channel;
            visual_.endStep = cursor_.step;
            visual_.endTick = cursor_.noteTick;
            visual_.endMidiNote = cursor_.midiNote;
            visual_.endPlaylistTrack = cursor_.playlistTrack;
            visual_.endPlaylistTick = cursor_.playlistTick;
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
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
            const int spd = effectiveSpeedMultiplier(key);
            if (key.ch == 'h') cursor_.playlistTick -= static_cast<int64_t>(count) * spd * plSnap;
            if (key.ch == 'l') cursor_.playlistTick += static_cast<int64_t>(count) * spd * plSnap;
            if (key.ch == 'j') cursor_.playlistTrack += count * spd;
            if (key.ch == 'k') cursor_.playlistTrack -= count * spd;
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
            const int count = consumeCountOrDefault(1);
            const int semi = ((key.ch == 'k' || key.ch == 'K') ? 12 : -12) * count;
            cmds.push_back(cmd::TransposePianoRollRange{cursor_.channel, minT, maxT, minN, maxN, semi});
            visual_.anchorMidiNote = std::clamp(visual_.anchorMidiNote + semi, 0, 127);
            visual_.endMidiNote = std::clamp(visual_.endMidiNote + semi, 0, 127);
            cursor_.midiNote = std::clamp(cursor_.midiNote + semi, 0, 127);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (key.ch == 'K' || key.ch == 'J')
        {
            const int count = consumeCountOrDefault(1);
            const int semi = (key.ch == 'K') ? count : -count;
            cmds.push_back(cmd::TransposePianoRollRange{cursor_.channel, minT, maxT, minN, maxN, semi});
            visual_.anchorMidiNote = std::clamp(visual_.anchorMidiNote + semi, 0, 127);
            visual_.endMidiNote = std::clamp(visual_.endMidiNote + semi, 0, 127);
            cursor_.midiNote = std::clamp(cursor_.midiNote + semi, 0, 127);
            clampCursor(ctx);
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        if (!key.ctrl && (key.ch == '-' || key.ch == '=' || key.ch == '+'))
        {
            const int count = consumeCountOrDefault(1);
            const float delta = (key.ch == '-' ? -0.05f : 0.05f) * static_cast<float>(count);
            cmds.push_back(cmd::NudgePianoRollVelocityRange{cursor_.channel, minT, maxT, minN, maxN, delta});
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

    // VISUAL F: fill each selected channel in range, hits start at the
    // selection's first step; stays in Visual like </> resize operators.
    if (!key.ctrl && (key.ch == 'F' || (key.shift && key.ch == 'f')))
    {
        const int every = consumeCountOrDefault(2);
        cmds.push_back(cmd::FillChannelSteps{minCh, maxCh, false, every, 0,
                                             StepFillMode::Replace, minSt, maxSt});
        return cmds;
    }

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

void ModalInputRouter::releaseActiveQwertyNotes(std::vector<ProjectCommand>& outCmds)
{
    for (const auto& [k, midiNote] : activeQwertyNotes_)
    {
        (void)k;
        outCmds.push_back(cmd::TriggerLiveNote{cursor_.channel, midiNote, 0.0f, false});
    }
    activeQwertyNotes_.clear();
}

void ModalInputRouter::togglePlayQwerty(std::vector<ProjectCommand>& outCmds)
{
    clearPendingCount();
    ctrlWPending_ = false;
    gPrefixPending_ = false;
    zPrefixPending_ = false;
    bracketPrefix_ = 0;
    visual_.active = false;

    if (mode_ == InputMode::PlayQwerty)
    {
        activeQwertyNotes_.clear();
        expression_.forceRelease();
        mode_ = InputMode::Normal;
        outCmds.push_back(cmd::AllNotesOff{});
        lastStatusMessage_ = "QWERTY Piano: OFF";
    }
    else
    {
        if (mode_ == InputMode::PlaylistGrab)
        {
            cursor_ = grabPreCursor_;
            grabStatusText_.clear();
            outCmds.push_back(cmd::CancelUndoTransaction{});
        }
        mode_ = InputMode::PlayQwerty;
        lastStatusMessage_ = "QWERTY Piano: ON";
    }
}

void ModalInputRouter::applyQwertyConfig(const cmd::ConfigureQwertyPiano& cfg, std::vector<ProjectCommand>& outCmds)
{
    bool mappingChanged = false;
    if (cfg.baseOctave.has_value())
    {
        const int nextOct = std::clamp(*cfg.baseOctave, 0, 8);
        if (nextOct != qwertyConfig_.baseOctave)
        {
            mappingChanged = true;
            qwertyConfig_.baseOctave = nextOct;
        }
    }
    if (cfg.velocity.has_value())
    {
        qwertyConfig_.velocity = std::clamp(*cfg.velocity, 10, 127);
    }
    if (cfg.scale.has_value())
    {
        if (*cfg.scale != qwertyConfig_.scale)
        {
            mappingChanged = true;
            qwertyConfig_.scale = *cfg.scale;
        }
    }
    if (cfg.rootNote.has_value())
    {
        const int nextRoot = ((*cfg.rootNote % 12) + 12) % 12;
        if (nextRoot != qwertyConfig_.rootNote)
        {
            mappingChanged = true;
            qwertyConfig_.rootNote = nextRoot;
        }
    }
    if (cfg.cycleScale)
    {
        mappingChanged = true;
        qwertyConfig_.scale = static_cast<QwertyScale>(
            (static_cast<int>(qwertyConfig_.scale) + 1) % kQwertyScaleCount);
    }
    if (cfg.cycleRoot)
    {
        mappingChanged = true;
        qwertyConfig_.rootNote = (qwertyConfig_.rootNote + 1) % 12;
    }

    if (mappingChanged && !activeQwertyNotes_.empty())
        releaseActiveQwertyNotes(outCmds);

    lastStatusMessage_ = qwertyConfig_.formatStatusBadge(false);
}

std::vector<ProjectCommand> ModalInputRouter::handlePlayQwerty(const KeyInput& key)
{
    std::vector<ProjectCommand> cmds;

    if (key.isKeyUp)
    {
        const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(key.ch)));
        const auto it = activeQwertyNotes_.find(lower);
        if (it != activeQwertyNotes_.end())
        {
            const int midiNote = it->second;
            activeQwertyNotes_.erase(it);
            cmds.push_back(cmd::TriggerLiveNote{cursor_.channel, midiNote, 0.0f, false});
            return cmds;
        }
        const int fallbackMidi = qwertyConfig_.mapKeyToMidiNote(key.ch);
        if (fallbackMidi >= 0)
            cmds.push_back(cmd::TriggerLiveNote{cursor_.channel, fallbackMidi, 0.0f, false});
        return cmds;
    }

    if (key.isSpace)
    {
        if (key.ctrl)
            cmds.push_back(cmd::TogglePause{});
        else
            cmds.push_back(cmd::TogglePlay{});
        return cmds;
    }

    // Toggle 2D pointer expression capture inside PLAY mode: Ctrl+E
    if (key.ctrl && (key.ch == 'e' || key.ch == 'E'))
    {
        const bool active = expression_.toggleCaptured();
        lastStatusMessage_ = active ? "Expression Capture: ON (Esc to release)" : "Expression Capture: OFF";
        return cmds;
    }

    // Toggle SPRING / LATCH release mode inside PLAY mode: Ctrl+L
    if (key.ctrl && (key.ch == 'l' || key.ch == 'L'))
    {
        expression_.toggleReleaseMode();
        lastStatusMessage_ = std::string("Expression Release: ")
            + expressionReleaseModeName(expression_.releaseMode());
        return cmds;
    }

    if (key.ctrl && (key.ch == 'r' || key.ch == 'R'))
    {
        cmds.push_back(cmd::ToggleMidiRecording{});
        return cmds;
    }

    // Octave shift: [ / Left (and z in Chromatic) = down, ] / Right (and x in Chromatic) = up
    // (release held notes cleanly first)
    const char lowerCh = static_cast<char>(std::tolower(static_cast<unsigned char>(key.ch)));
    const bool isChromaticOctDown = !key.ctrl && !key.alt
        && qwertyConfig_.scale == QwertyScale::Chromatic && lowerCh == 'z';
    const bool isChromaticOctUp = !key.ctrl && !key.alt
        && qwertyConfig_.scale == QwertyScale::Chromatic && lowerCh == 'x';
    if (key.isLeft || (!key.ctrl && !key.alt && key.ch == '[') || isChromaticOctDown)
    {
        if (qwertyConfig_.baseOctave > 0)
        {
            releaseActiveQwertyNotes(cmds);
            --qwertyConfig_.baseOctave;
        }
        return cmds;
    }
    if (key.isRight || (!key.ctrl && !key.alt && key.ch == ']') || isChromaticOctUp)
    {
        if (qwertyConfig_.baseOctave < 8)
        {
            releaseActiveQwertyNotes(cmds);
            ++qwertyConfig_.baseOctave;
        }
        return cmds;
    }

    // Velocity step: Up / = / + = +10, Down / - = -10 (clamped [10, 127])
    if (key.isUp || (!key.ctrl && !key.alt && (key.ch == '=' || key.ch == '+')))
    {
        qwertyConfig_.velocity = std::min(127, qwertyConfig_.velocity + 10);
        return cmds;
    }
    if (key.isDown || (!key.ctrl && !key.alt && key.ch == '-'))
    {
        qwertyConfig_.velocity = std::max(10, qwertyConfig_.velocity - 10);
        return cmds;
    }

    // Scale / Root cycle: Tab cycles scale preset, Shift+Tab cycles root note
    if (key.isTab)
    {
        releaseActiveQwertyNotes(cmds);
        if (key.shift)
            qwertyConfig_.rootNote = (qwertyConfig_.rootNote + 1) % 12;
        else
            qwertyConfig_.scale = static_cast<QwertyScale>(
                (static_cast<int>(qwertyConfig_.scale) + 1) % kQwertyScaleCount);
        return cmds;
    }

    if (key.ctrl || key.alt)
        return cmds;

    const int midiNote = qwertyConfig_.mapKeyToMidiNote(key.ch);
    if (midiNote >= 0)
    {
        const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(key.ch)));
        activeQwertyNotes_[lower] = midiNote;
        qwertyConfig_.lastMidiNote = midiNote;
        cmds.push_back(cmd::TriggerLiveNote{
            cursor_.channel, midiNote, qwertyConfig_.normalizedVelocity(), true});
    }
    return cmds;
}

std::vector<ProjectCommand> ModalInputRouter::handleCommandBar(const KeyInput& key)
{
    std::vector<ProjectCommand> cmds;

    if (key.isUp)
    {
        if (commandHistory_.empty())
            return cmds;
        if (historyCursor_ == -1)
        {
            commandDraft_ = commandBuffer_;
            historyCursor_ = static_cast<int>(commandHistory_.size()) - 1;
        }
        else if (historyCursor_ > 0)
        {
            --historyCursor_;
        }
        commandBuffer_ = commandHistory_[static_cast<std::size_t>(historyCursor_)];
        return cmds;
    }

    if (key.isDown)
    {
        if (historyCursor_ == -1)
            return cmds;
        ++historyCursor_;
        if (historyCursor_ >= static_cast<int>(commandHistory_.size()))
        {
            historyCursor_ = -1;
            commandBuffer_ = commandDraft_;
        }
        else
        {
            commandBuffer_ = commandHistory_[static_cast<std::size_t>(historyCursor_)];
        }
        return cmds;
    }

    if (key.ctrl)
    {
        if (key.ch == 'u' || key.ch == 'U')
        {
            commandBuffer_.clear();
            historyCursor_ = -1;
        }
        else if (key.ch == 'w' || key.ch == 'W')
        {
            deletePreviousWord(commandBuffer_);
            historyCursor_ = -1;
        }
        return cmds;
    }

    if (key.isBackspace)
    {
        if (!commandBuffer_.empty())
        {
            commandBuffer_.pop_back();
            historyCursor_ = -1;
        }
        return cmds;
    }

    if (key.isEnter)
    {
        const std::string trimmedEntry(trimAsciiWhitespace(commandBuffer_));
        if (!trimmedEntry.empty())
        {
            if (commandHistory_.empty() || commandHistory_.back() != trimmedEntry)
            {
                if (commandHistory_.size() >= kMaxCommandHistory)
                    commandHistory_.erase(commandHistory_.begin());
                commandHistory_.push_back(trimmedEntry);
            }
        }
        const ParseResult res = CommandParser::parse(commandBuffer_);
        commandBuffer_.clear();
        commandDraft_.clear();
        historyCursor_ = -1;
        mode_ = InputMode::Normal;
        if (res.ok())
        {
            if (!trimmedEntry.empty())
                Logger::instance().logInfo("cmd", "Ex command: :" + trimmedEntry);
            lastStatusMessage_.clear();
            if (const auto* pick = std::get_if<cmd::OpenSamplePicker>(&*res.command))
            {
                const int targetCh = pick->useFocusedChannel ? cursor_.channel : pick->targetChannel;
                const bool forPlaylist = pick->forPlaylist || (pick->useFocusedChannel && focusedPane_ == FocusedPane::Playlist);
                const int plTrk = pick->forPlaylist ? pick->playlistTrack : cursor_.playlistTrack;
                const int64_t plTick = pick->forPlaylist ? pick->playlistTick : cursor_.playlistTick;
                if (pick->openOsDialog)
                {
                    cmds.push_back(cmd::OpenFileDialog{targetCh, false, forPlaylist, plTrk, plTick});
                }
                else
                {
                    mode_ = InputMode::SamplePicker;
                    samplePickerQuery_.clear();
                    cmds.push_back(cmd::OpenSamplePicker{targetCh, false, false, forPlaylist, plTrk, plTick});
                }
            }
            else
            {
                cmds.push_back(*res.command);
            }
        }
        else
        {
            if (!trimmedEntry.empty())
                Logger::instance().logWarn("cmd", "Ex parse error for ':" + trimmedEntry + "': " + res.error);
            lastStatusMessage_ = res.error;
            cmds.push_back(cmd::ShowStatusMessage{res.error, true});
        }
        return cmds;
    }

    if (key.ch >= 32 && key.ch < 127)
    {
        commandBuffer_.push_back(key.ch);
        historyCursor_ = -1;
    }

    return cmds;
}

std::vector<ProjectCommand> ModalInputRouter::handleFuzzyPalette(const KeyInput& key)
{
    std::vector<ProjectCommand> cmds;
    if (key.ctrl)
    {
        if (key.ch == 'u' || key.ch == 'U')
            fuzzyQuery_.clear();
        else if (key.ch == 'w' || key.ch == 'W')
            deletePreviousWord(fuzzyQuery_);
        return cmds;
    }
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
    if (key.ch >= 32 && key.ch < 127)
    {
        fuzzyQuery_.push_back(key.ch);
    }
    return cmds;
}

std::vector<ProjectCommand> ModalInputRouter::handleSamplePicker(const KeyInput& key)
{
    std::vector<ProjectCommand> cmds;
    if (key.ctrl)
    {
        if (key.ch == 'o' || key.ch == 'O')
            cmds.push_back(cmd::OpenFileDialog{cursor_.channel, false});
        else if (key.ch == 'u' || key.ch == 'U')
            samplePickerQuery_.clear();
        else if (key.ch == 'w' || key.ch == 'W')
            deletePreviousWord(samplePickerQuery_);
        return cmds;
    }
    if (key.isBackspace)
    {
        if (!samplePickerQuery_.empty())
            samplePickerQuery_.pop_back();
        return cmds;
    }
    if (key.isEnter)
    {
        samplePickerQuery_.clear();
        mode_ = InputMode::Normal;
        cmds.push_back(cmd::StopAudition{});
        return cmds;
    }
    if (key.isSpace || (key.ch >= 32 && key.ch < 127))
    {
        samplePickerQuery_.push_back(key.isSpace ? ' ' : key.ch);
    }
    return cmds;
}

void ModalInputRouter::cycleSpeedMultiplier() noexcept
{
    switch (speedMultiplier_)
    {
        case 1:  speedMultiplier_ = 4;  break;
        case 4:  speedMultiplier_ = 8;  break;
        case 8:  speedMultiplier_ = 12; break;
        case 12: speedMultiplier_ = 24; break;
        default: speedMultiplier_ = 1;  break;
    }
    lastStatusMessage_ = "Speed: " + std::to_string(speedMultiplier_) + "x";
}

std::vector<ProjectCommand> ModalInputRouter::handlePlaylistGrab(const KeyInput& key, const GridContext& ctx)
{
    std::vector<ProjectCommand> cmds;
    if (!key.ctrl && !key.shift && !key.alt && key.ch == 'f')
    {
        clearPendingCount();
        cycleSpeedMultiplier();
        return cmds;
    }
    const int64_t plSnap = std::max<int64_t>(kNoneSnapMicroStepTicks, ctx.playlistSnapTicks) * effectiveSpeedMultiplier(key);

    if (key.isEnter)
    {
        clearPendingCount();
        gPrefixPending_ = false;
        mode_ = InputMode::Normal;
        grabStatusText_.clear();
        cmds.push_back(cmd::CommitUndoTransaction{});
        return cmds;
    }

    if (gPrefixPending_)
    {
        gPrefixPending_ = false;
        clearPendingCount();
        if (key.ch == 's')
        {
            cmds.push_back(cmd::SetGridSnap{GridSnap::Sixteenth, true, 2});
            return cmds;
        }
        if (key.ch == 'g' && grabKind_ == GrabKind::Move)
        {
            grabCurrentTrack_ = 0;
            cursor_.playlistTrack = 0;
            clampCursor(ctx);
            updateGrabStatusText();
            cmds.push_back(cmd::MovePlaylistClip{grabTarget_.clipId, grabCurrentTrack_, grabCurrentStartTick_});
            cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                           cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
            return cmds;
        }
        return cmds;
    }

    if (!key.ctrl && key.ch == 'g')
    {
        gPrefixPending_ = true;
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

    // Live Trim <-> Stretch toggle on Audio clips
    if (!key.ctrl && key.ch == 'T' && grabKind_ != GrabKind::Move && grabTarget_.kind == PlaylistClipKind::Audio)
    {
        clearPendingCount();
        grabKind_ = (grabKind_ == GrabKind::ResizeEnd) ? GrabKind::StretchEnd : GrabKind::ResizeEnd;
        const int64_t newDur = std::max<int64_t>(kNoneSnapMicroStepTicks, grabCurrentEndTick_ - grabCurrentStartTick_);
        const double baseDur = static_cast<double>(std::max<int64_t>(kNoneSnapMicroStepTicks, grabTarget_.durationTicks));
        const double baseRatio = grabTarget_.stretchRatio > 0.0f ? static_cast<double>(grabTarget_.stretchRatio) : 1.0;
        grabCurrentStretchRatio_ = (grabKind_ == GrabKind::StretchEnd)
            ? static_cast<float>(std::clamp(baseRatio * (static_cast<double>(newDur) / baseDur), 0.25, 4.0))
            : static_cast<float>(baseRatio);
        updateGrabStatusText();
        cmds.push_back(cmd::ResizeOrStretchPlaylistClipById{grabTarget_.clipId, newDur, grabKind_ == GrabKind::StretchEnd});
        return cmds;
    }

    const int count = consumeCountOrDefault(1);
    bool changed = false;

    if (key.ch == 'h' || key.ch == 'l')
    {
        const int64_t delta = (key.ch == 'l' ? 1 : -1) * static_cast<int64_t>(count) * plSnap;
        if (grabKind_ == GrabKind::Move)
        {
            grabCurrentStartTick_ = std::max<int64_t>(0, grabCurrentStartTick_ + delta);
            grabCurrentEndTick_ = grabCurrentStartTick_ + grabTarget_.durationTicks;
            cursor_.playlistTick = grabCurrentStartTick_;
        }
        else
        {
            grabCurrentEndTick_ = std::max<int64_t>(grabCurrentStartTick_ + kNoneSnapMicroStepTicks, grabCurrentEndTick_ + delta);
            cursor_.playlistTick = grabCurrentEndTick_;
        }
        changed = true;
    }
    else if (key.ch == 'H' || key.ch == 'L')
    {
        const int64_t delta = (key.ch == 'L' ? 1 : -1) * static_cast<int64_t>(count) * kTicksPerBar;
        if (grabKind_ == GrabKind::Move)
        {
            grabCurrentStartTick_ = std::max<int64_t>(0, grabCurrentStartTick_ + delta);
            grabCurrentEndTick_ = grabCurrentStartTick_ + grabTarget_.durationTicks;
            cursor_.playlistTick = grabCurrentStartTick_;
        }
        else
        {
            grabCurrentEndTick_ = std::max<int64_t>(grabCurrentStartTick_ + kNoneSnapMicroStepTicks, grabCurrentEndTick_ + delta);
            cursor_.playlistTick = grabCurrentEndTick_;
        }
        changed = true;
    }
    else if (key.ch == 'w' || key.ch == 'b' || key.ch == 'e' || key.ch == 'W' || key.ch == 'B')
    {
        applyWordMotion(key.ch, count, ctx);
        if (grabKind_ == GrabKind::Move)
        {
            grabCurrentStartTick_ = std::max<int64_t>(0, cursor_.playlistTick);
            grabCurrentEndTick_ = grabCurrentStartTick_ + grabTarget_.durationTicks;
        }
        else
        {
            grabCurrentEndTick_ = std::max<int64_t>(grabCurrentStartTick_ + kNoneSnapMicroStepTicks, cursor_.playlistTick);
            cursor_.playlistTick = grabCurrentEndTick_;
        }
        changed = true;
    }
    else if (key.ch == '0' || key.ch == '^')
    {
        if (grabKind_ == GrabKind::Move)
        {
            grabCurrentStartTick_ = 0;
            grabCurrentEndTick_ = grabTarget_.durationTicks;
            cursor_.playlistTick = 0;
        }
        else
        {
            grabCurrentEndTick_ = grabCurrentStartTick_ + plSnap;
            cursor_.playlistTick = grabCurrentEndTick_;
        }
        changed = true;
    }
    else if (key.ch == '$')
    {
        const int64_t endTick = std::max<int64_t>(plSnap, ctx.songEndTick);
        if (grabKind_ == GrabKind::Move)
        {
            grabCurrentStartTick_ = std::max<int64_t>(0, endTick - grabTarget_.durationTicks);
            grabCurrentEndTick_ = grabCurrentStartTick_ + grabTarget_.durationTicks;
            cursor_.playlistTick = grabCurrentStartTick_;
        }
        else
        {
            grabCurrentEndTick_ = std::max<int64_t>(grabCurrentStartTick_ + kNoneSnapMicroStepTicks, endTick);
            cursor_.playlistTick = grabCurrentEndTick_;
        }
        changed = true;
    }
    else if (grabKind_ == GrabKind::Move && (key.ch == 'j' || key.ch == 'k'))
    {
        grabCurrentTrack_ = std::clamp(grabCurrentTrack_ + (key.ch == 'j' ? count : -count), 0, kMaxPlaylistTracks - 1);
        cursor_.playlistTrack = grabCurrentTrack_;
        changed = true;
    }
    else if (grabKind_ == GrabKind::Move && key.ch == 'G')
    {
        grabCurrentTrack_ = kMaxPlaylistTracks - 1;
        cursor_.playlistTrack = grabCurrentTrack_;
        changed = true;
    }

    if (changed)
    {
        clampCursor(ctx);
        if (grabKind_ == GrabKind::Move)
        {
            cmds.push_back(cmd::MovePlaylistClip{grabTarget_.clipId, grabCurrentTrack_, grabCurrentStartTick_});
        }
        else
        {
            const int64_t newDur = std::max<int64_t>(kNoneSnapMicroStepTicks, grabCurrentEndTick_ - grabCurrentStartTick_);
            const double baseDur = static_cast<double>(std::max<int64_t>(kNoneSnapMicroStepTicks, grabTarget_.durationTicks));
            const double baseRatio = grabTarget_.stretchRatio > 0.0f ? static_cast<double>(grabTarget_.stretchRatio) : 1.0;
            if (grabKind_ == GrabKind::StretchEnd)
                grabCurrentStretchRatio_ = static_cast<float>(std::clamp(baseRatio * (static_cast<double>(newDur) / baseDur), 0.25, 4.0));
            cmds.push_back(cmd::ResizeOrStretchPlaylistClipById{grabTarget_.clipId, newDur, grabKind_ == GrabKind::StretchEnd});
        }
        updateGrabStatusText();
        cmds.push_back(cmd::MoveCursor{focusedPane_, cursor_.channel, cursor_.step, cursor_.mixerStrip,
                                       cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex});
    }
    return cmds;
}

} // namespace leeos
