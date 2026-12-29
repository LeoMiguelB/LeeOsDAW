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
    void setOnRequestPatternRename(std::function<void()> cb) { onRequestPatternRename_ = std::move(cb); }

    void updateFromState(const ProjectState& state, const EngineTelemetry& telemetry);
    void simulateBpmDragSequence(const std::vector<double>& bpms);
    void simulatePatternClick(bool rightOrShift = false);
    void simulatePatternWheel(float deltaY);
    void simulateRecClick();

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    juce::Rectangle<int> playButtonBounds() const noexcept;
    juce::Rectangle<int> pauseButtonBounds() const noexcept;
    juce::Rectangle<int> bpmMinusBounds() const noexcept;
    juce::Rectangle<int> bpmPlusBounds() const noexcept;
    juce::Rectangle<int> bpmValueBounds() const noexcept;
    juce::Rectangle<int> modeButtonBounds() const noexcept;
    juce::Rectangle<int> patternBadgeBounds() const noexcept;
    juce::Rectangle<int> snapButtonBounds() const noexcept;
    juce::Rectangle<int> recButtonBounds() const noexcept;
    juce::Rectangle<int> armBadgeBounds() const noexcept;
    void showPatternMenu();

    std::function<void(const ProjectCommand&)> dispatchCommand_;
    std::function<void()> onRequestPatternRename_;

    struct PatternMenuEntry
    {
        int index = 0;
        std::string name;
    };

    bool isPlaying_ = false;
    bool isRecording_ = false;
    int armedInsert_ = 0;
    TransportMode transportMode_ = TransportMode::Pattern;
    int activePatternIndex_ = 0;
    int livePatternCount_ = 1;
    std::vector<PatternMenuEntry> livePatterns_;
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
