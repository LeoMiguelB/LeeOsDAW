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

class PlaylistPane : public juce::Component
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

    // Shared parity helper for headless UI tests and mouse clicks
    void simulateClipClick(int trackIndex, int64_t startTick);

private:
    static constexpr int kHeaderHeight = 26;
    static constexpr int kTrackLabelWidth = 64;
    static constexpr int kVisibleTracks = 8;
    static constexpr int kVisibleBars = 8;

    CommandCallback dispatchCommand_;
    FocusSyncCallback onSyncFocus_;

    bool focused_ = false;
    TransportMode transportMode_ = TransportMode::Pattern;
    int activePatternIndex_ = 0;
    CursorPos cursor_{};
    VisualSelection visual_{};
    bool isPlaying_ = false;
    int64_t playheadTick_ = 0;
    int64_t songLengthTicks_ = kTicksPerBar * 4;
    int64_t playlistSnapTicks_ = kTicksPerBar;
    std::vector<PlaylistClip> clips_;
};

} // namespace leeos
