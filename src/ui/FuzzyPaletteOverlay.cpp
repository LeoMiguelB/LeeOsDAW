#include "ui/FuzzyPaletteOverlay.h"
#include "ui/Theme.h"

#include <algorithm>
#include <array>

namespace leeos
{
namespace
{
constexpr int kPadX = 10;
constexpr int kPadY = 8;
constexpr int kHeaderH = 24;
constexpr int kQueryH = 28;
constexpr int kGapH = 6;
constexpr int kFooterH = 22;
constexpr int kRowH = 24;
} // namespace

FuzzyPaletteOverlay::FuzzyPaletteOverlay(ActivateCallback onActivate)
    : onActivate_(std::move(onActivate))
{
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(true, false);
}

void FuzzyPaletteOverlay::setEntries(std::vector<FuzzyEntry> entries)
{
    model_.setEntries(std::move(entries));
    model_.setVisibleRows(computeVisibleRows());
    repaint();
}

void FuzzyPaletteOverlay::setQuery(const std::string& query)
{
    model_.setQuery(query);
    model_.setVisibleRows(computeVisibleRows());
    repaint();
}

void FuzzyPaletteOverlay::setContextTitle(const std::string& title)
{
    model_.setContextTitle(title);
    repaint();
}

void FuzzyPaletteOverlay::setEmptyHint(const std::string& hint)
{
    model_.setEmptyHint(hint);
    repaint();
}

void FuzzyPaletteOverlay::setTabFilterEnabled(bool enabled)
{
    model_.setTabFilterEnabled(enabled);
    model_.setVisibleRows(computeVisibleRows());
    repaint();
}

void FuzzyPaletteOverlay::cycleTab(int delta)
{
    model_.cycleTab(delta);
    model_.setVisibleRows(computeVisibleRows());
    repaint();
}

void FuzzyPaletteOverlay::moveSelection(int delta)
{
    model_.setVisibleRows(computeVisibleRows());
    model_.moveSelection(delta);
    repaint();
}

void FuzzyPaletteOverlay::pageSelection(int direction)
{
    model_.setVisibleRows(computeVisibleRows());
    model_.pageSelection(direction);
    repaint();
}

void FuzzyPaletteOverlay::scrollBy(int delta)
{
    model_.setVisibleRows(computeVisibleRows());
    model_.scrollBy(delta);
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

int FuzzyPaletteOverlay::computeVisibleRows() const noexcept
{
    const int listH = getHeight() - (kPadY * 2 + kHeaderH + 4 + kQueryH + kGapH + kFooterH + 4);
    return std::max(1, listH / kRowH);
}

void FuzzyPaletteOverlay::resized()
{
    model_.setVisibleRows(computeVisibleRows());
}

int FuzzyPaletteOverlay::rowAtY(int y) const noexcept
{
    constexpr int kListTop = kPadY + kHeaderH + 4 + kQueryH + kGapH;
    const int listBottom = getHeight() - kPadY - kFooterH - 4;
    if (y < kListTop || y >= listBottom)
        return -1;
    const int visRow = (y - kListTop) / kRowH;
    const int row = model_.scrollOffset() + visRow;
    const int count = static_cast<int>(model_.matches().size());
    return (row >= 0 && row < count) ? row : -1;
}

bool FuzzyPaletteOverlay::simulateRowClick(int row)
{
    const int count = static_cast<int>(model_.matches().size());
    if (row < 0 || row >= count)
        return false;
    const int delta = row - model_.selectedIndex();
    if (delta != 0)
        model_.moveSelection(delta);
    repaint();
    return activateSelected();
}

void FuzzyPaletteOverlay::mouseMove(const juce::MouseEvent& e)
{
    const int row = rowAtY(e.y);
    if (row >= 0 && row != model_.selectedIndex())
    {
        model_.moveSelection(row - model_.selectedIndex());
        repaint();
    }
}

void FuzzyPaletteOverlay::mouseDown(const juce::MouseEvent& e)
{
    const int row = rowAtY(e.y);
    if (row >= 0)
        simulateRowClick(row);
}

void FuzzyPaletteOverlay::mouseWheelMove(const juce::MouseEvent& /*e*/,
                                         const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY == 0.0f)
        return;
    const int steps = (wheel.deltaY > 0.0f) ? -2 : 2;
    scrollBy(steps);
}

void FuzzyPaletteOverlay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(juce::Colour(0xf2161923));
    g.fillRoundedRectangle(bounds.toFloat(), 6.0f);

    g.setColour(theme::kModePalette);
    g.drawRoundedRectangle(bounds.toFloat().reduced(1.0f), 6.0f, 2.0f);

    auto inner = bounds.reduced(kPadX, kPadY);

