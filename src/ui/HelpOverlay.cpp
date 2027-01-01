#include "ui/HelpOverlay.h"
#include "ui/Theme.h"
#include "ui/Utf8Text.h"

#include <algorithm>
#include <cmath>

namespace leeos
{

HelpOverlay::HelpOverlay(Callbacks callbacks)
    : callbacks_(std::move(callbacks))
{
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(true, false);
}

void HelpOverlay::setViewData(const HelpModel& model)
{
    const HelpPage* page = model.currentPage();
    title_ = page != nullptr ? page->title : std::string{"Help"};
    lines_ = page != nullptr ? page->lines : std::vector<std::string>{};
    pageIndicator_ = model.pageIndicator();
    scrollOffset_ = model.scrollOffset();
    pendingCount_ = model.pendingCount();
    gPending_ = model.gPending();
    repaint();
}

HelpOverlay::Layout HelpOverlay::computeLayout() const
{
    Layout layout;
    const auto bounds = getLocalBounds();
    const int modalW = std::min(860, std::max(420, bounds.getWidth() - 60));
    const int modalH = std::min(520, std::max(300, bounds.getHeight() - 80));
    layout.modal = juce::Rectangle<int>(
        (bounds.getWidth() - modalW) / 2,
        (bounds.getHeight() - modalH) / 2,
        modalW,
        modalH);

    auto content = layout.modal;
    content.removeFromTop(layout.headerHeight);
    content.removeFromBottom(layout.footerHeight);
    layout.content = content.reduced(12, 8);
    layout.visibleRows = std::max(1, layout.content.getHeight() / layout.lineHeight);
    return layout;
}

int HelpOverlay::visibleLines() const
{
    return computeLayout().visibleRows;
}

void HelpOverlay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(juce::Colour(0x940a0b10));
    g.fillRect(bounds);

    const Layout layout = computeLayout();
    const auto modal = layout.modal;

    // Modal frame (same visual language as SamplePickerOverlay).
    g.setColour(juce::Colour(0xf7161923));
    g.fillRoundedRectangle(modal.toFloat(), 6.0f);
    g.setColour(theme::kModePalette);
    g.drawRoundedRectangle(modal.toFloat().reduced(1.0f), 6.0f, 2.0f);

    // Header bar with page indicator.
    auto header = modal.withHeight(layout.headerHeight);
    g.setColour(theme::kBgHeader);
    g.fillRoundedRectangle(header.toFloat(), 5.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(header.getX()), static_cast<float>(header.getBottom()),
               static_cast<float>(header.getRight()), static_cast<float>(header.getBottom()), 1.0f);

    g.setColour(theme::kModePalette);
    g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
    g.drawText("HELP", header.getX() + 12, header.getY(), 60, header.getHeight(),
               juce::Justification::centredLeft);

    const int chipW = std::min(420, std::max(180, static_cast<int>(pageIndicator_.size()) * 7 + 16));
    const juce::Rectangle<int> chip(header.getX() + 80, header.getY() + 6, chipW, header.getHeight() - 12);
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(chip.toFloat(), 3.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawRoundedRectangle(chip.toFloat(), 3.0f, 1.0f);
    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
    g.drawText(ui_text::fromUtf8(pageIndicator_), chip.reduced(6, 0),
               juce::Justification::centredLeft);

    // Title + pending-count showcmd, right-aligned in the header.
    std::string headerRight = title_;
    if (pendingCount_ > 0)
        headerRight += "  [" + std::to_string(pendingCount_) + "]";
    else if (gPending_)
        headerRight += "  [g]";
    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(ui_text::fromUtf8(headerRight),
               chip.getRight() + 8, header.getY(),
               header.getRight() - chip.getRight() - 20, header.getHeight(),
               juce::Justification::centredRight);

    // Body lines: every line of the page is reachable via scrollOffset_.
    const auto content = layout.content;
    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(12.0f).withName(juce::Font::getDefaultMonospacedFontName()));
    const int start = std::clamp(scrollOffset_, 0, static_cast<int>(lines_.size()));
    const int end = std::min(start + layout.visibleRows, static_cast<int>(lines_.size()));
    for (int i = start; i < end; ++i)
    {
        const int y = content.getY() + (i - start) * layout.lineHeight;
        g.drawText(ui_text::fromUtf8(lines_[static_cast<std::size_t>(i)]),
                   content.getX(), y, content.getWidth() - 10, layout.lineHeight,
                   juce::Justification::centredLeft);
    }
    if (lines_.empty())
    {
        g.setColour(theme::kTextMuted);
        g.drawText("No help available.", content.getX(), content.getY(),
                   content.getWidth(), layout.lineHeight, juce::Justification::centredLeft);
    }

    // Scrollbar thumb (position within the full page).
    if (!lines_.empty() && static_cast<int>(lines_.size()) > layout.visibleRows)
    {
        const auto track = juce::Rectangle<int>(content.getRight() - 4, content.getY(), 4, content.getHeight());
        g.setColour(theme::kBgControl);
        g.fillRoundedRectangle(track.toFloat(), 2.0f);
        const float frac = static_cast<float>(layout.visibleRows) / static_cast<float>(lines_.size());
        const float pos = static_cast<float>(start) / static_cast<float>(std::max(1, static_cast<int>(lines_.size()) - layout.visibleRows));
        const int thumbH = std::max(12, static_cast<int>(track.getHeight() * frac));
        const int thumbY = track.getY() + static_cast<int>(pos * static_cast<float>(track.getHeight() - thumbH));
        g.setColour(theme::kModePalette);
        g.fillRoundedRectangle(juce::Rectangle<int>(track.getX(), thumbY, track.getWidth(), thumbH).toFloat(), 2.0f);
    }

    // Footer legend: must match HelpModel bindings exactly.
    auto footer = modal.withY(modal.getBottom() - layout.footerHeight).withHeight(layout.footerHeight);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(footer.getX()), static_cast<float>(footer.getY()),
               static_cast<float>(footer.getRight()), static_cast<float>(footer.getY()), 1.0f);
    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(10.5f));
    g.drawText("j/k/arrows scroll (5j count)  Ctrl-d/u half-page  gg/G top/bottom",
               footer.getX() + 10, footer.getY() + 3, footer.getWidth() - 20, 18,
               juce::Justification::centred);
    g.drawText("h/l, [/ ]/ pages  q/Esc/F1 close",
               footer.getX() + 10, footer.getY() + 22, footer.getWidth() - 20, 18,
               juce::Justification::centred);
}

void HelpOverlay::mouseDown(const juce::MouseEvent& event)
{
    const Layout layout = computeLayout();
    if (!layout.modal.contains(event.getPosition()) && callbacks_.onClose)
        callbacks_.onClose();
}

void HelpOverlay::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    simulateWheelScroll(wheel.deltaY);
}

void HelpOverlay::simulateWheelScroll(float deltaY)
{
    if (std::abs(deltaY) < 1e-4f)
        return;
    const int deltaLines = (deltaY > 0.0f) ? -3 : 3;
    if (callbacks_.onScrollBy)
        callbacks_.onScrollBy(deltaLines, visibleLines());
    repaint();
}

} // namespace leeos
