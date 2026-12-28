#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "model/CommandParser.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"

#include <random>
#include <variant>
#include <vector>

using namespace leeos;

namespace
{

KeyInput kChar(char c, bool shift = false, bool ctrl = false)
{
    KeyInput k;
    k.ch = c;
    k.shift = shift;
    k.ctrl = ctrl;
    return k;
}

KeyInput kEsc()
{
    KeyInput k;
    k.isEscape = true;
    return k;
}

KeyInput kEnter()
{
    KeyInput k;
    k.isEnter = true;
    return k;
}

KeyInput kSpace()
{
    KeyInput k;
    k.isSpace = true;
    return k;
}

KeyInput kBackspace()
{
    KeyInput k;
    k.isBackspace = true;
    return k;
}

GridContext makeCtx(int channels = 4, int steps = 16)
{
    GridContext ctx;
    ctx.numChannels = channels;
    ctx.patternLength = steps;
    ctx.readStep = [](int, int) { return false; };
    return ctx;
}

} // namespace

TEST_CASE("ModalInputRouter counted motions and clamping", "[vim][router]")
{
    ModalInputRouter router;
    const auto ctx = makeCtx(4, 16);

    router.handleKey(kChar('4'), ctx);
    REQUIRE(router.pendingCountString() == "4");

    auto cmds = router.handleKey(kChar('l'), ctx);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::MoveCursor>(cmds[0]));
    REQUIRE(router.cursor().step == 4);
    REQUIRE(router.pendingCountString().empty());

    router.handleKey(kChar('2'), ctx);
    router.handleKey(kChar('j'), ctx);
    REQUIRE(router.cursor().channel == 2);

    // Clamping at bounds
    router.handleKey(kChar('9'), ctx);
    router.handleKey(kChar('9'), ctx);
    router.handleKey(kChar('l'), ctx);
    REQUIRE(router.cursor().step == 15);

    router.handleKey(kChar('9'), ctx);
    router.handleKey(kChar('j'), ctx);
    REQUIRE(router.cursor().channel == 3);

    router.handleKey(kChar('9'), ctx);
    router.handleKey(kChar('9'), ctx);
    router.handleKey(kChar('h'), ctx);
    REQUIRE(router.cursor().step == 0);
}

TEST_CASE("ModalInputRouter Ctrl-w pane switching", "[vim][router]")
{
    ModalInputRouter router;
    const auto ctx = makeCtx(4, 16);

    REQUIRE(router.focusedPane() == FocusedPane::ChannelRack);

    router.handleKey(kChar('w', false, true), ctx);
    REQUIRE(router.ctrlWPending());
    auto cmds = router.handleKey(kChar('l'), ctx);
    REQUIRE_FALSE(router.ctrlWPending());
    REQUIRE(router.focusedPane() == FocusedPane::Mixer);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::get<cmd::FocusPane>(cmds[0]).pane == FocusedPane::Mixer);

    router.handleKey(kChar('w', false, true), ctx);
    cmds = router.handleKey(kChar('w'), ctx);
    REQUIRE(router.focusedPane() == FocusedPane::ChannelRack);

    router.handleKey(kChar('w', false, true), ctx);
    cmds = router.handleKey(kChar('w'), ctx);
    REQUIRE(router.focusedPane() == FocusedPane::Mixer);

    router.handleKey(kChar('w', false, true), ctx);
    cmds = router.handleKey(kChar('h'), ctx);
    REQUIRE(router.focusedPane() == FocusedPane::ChannelRack);
}

