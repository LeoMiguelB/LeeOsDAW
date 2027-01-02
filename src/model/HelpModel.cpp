#include "model/HelpModel.h"

#include <md4c.h>

#include <algorithm>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace leeos
{

namespace
{

struct ListState
{
    bool ordered = false;
    int nextOrdinal = 1;
};

struct BlockFrame
{
    MD_BLOCKTYPE type = MD_BLOCK_DOC;
    bool ownsBlock = false;
};

struct CellTarget
{
    std::size_t rowIndex = 0;
    std::size_t cellIndex = 0;
};

struct ParseContext
{
    HelpPage page;
    std::vector<std::size_t> blockStack;
    std::vector<BlockFrame> frameStack;
    std::vector<ListState> listStack;
    std::vector<CellTarget> cellStack;
    std::optional<std::size_t> tableRowIndex;
    bool inTableHeader = false;
    int boldDepth = 0;
    int emphasisDepth = 0;
    int codeDepth = 0;
    std::exception_ptr callbackException;
};

template <typename Callback>
int guardedCallback(void* userdata, Callback&& callback) noexcept
{
    auto& context = *static_cast<ParseContext*>(userdata);
    try
    {
        callback(context);
        return 0;
    }
    catch (...)
    {
        context.callbackException = std::current_exception();
    }
    return 1;
}

void pushBlock(ParseContext& context, HelpBlock block)
{
    context.page.blocks.push_back(std::move(block));
    context.blockStack.push_back(context.page.blocks.size() - 1);
}

void appendInline(std::vector<HelpInline>& inlines, const std::string& text,
                  bool bold, bool emphasis, bool code)
{
    if (text.empty())
        return;

    if (!inlines.empty() && inlines.back().bold == bold
        && inlines.back().emphasis == emphasis && inlines.back().code == code)
    {
        inlines.back().text += text;
        return;
    }
    inlines.push_back({text, bold, emphasis, code});
}

void appendText(ParseContext& context, const std::string& text, bool code)
{
    if (context.cellStack.empty() && context.blockStack.empty())
        return;

    std::string normalized;
    normalized.reserve(text.size());
    for (const char ch : text)
        normalized.push_back((ch == '\r' || ch == '\n' || ch == '\t') ? ' ' : ch);

    if (!context.cellStack.empty())
    {
        const auto target = context.cellStack.back();
        auto& row = context.page.blocks[target.rowIndex];
        appendInline(row.cells[target.cellIndex], normalized,
                     context.boldDepth > 0, context.emphasisDepth > 0,
                     code || context.codeDepth > 0);
        return;
    }

    auto& block = context.page.blocks[context.blockStack.back()];
    appendInline(block.inlines, normalized, context.boldDepth > 0,
                 context.emphasisDepth > 0, code || context.codeDepth > 0);
}

std::string plainText(const std::vector<HelpInline>& inlines)
{
    std::string text;
    for (const auto& run : inlines)
        text += run.text;
    return text;
}

int enterBlock(MD_BLOCKTYPE type, void* detail, void* userdata)
{
    return guardedCallback(userdata, [type, detail](ParseContext& context) {
        BlockFrame frame{type, false};
        switch (type)
        {
        case MD_BLOCK_H:
        {
            HelpBlock block;
            block.kind = HelpBlockKind::Heading;
            block.headingLevel = static_cast<int>(static_cast<MD_BLOCK_H_DETAIL*>(detail)->level);
            pushBlock(context, std::move(block));
            frame.ownsBlock = true;
            break;
        }
        case MD_BLOCK_P:
            if (context.blockStack.empty())
            {
                HelpBlock block;
                block.kind = HelpBlockKind::Paragraph;
                pushBlock(context, std::move(block));
                frame.ownsBlock = true;
            }
            break;
        case MD_BLOCK_UL:
            context.listStack.push_back({false, 1});
            break;
        case MD_BLOCK_OL:
        {
            const auto* ordered = static_cast<MD_BLOCK_OL_DETAIL*>(detail);
            context.listStack.push_back({true, static_cast<int>(ordered->start)});
            break;
        }
        case MD_BLOCK_LI:
        {
            HelpBlock block;
            block.kind = HelpBlockKind::ListItem;
            if (!context.listStack.empty())
            {
                auto& list = context.listStack.back();
                block.listDepth = static_cast<int>(context.listStack.size()) - 1;
                block.listOrdered = list.ordered;
                block.listOrdinal = list.nextOrdinal++;
            }
            pushBlock(context, std::move(block));
            frame.ownsBlock = true;
            break;
        }
        case MD_BLOCK_HR:
        {
            HelpBlock block;
            block.kind = HelpBlockKind::HorizontalRule;
            context.page.blocks.push_back(std::move(block));
            break;
        }
        case MD_BLOCK_TR:
        {
            HelpBlock block;
            block.kind = HelpBlockKind::TableRow;
            block.tableHeader = context.inTableHeader;
            context.page.blocks.push_back(std::move(block));
            context.tableRowIndex = context.page.blocks.size() - 1;
            context.blockStack.push_back(*context.tableRowIndex);
            frame.ownsBlock = true;
            break;
        }
        case MD_BLOCK_THEAD:
            context.inTableHeader = true;
            break;
        case MD_BLOCK_TBODY:
            context.inTableHeader = false;
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            if (context.tableRowIndex.has_value())
            {
                auto& row = context.page.blocks[*context.tableRowIndex];
                row.cells.emplace_back();
                context.cellStack.push_back(
                    {*context.tableRowIndex, row.cells.size() - 1});
            }
            break;
        case MD_BLOCK_CODE:
        {
            HelpBlock block;
            block.kind = HelpBlockKind::Paragraph;
            pushBlock(context, std::move(block));
            frame.ownsBlock = true;
            ++context.codeDepth;
            break;
        }
        default:
            break;
        }
        context.frameStack.push_back(frame);
    });
}

int leaveBlock(MD_BLOCKTYPE type, void*, void* userdata)
{
    return guardedCallback(userdata, [type](ParseContext& context) {
        if (context.frameStack.empty() || context.frameStack.back().type != type)
            throw std::runtime_error("Mismatched md4c block callbacks");

        const BlockFrame frame = context.frameStack.back();
        context.frameStack.pop_back();
        if ((type == MD_BLOCK_TH || type == MD_BLOCK_TD) && !context.cellStack.empty())
            context.cellStack.pop_back();
        if (type == MD_BLOCK_THEAD || type == MD_BLOCK_TBODY)
            context.inTableHeader = false;
        if (type == MD_BLOCK_UL || type == MD_BLOCK_OL)
        {
            if (!context.listStack.empty())
                context.listStack.pop_back();
        }
        if (type == MD_BLOCK_CODE && context.codeDepth > 0)
            --context.codeDepth;
        if (frame.ownsBlock)
        {
            if (context.blockStack.empty())
                throw std::runtime_error("Missing md4c block context");
            context.blockStack.pop_back();
        }
        if (type == MD_BLOCK_TR)
            context.tableRowIndex.reset();
    });
}

int enterSpan(MD_SPANTYPE type, void*, void* userdata)
{
    return guardedCallback(userdata, [type](ParseContext& context) {
        if (type == MD_SPAN_STRONG)
            ++context.boldDepth;
        else if (type == MD_SPAN_EM)
            ++context.emphasisDepth;
        else if (type == MD_SPAN_CODE)
            ++context.codeDepth;
    });
}

int leaveSpan(MD_SPANTYPE type, void*, void* userdata)
{
    return guardedCallback(userdata, [type](ParseContext& context) {
        if (type == MD_SPAN_STRONG && context.boldDepth > 0)
            --context.boldDepth;
        else if (type == MD_SPAN_EM && context.emphasisDepth > 0)
            --context.emphasisDepth;
        else if (type == MD_SPAN_CODE && context.codeDepth > 0)
            --context.codeDepth;
    });
}

int textCallback(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* userdata)
{
    return guardedCallback(userdata, [type, text, size](ParseContext& context) {
        if (size == 0)
            return;
        if (type == MD_TEXT_BR || type == MD_TEXT_SOFTBR)
        {
            appendText(context, " ", false);
            return;
        }
        if (type == MD_TEXT_HTML || type == MD_TEXT_NULLCHAR)
            return;
        appendText(context, std::string(text, static_cast<std::size_t>(size)),
                   type == MD_TEXT_CODE || type == MD_TEXT_LATEXMATH);
    });
}

} // namespace

std::vector<HelpPage> HelpModel::parsePages(const std::vector<std::string>& rawTexts)
{
    std::vector<HelpPage> pages;
    pages.reserve(rawTexts.size());

    MD_PARSER parser{};
    parser.abi_version = 0;
    parser.flags = MD_FLAG_TABLES | MD_FLAG_COLLAPSEWHITESPACE | MD_FLAG_NOHTML;
    parser.enter_block = enterBlock;
    parser.leave_block = leaveBlock;
    parser.enter_span = enterSpan;
    parser.leave_span = leaveSpan;
    parser.text = textCallback;

    for (const auto& raw : rawTexts)
    {
        if (raw.size() > static_cast<std::size_t>(std::numeric_limits<MD_SIZE>::max()))
            throw std::length_error("Help Markdown page exceeds md4c input limit");

        ParseContext context;
        const int result = md_parse(raw.data(), static_cast<MD_SIZE>(raw.size()),
                                    &parser, &context);
        if (result != 0)
        {
            if (context.callbackException)
                std::rethrow_exception(context.callbackException);
            throw std::runtime_error(
                "Could not parse embedded help Markdown: md4c returned "
                + std::to_string(result));
        }

        if (!context.page.blocks.empty()
            && context.page.blocks.front().kind == HelpBlockKind::Heading
            && context.page.blocks.front().headingLevel == 1)
        {
            context.page.title = plainText(context.page.blocks.front().inlines);
            context.page.blocks.erase(context.page.blocks.begin());
        }
        else if (!context.page.blocks.empty())
        {
            const auto& first = context.page.blocks.front();
            context.page.title = first.kind == HelpBlockKind::TableRow
                ? (first.cells.empty() ? std::string{} : plainText(first.cells.front()))
                : plainText(first.inlines);
        }

        if (context.page.title.empty())
            context.page.title = "Help";
        pages.push_back(std::move(context.page));
    }
    return pages;
}

void HelpModel::setPages(std::vector<HelpPage> pages)
{
    pages_ = std::move(pages);
    pageIndex_ = 0;
    scrollOffset_ = 0;
    totalVisualRows_ = 0;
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

int HelpModel::currentBlockCount() const noexcept
{
    const HelpPage* page = currentPage();
    return page != nullptr ? static_cast<int>(page->blocks.size()) : 0;
}

int HelpModel::maxScrollOffset(int visibleRows) const noexcept
{
    return std::max(0, totalVisualRows_ - std::max(1, visibleRows));
}

std::string HelpModel::pageIndicator() const
{
    const HelpPage* page = currentPage();
    const std::string title = page != nullptr ? page->title : std::string{"Help"};
    return "Page " + std::to_string(pageCount() == 0 ? 0 : pageIndex_ + 1) + "/"
        + std::to_string(pageCount()) + " - " + title;
}

void HelpModel::setVisualRowCounts(int totalRows, int visibleRows) noexcept
{
    totalVisualRows_ = std::max(0, totalRows);
    lastVisibleRows_ = std::max(1, visibleRows);
    clampScroll(lastVisibleRows_);
}

void HelpModel::clampScroll(int visibleRows) noexcept
{
    scrollOffset_ = std::clamp(scrollOffset_, 0, maxScrollOffset(visibleRows));
}

void HelpModel::scrollBy(int deltaRows, int visibleRows) noexcept
{
    lastVisibleRows_ = std::max(1, visibleRows);
    scrollOffset_ += deltaRows;
    clampScroll(lastVisibleRows_);
}

void HelpModel::scrollToTop(int visibleRows) noexcept
{
    lastVisibleRows_ = std::max(1, visibleRows);
    scrollOffset_ = 0;
}

void HelpModel::scrollToBottom(int visibleRows) noexcept
{
    lastVisibleRows_ = std::max(1, visibleRows);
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

HelpKeyResult HelpModel::handleKey(const KeyInput& key, int visibleRows)
{
    HelpKeyResult result;
    result.handled = true;
    const int rows = std::max(1, visibleRows);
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

    if (gPending_)
    {
        gPending_ = false;
        clearPending();
        if (!key.ctrl && key.ch == 'g')
            scrollToTop(rows);
        return result;
    }

    if (!key.ctrl && !key.alt && key.ch >= '0' && key.ch <= '9')
    {
        if (pendingCount_ == 0 && key.ch == '0')
            return result;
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
