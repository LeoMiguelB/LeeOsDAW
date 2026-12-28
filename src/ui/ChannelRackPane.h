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

class ChannelRackPane : public juce::Component
{
public:
    ChannelRackPane(std::function<void(const ProjectCommand&)> dispatchCommand,
                    std::function<void(FocusedPane, CursorPos)> onSyncFocus);

    void updateViewState(const ProjectState& state,
                         const ModalInputRouter& router,
                         const EngineTelemetry& telemetry);

    void simulateStepClick(int channel, int step);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    struct ChannelSnapshot
    {
        std::string name;
        std::string instrumentPluginName;
        uint64_t stepMask = 0;
        float gainDb = 0.0f;
        float pan = 0.0f;
        bool mute = false;
        bool solo = false;
        bool cutSelf = false;
        int targetInsert = 0;
        bool instrumentCrashed = false;
    };

    static constexpr int kHeaderHeight = 28;
    static constexpr int kRowHeight = 36;
    static constexpr int kRowPadding = 4;
    static constexpr int kLeftInfoWidth = 220;

    juce::Rectangle<int> rowBounds(int ch) const noexcept;
    juce::Rectangle<int> muteButtonBounds(int ch) const noexcept;
    juce::Rectangle<int> soloButtonBounds(int ch) const noexcept;
    juce::Rectangle<int> cutButtonBounds(int ch) const noexcept;
    juce::Rectangle<int> stepCellBounds(int ch, int step) const noexcept;

    std::function<void(const ProjectCommand&)> dispatchCommand_;
    std::function<void(FocusedPane, CursorPos)> onSyncFocus_;

    std::vector<ChannelSnapshot> channels_;
    int patternLength_ = 16;
    int playheadStep_ = 0;
    bool isPlaying_ = false;
    bool isFocused_ = true;
    CursorPos cursor_{};
    VisualSelection visual_{};
};

} // namespace leeos
