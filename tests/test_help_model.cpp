#include <catch2/catch_test_macros.hpp>

#include "model/CommandParser.h"
#include "model/HelpModel.h"
#include "model/ModalInputRouter.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

using namespace leeos;

namespace
{

KeyInput keyChar(char ch, bool ctrl = false, bool shift = false)
{
    KeyInput k;
    k.ch = ch;
    k.ctrl = ctrl;
    k.shift = shift;
    return k;
}

KeyInput keyArrowDown()
{
    KeyInput k;
    k.isDown = true;
    return k;
}

HelpModel makeModel(int linesPerPage = 30, int pageCount = 3)
{
    std::vector<HelpPage> pages;
    for (int p = 0; p < pageCount; ++p)
    {
        HelpPage page;
        page.title = "Page " + std::to_string(p + 1);
        for (int i = 0; i < linesPerPage; ++i)
            page.lines.push_back("line " + std::to_string(i));
        pages.push_back(std::move(page));
    }
    HelpModel model;
    model.setPages(std::move(pages));
    model.open(0);
    return model;
}

void feed(HelpModel& model, const std::string& keys, int visibleLines = 10)
{
    for (char c : keys)
        model.handleKey(keyChar(c), visibleLines);
}

} // namespace

TEST_CASE("HelpModel parses markdown titles and keeps every line", "[help][model]")
{
    HelpModel model;
    model.setPagesFromTexts({
        "# Basic Navigation\n\n## Moving\n- **h** - left\n- **j** - down\n",
        "No heading here\nsecond line\n",
    });

    REQUIRE(model.pageCount() == 2);
    REQUIRE(model.pages()[0].title == "Basic Navigation");
    // Title line shown in header; blank + body lines kept in order.
    REQUIRE(model.pages()[0].lines.size() == 4u);
    REQUIRE(model.pages()[0].lines[2] == "- **h** - left");
    REQUIRE(model.pages()[1].title == "No heading here");
    REQUIRE(model.pages()[1].lines.size() == 2u);
    REQUIRE(model.pageIndicator() == "Page 1/2 - Basic Navigation");
}

TEST_CASE("HelpModel embedded pages are the on-disk help_pages markdown", "[help][model][embedded]")
{
    std::vector<std::string> onDisk;
    const auto dir = std::filesystem::path(LEEOS_SOURCE_DIR) / "src" / "ui" / "help_pages";
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir))
        if (entry.path().extension() == ".md")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    REQUIRE(files.size() == 5u);
    for (const auto& f : files)
    {
        std::ifstream in(f, std::ios::binary);
        REQUIRE(in.good());
        std::ostringstream ss;
        ss << in.rdbuf();
        onDisk.push_back(ss.str());
    }

    REQUIRE(embeddedHelpPageTexts() == onDisk);

    HelpModel model;
    model.setEmbeddedPages();
    REQUIRE(model.pageCount() == 5);
    REQUIRE(model.pages()[0].title == "Basic Navigation");
    REQUIRE(model.pages()[4].title == "File Operations");
    for (const auto& page : model.pages())
        REQUIRE_FALSE(page.lines.empty());
}

TEST_CASE("HelpModel scroll clamps at top and bottom", "[help][model]")
{
    HelpModel model = makeModel(30, 1); // 30 lines, visible 10 -> max offset 20

    feed(model, std::string(25, 'j'));
    REQUIRE(model.scrollOffset() == 20);
    REQUIRE(model.maxScrollOffset(10) == 20);

    feed(model, std::string(25, 'k'));
    REQUIRE(model.scrollOffset() == 0);

    // All lines reachable: bottom window ends at the last line.
    feed(model, "G");
    const auto visible = model.visiblePageLines(10);
    REQUIRE(visible.size() == 10u);
    REQUIRE(visible.back() == "line 29");
}

TEST_CASE("HelpModel counted motions and arrows", "[help][model]")
{
    HelpModel model = makeModel();

    feed(model, "5j");
    REQUIRE(model.scrollOffset() == 5);

    feed(model, "3k");
    REQUIRE(model.scrollOffset() == 2);

    const auto res = model.handleKey(keyArrowDown(), 10);
    REQUIRE(res.handled);
    REQUIRE_FALSE(res.closeModal);
    REQUIRE(model.scrollOffset() == 3);

    // Count does not leak into the next motion.
    feed(model, "12j");
    REQUIRE(model.pendingCount() == 0);
    REQUIRE(model.scrollOffset() == 15);

    // Bare 0 is not a count start.
    feed(model, "0j");
    REQUIRE(model.scrollOffset() == 16);
}

