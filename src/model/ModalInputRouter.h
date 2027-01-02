#pragma once

#include "ProjectCommand.h"
#include "ExpressionController.h"
#include "PianoRoll.h"
#include "QwertyPiano.h"

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace leeos
{

class HeldKeyTracker
{
public:
    bool onKeyDown(int keyCode, char ch)
    {
        for (const auto& entry : held_)
        {
            if (entry.first == keyCode)
                return false;
        }
        held_.emplace_back(keyCode, ch);
        return true;
    }

    std::vector<std::pair<int, char>> pollReleased(const std::function<bool(int)>& isDownFn)
    {
        std::vector<std::pair<int, char>> released;
        if (!isDownFn)
            return released;

        std::vector<std::pair<int, char>> stillHeld;
        stillHeld.reserve(held_.size());
        for (const auto& entry : held_)
        {
            if (isDownFn(entry.first))
                stillHeld.push_back(entry);
            else
                released.push_back(entry);
        }
        held_ = std::move(stillHeld);
        return released;
    }

    void clear() noexcept { held_.clear(); }
    bool isHeld(int keyCode) const noexcept
    {
        for (const auto& entry : held_)
        {
            if (entry.first == keyCode)
                return true;
        }
        return false;
    }
    size_t size() const noexcept { return held_.size(); }

private:
    std::vector<std::pair<int, char>> held_;
};

std::string sanitizeClipboardText(std::string_view raw, bool quoteIfSpaces = false);

struct PlaylistGrabTarget
{
    uint32_t clipId = 0;
    PlaylistClipKind kind = PlaylistClipKind::Pattern;
    int trackIndex = 0;
    int64_t startTick = 0;
    int64_t durationTicks = kTicksPerBar;
    float stretchRatio = 1.0f;
};

struct GridContext
{
    int numChannels = 1;
    int patternLength = 16;
    std::function<bool(int ch, int step)> readStep;
    std::function<bool(int ch, int64_t tick, int midiNote)> hasPianoRollNote;

    // Phase 2/3 optional context (defaults preserve Phase 1/2 behavior identically)
    bool pianoRollVisible = false;
    bool browserVisible = false;
    bool playlistVisible = false;
    bool playlistStretchMode = false;
    int64_t gridSnapTicks = 240; // 1/16th note at 960 PPQN
    int64_t playlistSnapTicks = kTicksPerBar;
    int64_t songEndTick = kTicksPerBar;
    int browserItemCount = 0;
    int browserVisibleRows = 16;
    int channelRackVisibleRows = 16;
    std::function<bool(int ch)> channelShowsPianoRollPreview;
    std::function<PianoRollYankBuffer(int ch, int64_t minTick, int64_t maxTick, int minNote, int maxNote)> yankPianoRollNotes;
    std::function<PlaylistYankBuffer(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick)> yankPlaylistClips;
    std::function<std::optional<std::pair<int64_t, int>>(int ch, int64_t tick, int dir, bool toEnd)> findPianoRollToken;
    std::function<std::optional<int64_t>(int track, int64_t tick, int dir, bool toEnd)> findPlaylistClipToken;
    std::function<std::optional<PlaylistGrabTarget>(int track, int64_t tick)> findPlaylistClipAt;
    std::function<bool(int mixerStrip, int fxSlot)> isMixerFxSlotOccupied;
};

class ModalInputRouter
{
public:
    std::vector<ProjectCommand> handleKey(const KeyInput& key, const GridContext& ctx);

    void syncFocusAndCursor(FocusedPane pane, CursorPos cursor, const GridContext& ctx) noexcept;
    void resnapCursorToGrid(FocusedPane pane, GridSnap newSnap, const GridContext& ctx) noexcept;

    InputMode mode() const noexcept { return mode_; }
    FocusedPane focusedPane() const noexcept { return focusedPane_; }
    CursorPos cursor() const noexcept { return cursor_; }
    const VisualSelection& visualSelection() const noexcept { return visual_; }
    const std::string& pendingCountString() const noexcept { return pendingCountStr_; }
    const std::string& commandBuffer() const noexcept { return commandBuffer_; }
    const std::string& fuzzyQuery() const noexcept { return fuzzyQuery_; }
    const std::string& samplePickerQuery() const noexcept { return samplePickerQuery_; }
    const std::string& lastStatusMessage() const noexcept { return lastStatusMessage_; }
    const YankBuffer& yankBuffer() const noexcept { return yankBuffer_; }
    const PianoRollYankBuffer& pianoRollYankBuffer() const noexcept { return prYankBuffer_; }
    const PlaylistYankBuffer& playlistYankBuffer() const noexcept { return plYankBuffer_; }
    bool ctrlWPending() const noexcept { return ctrlWPending_; }
    bool gPrefixPending() const noexcept { return gPrefixPending_; }
    bool zPrefixPending() const noexcept { return zPrefixPending_; }
    char bracketPrefix() const noexcept { return bracketPrefix_; }
    GrabKind grabKind() const noexcept { return grabKind_; }
    const std::string& grabStatusText() const noexcept { return grabStatusText_; }
    int speedMultiplier() const noexcept { return speedMultiplier_; }
    int effectiveSpeedMultiplier(const KeyInput& key) const noexcept
    {
        return key.alt ? std::max(4, speedMultiplier_) : speedMultiplier_;
    }
    std::string pendingOperatorString() const
    {
        if (ctrlWPending_) return "Ctrl-w";
        if (gPrefixPending_) return "g";
        if (zPrefixPending_) return "z";
        if (bracketPrefix_ != 0) return std::string(1, bracketPrefix_);
        return {};
    }

    void openCommandBarWithText(std::string_view text)
    {
        mode_ = InputMode::CommandBar;
        clearPendingCount();
        ctrlWPending_ = false;
        gPrefixPending_ = false;
        zPrefixPending_ = false;
        bracketPrefix_ = 0;
        visual_.active = false;
        commandBuffer_.assign(text);
    }

    void pasteText(std::string_view rawText);

    void openSamplePicker() noexcept
    {
        mode_ = InputMode::SamplePicker;
        samplePickerQuery_.clear();
    }

    void closeSamplePicker() noexcept
    {
        if (mode_ == InputMode::SamplePicker)
        {
            mode_ = InputMode::Normal;
            samplePickerQuery_.clear();
        }
    }

    void closeFuzzyPalette() noexcept
    {
        if (mode_ == InputMode::FuzzyPalette)
        {
            mode_ = InputMode::Normal;
            fuzzyQuery_.clear();
        }
    }

    void openPathsManager() noexcept
    {
        mode_ = InputMode::PathsManager;
        clearPendingCount();
        ctrlWPending_ = false;
        gPrefixPending_ = false;
        bracketPrefix_ = 0;
        visual_.active = false;
    }

    void closePathsManager() noexcept
    {
        if (mode_ == InputMode::PathsManager)
            mode_ = InputMode::Normal;
    }

    void openHelp() noexcept
    {
        if (mode_ != InputMode::Help)
            helpReturnMode_ = mode_;
        mode_ = InputMode::Help;
        clearPendingCount();
        ctrlWPending_ = false;
        gPrefixPending_ = false;
        zPrefixPending_ = false;
        bracketPrefix_ = 0;
        // visual_ intentionally preserved: closing help restores the exact
        // prior mode, including an active VISUAL selection opened via F1.
    }

    void closeHelp() noexcept
    {
        if (mode_ == InputMode::Help)
            mode_ = (helpReturnMode_ == InputMode::Help) ? InputMode::Normal : helpReturnMode_;
    }

    void openExitConfirm() noexcept
    {
        mode_ = InputMode::ExitConfirm;
        clearPendingCount();
        ctrlWPending_ = false;
        gPrefixPending_ = false;
        zPrefixPending_ = false;
        bracketPrefix_ = 0;
        visual_.active = false;
    }

    void closeExitConfirm() noexcept
    {
        if (mode_ == InputMode::ExitConfirm)
            mode_ = InputMode::Normal;
    }

    InputMode helpReturnMode() const noexcept { return helpReturnMode_; }

    const QwertyPianoConfig& qwertyConfig() const noexcept { return qwertyConfig_; }
    ExpressionController& expressionController() noexcept { return expression_; }
    const ExpressionController& expressionController() const noexcept { return expression_; }
    void togglePlayQwerty(std::vector<ProjectCommand>& outCmds);
    void applyQwertyConfig(const cmd::ConfigureQwertyPiano& cfg, std::vector<ProjectCommand>& outCmds);

private:
    void releaseActiveQwertyNotes(std::vector<ProjectCommand>& outCmds);
    void clampCursor(const GridContext& ctx) noexcept;
    void applyWordMotion(char key, int count, const GridContext& ctx);
    int consumeCountOrDefault(int def = 1) noexcept;
    void clearPendingCount() noexcept;
    void cycleSpeedMultiplier() noexcept;
    CommandTarget currentTarget() const noexcept;
    void cycleFocusPane(char dirKey, const GridContext& ctx) noexcept;

    std::vector<ProjectCommand> handleNormal(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handleInsertStep(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handleVisual(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handlePlaylistGrab(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handlePlayQwerty(const KeyInput& key);
    std::vector<ProjectCommand> handleCommandBar(const KeyInput& key);
    std::vector<ProjectCommand> handleFuzzyPalette(const KeyInput& key);
    std::vector<ProjectCommand> handleSamplePicker(const KeyInput& key);
    std::optional<cmd::ViewportZoom> handleZoomPrefixOrCtrl(const KeyInput& key, int count);
    void updateGrabStatusText();

    InputMode mode_ = InputMode::Normal;
    InputMode helpReturnMode_ = InputMode::Normal;
    FocusedPane focusedPane_ = FocusedPane::ChannelRack;
    CursorPos cursor_;
    VisualSelection visual_;
    YankBuffer yankBuffer_;
    PianoRollYankBuffer prYankBuffer_;
    PlaylistYankBuffer plYankBuffer_;
    std::string pendingCountStr_;
    int pendingCount_ = 0;
    bool ctrlWPending_ = false;
    bool gPrefixPending_ = false;
    bool zPrefixPending_ = false;
    char bracketPrefix_ = 0;

    // Interactive Playlist Grab state
    GrabKind grabKind_ = GrabKind::Move;
    PlaylistGrabTarget grabTarget_{};
    CursorPos grabPreCursor_{};
    int64_t grabCurrentStartTick_ = 0;
    int64_t grabCurrentEndTick_ = 0;
    int grabCurrentTrack_ = 0;
    float grabCurrentStretchRatio_ = 1.0f;
    std::string grabStatusText_;
    int speedMultiplier_ = 1;
    static constexpr std::size_t kMaxCommandHistory = 64;

    QwertyPianoConfig qwertyConfig_{};
    ExpressionController expression_{};
    std::unordered_map<char, int> activeQwertyNotes_;

    std::string commandBuffer_;
    std::vector<std::string> commandHistory_;
    int historyCursor_ = -1; // -1 = live draft
    std::string commandDraft_;
    std::string fuzzyQuery_;
    std::string samplePickerQuery_;
    std::string lastStatusMessage_;
};

} // namespace leeos