    // 1. Context Title Header + optional filter tabs
    auto header = inner.removeFromTop(kHeaderH);
    if (model_.tabFilterEnabled())
    {
        constexpr std::array<SelectorTab, 4> kTabs = {
            SelectorTab::All,
            SelectorTab::Effects,
            SelectorTab::Instruments,
            SelectorTab::Actions
        };
        auto tabArea = header.removeFromRight(290);
        const int tabW = tabArea.getWidth() / static_cast<int>(kTabs.size());
        for (const auto tab : kTabs)
        {
            auto pill = tabArea.removeFromLeft(tabW).reduced(2, 2);
            const bool active = (model_.activeTab() == tab);
            g.setColour(active ? theme::kModePalette.withAlpha(0.28f) : theme::kBgControl);
            g.fillRoundedRectangle(pill.toFloat(), 3.0f);
            g.setColour(active ? theme::kModePalette : theme::kTextMuted);
            g.setFont(juce::FontOptions(10.5f).withStyle(active ? "Bold" : "Plain"));
            g.drawText(selectorTabLabel(tab), pill, juce::Justification::centred);
        }
    }

    const std::string title = model_.contextTitle().empty()
        ? std::string("Command & Plugin Selector")
        : model_.contextTitle();
    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
    g.drawText(juce::String(title), header.reduced(2, 0), juce::Justification::centredLeft, true);

    inner.removeFromTop(4);

    // 2. Query Input Bar with match counter
    auto queryBox = inner.removeFromTop(kQueryH);
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(queryBox.toFloat(), 4.0f);

    const auto& matches = model_.matches();
    const juce::String countText = juce::String(static_cast<int>(matches.size()))
                                 + "/" + juce::String(static_cast<int>(model_.entryCount()));
    auto countArea = queryBox.removeFromRight(72).reduced(6, 0);
    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(countText, countArea, juce::Justification::centredRight);

    g.setColour(theme::kModePalette);
    g.setFont(juce::FontOptions(14.0f).withStyle("Bold"));
    g.drawText("/ " + juce::String(model_.query()), queryBox.reduced(8, 0), juce::Justification::centredLeft);

    inner.removeFromTop(kGapH);

    // 4. Reserve Footer Keybind Legend at the bottom
    auto footer = inner.removeFromBottom(kFooterH);
    inner.removeFromBottom(4);

    // 3. Scrollable Match List
    if (matches.empty())
    {
        const juce::String emptyMsg = model_.emptyHint().empty()
            ? juce::String("No matches")
            : juce::String(model_.emptyHint());
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(emptyMsg, inner.reduced(6, 6), juce::Justification::topLeft, true);
    }
    else
    {
        const int visRows = std::max(1, inner.getHeight() / kRowH);
        const int totalMatches = static_cast<int>(matches.size());
        const int startIdx = std::clamp(model_.scrollOffset(), 0, std::max(0, totalMatches - 1));
        const int endIdx = std::min(totalMatches, startIdx + visRows);

        for (int i = startIdx; i < endIdx; ++i)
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

            if (!e.shortcutHint.empty())
            {
                const int pillW = std::clamp(static_cast<int>(e.shortcutHint.size()) * 7 + 16, 44, 110);
                auto pill = row.removeFromRight(pillW).reduced(4, 3);
                g.setColour(theme::kBgControl);
                g.fillRoundedRectangle(pill.toFloat(), 3.0f);
                g.setColour(selected ? theme::kAccent : theme::kTextMuted);
                g.setFont(juce::FontOptions(10.5f).withStyle("Bold"));
                g.drawText("[" + juce::String(e.shortcutHint) + "]", pill, juce::Justification::centred);
            }

            g.setColour(theme::kModePalette);
            g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
            g.drawText("[" + juce::String(fuzzyEntryKindLabel(e.kind)) + "]",
                       row.removeFromLeft(74).reduced(4, 0),
                       juce::Justification::centredLeft);

            g.setColour(theme::kTextPrimary);
            g.setFont(juce::FontOptions(12.0f));
            g.drawText(juce::String(e.label), row.reduced(4, 0), juce::Justification::centredLeft, true);
        }
    }

    // Draw Footer Legend
    g.setColour(theme::kBorderUnfocused);
    g.drawHorizontalLine(footer.getY(), static_cast<float>(footer.getX()), static_cast<float>(footer.getRight()));
    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(10.5f));
    const juce::String legend = model_.tabFilterEnabled()
        ? "Ctrl-j/k: Move  Ctrl-d/u: Page  Tab: Filter  Enter: Select  Esc: Close"
        : "Ctrl-j/k: Move  Ctrl-d/u: Page  Enter: Select  Esc: Close";
    g.drawText(legend, footer.reduced(4, 0), juce::Justification::centredLeft, true);
}

} // namespace leeos
