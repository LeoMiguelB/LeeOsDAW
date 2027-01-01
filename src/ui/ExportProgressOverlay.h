#pragma once

#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>

namespace leeos
{

class ExportProgressOverlay : public juce::Component
{
public:
    struct Callbacks
    {
        std::function<void()> onCancel;
    };

    explicit ExportProgressOverlay(Callbacks callbacks = {});

    void setViewData(const ProjectState::ExportSnapshot& snapshot);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    struct HitRegions
    {
        juce::Rectangle<int> modal;
        juce::Rectangle<int> progressBar;
        juce::Rectangle<int> cancelBtn;
    };

    HitRegions computeLayout() const;

    Callbacks callbacks_;
    ProjectState::ExportSnapshot snapshot_{};
};

} // namespace leeos