TEST_CASE("ModalInputRouter Visual yank, counted paste, and delete", "[vim][router]")
{
    ModalInputRouter router;
    std::vector<bool> grid(4 * 16, false);
    grid[0] = true;
    grid[2] = true;

    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;
    ctx.readStep = [&](int ch, int st) { return grid[static_cast<size_t>(ch * 16 + st)]; };

    router.handleKey(kChar('v'), ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(router.visualSelection().active);

    router.handleKey(kChar('3'), ctx);
    router.handleKey(kChar('l'), ctx);
    REQUIRE(router.cursor().step == 3);

    router.handleKey(kChar('y'), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE_FALSE(router.visualSelection().active);
    REQUIRE(router.yankBuffer().numChannels == 1);
    REQUIRE(router.yankBuffer().numSteps == 4);
    REQUIRE(router.yankBuffer().steps == std::vector<bool>{true, false, true, false});

    router.handleKey(kChar('l'), ctx);
    REQUIRE(router.cursor().step == 4);

    router.handleKey(kChar('3'), ctx);
    auto cmds = router.handleKey(kChar('p'), ctx);
    REQUIRE(cmds.size() == 1);
    const auto& paste = std::get<cmd::PasteSteps>(cmds[0]);
    REQUIRE(paste.startChannel == 0);
    REQUIRE(paste.startStep == 4);
    REQUIRE(paste.repeatCount == 3);
    REQUIRE(paste.buffer.numSteps == 4);

    // Visual delete
    router.handleKey(kChar('v'), ctx);
    router.handleKey(kChar('2'), ctx);
    router.handleKey(kChar('l'), ctx);
    cmds = router.handleKey(kChar('d'), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(cmds.size() == 1);
    const auto& clr = std::get<cmd::ClearStepsRange>(cmds[0]);
    REQUIRE(clr.minStep == 4);
    REQUIRE(clr.maxStep == 6);
}

TEST_CASE("ModalInputRouter InsertStep auto-advance and PlayQwerty isolation", "[vim][router]")
{
    ModalInputRouter router;
    const auto ctx = makeCtx(4, 16);

    // Normal mode letters never emit TriggerLiveNote
    auto cmds = router.handleKey(kChar('z'), ctx);
    REQUIRE(cmds.empty());

    // InsertStep auto-advance
    router.handleKey(kChar('i'), ctx);
    REQUIRE(router.mode() == InputMode::InsertStep);
    cmds = router.handleKey(kSpace(), ctx);
    REQUIRE(cmds.size() == 2);
    REQUIRE(std::holds_alternative<cmd::ToggleStep>(cmds[0]));
    REQUIRE(std::holds_alternative<cmd::MoveCursor>(cmds[1]));
    REQUIRE(router.cursor().step == 1);

    router.handleKey(kEsc(), ctx);
    REQUIRE(router.mode() == InputMode::Normal);

    // PlayQwerty
    router.handleKey(kChar('P', true), ctx);
    REQUIRE(router.mode() == InputMode::PlayQwerty);

    cmds = router.handleKey(kChar('z'), ctx);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 60);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).isNoteOn);

    cmds = router.handleKey(kChar('q'), ctx);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 72);

    cmds = router.handleKey(kChar('i'), ctx);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 84);

    cmds = router.handleKey(kEsc(), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::AllNotesOff>(cmds[0]));
}

