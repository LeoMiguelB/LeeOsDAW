#include "ui/FuzzyPaletteOverlay.h"
#include "ui/Theme.h"

#include <algorithm>

namespace leeos
{

FuzzyPaletteOverlay::FuzzyPaletteOverlay(ActivateCallback onActivate)
    : onActivate_(std::move(onActivate))
{
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(false, false);
}

void FuzzyPaletteOverlay::setEntries(std::vector<FuzzyEntry> entries)
{
    model_.setEntries(std::move(entries));
    repaint();
}

void FuzzyPaletteOverlay::setQuery(const std::string& query)
{
    model_.setQuery(query);
    repaint();
}

void FuzzyPaletteOverlay::moveSelection(int delta)
{
    model_.moveSelection(delta);
    repaint();
}

bool FuzzyPaletteOverlay::activateSelected()
{
    const auto* entry = model_.selectedEntry();
    if (entry == nullptr)
        return false;
    if (onActivate_)
        onActivate_(*entry);
    return true;
}

void FuzzyPaletteOverlay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(juce::Colour(0xf2161923));
    g.fillRoundedRectangle(bounds.toFloat(), 6.0f);

    g.setColour(theme::kModePalette);
    g.drawRoundedRectangle(bounds.toFloat().reduced(1.0f), 6.0f, 2.0f);

    auto inner = bounds.reduced(10, 8);
    auto queryBox = inner.removeFromTop(28);
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(queryBox.toFloat(), 4.0f);
    g.setColour(theme::kModePalette);
    g.setFont(juce::FontOptions(14.0f).withStyle("Bold"));
    g.drawText("/ " + juce::String(model_.query()), queryBox.reduced(8, 0), juce::Justification::centredLeft);

    inner.removeFromTop(6);
    const auto& matches = model_.matches();
    if (matches.empty())
    {
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText("No matches", inner, juce::Justification::topLeft);
        return;
    }

    constexpr int kRowH = 24;
    const int maxRows = std::min(static_cast<int>(matches.size()), std::max(1, inner.getHeight() / kRowH));
    for (int i = 0; i < maxRows; ++i)
    {
        const auto& m = matches[static_cast<std::size_t>(i)];
        const auto& e = model_.entryAt(m.entryIndex);
        auto row = inner.removeFromTop(kRowH);
        const bool selected = (i == model_.selectedIndex());
        if (selected)
        {
            g.setColour(theme::kBorderFocused.withAlpha(0.35f));
            g.fillRoundedRectangle(row.toFloat(), 3.0f);
        }

        g.setColour(theme::kModePalette);
        g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
        g.drawText("[" + juce::String(fuzzyEntryKindLabel(e.kind)) + "]",
                   row.removeFromLeft(74).reduced(4, 0),
                   juce::Justification::centredLeft);

        g.setColour(theme::kTextPrimary);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(juce::String(e.label), row.reduced(4, 0), juce::Justification::centredLeft);
    }
}

} // namespace leeos
