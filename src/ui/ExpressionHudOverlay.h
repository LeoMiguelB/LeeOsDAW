#pragma once

#include "model/ExpressionController.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace leeos
{

/**
 * @brief Compact HUD overlay shown when 2D Pointer Expression Capture is active
 * in PLAY mode. Displays crosshair, neutral center, cardinal vs. diagonal zone
 * feedback, release mode (SPRING / LATCH), and live readouts for Volume, Axis B,
 * and Diagonal C.
 */
class ExpressionHudOverlay : public juce::Component
{
public:
    ExpressionHudOverlay();

    void updateFromController(const ExpressionController& controller);
    void paint(juce::Graphics& g) override;

private:
    bool captured_ = false;
    ExpressionReleaseMode releaseMode_ = ExpressionReleaseMode::Spring;
    ExpressionOutput output_{};
    float deadzone_ = ExpressionController::kDefaultDeadzone;
};

} // namespace leeos
