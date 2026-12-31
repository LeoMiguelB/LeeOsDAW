#pragma once

#include "engine/DeviceController.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <string>

namespace leeos
{

class StatuslineBar : public juce::Component
{
public:
    StatuslineBar();

    void updateViewState(const ModalInputRouter& router,
                         const ProjectState& state,
                         const DeviceStatus& deviceStatus);

    void paint(juce::Graphics& g) override;

    const std::string& displayedFuzzyQuery() const noexcept { return fuzzyQuery_; }
    const std::string& displayedPendingOp() const noexcept { return pendingOp_; }
    const std::string& displayedGrabStatus() const noexcept { return grabStatus_; }
    const std::string& displayedPlayQwertyStatus() const noexcept { return playQwertyStatus_; }
    int displayedSpeedMultiplier() const noexcept { return speedMultiplier_; }
    int displayedCountInBarsRemaining() const noexcept { return countInBarsRemaining_; }

private:
    InputMode mode_ = InputMode::Normal;
    FocusedPane focusedPane_ = FocusedPane::ChannelRack;
    CursorPos cursor_{};
    std::string pendingCount_;
    std::string pendingOp_;
    std::string grabStatus_;
    std::string playQwertyStatus_;
    bool midiRecording_ = false;
    std::string commandBuffer_;
    std::string fuzzyQuery_;
    std::string message_;
    bool isError_ = false;
    int speedMultiplier_ = 1;
    int countInBarsRemaining_ = 0;
    DeviceStatus deviceStatus_{};
};

} // namespace leeos
