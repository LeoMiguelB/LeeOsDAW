#include "model/HelpModel.h"

#include <algorithm>
#include <sstream>

namespace leeos
{

std::vector<HelpPage> HelpModel::parsePages(const std::vector<std::string>& rawTexts)
{
    std::vector<HelpPage> pages;
    pages.reserve(rawTexts.size());
    for (const auto& raw : rawTexts)
    {
        HelpPage page;
        std::istringstream stream(raw);
        std::string line;
        bool sawContent = false;
        while (std::getline(stream, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (!sawContent)
            {
                const auto first = line.find_first_not_of(" \t");
                if (first == std::string::npos)
                    continue;
                sawContent = true;
                if (line[first] == '#')
                {
                    auto hashCount = 0;
                    while (first + static_cast<std::size_t>(hashCount) < line.size()
                           && line[first + static_cast<std::size_t>(hashCount)] == '#')
                        ++hashCount;
                    std::string title = line.substr(first + static_cast<std::size_t>(hashCount));
                    const auto tFirst = title.find_first_not_of(" \t");
                    page.title = (tFirst == std::string::npos) ? std::string{} : title.substr(tFirst);
                    continue; // title line is shown in the header, not the body
                }
                page.title = line.substr(first);
                // Fall through: a non-heading first line is also body content.
            }
            page.lines.push_back(line);
        }
        if (page.title.empty())
            page.title = "Help";
        pages.push_back(std::move(page));
    }
    return pages;
}

void HelpModel::setPages(std::vector<HelpPage> pages)
{
    pages_ = std::move(pages);
    pageIndex_ = 0;
    scrollOffset_ = 0;
    clearPending();
}

void HelpModel::setPagesFromTexts(const std::vector<std::string>& rawTexts)
{
    setPages(parsePages(rawTexts));
}

void HelpModel::setEmbeddedPages()
{
    setPagesFromTexts(embeddedHelpPageTexts());
}

void HelpModel::open(int pageIndex)
{
    open_ = true;
    clearPending();
    goToPage(pageIndex);
}

void HelpModel::close()
{
    open_ = false;
    clearPending();
}

const HelpPage* HelpModel::currentPage() const noexcept
{
    if (pages_.empty() || pageIndex_ < 0 || pageIndex_ >= static_cast<int>(pages_.size()))
        return nullptr;
    return &pages_[static_cast<std::size_t>(pageIndex_)];
}

int HelpModel::currentLineCount() const noexcept
{
    const HelpPage* page = currentPage();
    return page != nullptr ? static_cast<int>(page->lines.size()) : 0;
}

int HelpModel::maxScrollOffset(int visibleLines) const noexcept
{
    return std::max(0, currentLineCount() - std::max(1, visibleLines));
}

std::string HelpModel::pageIndicator() const
{
    const HelpPage* page = currentPage();
    const std::string title = page != nullptr ? page->title : std::string{"Help"};
    return "Page " + std::to_string(pageCount() == 0 ? 0 : pageIndex_ + 1) + "/"
        + std::to_string(pageCount()) + " - " + title;
}

std::vector<std::string> HelpModel::visiblePageLines(int visibleLines) const
{
    std::vector<std::string> out;
    const HelpPage* page = currentPage();
    if (page == nullptr)
        return out;
    const int rows = std::max(1, visibleLines);
    const int start = std::clamp(scrollOffset_, 0, static_cast<int>(page->lines.size()));
    const int end = std::min(start + rows, static_cast<int>(page->lines.size()));
    out.reserve(static_cast<std::size_t>(std::max(0, end - start)));
    for (int i = start; i < end; ++i)
        out.push_back(page->lines[static_cast<std::size_t>(i)]);
    return out;
}

void HelpModel::setVisibleLines(int visibleLines) noexcept
{
    lastVisibleRows_ = std::max(1, visibleLines);
    clampScroll(lastVisibleRows_);
}

void HelpModel::clampScroll(int visibleLines) noexcept
{
    scrollOffset_ = std::clamp(scrollOffset_, 0, maxScrollOffset(visibleLines));
}

void HelpModel::scrollBy(int deltaLines, int visibleLines) noexcept
{
    lastVisibleRows_ = std::max(1, visibleLines);
    scrollOffset_ += deltaLines;
    clampScroll(lastVisibleRows_);
}

void HelpModel::scrollToTop(int visibleLines) noexcept
{
    lastVisibleRows_ = std::max(1, visibleLines);
    scrollOffset_ = 0;
}

void HelpModel::scrollToBottom(int visibleLines) noexcept
{
    lastVisibleRows_ = std::max(1, visibleLines);
    scrollOffset_ = maxScrollOffset(lastVisibleRows_);
}

void HelpModel::nextPage(int count) noexcept
{
    goToPage(pageIndex_ + std::max(1, count));
}

void HelpModel::prevPage(int count) noexcept
{
    goToPage(pageIndex_ - std::max(1, count));
}

void HelpModel::goToPage(int index) noexcept
{
    if (!pages_.empty())
        pageIndex_ = std::clamp(index, 0, static_cast<int>(pages_.size()) - 1);
    else
        pageIndex_ = 0;
    scrollOffset_ = 0;
    clampScroll(lastVisibleRows_);
}

int HelpModel::consumeCountOrDefault(int def) noexcept
{
    const int count = pendingCount_ > 0 ? pendingCount_ : def;
    pendingCount_ = 0;
    return count;
}

void HelpModel::clearPending() noexcept
{
    pendingCount_ = 0;
    gPending_ = false;
    bracketPending_ = 0;
}

HelpKeyResult HelpModel::handleKey(const KeyInput& key, int visibleLines)
{
    HelpKeyResult result;
    result.handled = true; // help swallows every key: nothing leaks underneath
    const int rows = std::max(1, visibleLines);
    lastVisibleRows_ = rows;
    clampScroll(rows);

    if (key.isEscape || key.isFunction1 || (!key.ctrl && key.ch == 'q'))
    {
        clearPending();
        open_ = false;
        result.closeModal = true;
        return result;
    }

    if (key.ch == 0 && !key.isUp && !key.isDown && !key.isLeft && !key.isRight && !key.ctrl)
    {
        clearPending();
        return result;
    }

    // Bracket prefix: [/ previous page, ]/ next page.
    if (bracketPending_ != 0)
    {
        const char prefix = bracketPending_;
        const int count = consumeCountOrDefault(1);
        bracketPending_ = 0;
        if (key.ch == '/')
        {
            if (prefix == '[')
                prevPage(count);
            else
                nextPage(count);
        }
        return result;
    }
    if (!key.ctrl && (key.ch == '[' || key.ch == ']'))
    {
        bracketPending_ = key.ch;
        return result;
    }

    // gg prefix.
    if (gPending_)
    {
        gPending_ = false;
        clearPending();
        if (!key.ctrl && key.ch == 'g')
            scrollToTop(rows);
        return result;
    }

    // Count prefix.
    if (!key.ctrl && !key.alt && key.ch >= '0' && key.ch <= '9')
    {
        if (pendingCount_ == 0 && key.ch == '0')
            return result; // bare 0 is not a motion here
        pendingCount_ = std::min(9999, pendingCount_ * 10 + (key.ch - '0'));
        return result;
    }

    if (key.ctrl && (key.ch == 'd' || key.ch == 'D'))
    {
        const int half = std::max(1, rows / 2) * consumeCountOrDefault(1);
        scrollBy(half, rows);
        return result;
    }
    if (key.ctrl && (key.ch == 'u' || key.ch == 'U'))
    {
        const int half = std::max(1, rows / 2) * consumeCountOrDefault(1);
        scrollBy(-half, rows);
        return result;
    }

    const bool down = key.isDown || (!key.ctrl && key.ch == 'j');
    const bool up = key.isUp || (!key.ctrl && key.ch == 'k');
    const bool right = key.isRight || (!key.ctrl && key.ch == 'l');
    const bool left = key.isLeft || (!key.ctrl && key.ch == 'h');

    if (down)
    {
        scrollBy(consumeCountOrDefault(1), rows);
        return result;
    }
    if (up)
    {
        scrollBy(-consumeCountOrDefault(1), rows);
        return result;
    }
    if (right)
    {
        nextPage(consumeCountOrDefault(1));
        return result;
    }
    if (left)
    {
        prevPage(consumeCountOrDefault(1));
        return result;
    }
    if (!key.ctrl && key.ch == 'g')
    {
        clearPending();
        gPending_ = true;
        return result;
    }
    if (!key.ctrl && key.ch == 'G')
    {
        clearPending();
        scrollToBottom(rows);
        return result;
    }

    clearPending();
    return result;
}

} // namespace leeos