TEST_CASE("HelpModel half-page Ctrl-d/Ctrl-u and gg/G", "[help][model]")
{
    HelpModel model = makeModel();

    KeyInput ctrlD = keyChar('d', true);
    model.handleKey(ctrlD, 10);
    REQUIRE(model.scrollOffset() == 5); // half of 10

    KeyInput ctrlU = keyChar('u', true);
    model.handleKey(ctrlU, 10);
    REQUIRE(model.scrollOffset() == 0);

    feed(model, "G");
    REQUIRE(model.scrollOffset() == model.maxScrollOffset(10));

    feed(model, "gg");
    REQUIRE(model.scrollOffset() == 0);

    // 'g' followed by a non-'g' key cancels without scrolling.
    feed(model, "5j");
    feed(model, "gx");
    REQUIRE(model.scrollOffset() == 5);
    REQUIRE_FALSE(model.gPending());
}

TEST_CASE("HelpModel page navigation clamps and resets scroll", "[help][model]")
{
    HelpModel model = makeModel();

    feed(model, "5j");
    feed(model, "l");
    REQUIRE(model.pageIndex() == 1);
    REQUIRE(model.scrollOffset() == 0);
    REQUIRE(model.pageIndicator() == "Page 2/3 - Page 2");

    feed(model, "ll"); // clamp at last page
    REQUIRE(model.pageIndex() == 2);

    feed(model, "hh");
    REQUIRE(model.pageIndex() == 0);

    feed(model, "h"); // clamp at first page
    REQUIRE(model.pageIndex() == 0);

    feed(model, "2l");
    REQUIRE(model.pageIndex() == 2);

    // [/ and ]/ bracket motions.
    feed(model, "[/");
    REQUIRE(model.pageIndex() == 1);
    feed(model, "]/");
    REQUIRE(model.pageIndex() == 2);
    REQUIRE_FALSE(model.bracketPending());
}

TEST_CASE("HelpModel close keys and key swallowing", "[help][model]")
{
    HelpModel model = makeModel();

    const auto q = model.handleKey(keyChar('q'), 10);
    REQUIRE(q.handled);
    REQUIRE(q.closeModal);
    REQUIRE_FALSE(model.isOpen());

    model.open(0);
    KeyInput esc;
    esc.isEscape = true;
    REQUIRE(model.handleKey(esc, 10).closeModal);

    model.open(0);
    KeyInput f1;
    f1.isFunction1 = true;
    REQUIRE(model.handleKey(f1, 10).closeModal);

    // Unknown keys are swallowed: handled, no scroll/page/close side effects.
    model.open(0);
    feed(model, "5j");
    const auto unknown = model.handleKey(keyChar('x'), 10);
    REQUIRE(unknown.handled);
    REQUIRE_FALSE(unknown.closeModal);
    REQUIRE(model.scrollOffset() == 5);
    REQUIRE(model.pageIndex() == 0);
    REQUIRE(model.isOpen());
}

TEST_CASE("ModalInputRouter ? opens help and close restores prior mode", "[help][router]")
{
    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;

    const auto cmds = router.handleKey(keyChar('?', false, true), ctx);
    REQUIRE(router.mode() == InputMode::Help);
    REQUIRE(router.helpReturnMode() == InputMode::Normal);
    REQUIRE(cmds.size() == 1u);
    REQUIRE(std::holds_alternative<cmd::OpenHelp>(cmds[0]));

    KeyInput esc;
    esc.isEscape = true;
    router.handleKey(esc, ctx);
    REQUIRE(router.mode() == InputMode::Normal);

    // F1 toggle from VISUAL restores VISUAL exactly (incl. selection anchor).
    router.handleKey(keyChar('v'), ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(router.visualSelection().active);

    KeyInput f1;
    f1.isFunction1 = true;
    router.handleKey(f1, ctx);
    REQUIRE(router.mode() == InputMode::Help);
    REQUIRE(router.helpReturnMode() == InputMode::Visual);

    router.handleKey(f1, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(router.visualSelection().active);

    // Keys are swallowed while in Help: no cursor movement leaks through.
    router.handleKey(f1, ctx);
    REQUIRE(router.mode() == InputMode::Help);
    const CursorPos before = router.cursor();
    router.handleKey(keyChar('x'), ctx);
    router.handleKey(keyChar('j'), ctx);
    REQUIRE(router.cursor().channel == before.channel);
    REQUIRE(router.cursor().step == before.step);
}

TEST_CASE("CommandParser parses :help with optional page", "[help][parser]")
{
    const auto plain = CommandParser::parse("help");
    REQUIRE(plain.ok());
    REQUIRE(std::holds_alternative<cmd::OpenHelp>(*plain.command));
    REQUIRE(std::get<cmd::OpenHelp>(*plain.command).pageIndex == 0);

    const auto paged = CommandParser::parse("help 3");
    REQUIRE(paged.ok());
    REQUIRE(std::get<cmd::OpenHelp>(*paged.command).pageIndex == 2);

    REQUIRE_FALSE(CommandParser::parse("help 0").ok());
    REQUIRE_FALSE(CommandParser::parse("help abc").ok());
    REQUIRE_FALSE(CommandParser::parse("help 1 2").ok());
    REQUIRE(inputModeName(InputMode::Help) == std::string{"HELP"});
}
