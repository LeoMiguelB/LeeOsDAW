#pragma once

#include "ProjectCommand.h"
#include "PianoRoll.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace leeos
{

std::string sanitizeClipboardText(std::string_view raw, bool quoteIfSpaces = false);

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
    int64_t gridSnapTicks = 240; // 1/16th note at 960 PPQN
    int64_t playlistSnapTicks = kTicksPerBar;
    int64_t songEndTick = kTicksPerBar;
    int browserItemCount = 0;
    std::function<bool(int ch)> channelShowsPianoRollPreview;
    std::function<PianoRollYankBuffer(int ch, int64_t minTick, int64_t maxTick, int minNote, int maxNote)> yankPianoRollNotes;
    std::function<PlaylistYankBuffer(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick)> yankPlaylistClips;
};

class ModalInputRouter
{
public:
    std::vector<ProjectCommand> handleKey(const KeyInput& key, const GridContext& ctx);

    void syncFocusAndCursor(FocusedPane pane, CursorPos cursor, const GridContext& ctx) noexcept;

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

private:
    void clampCursor(const GridContext& ctx) noexcept;
    int consumeCountOrDefault(int def = 1) noexcept;
    void clearPendingCount() noexcept;
    CommandTarget currentTarget() const noexcept;
    void cycleFocusPane(char dirKey, const GridContext& ctx) noexcept;

    std::vector<ProjectCommand> handleNormal(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handleInsertStep(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handleVisual(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handlePlayQwerty(const KeyInput& key);
    std::vector<ProjectCommand> handleCommandBar(const KeyInput& key);
    std::vector<ProjectCommand> handleFuzzyPalette(const KeyInput& key);
    std::vector<ProjectCommand> handleSamplePicker(const KeyInput& key);

    InputMode mode_ = InputMode::Normal;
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
    std::string commandBuffer_;
    std::string fuzzyQuery_;
    std::string samplePickerQuery_;
    std::string lastStatusMessage_;
};

} // namespace leeos
