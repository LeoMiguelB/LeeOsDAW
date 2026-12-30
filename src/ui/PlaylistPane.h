#pragma once

#include "engine/EngineTelemetry.h"
#include "model/ModalInputRouter.h"
#include "model/Playlist.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace leeos
{

class PlaylistPane : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     public juce::DragAndDropTarget
{
public:
    using CommandCallback = std::function<void(const ProjectCommand&)>;
    using FocusSyncCallback = std::function<void(FocusedPane, CursorPos)>;

    PlaylistPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus);

    void updateViewState(const ProjectState& state,
                         const ModalInputRouter& router,
                         const EngineTelemetry& telemetry);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    // External OS file drag-and-drop
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // Internal Browser drag-and-drop
    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDragMove(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDragExit(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;

    // Shared parity helpers for headless UI tests and mouse interactions
    void simulateClipClick(int trackIndex, int64_t startTick);
    void simulateFileDrop(const std::vector<std::string>& paths, int trackIndex, int64_t startTick);
    void simulateClipDrag(uint32_t clipId, int newTrack, int64_t newStartTick);
    void simulateRulerClick(int64_t tick);
    void simulateWheelScroll(float deltaY, bool shift, bool ctrl);
    void simulateAutomationInsertPoint(uint32_t clipId, int64_t tickOffset, float value);
    void simulateAutomationDragSequence(uint32_t clipId, int pointIndex, const std::vector<AutomationPoint>& steps);
    void simulateAutomationDeletePoint(uint32_t clipId, int pointIndex);
    void simulateClipRightEdgeDrag(uint32_t clipId, const std::vector<int64_t>& targetDurationsTicks);

    static const PlaylistClip* findSliceableClipAt(const std::vector<PlaylistClip>& clips, int track, int64_t tick) noexcept;
    static juce::String formatCutHeaderBadge(int64_t tick);
    static juce::String formatAudioClipBadge(const PlaylistClip& clip);
    static juce::String formatClipHeaderInfo(const PlaylistClip& clip);

    PlaylistGridGeometry currentGridGeometry() const noexcept;
    AutomationClipGeometry automationGeometryForClip(const PlaylistClip& clip) const noexcept;
    const PlaylistViewport& viewport() const noexcept { return viewport_; }
    void applyViewportZoom(ViewportZoomAction action, int count, int64_t songEndTick, int cursorTrack, int64_t cursorTick);

private:
    static constexpr int kHeaderHeight = 26;
    static constexpr int kRulerHeight = 20;
    static constexpr int kTrackLabelWidth = 64;

    void clearDropPreview() noexcept;
    void updateDropPreview(int x, int y, int fileCount);
    void showAudioClipMenu(const PlaylistClip& clip);
    juce::Rectangle<int> rulerBounds() const noexcept;

    CommandCallback dispatchCommand_;
    FocusSyncCallback onSyncFocus_;

    PlaylistViewport viewport_{};
    bool focused_ = false;
    bool stretchMode_ = false;
    TransportMode transportMode_ = TransportMode::Pattern;
    int activePatternIndex_ = 0;
    CursorPos cursor_{};
    VisualSelection visual_{};
    bool isPlaying_ = false;
    int64_t playheadTick_ = 0;
    int64_t songLengthTicks_ = kTicksPerBar * 4;
    int64_t playlistSnapTicks_ = kTicksPerBar;
    std::vector<PlaylistClip> clips_;

    bool dropPreviewActive_ = false;
    int dropPreviewTrack_ = 0;
    int64_t dropPreviewTick_ = 0;
    int dropPreviewCount_ = 0;

    uint32_t draggingClipId_ = 0;
    int dragOrigTrack_ = 0;
    int64_t dragOrigTick_ = 0;
    int64_t dragDurationTicks_ = kTicksPerBar;
    int64_t dragGrabOffsetTicks_ = 0;
    juce::Point<int> dragPressPos_{};
    bool dragMoved_ = false;
    int dragPreviewTrack_ = 0;
    int64_t dragPreviewTick_ = 0;

    uint32_t draggingAutoClipId_ = 0;
    int draggingAutoPointIdx_ = -1;

    uint32_t resizingClipId_ = 0;
    int64_t resizeClipStartTick_ = 0;
    int64_t resizeLastDurationTicks_ = kTicksPerBar;
};

} // namespace leeos
