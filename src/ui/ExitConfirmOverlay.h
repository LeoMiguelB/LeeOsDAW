#pragma once

#include "model/ExitConfirmModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>

namespace leeos
{

class ExitConfirmOverlay : public juce::Component
{
public:
    struct Callbacks
    {
        std::function<void(ExitConfirmAction)> onAction;
    };

    explicit ExitConfirmOverlay(Callbacks callbacks = {});

    void setViewData(const ExitConfirmModel& model);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    struct HitRegions
    {
        juce::Rectangle<int> modal;
        juce::Rectangle<int> saveBtn;
        juce::Rectangle<int> discardBtn;
        juce::Rectangle<int> cancelBtn;
    };

    HitRegions computeLayout() const;

    Callbacks callbacks_;
    ExitConfirmChoice selected_ = ExitConfirmChoice::SaveAndQuit;
    std::string projectLabel_ = "Untitled";
};

} // namespace leeos
