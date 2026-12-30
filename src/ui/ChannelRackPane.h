#pragma once

#include "engine/EngineTelemetry.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace leeos
{

class ChannelRackPane : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        public juce::DragAndDropTarget
{
public:
    ChannelRackPane(std::function<void(const ProjectCommand&)> dispatchCommand,
                    std::function<void(FocusedPane, CursorPos)> onSyncFocus);

    void setOnAuditionChannel(std::function<void(int)> cb) { onAuditionChannel_ = std::move(cb); }
    void setOnRequestRename(std::function<void(int)> cb) { onRequestRename_ = std::move(cb); }

    void updateViewState(const ProjectState& state,
                         const ModalInputRouter& router,
                         const EngineTelemetry& telemetry);

    void simulateStepClick(int channel, int step);
    void simulateStepDragPaint(int channel, int startStep, int endStep, bool isRightClick = false);
    void simulateLabelClick(int channel);
    void simulateInsertBadgeClick(int channel, int delta);
    void simulateInsertBadgeWheel(int channel, float deltaY);
    void simulateMiniPreviewClick(int channel);
    void simulateFillSteps(int channel, int every, StepFillMode mode);
    void simulateFileDrop(const std::vector<std::string>& paths, int targetRow);
    void simulateWheelScroll(float deltaY);
    int scrollRow() const noexcept { return scrollRow_; }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDragMove(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDragExit(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;

private:
    int targetRowForY(int y) const noexcept;
    int visibleRowCount() const noexcept;
    void clampScrollRow() noexcept;
    struct MiniNote
    {
        int64_t startTick = 0;
        int64_t durationTicks = 240;
        int midiNote = 60;
        bool isSlide = false;
    };

    struct ChannelSnapshot
    {
        ChannelKind kind = ChannelKind::Sampler;
        std::string name;
        std::string sampleFileStem;
        std::string instrumentPluginName;
        uint64_t stepMask = 0;
        float gainDb = 0.0f;
        float pan = 0.0f;
        int pitchSemitones = 0;
        bool mute = false;
        bool solo = false;
        bool cutSelf = false;
        int targetInsert = 0;
        bool instrumentCrashed = false;
        std::vector<MiniNote> miniNotes;
        bool showMiniPreview = false;
    };

    enum class StepDragMode : uint8_t
    {
        None,
        Paint,
        Erase
    };

    static constexpr int kHeaderHeight = 28;
    static constexpr int kRowHeight = 36;
    static constexpr int kRowPadding = 4;
    static constexpr int kLeftInfoWidth = 220;

    juce::Rectangle<int> rowBounds(int ch) const noexcept;
    juce::Rectangle<int> labelBounds(int ch) const noexcept;
    juce::Rectangle<int> insertBadgeBounds(int ch) const noexcept;
    juce::Rectangle<int> muteButtonBounds(int ch) const noexcept;
    juce::Rectangle<int> soloButtonBounds(int ch) const noexcept;
    juce::Rectangle<int> cutButtonBounds(int ch) const noexcept;
    juce::Rectangle<int> stepCellBounds(int ch, int step) const noexcept;
    juce::Rectangle<int> previewBounds(int ch) const noexcept;
    int stepIndexForX(int ch, int x) const noexcept;
    void showChannelContextMenu(int ch);

    std::function<void(const ProjectCommand&)> dispatchCommand_;
    std::function<void(FocusedPane, CursorPos)> onSyncFocus_;
    std::function<void(int)> onAuditionChannel_;
    std::function<void(int)> onRequestRename_;

    std::vector<ChannelSnapshot> channels_;
    int patternLength_ = 16;
    int playheadStep_ = 0;
    int64_t playheadTick_ = 0;
    bool isPlaying_ = false;
    bool isFocused_ = true;
    bool stepViewOverride_ = false;
    int dropHoverRow_ = -1;
    int scrollRow_ = 0;
    StepDragMode dragMode_ = StepDragMode::None;
    int dragChannel_ = -1;
    int lastDraggedStep_ = -1;
    bool dragPaintValue_ = false;
    CursorPos cursor_{};
    VisualSelection visual_{};
};

} // namespace leeos
