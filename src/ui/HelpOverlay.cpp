#include "ui/HelpOverlay.h"
#include "ui/Theme.h"
#include "ui/Utf8Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

namespace leeos
{

namespace
{

juce::Font helpFont(HelpBlockKind kind, int headingLevel, const HelpInline& run,
                    bool tableHeader = false)
{
    float size = 12.5f;
    if (kind == HelpBlockKind::Heading)
        size = std::max(13.0f, 19.0f - static_cast<float>(std::max(1, headingLevel) - 1) * 1.1f);
    else if (kind == HelpBlockKind::TableRow)
        size = 11.5f;

    const bool bold = run.bold || tableHeader || kind == HelpBlockKind::Heading;
    std::string style;
    if (bold)
        style = "Bold";
    if (run.emphasis)
        style += style.empty() ? "Italic" : " Italic";

    auto options = juce::FontOptions(size);
    if (run.code)
        options = options.withName(juce::Font::getDefaultMonospacedFontName());
    if (!style.empty())
        options = options.withStyle(style);
    return juce::Font(options);
}

float textWidth(const juce::Font& font, const std::string& text)
{
    const auto value = juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
    return juce::GlyphArrangement::getStringWidth(font, value);
}

void appendRun(std::vector<HelpInline>& runs, const HelpInline& style,
               const std::string& text)
{
    if (text.empty())
        return;
    if (!runs.empty() && runs.back().bold == style.bold
        && runs.back().emphasis == style.emphasis && runs.back().code == style.code)
        runs.back().text += text;
    else
        runs.push_back({text, style.bold, style.emphasis, style.code});
}

std::vector<std::vector<HelpInline>> wrapInlineRuns(
    const std::vector<HelpInline>& runs, HelpBlockKind kind, int headingLevel,
    int width, bool tableHeader = false)
{
    std::vector<std::vector<HelpInline>> lines(1);
    float lineWidth = 0.0f;
    bool hasWord = false;
    const int available = std::max(12, width);

    const auto pushWord = [&](const HelpInline& style, const std::string& word,
                              bool needsSpace) {
        const auto font = helpFont(kind, headingLevel, style, tableHeader);
        const float spaceWidth = needsSpace && hasWord ? textWidth(font, " ") : 0.0f;
        const float wordWidth = textWidth(font, word);
        if (hasWord && lineWidth + spaceWidth + wordWidth > static_cast<float>(available))
        {
            lines.emplace_back();
            lineWidth = 0.0f;
            hasWord = false;
        }

        if (wordWidth <= static_cast<float>(available))
        {
            if (needsSpace && hasWord)
            {
                appendRun(lines.back(), style, " ");
                lineWidth += spaceWidth;
            }
            appendRun(lines.back(), style, word);
            lineWidth += wordWidth;
            hasWord = true;
            return;
        }

        const auto unicode = juce::String::fromUTF8(word.data(), static_cast<int>(word.size()));
        for (int i = 0; i < unicode.length(); ++i)
        {
            const auto codepoint = juce::String::charToString(unicode[i]).toStdString();
            const float glyphWidth = textWidth(font, codepoint);
            if (hasWord && lineWidth + glyphWidth > static_cast<float>(available))
            {
                lines.emplace_back();
                lineWidth = 0.0f;
                hasWord = false;
            }
            appendRun(lines.back(), style, codepoint);
            lineWidth += glyphWidth;
            hasWord = true;
        }
    };

    bool pendingSpace = false;
    for (const auto& run : runs)
    {
        std::string word;
        const auto flushWord = [&]() {
            if (!word.empty())
            {
                pushWord(run, word, pendingSpace);
                pendingSpace = false;
                word.clear();
            }
        };
        for (const unsigned char ch : run.text)
        {
            if (std::isspace(ch) != 0)
            {
                flushWord();
                pendingSpace = true;
            }
            else
                word.push_back(static_cast<char>(ch));
        }
        flushWord();
    }

    while (lines.size() > 1 && lines.back().empty())
        lines.pop_back();
    if (lines.size() == 1 && lines.front().empty())
        lines.clear();
    return lines;
}

void drawRuns(juce::Graphics& g, const std::vector<HelpInline>& runs,
              HelpBlockKind kind, int headingLevel, int x, int y, int width,
              int lineHeight, bool tableHeader = false)
{
    float cursorX = static_cast<float>(x);
    for (const auto& run : runs)
    {
        const auto font = helpFont(kind, headingLevel, run, tableHeader);
        const float runWidth = textWidth(font, run.text);
        g.setColour(run.code ? theme::kAccent : theme::kTextPrimary);
        g.setFont(font);
        const int drawWidth = std::max(1, std::min(width, static_cast<int>(std::ceil(runWidth + 2.0f))));
        g.drawText(juce::String::fromUTF8(run.text.data(), static_cast<int>(run.text.size())),
                   static_cast<int>(std::round(cursorX)), y, drawWidth, lineHeight,
                   juce::Justification::centredLeft, false);
        cursorX += runWidth;
    }
}

HelpOverlay::VisualRow emptyRow(HelpBlockKind kind)
{
    HelpOverlay::VisualRow row;
    row.kind = kind;
    row.spacer = true;
    return row;
}

} // namespace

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
    pageIndicator_ = model.pageIndicator();
    scrollOffset_ = model.scrollOffset();
    pendingCount_ = model.pendingCount();
    gPending_ = model.gPending();
    const Layout layout = computeLayout();
    buildVisualRows(page, layout.content.getWidth() - 12);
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

void HelpOverlay::buildVisualRows(const HelpPage* page, int contentWidth)
{
    rows_.clear();
    if (page == nullptr)
        return;

    HelpBlockKind previousKind = HelpBlockKind::HorizontalRule;
    bool havePrevious = false;
    for (std::size_t blockIndex = 0; blockIndex < page->blocks.size(); ++blockIndex)
    {
        const auto& block = page->blocks[blockIndex];
        const bool relatedTableRows = havePrevious
            && previousKind == HelpBlockKind::TableRow
            && block.kind == HelpBlockKind::TableRow;
        const bool relatedListItems = havePrevious
            && previousKind == HelpBlockKind::ListItem
            && block.kind == HelpBlockKind::ListItem;
        if (havePrevious && !relatedTableRows && !relatedListItems)
            rows_.push_back(emptyRow(HelpBlockKind::HorizontalRule));

        if (block.kind == HelpBlockKind::TableRow)
        {
            std::size_t tableEnd = blockIndex;
            std::size_t columnCount = 0;
            while (tableEnd < page->blocks.size()
                   && page->blocks[tableEnd].kind == HelpBlockKind::TableRow)
            {
                columnCount = std::max(columnCount, page->blocks[tableEnd].cells.size());
                ++tableEnd;
            }
            columnCount = std::max<std::size_t>(1, columnCount);
            const int gap = 12;
            const int cellWidth = std::max(24,
                (contentWidth - static_cast<int>(columnCount - 1) * gap) / static_cast<int>(columnCount));
            for (std::size_t tableRow = blockIndex; tableRow < tableEnd; ++tableRow)
            {
                const auto& source = page->blocks[tableRow];
                std::vector<std::vector<std::vector<HelpInline>>> cellWrapped;
                std::size_t visualLineCount = 1;
                for (std::size_t cell = 0; cell < columnCount; ++cell)
                {
                    const std::vector<HelpInline> empty;
                    const auto& cellRuns = cell < source.cells.size() ? source.cells[cell] : empty;
                    auto wrapped = wrapInlineRuns(cellRuns, HelpBlockKind::TableRow, 0,
                                                  cellWidth - 8, source.tableHeader);
                    if (wrapped.empty())
                        wrapped.emplace_back();
                    visualLineCount = std::max(visualLineCount, wrapped.size());
                    cellWrapped.push_back(std::move(wrapped));
                }

                for (std::size_t visualLine = 0; visualLine < visualLineCount; ++visualLine)
                {
                    VisualRow row = emptyRow(HelpBlockKind::TableRow);
                    row.tableHeader = source.tableHeader;
                    row.tableFirst = tableRow == blockIndex && visualLine == 0;
                    row.tableLast = tableRow + 1 == tableEnd && visualLine + 1 == visualLineCount;
                    row.cells.resize(columnCount);
                    for (std::size_t cell = 0; cell < columnCount; ++cell)
                        if (visualLine < cellWrapped[cell].size())
                            row.cells[cell] = std::move(cellWrapped[cell][visualLine]);
                    rows_.push_back(std::move(row));
                }
            }
            blockIndex = tableEnd - 1;
        }
        else if (block.kind == HelpBlockKind::HorizontalRule)
            rows_.push_back(VisualRow{.kind = HelpBlockKind::HorizontalRule});
        else
        {
            const int indent = block.kind == HelpBlockKind::ListItem
                ? 22 + block.listDepth * 18
                : 0;
            auto wrapped = wrapInlineRuns(block.inlines, block.kind, block.headingLevel,
                                          contentWidth - indent);
            if (wrapped.empty())
                wrapped.emplace_back();
            for (std::size_t line = 0; line < wrapped.size(); ++line)
            {
                VisualRow row = emptyRow(block.kind);
                row.headingLevel = block.headingLevel;
                row.listDepth = block.listDepth;
                row.listOrdinal = block.listOrdinal;
                row.listOrdered = block.listOrdered;
                row.listContinuation = line > 0;
                row.inlines = std::move(wrapped[line]);
                rows_.push_back(std::move(row));
            }
        }
        previousKind = block.kind;
        havePrevious = true;
    }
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

    g.setColour(juce::Colour(0xf7161923));
    g.fillRoundedRectangle(modal.toFloat(), 6.0f);
    g.setColour(theme::kModePalette);
    g.drawRoundedRectangle(modal.toFloat().reduced(1.0f), 6.0f, 2.0f);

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

    const auto content = layout.content;
    const int start = std::clamp(scrollOffset_, 0, static_cast<int>(rows_.size()));
    const int end = std::min(start + layout.visibleRows, static_cast<int>(rows_.size()));
    const int tableGap = 12;
    for (int rowIndex = start; rowIndex < end; ++rowIndex)
    {
        const auto& row = rows_[static_cast<std::size_t>(rowIndex)];
        const int y = content.getY() + (rowIndex - start) * layout.lineHeight;
        if (row.spacer)
            continue;
        if (row.kind == HelpBlockKind::HorizontalRule)
        {
            g.setColour(theme::kBorderUnfocused.withAlpha(0.65f));
            g.drawLine(static_cast<float>(content.getX()), static_cast<float>(y + layout.lineHeight / 2),
                       static_cast<float>(content.getRight() - 8), static_cast<float>(y + layout.lineHeight / 2), 1.0f);
            continue;
        }

        if (row.kind == HelpBlockKind::TableRow)
        {
            const int columnCount = std::max(1, static_cast<int>(row.cells.size()));
            const int cellWidth = (content.getWidth() - (columnCount - 1) * tableGap) / columnCount;
            if (row.tableHeader)
            {
                g.setColour(theme::kBgHeader.withAlpha(0.7f));
                g.fillRect(content.getX(), y, content.getWidth() - 8, layout.lineHeight);
            }
            if (row.tableFirst)
            {
                g.setColour(theme::kBorderUnfocused.withAlpha(0.75f));
                g.drawLine(static_cast<float>(content.getX()), static_cast<float>(y),
                           static_cast<float>(content.getRight() - 8), static_cast<float>(y), 1.0f);
            }
            for (int cell = 0; cell < columnCount; ++cell)
            {
                const int x = content.getX() + cell * (cellWidth + tableGap) + 4;
                drawRuns(g, row.cells[static_cast<std::size_t>(cell)], row.kind, 0,
                         x, y, cellWidth - 8, layout.lineHeight, row.tableHeader);
                if (cell > 0)
                {
                    g.setColour(theme::kBorderUnfocused.withAlpha(0.35f));
                    const int separatorX = content.getX() + cell * (cellWidth + tableGap) - tableGap / 2;
                    g.drawLine(static_cast<float>(separatorX), static_cast<float>(y + 3),
                               static_cast<float>(separatorX), static_cast<float>(y + layout.lineHeight - 3), 1.0f);
                }
            }
            if (row.tableHeader || row.tableLast)
            {
                g.setColour(theme::kBorderUnfocused.withAlpha(0.75f));
                g.drawLine(static_cast<float>(content.getX()), static_cast<float>(y + layout.lineHeight - 1),
                           static_cast<float>(content.getRight() - 8), static_cast<float>(y + layout.lineHeight - 1), 1.0f);
            }
            continue;
        }

        int x = content.getX() + 4;
        if (row.kind == HelpBlockKind::ListItem)
        {
            x += row.listDepth * 18;
            if (!row.listContinuation)
            {
                if (row.listOrdered)
                {
                    const std::string marker = std::to_string(row.listOrdinal) + ".";
                    g.setColour(theme::kTextMuted);
                    g.setFont(juce::FontOptions(12.0f));
                    g.drawText(juce::String(marker.c_str()), x, y, 18, layout.lineHeight,
                               juce::Justification::centredLeft);
                }
                else
                {
                    g.setColour(theme::kModePalette);
                    g.fillEllipse(static_cast<float>(x + 5), static_cast<float>(y + 8), 4.0f, 4.0f);
                }
            }
            x += 18;
        }
        drawRuns(g, row.inlines, row.kind, row.headingLevel, x, y,
                 content.getRight() - 8 - x, layout.lineHeight);
    }
    if (rows_.empty())
    {
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(12.5f));
        g.drawText("No help available.", content.getX(), content.getY(),
                   content.getWidth(), layout.lineHeight, juce::Justification::centredLeft);
    }

    if (static_cast<int>(rows_.size()) > layout.visibleRows)
    {
        const auto track = juce::Rectangle<int>(content.getRight() - 4, content.getY(), 4, content.getHeight());
        g.setColour(theme::kBgControl);
        g.fillRoundedRectangle(track.toFloat(), 2.0f);
        const float frac = static_cast<float>(layout.visibleRows) / static_cast<float>(rows_.size());
        const float pos = static_cast<float>(start) / static_cast<float>(
            std::max(1, static_cast<int>(rows_.size()) - layout.visibleRows));
        const int thumbH = std::max(12, static_cast<int>(track.getHeight() * frac));
        const int thumbY = track.getY() + static_cast<int>(pos * static_cast<float>(track.getHeight() - thumbH));
        g.setColour(theme::kModePalette);
        g.fillRoundedRectangle(juce::Rectangle<int>(track.getX(), thumbY, track.getWidth(), thumbH).toFloat(), 2.0f);
    }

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
    const int deltaRows = (deltaY > 0.0f) ? -3 : 3;
    if (callbacks_.onScrollBy)
        callbacks_.onScrollBy(deltaRows, visibleLines());
    repaint();
}

} // namespace leeos
