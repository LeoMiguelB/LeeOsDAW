#pragma once

#include "engine/EngineTelemetry.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <bitset>
#include <cstdint>
#include <functional>
#include <vector>

namespace leeos
{

class PianoRollPane : public juce::Component
{
public:
    using CommandCallback = std::function<void(const ProjectCommand&)>;
    using FocusSyncCallback = std::function<void(FocusedPane, CursorPos)>;
    using AuditionCallback = std::function<void(int channel, int midiNote, float velocity)>;

    PianoRollPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus);

    void setAuditionCallback(AuditionCallback cb) { onAudition_ = std::move(cb); }

    void updateViewState(const ProjectState& state,
                         const ModalInputRouter& router,
                         const EngineTelemetry& telemetry);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    // Shared parity helpers for headless UI tests and mouse interactions
    void simulateNoteClick(int64_t tick, int midiNote);
    void simulateKeyStripClick(int midiNote);
    void simulateRightClickDelete(int64_t tick, int midiNote);
    void simulateNoteDragMove(uint32_t noteId, int64_t newStartTick, int newMidiNote);
    void simulateNoteResizeDrag(int64_t startTick, int midiNote, int64_t deltaTicks);
    void simulateRulerClick(int64_t tick);
    void simulateWheelScroll(float deltaY, bool shift, bool ctrl);
    void simulateVelocityStalkDrag(uint32_t noteId, const std::vector<float>& velocities);

    PianoRollGridGeometry currentGridGeometry() const noexcept;
    VelocityLaneGeometry currentVelocityLaneGeometry() const noexcept;
    const PianoRollViewport& viewport() const noexcept { return viewport_; }
    void applyViewportZoom(ViewportZoomAction action, int count, int cursorMidiNote, int64_t cursorTick);
    bool ghostNotesVisible() const noexcept { return ghostNotesEnabled_; }
    size_t ghostNoteCount() const noexcept { return ghostNotes_.size(); }

private:
    static constexpr int kHeaderHeight = 26;
    static constexpr int kRulerHeight = 20;
    static constexpr int kKeyStripWidth = 44;

    bool shouldShowVelocityLane() const noexcept { return getHeight() >= VelocityLaneGeometry::kMinPaneHeightForLane; }
    juce::Rectangle<int> rulerBounds() const noexcept;
    juce::Rectangle<int> keyStripBounds() const noexcept;
    juce::Rectangle<int> velocityLaneBounds() const noexcept;

    CommandCallback dispatchCommand_;
    FocusSyncCallback onSyncFocus_;
    AuditionCallback onAudition_;

    PianoRollViewport viewport_{};
    bool focused_ = false;
    int channelIndex_ = 0;
    std::string channelName_;
    int patternLength_ = 16;
    int64_t gridSnapTicks_ = 240;
    CursorPos cursor_{};
    VisualSelection visual_{};
    bool isPlaying_ = false;
    int64_t playheadTick_ = 0;
    std::vector<PianoRollNote> notes_;
    std::vector<PianoRollNote> ghostNotes_;
    std::bitset<128> heldLiveNotes_{};
    bool ghostNotesEnabled_ = true;
    bool viewportInitialized_ = false;

    enum class DragMode { None, Move, Resize, Velocity };
    DragMode dragMode_ = DragMode::None;
    uint32_t draggingNoteId_ = 0;
    int64_t dragOrigStartTick_ = 0;
    int64_t dragOrigDurationTicks_ = 240;
    int dragOrigMidiNote_ = 60;
    int64_t dragGrabOffsetTicks_ = 0;
    juce::Point<int> dragPressPos_{};
    bool dragMoved_ = false;
    int64_t dragPreviewStartTick_ = 0;
    int64_t dragPreviewDurationTicks_ = 240;
    int dragPreviewMidiNote_ = 60;
};

} // namespace leeos
