#pragma once

#include "engine/EngineTelemetry.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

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

    PianoRollPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus);

    void updateViewState(const ProjectState& state,
                         const ModalInputRouter& router,
                         const EngineTelemetry& telemetry);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;

    // Shared parity helper for headless UI tests and mouse clicks
    void simulateNoteClick(int64_t tick, int midiNote);

private:
    static constexpr int kHeaderHeight = 26;
    static constexpr int kKeyStripWidth = 44;
    static constexpr int kVisibleOctaveNotes = 25; // 2 octaves visible at once

    CommandCallback dispatchCommand_;
    FocusSyncCallback onSyncFocus_;

    bool focused_ = false;
    int channelIndex_ = 0;
    std::string channelName_;
    int patternLength_ = 16;
    int64_t gridSnapTicks_ = 240;
    int baseMidiNote_ = 48; // bottom visible row (C3)
    CursorPos cursor_{};
    VisualSelection visual_{};
    bool isPlaying_ = false;
    int64_t playheadTick_ = 0;
    std::vector<PianoRollNote> notes_;
    uint64_t stepMask_ = 0;
};

} // namespace leeos
