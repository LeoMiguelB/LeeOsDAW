#pragma once

#include "engine/EngineConstants.h"
#include "engine/EngineTelemetry.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

namespace leeos
{

class MixerPane : public juce::Component
{
public:
    MixerPane(std::function<void(const ProjectCommand&)> dispatchCommand,
              std::function<void(FocusedPane, CursorPos)> onSyncFocus);

    void updateViewState(const ProjectState& state,
                         const ModalInputRouter& router,
                         const EngineTelemetry& telemetry);

    void simulateFaderDrag(int stripIndex, float gainDb);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

private:
    struct StripSnapshot
    {
        float gainDb = 0.0f;
        float pan = 0.0f;
        bool mute = false;
        bool solo = false;
        float peakL = 0.0f;
        float peakR = 0.0f;
        int fxCount = 0;
        bool hasCrashedFx = false;
    };

    static constexpr int kHeaderHeight = 28;

    static CommandTarget targetForStrip(int stripIndex) noexcept;
    juce::Rectangle<int> stripBounds(int stripIndex) const noexcept;
    juce::Rectangle<int> faderTrackBounds(int stripIndex) const noexcept;
    juce::Rectangle<int> muteButtonBounds(int stripIndex) const noexcept;
    juce::Rectangle<int> soloButtonBounds(int stripIndex) const noexcept;
    float gainDbFromY(int stripIndex, int y) const noexcept;

    std::function<void(const ProjectCommand&)> dispatchCommand_;
    std::function<void(FocusedPane, CursorPos)> onSyncFocus_;

    std::array<StripSnapshot, kNumMixerNodes> strips_{};
    bool isFocused_ = false;
    int selectedStrip_ = 1;
    CursorPos cursor_{};
    int draggingStrip_ = -1;
};

} // namespace leeos
