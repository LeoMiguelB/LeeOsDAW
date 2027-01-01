#include "ui/ExpressionHudOverlay.h"

#include <cstdio>

namespace leeos
{

ExpressionHudOverlay::ExpressionHudOverlay()
{
    setInterceptsMouseClicks(false, false);
    setVisible(false);
}

void ExpressionHudOverlay::updateFromController(const ExpressionController& controller)
{
    captured_ = controller.isCaptured();
    releaseMode_ = controller.releaseMode();
    deadzone_ = controller.deadzone();
    output_ = controller.evaluate();
    setVisible(captured_);
    if (captured_)
        repaint();
}

void ExpressionHudOverlay::paint(juce::Graphics& g)
{
    if (!captured_)
        return;

    const auto bounds = getLocalBounds().toFloat();
    g.setColour(juce::Colour::fromRGBA(18, 22, 28, 230));
    g.fillRoundedRectangle(bounds, 6.0f);

    const juce::Colour borderCol = (output_.zone == ExpressionZone::Diagonal)
        ? juce::Colour::fromRGB(245, 166, 35)
        : (output_.zone == ExpressionZone::Neutral
            ? juce::Colour::fromRGB(90, 105, 125)
            : juce::Colour::fromRGB(80, 200, 140));
    g.setColour(borderCol);
    g.drawRoundedRectangle(bounds.reduced(1.0f), 6.0f, 1.5f);

    // Header
    g.setFont(11.0f);
    g.setColour(juce::Colour::fromRGB(220, 230, 240));
    const juce::String header = juce::String("EXPR [")
        + expressionReleaseModeName(releaseMode_) + "] "
        + expressionZoneName(output_.zone);
    g.drawText(header, 8, 4, getWidth() - 16, 16, juce::Justification::centredLeft, false);

    // 2D pad area
    const float padSize = juce::jmax(40.0f, juce::jmin(bounds.getWidth() - 16.0f, bounds.getHeight() - 62.0f));
    const juce::Rectangle<float> pad((bounds.getWidth() - padSize) * 0.5f, 24.0f, padSize, padSize);
    g.setColour(juce::Colour::fromRGB(28, 34, 42));
    g.fillRect(pad);

    // Cardinal deadzone band
    const float dzPx = deadzone_ * (padSize * 0.5f);
    const float cx = pad.getCentreX();
    const float cy = pad.getCentreY();
    g.setColour(juce::Colour::fromRGBA(120, 140, 165, 55));
    g.fillRect(cx - dzPx, pad.getY(), dzPx * 2.0f, pad.getHeight());
    g.fillRect(pad.getX(), cy - dzPx, pad.getWidth(), dzPx * 2.0f);

    // Center crosshair axes
    g.setColour(juce::Colour::fromRGB(80, 95, 115));
    g.drawHorizontalLine(static_cast<int>(cy), pad.getX(), pad.getRight());
    g.drawVerticalLine(static_cast<int>(cx), pad.getY(), pad.getBottom());

    // Live cursor dot
    const float dotX = cx + output_.x * (padSize * 0.5f);
    const float dotY = cy - output_.y * (padSize * 0.5f);
    g.setColour(borderCol);
    g.fillEllipse(dotX - 5.0f, dotY - 5.0f, 10.0f, 10.0f);

    // Footer readouts
    char buf[96];
    std::snprintf(buf, sizeof(buf), "V:%+.1fdB  B:%+.2f  C:%.2f",
                  static_cast<double>(output_.volumeDb),
                  static_cast<double>(output_.axisB),
                  static_cast<double>(output_.axisC));
    g.setColour(juce::Colour::fromRGB(200, 212, 226));
    g.setFont(10.5f);
    g.drawText(buf, 8, static_cast<int>(pad.getBottom()) + 4, getWidth() - 16, 16,
               juce::Justification::centred, false);
    g.setColour(juce::Colour::fromRGB(130, 145, 165));
    g.drawText("Ctrl+E toggle | Ctrl+L mode | Esc exit", 8, getHeight() - 18, getWidth() - 16, 14,
               juce::Justification::centred, false);
}

} // namespace leeos
