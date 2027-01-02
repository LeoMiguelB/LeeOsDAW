#include "ui/ExitConfirmOverlay.h"
#include "ui/Theme.h"

#include <algorithm>

namespace leeos
{

ExitConfirmOverlay::ExitConfirmOverlay(Callbacks callbacks)
    : callbacks_(std::move(callbacks))
{
    setInterceptsMouseClicks(true, true);
}

void ExitConfirmOverlay::setViewData(const ExitConfirmModel& model)
{
    selected_ = model.selected();
    projectLabel_ = model.projectLabel();
    repaint();
}

ExitConfirmOverlay::HitRegions ExitConfirmOverlay::computeLayout() const
{
    HitRegions r;
    const auto bounds = getLocalBounds();
    const auto safe = bounds.reduced(16);
    const int modalW = std::min(460, std::max(280, safe.getWidth()));
    const int modalH = std::min(190, std::max(160, safe.getHeight()));
    r.modal = juce::Rectangle<int>(0, 0, modalW, modalH).withCentre(bounds.getCentre());

    const int padX = 12;
    const int gap = 10;
    const int btnH = 32;
    const int btnY = r.modal.getBottom() - 8 - btnH;
    const int availW = std::max(90, r.modal.getWidth() - padX * 2 - gap * 2);
    const int btnW = availW / 3;

    r.saveBtn = juce::Rectangle<int>(r.modal.getX() + padX, btnY, btnW, btnH);
    r.discardBtn = juce::Rectangle<int>(r.saveBtn.getRight() + gap, btnY, btnW, btnH);
    r.cancelBtn = juce::Rectangle<int>(r.discardBtn.getRight() + gap, btnY,
                                       r.modal.getRight() - padX - (r.discardBtn.getRight() + gap), btnH);
    return r;
}

void ExitConfirmOverlay::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xaa0b0c10));

    const auto layout = computeLayout();
    const auto modal = layout.modal;

    g.setColour(theme::kBgPane);
    g.fillRoundedRectangle(modal.toFloat(), 6.0f);

    const auto header = modal.withHeight(36);
    g.setColour(theme::kBgHeader);
    g.fillRoundedRectangle(header.toFloat(), 6.0f);
    g.fillRect(header.getX(), header.getBottom() - 6, header.getWidth(), 6);

    g.setColour(theme::kBorderFocused);
    g.drawRoundedRectangle(modal.toFloat().reduced(0.5f), 6.0f, 1.0f);

    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(15.0f).withStyle("Bold"));
    g.drawText("Unsaved Changes",
               header.reduced(14, 0),
               juce::Justification::centredLeft,
               false);

    const int bodyTop = header.getBottom() + 14;
    const int bodyW = modal.getWidth() - 28;
    const std::string line1 = "You have unsaved changes in " + projectLabel_ + ".";

    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(13.5f));
    g.drawText(line1,
               modal.getX() + 14, bodyTop, bodyW, 22,
               juce::Justification::centredLeft,
               true);

    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(12.5f));
    g.drawText("Save your project before quitting?",
               modal.getX() + 14, bodyTop + 24, bodyW, 20,
               juce::Justification::centredLeft,
               false);

    g.setFont(juce::FontOptions(11.0f));
    g.drawText("[Left/Right / Tab] Select   [Enter] Confirm   [Esc] Cancel   (s/d/c)",
               modal.getX() + 14, bodyTop + 50, bodyW, 18,
               juce::Justification::centredLeft,
               false);

    const auto drawButton = [&](const juce::Rectangle<int>& rect,
                                const juce::String& label,
                                ExitConfirmChoice choice,
                                const juce::Colour& focusBorder)
    {
        const bool isFocused = (selected_ == choice);
        g.setColour(isFocused ? theme::kBgControl : theme::kBgHeader);
        g.fillRoundedRectangle(rect.toFloat(), 4.0f);

        g.setColour(isFocused ? focusBorder : theme::kBorderUnfocused);
        g.drawRoundedRectangle(rect.toFloat().reduced(0.5f), 4.0f, isFocused ? 2.0f : 1.0f);

        g.setColour(isFocused ? theme::kTextPrimary : theme::kTextMuted);
        g.setFont(juce::FontOptions(12.5f).withStyle(isFocused ? "Bold" : "Regular"));
        g.drawText(label, rect, juce::Justification::centred, false);
    };

    drawButton(layout.saveBtn, "Save & Quit (s)", ExitConfirmChoice::SaveAndQuit, theme::kAccent);
    drawButton(layout.discardBtn, "Discard & Quit (d)", ExitConfirmChoice::DiscardAndQuit, theme::kError);
    drawButton(layout.cancelBtn, "Cancel (c)", ExitConfirmChoice::Cancel, theme::kBorderFocused);
}

void ExitConfirmOverlay::mouseDown(const juce::MouseEvent& event)
{
    if (!callbacks_.onAction)
        return;

    const auto pos = event.getPosition();
    const auto layout = computeLayout();
    if (layout.saveBtn.contains(pos))
        callbacks_.onAction(ExitConfirmAction::SaveAndQuit);
    else if (layout.discardBtn.contains(pos))
        callbacks_.onAction(ExitConfirmAction::DiscardAndQuit);
    else if (layout.cancelBtn.contains(pos))
        callbacks_.onAction(ExitConfirmAction::Cancel);
}

} // namespace leeos
