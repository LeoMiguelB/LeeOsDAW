#pragma once

#include "model/HelpModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

// Centred modal help overlay rendered inside the DAW window (dimmed scrim,
// no native title bar), mirroring SamplePickerOverlay. Pure view: all help
// state lives in HelpModel; this component only draws a snapshot and forwards
// wheel/click-close through callbacks.
class HelpOverlay : public juce::Component
{
public:
    struct Callbacks
    {
        std::function<void()> onClose;
        std::function<void(int deltaLines, int visibleLines)> onScrollBy;
    };

    explicit HelpOverlay(Callbacks callbacks = {});

    void setViewData(const HelpModel& model);
    int visibleLines() const;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    void simulateWheelScroll(float deltaY);

private:
    struct Layout
    {
        juce::Rectangle<int> modal;
        juce::Rectangle<int> content;
        int headerHeight = 32;
        int footerHeight = 44;
        int lineHeight = 18;
        int visibleRows = 1;
    };

    Layout computeLayout() const;

    Callbacks callbacks_;
    std::string title_;
    std::string pageIndicator_ = "Page 0/0 - Help";
    std::vector<std::string> lines_;
    int scrollOffset_ = 0;
    int pendingCount_ = 0;
    bool gPending_ = false;
};

} // namespace leeos
