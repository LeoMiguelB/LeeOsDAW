#pragma once

#include "engine/EngineTelemetry.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace leeos
{

class TransportBar : public juce::Component
{
public:
    explicit TransportBar(std::function<void(const ProjectCommand&)> dispatchCommand);

    void updateFromState(const ProjectState& state, const EngineTelemetry& telemetry);
    void simulateBpmDragSequence(const std::vector<double>& bpms);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

private:
    juce::Rectangle<int> playButtonBounds() const noexcept;
    juce::Rectangle<int> pauseButtonBounds() const noexcept;
    juce::Rectangle<int> bpmMinusBounds() const noexcept;
    juce::Rectangle<int> bpmPlusBounds() const noexcept;
    juce::Rectangle<int> bpmValueBounds() const noexcept;
    juce::Rectangle<int> modeButtonBounds() const noexcept;
    juce::Rectangle<int> snapButtonBounds() const noexcept;

    std::function<void(const ProjectCommand&)> dispatchCommand_;

    bool isPlaying_ = false;
    bool isRecording_ = false;
    TransportMode transportMode_ = TransportMode::Pattern;
    int activePatternIndex_ = 0;
    double bpm_ = 120.0;
    int currentBar_ = 1;
    int currentBeat_ = 1;
    int currentStep_ = 0;
    float cpuLoad_ = 0.0f;
    GridSnap activeSnap_ = GridSnap::Sixteenth;
    bool snapIsPlaylist_ = false;

    double dragStartBpm_ = 120.0;
    int dragStartY_ = 0;
    bool draggingBpm_ = false;
};

} // namespace leeos