TEST_CASE("CommandParser full command matrix", "[vim][parser]")
{
    {
        auto res = CommandParser::parse(":bpm 140.5");
        REQUIRE(res.ok());
        REQUIRE(std::get<cmd::SetBpm>(*res.command).bpm == Catch::Approx(140.5));
    }
    {
        auto res = CommandParser::parse(":steps 32");
        REQUIRE(res.ok());
        REQUIRE(std::get<cmd::SetPatternLength>(*res.command).steps == 32);
    }
    {
        auto res = CommandParser::parse(":add Kick Drum");
        REQUIRE(res.ok());
        REQUIRE(std::get<cmd::AddChannel>(*res.command).name == "Kick Drum");
    }
    {
        auto res = CommandParser::parse(":load 1 \"/path/with spaces/kick.wav\"");
        REQUIRE(res.ok());
        const auto& load = std::get<cmd::LoadSample>(*res.command);
        REQUIRE(load.channel == 0);
        REQUIRE(load.path == "/path/with spaces/kick.wav");
    }
    {
        auto res = CommandParser::parse(":route 2 ins3");
        REQUIRE(res.ok());
        const auto& rt = std::get<cmd::SetChannelInsert>(*res.command);
        REQUIRE(rt.channel == 1);
        REQUIRE(rt.targetInsert == 3);
    }
    {
        auto res = CommandParser::parse(":route ins1 ins2");
        REQUIRE(res.ok());
        const auto& rt = std::get<cmd::RouteMixerNode>(*res.command);
        REQUIRE(rt.fromNode == 1);
        REQUIRE(rt.toNode == 2);
    }
    {
        auto res = CommandParser::parse(":route ins1 master");
        REQUIRE(res.ok());
        const auto& rt = std::get<cmd::RouteMixerNode>(*res.command);
        REQUIRE(rt.fromNode == 1);
        REQUIRE(rt.toNode == 0);
    }
    {
        auto res = CommandParser::parse(":vol master -6.0");
        REQUIRE(res.ok());
        const auto& vol = std::get<cmd::SetFaderDb>(*res.command);
        REQUIRE(vol.target.kind == TargetKind::Master);
        REQUIRE(vol.gainDb == Catch::Approx(-6.0f));
    }
    {
        auto res = CommandParser::parse(":pan ins4 0.5");
        REQUIRE(res.ok());
        const auto& pan = std::get<cmd::SetPan>(*res.command);
        REQUIRE(pan.target.kind == TargetKind::MixerInsert);
        REQUIRE(pan.target.index == 4);
        REQUIRE(pan.pan == Catch::Approx(0.5f));
    }
    {
        auto res = CommandParser::parse(":cutself 1 on");
        REQUIRE(res.ok());
        REQUIRE(std::get<cmd::SetCutSelf>(*res.command).action == CutSelfAction::On);
        REQUIRE(std::get<cmd::SetCutSelf>(CommandParser::parse(":cutself 1 off").command.value()).action == CutSelfAction::Off);
        REQUIRE(std::get<cmd::SetCutSelf>(CommandParser::parse(":cutself 1").command.value()).action == CutSelfAction::Toggle);
    }
    {
        REQUIRE(std::holds_alternative<cmd::Quit>(*CommandParser::parse(":q").command));
        REQUIRE(std::holds_alternative<cmd::Quit>(*CommandParser::parse(":quit").command));
    }
    {
        auto rPer = CommandParser::parse(":sandbox per-plugin");
        REQUIRE(rPer.ok());
        REQUIRE(std::get<cmd::SetSandboxMode>(*rPer.command).mode == SandboxMode::PerPlugin);
        auto rShared = CommandParser::parse(":sandbox shared");
        REQUIRE(rShared.ok());
        REQUIRE(std::get<cmd::SetSandboxMode>(*rShared.command).mode == SandboxMode::Shared);
        auto rOff = CommandParser::parse(":sandbox off");
        REQUIRE(rOff.ok());
        REQUIRE(std::get<cmd::SetSandboxMode>(*rOff.command).mode == SandboxMode::Off);
        REQUIRE_FALSE(CommandParser::parse(":sandbox invalid").ok());

        auto rRelFocused = CommandParser::parse(":reload");
        REQUIRE(rRelFocused.ok());
        REQUIRE(std::get<cmd::ReloadPlugin>(*rRelFocused.command).useFocusedTarget);
        auto rRelSlot = CommandParser::parse(":reload ins2 3");
        REQUIRE(rRelSlot.ok());
        const auto& rel = std::get<cmd::ReloadPlugin>(*rRelSlot.command);
        REQUIRE_FALSE(rel.useFocusedTarget);
        REQUIRE(rel.target.kind == TargetKind::MixerInsert);
        REQUIRE(rel.target.index == 2);
        REQUIRE(rel.slot == 2);
    }

    // Normal-mode gr binding dispatches ReloadPlugin
    {
        ModalInputRouter router;
        const auto ctx = makeCtx(4, 16);
        router.handleKey(KeyInput{'g'}, ctx);
        REQUIRE(router.gPrefixPending());
        auto cmds = router.handleKey(KeyInput{'r'}, ctx);
        REQUIRE(cmds.size() == 1);
        REQUIRE(std::holds_alternative<cmd::ReloadPlugin>(cmds[0]));
        REQUIRE(std::get<cmd::ReloadPlugin>(cmds[0]).useFocusedTarget);
    }

    // Rejections
    REQUIRE_FALSE(CommandParser::parse(":bpm 10").ok());
    REQUIRE_FALSE(CommandParser::parse(":bpm nan").ok());
    REQUIRE_FALSE(CommandParser::parse(":steps 0").ok());
    REQUIRE_FALSE(CommandParser::parse(":steps 65").ok());
    REQUIRE_FALSE(CommandParser::parse(":load 0 kick.wav").ok());
    REQUIRE_FALSE(CommandParser::parse(":vol master 12.0").ok());
    REQUIRE_FALSE(CommandParser::parse(":pan 1 1.5").ok());
    REQUIRE_FALSE(CommandParser::parse(":unknowncmd").ok());
    REQUIRE_FALSE(CommandParser::parse(":load 1 \"unterminated").ok());
}

TEST_CASE("ModalInputRouter 100k-keystroke deterministic fuzz test", "[vim][fuzz]")
{
    ModalInputRouter router;
    const auto ctx = makeCtx(8, 32);
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> charDist(32, 126);
    std::uniform_int_distribution<int> flagDist(0, 19);

    for (int i = 0; i < 100000; ++i)
    {
        KeyInput key;
        const int f = flagDist(rng);
        if (f == 0) key.isEscape = true;
        else if (f == 1) key.isEnter = true;
        else if (f == 2) key.isBackspace = true;
        else if (f == 3) key.isSpace = true;
        else if (f == 4) key.isTab = true;
        else key.ch = static_cast<char>(charDist(rng));

        key.ctrl = (flagDist(rng) == 0);
        key.shift = (flagDist(rng) == 0);
        key.isKeyUp = (flagDist(rng) == 0);

        (void)router.handleKey(key, ctx);

        const auto cur = router.cursor();
        REQUIRE(cur.channel >= 0);
        REQUIRE(cur.channel < ctx.numChannels);
        REQUIRE(cur.step >= 0);
        REQUIRE(cur.step < ctx.patternLength);
        REQUIRE(cur.mixerStrip >= 0);
        REQUIRE(cur.mixerStrip <= 16);
    }

    // Sending Escape always returns to Normal with empty buffers
    router.handleKey(kEsc(), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(router.pendingCountString().empty());
    REQUIRE(router.commandBuffer().empty());
    REQUIRE_FALSE(router.visualSelection().active);
    REQUIRE_FALSE(router.ctrlWPending());
}
