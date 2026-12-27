#pragma once

#include "ProjectCommand.h"

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

struct GridContext
{
    int numChannels = 1;
    int patternLength = 16;
    std::function<bool(int ch, int step)> readStep;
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
    const std::string& lastStatusMessage() const noexcept { return lastStatusMessage_; }
    const YankBuffer& yankBuffer() const noexcept { return yankBuffer_; }
    bool ctrlWPending() const noexcept { return ctrlWPending_; }

private:
    void clampCursor(const GridContext& ctx) noexcept;
    int consumeCountOrDefault(int def = 1) noexcept;
    void clearPendingCount() noexcept;
    CommandTarget currentTarget() const noexcept;

    std::vector<ProjectCommand> handleNormal(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handleInsertStep(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handleVisual(const KeyInput& key, const GridContext& ctx);
    std::vector<ProjectCommand> handlePlayQwerty(const KeyInput& key);
    std::vector<ProjectCommand> handleCommandBar(const KeyInput& key);

    InputMode mode_ = InputMode::Normal;
    FocusedPane focusedPane_ = FocusedPane::ChannelRack;
    CursorPos cursor_;
    VisualSelection visual_;
    YankBuffer yankBuffer_;
    std::string pendingCountStr_;
    int pendingCount_ = 0;
    bool ctrlWPending_ = false;
    std::string commandBuffer_;
    std::string lastStatusMessage_;
};

} // namespace leeos
