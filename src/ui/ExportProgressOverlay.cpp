#include "ui/ExportProgressOverlay.h"
#include "ui/Theme.h"

#include <algorithm>
#include <filesystem>

namespace leeos
{

ExportProgressOverlay::ExportProgressOverlay(Callbacks callbacks)
    : callbacks_(std::move(callbacks))
{
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(true, false);
}

void ExportProgressOverlay::setViewData(const ProjectState::ExportSnapshot& snapshot)
{
    snapshot_ = snapshot;
    repaint();
}

ExportProgressOverlay::HitRegions ExportProgressOverlay::computeLayout() const
{
    HitRegions hr;
    const auto bounds = getLocalBounds();
    const int modalW = std::min(520, std::max(340, bounds.getWidth() - 80));
    const int modalH = 190;
    hr.modal = juce::Rectangle<int>(
        (bounds.getWidth() - modalW) / 2,
        (bounds.getHeight() - modalH) / 2,
        modalW,
        modalH);

    auto area = hr.modal.reduced(20, 16);
    area.removeFromTop(30); // header
    area.removeFromTop(34); // filename + phase
    hr.progressBar = area.removeFromTop(22);
    area.removeFromTop(28); // frames / percent
    hr.cancelBtn = area.removeFromBottom(30).withSizeKeepingCentre(120, 30);
    return hr;
}

void ExportProgressOverlay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(juce::Colour(0x940a0b10));
    g.fillRect(bounds);

    const HitRegions hr = computeLayout();
    const auto modal = hr.modal;

    g.setColour(juce::Colour(0xf7161923));
    g.fillRoundedRectangle(modal.toFloat(), 6.0f);
    g.setColour(theme::kAccent);
    g.drawRoundedRectangle(modal.toFloat().reduced(1.0f), 6.0f, 2.0f);

    // Header
    auto header = modal.withHeight(34);
    g.setColour(theme::kBgHeader);
    g.fillRoundedRectangle(header.toFloat(), 5.0f);
    g.setColour(theme::kAccent);
    g.setFont(juce::FontOptions(13.0f).withStyle("Bold"));
    g.drawText("EXPORTING AUDIO",
               header.getX() + 14, header.getY(), header.getWidth() - 28, header.getHeight(),
               juce::Justification::centredLeft);

    const int contentX = modal.getX() + 20;
    const int contentW = modal.getWidth() - 40;

    // Filename & phase
    const std::string fileName = snapshot_.outputPath.empty()
        ? "export.wav"
        : std::filesystem::path(snapshot_.outputPath).filename().string();
    const std::string phaseText = snapshot_.cancelled
        ? "Cancelling..."
        : (snapshot_.phase == ExportPhase::WritingWav ? "Writing WAV file..." : "Rendering audio...");

    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(12.0f).withStyle("Bold"));
    g.drawText(fileName, contentX, modal.getY() + 44, contentW, 18, juce::Justification::centredLeft, true);

    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(10.5f));
    g.drawText(phaseText, contentX, modal.getY() + 62, contentW, 16, juce::Justification::centredLeft);

    // Progress bar
    const auto bar = hr.progressBar;
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(bar.toFloat(), 4.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawRoundedRectangle(bar.toFloat(), 4.0f, 1.0f);

    const float frac = std::clamp(snapshot_.fraction, 0.0f, 1.0f);
    if (frac > 0.0f)
    {
        auto fill = bar.reduced(2);
        fill.setWidth(std::max(4, static_cast<int>(fill.getWidth() * frac)));
        g.setColour(snapshot_.cancelled ? theme::kTextMuted : theme::kAccent);
        g.fillRoundedRectangle(fill.toFloat(), 3.0f);
    }

    // Percentage & frames text
    const int pct = static_cast<int>(std::lround(frac * 100.0f));
    const std::string framesText = std::to_string(snapshot_.framesDone)
        + " / " + std::to_string(snapshot_.totalFrames) + " frames";

    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(10.5f));
    g.drawText(framesText, contentX, bar.getBottom() + 6, contentW - 60, 18, juce::Justification::centredLeft);

    g.setColour(theme::kAccent);
    g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
    g.drawText(std::to_string(pct) + "%", contentX + contentW - 56, bar.getBottom() + 6, 56, 18,
               juce::Justification::centredRight);

    // Cancel button
    const auto btn = hr.cancelBtn;
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(btn.toFloat(), 4.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawRoundedRectangle(btn.toFloat(), 4.0f, 1.0f);
    g.setColour(snapshot_.cancelled ? theme::kTextMuted : theme::kTextPrimary);
    g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
    g.drawText(snapshot_.cancelled ? "CANCELLING" : "CANCEL (ESC)", btn, juce::Justification::centred);
}

void ExportProgressOverlay::mouseDown(const juce::MouseEvent& event)
{
    const HitRegions hr = computeLayout();
    if (hr.cancelBtn.contains(event.getPosition()) && !snapshot_.cancelled)
    {
        if (callbacks_.onCancel)
            callbacks_.onCancel();
    }
}

} // namespace leeos
