#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "engine/Logger.h"
#include "model/CommandParser.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"

#include <filesystem>
#include <fstream>
#include <iterator>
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

    cmds = router.handleKey(kChar('a'), ctx);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 60);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).isNoteOn);

    cmds = router.handleKey(kChar('k'), ctx);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 72);

    cmds = router.handleKey(kChar(';'), ctx);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 76);

    cmds = router.handleKey(kChar('x'), ctx);
    REQUIRE(cmds.size() == 3);
    for (const auto& cmd : cmds)
        REQUIRE_FALSE(std::get<cmd::TriggerLiveNote>(cmd).isNoteOn);
    cmds = router.handleKey(kChar('a'), ctx);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 72);

    cmds = router.handleKey(kChar('z'), ctx);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 72);
    REQUIRE_FALSE(std::get<cmd::TriggerLiveNote>(cmds[0]).isNoteOn);
    cmds = router.handleKey(kChar('a'), ctx);
    REQUIRE(cmds.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(cmds[0]).midiNote == 60);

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

TEST_CASE("GridSnap exact 960 PPQN tick table, parser, and FL/Vim ergonomics bindings", "[vim][ergonomics]")
{
    // GridSnap exact tick values including triplet divisions
    REQUIRE(gridSnapTicks(GridSnap::Bar) == 3840);
    REQUIRE(gridSnapTicks(GridSnap::Half) == 1920);
    REQUIRE(gridSnapTicks(GridSnap::Quarter) == 960);
    REQUIRE(gridSnapTicks(GridSnap::Eighth) == 480);
    REQUIRE(gridSnapTicks(GridSnap::Sixteenth) == 240);
    REQUIRE(gridSnapTicks(GridSnap::ThirtySecond) == 120);
    REQUIRE(gridSnapTicks(GridSnap::TripletQuarter) == 640);
    REQUIRE(gridSnapTicks(GridSnap::TripletEighth) == 320);
    REQUIRE(gridSnapTicks(GridSnap::None) == 15);
    REQUIRE(gridSnapQuantizeTicks(GridSnap::None) == 0);
    REQUIRE(parseGridSnap("1/3").value() == GridSnap::TripletQuarter);
    REQUIRE(parseGridSnap("bar").value() == GridSnap::Bar);
    REQUIRE(parseGridSnap("none").value() == GridSnap::None);
    REQUIRE_FALSE(parseGridSnap("1/7").has_value());

    // Ex commands: :snap, :rename, :stepview
    {
        auto s1 = CommandParser::parse(":snap 1/8");
        REQUIRE(s1.ok());
        REQUIRE(std::get<cmd::SetGridSnap>(*s1.command).snap == GridSnap::Eighth);
        auto s2 = CommandParser::parse(":snap pl 1/2");
        REQUIRE(s2.ok());
        REQUIRE(std::get<cmd::SetGridSnap>(*s2.command).targetPane == 2);
        REQUIRE(std::get<cmd::SetGridSnap>(*s2.command).snap == GridSnap::Half);
        REQUIRE_FALSE(CommandParser::parse(":snap 1/9").ok());

        auto r1 = CommandParser::parse(":rename 2 \"Sub 808\"");
        REQUIRE(r1.ok());
        REQUIRE(std::get<cmd::RenameChannel>(*r1.command).channel == 1);
        REQUIRE(std::get<cmd::RenameChannel>(*r1.command).name == "Sub 808");
        auto r2 = CommandParser::parse(":rename Snare Tight");
        REQUIRE(r2.ok());
        REQUIRE(std::get<cmd::RenameChannel>(*r2.command).useFocusedChannel);
        REQUIRE(std::get<cmd::RenameChannel>(*r2.command).name == "Snare Tight");
        REQUIRE_FALSE(CommandParser::parse(":rename").ok());
        REQUIRE_FALSE(CommandParser::parse(":rename 99 Boom").ok());

        REQUIRE(std::holds_alternative<cmd::ToggleStepView>(*CommandParser::parse(":stepview").command));

        // Ex command: :fill presets (focused / explicit channel, offset, modes, clear)
        {
            auto f1 = CommandParser::parse(":fill 2");
            REQUIRE(f1.ok());
            const auto& fc1 = std::get<cmd::FillChannelSteps>(*f1.command);
            REQUIRE(fc1.useFocusedChannel);
            REQUIRE(fc1.every == 2);
            REQUIRE(fc1.offset == 0);
            REQUIRE(fc1.mode == StepFillMode::Replace);

            auto f2 = CommandParser::parse(":fill 3 4");
            REQUIRE(f2.ok());
            const auto& fc2 = std::get<cmd::FillChannelSteps>(*f2.command);
            REQUIRE_FALSE(fc2.useFocusedChannel);
            REQUIRE(fc2.minChannel == 2);
            REQUIRE(fc2.maxChannel == 2);
            REQUIRE(fc2.every == 4);

            auto f3 = CommandParser::parse(":fill 2 4 1 add");
            REQUIRE(f3.ok());
            const auto& fc3 = std::get<cmd::FillChannelSteps>(*f3.command);
            REQUIRE(fc3.minChannel == 1);
            REQUIRE(fc3.every == 4);
            REQUIRE(fc3.offset == 1);
            REQUIRE(fc3.mode == StepFillMode::Add);

            auto f4 = CommandParser::parse(":fill 2 toggle");
            REQUIRE(f4.ok());
            REQUIRE(std::get<cmd::FillChannelSteps>(*f4.command).mode == StepFillMode::Toggle);

            auto f5 = CommandParser::parse(":fill clear");
            REQUIRE(f5.ok());
            const auto& fc5 = std::get<cmd::FillChannelSteps>(*f5.command);
            REQUIRE(fc5.useFocusedChannel);
            REQUIRE(fc5.every == 0);

            auto f6 = CommandParser::parse(":fill 3 clear");
            REQUIRE(f6.ok());
            const auto& fc6 = std::get<cmd::FillChannelSteps>(*f6.command);
            REQUIRE(fc6.minChannel == 2);
            REQUIRE(fc6.every == 0);

            REQUIRE_FALSE(CommandParser::parse(":fill").ok());
            REQUIRE_FALSE(CommandParser::parse(":fill 99").ok());
            REQUIRE_FALSE(CommandParser::parse(":fill 2 99").ok());
            REQUIRE_FALSE(CommandParser::parse(":fill x").ok());
            REQUIRE_FALSE(CommandParser::parse(":fill 2 4 4").ok()); // offset must be < every
            REQUIRE_FALSE(CommandParser::parse(":fill 33 2").ok());  // channel out of range
        }

        // Ex commands: :clearpr, :pitch, :auto pan, :patclone/:patdel/:patrename
        {
            auto cp1 = CommandParser::parse(":clearpr");
            REQUIRE(cp1.ok());
            REQUIRE(std::get<cmd::ClearPianoRollChannel>(*cp1.command).useFocusedChannel);
            auto cp2 = CommandParser::parse(":clearpr 3");
            REQUIRE(cp2.ok());
            REQUIRE(std::get<cmd::ClearPianoRollChannel>(*cp2.command).channel == 2);
            REQUIRE_FALSE(CommandParser::parse(":clearpr 99").ok());
            REQUIRE_FALSE(CommandParser::parse(":clearpr 1 2").ok());

            auto pi1 = CommandParser::parse(":pitch -12");
            REQUIRE(pi1.ok());
            const auto& p1 = std::get<cmd::SetChannelPitch>(*pi1.command);
            REQUIRE(p1.useFocusedChannel);
            REQUIRE(p1.semitones == -12);
            auto pi2 = CommandParser::parse(":pitch 4 7");
            REQUIRE(pi2.ok());
            REQUIRE(std::get<cmd::SetChannelPitch>(*pi2.command).channel == 3);
            REQUIRE(std::get<cmd::SetChannelPitch>(*pi2.command).semitones == 7);
            REQUIRE_FALSE(CommandParser::parse(":pitch 49").ok());
            REQUIRE_FALSE(CommandParser::parse(":pitch -49").ok());
            REQUIRE_FALSE(CommandParser::parse(":pitch").ok());
            REQUIRE_FALSE(CommandParser::parse(":pitch 2 x").ok());

            auto ap1 = CommandParser::parse(":auto pan 2 1 4 ins1 1.0 0.0");
            REQUIRE(ap1.ok());
            const auto& a1 = std::get<cmd::AddAutomationClip>(*ap1.command);
            REQUIRE(a1.targetKind == AutomationTargetKind::MixerPan);
            REQUIRE(a1.trackIndex == 1);
            REQUIRE(a1.durationTicks == kTicksPerBar * 4);
            REQUIRE(a1.targetNodeId == 1);
            auto ap2 = CommandParser::parse(":auto 2 1 4 ins1 0.0 1.0");
            REQUIRE(ap2.ok());
            REQUIRE(std::get<cmd::AddAutomationClip>(*ap2.command).targetKind == AutomationTargetKind::MixerGainDb);
            REQUIRE_FALSE(CommandParser::parse(":auto pan 2 1 4 ins1 2.0 0.0").ok());
            REQUIRE_FALSE(CommandParser::parse(":auto pan 2 1").ok());

            auto pc1 = CommandParser::parse(":patclone");
            REQUIRE(pc1.ok());
            REQUIRE(std::get<cmd::ClonePattern>(*pc1.command).useActiveSource);
            auto pc2 = CommandParser::parse(":patclone 3");
            REQUIRE(pc2.ok());
            const auto& c2 = std::get<cmd::ClonePattern>(*pc2.command);
            REQUIRE_FALSE(c2.useActiveSource);
            REQUIRE(c2.sourceIndex == 2);
            REQUIRE(c2.name.empty());
            auto pc3 = CommandParser::parse(":patclone 3 \"My Hook\"");
            REQUIRE(pc3.ok());
            REQUIRE(std::get<cmd::ClonePattern>(*pc3.command).name == "My Hook");
            REQUIRE_FALSE(CommandParser::parse(":patclone 99").ok());
            REQUIRE_FALSE(CommandParser::parse(":patclone x").ok());

            REQUIRE(std::holds_alternative<cmd::DeletePattern>(*CommandParser::parse(":patdel 2").command));
            REQUIRE_FALSE(CommandParser::parse(":patdel").ok());
            REQUIRE_FALSE(CommandParser::parse(":patdel 99").ok());
            REQUIRE_FALSE(CommandParser::parse(":patdel 2 3").ok());

            auto pr1 = CommandParser::parse(":patrename Verse");
            REQUIRE(pr1.ok());
            const auto& r1 = std::get<cmd::RenamePattern>(*pr1.command);
            REQUIRE(r1.useActivePattern);
            REQUIRE(r1.name == "Verse");
            auto pr2 = CommandParser::parse(":patrename 2 Verse Chorus");
            REQUIRE(pr2.ok());
            const auto& r2 = std::get<cmd::RenamePattern>(*pr2.command);
            REQUIRE_FALSE(r2.useActivePattern);
            REQUIRE(r2.patternIndex == 1);
            REQUIRE(r2.name == "Verse Chorus");
            REQUIRE_FALSE(CommandParser::parse(":patrename").ok());
            REQUIRE_FALSE(CommandParser::parse(":patrename 99 X").ok());
        }
    }

    ModalInputRouter router;
    auto ctx = makeCtx(4, 16);
    ctx.pianoRollVisible = true;
    ctx.playlistVisible = true;
    ctx.browserVisible = true;
    ctx.browserItemCount = 5;
    ctx.gridSnapTicks = 240;
    ctx.playlistSnapTicks = kTicksPerBar;
    ctx.songEndTick = kTicksPerBar * 4;

    // Space = TogglePlay (stop/rewind), Ctrl+Space = TogglePause
    KeyInput spaceKey;
    spaceKey.isSpace = true;
    spaceKey.ch = ' ';
    REQUIRE(std::holds_alternative<cmd::TogglePlay>(router.handleKey(spaceKey, ctx)[0]));
    KeyInput ctrlSpace = spaceKey;
    ctrlSpace.ctrl = true;
    REQUIRE(std::holds_alternative<cmd::TogglePause>(router.handleKey(ctrlSpace, ctx)[0]));

    // 10l still accumulates count 10; bare 0 and ^ jump to 0; $ jumps to last step 15
    router.handleKey(KeyInput{'1'}, ctx);
    router.handleKey(KeyInput{'0'}, ctx);
    router.handleKey(KeyInput{'l'}, ctx);
    REQUIRE(router.cursor().step == 10);

    router.handleKey(KeyInput{'$'}, ctx);
    REQUIRE(router.cursor().step == 15);
    router.handleKey(KeyInput{'0'}, ctx);
    REQUIRE(router.cursor().step == 0);
    router.handleKey(KeyInput{'$'}, ctx);
    REQUIRE(router.cursor().step == 15);
    router.handleKey(KeyInput{'^'}, ctx);
    REQUIRE(router.cursor().step == 0);

    // Visual mode $ extends selection endpoint
    router.handleKey(KeyInput{'v'}, ctx);
    router.handleKey(KeyInput{'$'}, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(router.visualSelection().endStep == 15);
    router.handleKey(kEsc(), ctx);

    // R prefills CommandBar with ":rename 1 "
    KeyInput bigR;
    bigR.ch = 'R';
    bigR.shift = true;
    router.handleKey(bigR, ctx);
    REQUIRE(router.mode() == InputMode::CommandBar);
    REQUIRE(router.commandBuffer() == "rename 1 ");
    router.handleKey(kEsc(), ctx);

    // gs and gv bindings
    router.handleKey(KeyInput{'g'}, ctx);
    REQUIRE(std::holds_alternative<cmd::SetGridSnap>(router.handleKey(KeyInput{'s'}, ctx)[0]));
    router.handleKey(KeyInput{'g'}, ctx);
    REQUIRE(std::holds_alternative<cmd::ToggleStepView>(router.handleKey(KeyInput{'v'}, ctx)[0]));

    // F fill presets in Normal (Channel Rack): bare F = every 2, <count>F, and gF alias
    {
        const int focusedCh = router.cursor().channel;

        auto fCmds = router.handleKey(kChar('F', true), ctx);
        REQUIRE(fCmds.size() == 1);
        const auto& fc = std::get<cmd::FillChannelSteps>(fCmds[0]);
        REQUIRE_FALSE(fc.useFocusedChannel);
        REQUIRE(fc.minChannel == focusedCh);
        REQUIRE(fc.maxChannel == focusedCh);
        REQUIRE(fc.every == 2);
        REQUIRE(fc.mode == StepFillMode::Replace);
        REQUIRE(fc.minStep == 0);
        REQUIRE(fc.maxStep == -1);

        router.handleKey(kChar('3'), ctx);
        auto f3Cmds = router.handleKey(kChar('F', true), ctx);
        REQUIRE(f3Cmds.size() == 1);
        REQUIRE(std::get<cmd::FillChannelSteps>(f3Cmds[0]).every == 3);

        router.handleKey(kChar('g'), ctx);
        auto gfCmds = router.handleKey(kChar('F', true), ctx);
        REQUIRE(gfCmds.size() == 1);
        REQUIRE(std::get<cmd::FillChannelSteps>(gfCmds[0]).every == 2);

        // F is a no-op outside the Channel Rack pane.
        ModalInputRouter mixerRouter;
        mixerRouter.syncFocusAndCursor(FocusedPane::Mixer, CursorPos{0, 0, 1, 0, 60}, ctx);
        REQUIRE(mixerRouter.handleKey(kChar('F', true), ctx).empty());
    }

    // VISUAL F fills the selected step range and stays in Visual mode
    {
        ModalInputRouter fr;
        fr.syncFocusAndCursor(FocusedPane::ChannelRack, CursorPos{1, 2, 1, 0, 60}, ctx);
        fr.handleKey(kChar('v'), ctx);
        fr.handleKey(kChar('l'), ctx);
        fr.handleKey(kChar('l'), ctx); // selection: channel 2, steps 2..4
        fr.handleKey(kChar('3'), ctx);
        auto vf = fr.handleKey(kChar('F', true), ctx);
        REQUIRE(fr.mode() == InputMode::Visual);
        REQUIRE(vf.size() == 1);
        const auto& vfc = std::get<cmd::FillChannelSteps>(vf[0]);
        REQUIRE(vfc.every == 3);
        REQUIRE(vfc.minChannel == 1);
        REQUIRE(vfc.maxChannel == 1);
        REQUIRE(vfc.minStep == 2);
        REQUIRE(vfc.maxStep == 4);
        fr.handleKey(kEsc(), ctx);
    }

    // Piano Roll Enter uniformly dispatches TogglePianoRollNote on the single-source-of-truth note list.
    {
        auto stepCtx = makeCtx(4, 16);
        stepCtx.gridSnapTicks = 240;

        ModalInputRouter sn;
        sn.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 0, 60}, stepCtx);
        auto snc = sn.handleKey(kEnter(), stepCtx);
        REQUIRE(snc.size() == 1);
        const auto& tn = std::get<cmd::TogglePianoRollNote>(snc[0]);
        REQUIRE(tn.channel == 0);
        REQUIRE(tn.tick == 0);
        REQUIRE(tn.midiNote == 60);

        // Authored note at cursor -> TogglePianoRollNote
        auto noteCtx = stepCtx;
        noteCtx.hasPianoRollNote = [](int, int64_t tick, int note) { return tick == 0 && note == 60; };
        ModalInputRouter an;
        an.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 0, 60}, noteCtx);
        auto anc = an.handleKey(kEnter(), noteCtx);
        REQUIRE(std::holds_alternative<cmd::TogglePianoRollNote>(anc[0]));

        // Neither -> TogglePianoRollNote adds a note at pitch 60
        auto emptyCtx = stepCtx;
        emptyCtx.readStep = [](int, int) { return false; };
        ModalInputRouter nn;
        nn.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 0, 60}, emptyCtx);
        auto nnc = nn.handleKey(kEnter(), emptyCtx);
        REQUIRE(std::holds_alternative<cmd::TogglePianoRollNote>(nnc[0]));

        // INSERT mode: unified PianoRollClip single source of truth emits TogglePianoRollNote and advances cursor.
        ModalInputRouter ins;
        ins.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 0, 60}, stepCtx);
        ins.handleKey(kChar('i'), stepCtx);
        auto insc = ins.handleKey(kEnter(), stepCtx);
        REQUIRE(std::holds_alternative<cmd::TogglePianoRollNote>(insc[0]));
        REQUIRE(std::get<cmd::TogglePianoRollNote>(insc[0]).tick == 0);

        ModalInputRouter ins2;
        ins2.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 0, 60}, noteCtx);
        ins2.handleKey(kChar('i'), noteCtx);
        auto ins2c = ins2.handleKey(kEnter(), noteCtx);
        REQUIRE(std::holds_alternative<cmd::TogglePianoRollNote>(ins2c[0]));
        REQUIRE(ins2.cursor().noteTick == 240); // advanced past the toggled note
    }

    // Ctrl-w > / < / + / - / = emit ResizePane
    KeyInput ctrlW;
    ctrlW.ctrl = true;
    ctrlW.ch = 'w';
    router.handleKey(ctrlW, ctx);
    auto wCmds = router.handleKey(KeyInput{'>'}, ctx);
    REQUIRE(std::get<cmd::ResizePane>(wCmds[0]).action == PaneResizeAction::Widen);
    router.handleKey(ctrlW, ctx);
    auto eqCmds = router.handleKey(KeyInput{'='}, ctx);
    REQUIRE(std::get<cmd::ResizePane>(eqCmds[0]).action == PaneResizeAction::Equalize);

    // Visual > in Piano Roll emits ResizePianoRollRange AND stays in Visual mode
    router.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 0, 60}, ctx);
    router.handleKey(KeyInput{'v'}, ctx);
    router.handleKey(KeyInput{'2'}, ctx);
    auto prResize = router.handleKey(KeyInput{'>'}, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(std::get<cmd::ResizePianoRollRange>(prResize[0]).deltaTicks == 480);
    router.handleKey(kEsc(), ctx);

    // Visual < in Playlist emits ResizePlaylistRange AND stays in Visual mode
    router.syncFocusAndCursor(FocusedPane::Playlist, CursorPos{0, 0, 1, 0, 60, 0, 0, 0, 0}, ctx);
    router.handleKey(KeyInput{'v'}, ctx);
    auto plResize = router.handleKey(KeyInput{'<'}, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(std::get<cmd::ResizePlaylistRange>(plResize[0]).deltaTicks == -kTicksPerBar);
}

TEST_CASE("Clipboard sanitization, prompt editing, Ctrl guard, and Sample Picker Ex commands", "[vim][clipboard]")
{
    REQUIRE(sanitizeClipboardText("file:///home/user/My%20Drums/Kick%2001.wav\nsecond line", true)
            == "\"/home/user/My Drums/Kick 01.wav\"");
    REQUIRE(sanitizeClipboardText("file://localhost/tmp/snare%20rim.wav\r\n", false)
            == "/tmp/snare rim.wav");
    REQUIRE(sanitizeClipboardText("  \"/tmp/a b.wav\"  ", true) == "\"/tmp/a b.wav\"");
    REQUIRE(sanitizeClipboardText("/tmp/kick.wav", true) == "/tmp/kick.wav");
    REQUIRE(sanitizeClipboardText("\n\n  \r\n", true).empty());

    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;

    // :load 1 <Ctrl-V> pastes quoted path without leaking 'v'
    router.handleKey(KeyInput{':'}, ctx);
    for (char c : std::string("load 1 "))
        router.handleKey(KeyInput{c}, ctx);
    KeyInput ctrlV;
    ctrlV.ctrl = true;
    ctrlV.ch = 'v';
    router.handleKey(ctrlV, ctx);
    REQUIRE(router.commandBuffer() == "load 1 ");
    router.pasteText("file:///home/u/My%20Drums/Kick%2001.wav\nignored");
    REQUIRE(router.commandBuffer() == "load 1 \"/home/u/My Drums/Kick 01.wav\"");

    // Ctrl+W deletes trailing word, Ctrl+U clears line
    KeyInput ctrlW;
    ctrlW.ctrl = true;
    ctrlW.ch = 'w';
    router.handleKey(ctrlW, ctx);
    REQUIRE(router.commandBuffer().size() < std::string("load 1 \"/home/u/My Drums/Kick 01.wav\"").size());
    KeyInput ctrlU;
    ctrlU.ctrl = true;
    ctrlU.ch = 'u';
    router.handleKey(ctrlU, ctx);
    REQUIRE(router.commandBuffer().empty());
    router.handleKey(kEsc(), ctx);

    // gf opens SamplePicker
    router.handleKey(KeyInput{'g'}, ctx);
    auto gfCmds = router.handleKey(KeyInput{'f'}, ctx);
    REQUIRE(router.mode() == InputMode::SamplePicker);
    REQUIRE(gfCmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::OpenSamplePicker>(gfCmds[0]));
    router.handleKey(kEsc(), ctx);
    REQUIRE(router.mode() == InputMode::Normal);

    // CommandParser picker / load / roots variants
    REQUIRE(std::holds_alternative<cmd::OpenSamplePicker>(*CommandParser::parse(":load").command));
    auto loadCh = CommandParser::parse(":load 2");
    REQUIRE(loadCh.ok());
    REQUIRE(std::get<cmd::OpenSamplePicker>(*loadCh.command).targetChannel == 1);
    REQUIRE_FALSE(std::get<cmd::OpenSamplePicker>(*loadCh.command).openOsDialog);

    auto loadBang = CommandParser::parse(":load!");
    REQUIRE(loadBang.ok());
    REQUIRE(std::get<cmd::OpenSamplePicker>(*loadBang.command).openOsDialog);

    auto loadChBang = CommandParser::parse(":load 3!");
    REQUIRE(loadChBang.ok());
    REQUIRE(std::get<cmd::OpenSamplePicker>(*loadChBang.command).targetChannel == 2);
    REQUIRE(std::get<cmd::OpenSamplePicker>(*loadChBang.command).openOsDialog);

    auto pickOs = CommandParser::parse(":pick os");
    REQUIRE(pickOs.ok());
    REQUIRE(std::get<cmd::OpenSamplePicker>(*pickOs.command).openOsDialog);
    REQUIRE(std::holds_alternative<cmd::OpenSamplePicker>(*CommandParser::parse(":samples").command));

    REQUIRE(std::holds_alternative<cmd::ListLibraryRoots>(*CommandParser::parse(":roots").command));
    REQUIRE(std::holds_alternative<cmd::OpenDirectoryPicker>(*CommandParser::parse(":roots add").command));
    auto addRoot = CommandParser::parse(":roots add \"/tmp/My Drums\"");
    REQUIRE(addRoot.ok());
    REQUIRE(std::get<cmd::AddLibraryRoot>(*addRoot.command).directory == "/tmp/My Drums");
    auto rmRoot = CommandParser::parse(":roots rm 2");
    REQUIRE(rmRoot.ok());
    REQUIRE(std::get<cmd::RemoveLibraryRoot>(*rmRoot.command).index == 1);

    // Context-aware gf, :pick, and :pick os from focused Playlist carry track & tick
    ctx.playlistVisible = true;
    router.syncFocusAndCursor(FocusedPane::Playlist, CursorPos{0, 0, 1, 0, 60, 0, 0, 3, kTicksPerBar * 2}, ctx);
    router.handleKey(KeyInput{'g'}, ctx);
    auto plGf = router.handleKey(KeyInput{'f'}, ctx);
    REQUIRE(router.mode() == InputMode::SamplePicker);
    REQUIRE(plGf.size() == 1);
    const auto& gfOpen = std::get<cmd::OpenSamplePicker>(plGf[0]);
    REQUIRE(gfOpen.forPlaylist);
    REQUIRE(gfOpen.playlistTrack == 3);
    REQUIRE(gfOpen.playlistTick == kTicksPerBar * 2);
    router.handleKey(kEsc(), ctx);

    router.handleKey(KeyInput{':'}, ctx);
    for (char c : std::string("pick"))
        router.handleKey(KeyInput{c}, ctx);
    auto plPick = router.handleKey(kEnter(), ctx);
    REQUIRE(plPick.size() == 1);
    const auto& pickOpen = std::get<cmd::OpenSamplePicker>(plPick[0]);
    REQUIRE(pickOpen.forPlaylist);
    REQUIRE(pickOpen.playlistTrack == 3);
    REQUIRE(pickOpen.playlistTick == kTicksPerBar * 2);
    REQUIRE_FALSE(pickOpen.openOsDialog);
    router.handleKey(kEsc(), ctx);

    router.handleKey(KeyInput{':'}, ctx);
    for (char c : std::string("pick os"))
        router.handleKey(KeyInput{c}, ctx);
    auto plPickOs = router.handleKey(kEnter(), ctx);
    REQUIRE(plPickOs.size() == 1);
    const auto& pickOsDialog = std::get<cmd::OpenFileDialog>(plPickOs[0]);
    REQUIRE(pickOsDialog.forPlaylist);
    REQUIRE_FALSE(pickOsDialog.pickDirectory);
    REQUIRE(pickOsDialog.playlistTrack == 3);
    REQUIRE(pickOsDialog.playlistTick == kTicksPerBar * 2);
}

TEST_CASE("HeldKeyTracker deduplicates key repeats and polls releases", "[vim][play]")
{
    HeldKeyTracker tracker;
    REQUIRE(tracker.onKeyDown('Z', 'z'));
    REQUIRE_FALSE(tracker.onKeyDown('Z', 'z')); // repeat suppressed
    REQUIRE(tracker.onKeyDown('X', 'x'));
    REQUIRE(tracker.size() == 2);

    auto rel1 = tracker.pollReleased([](int k) { return k == 'X'; });
    REQUIRE(rel1.size() == 1);
    REQUIRE((rel1[0].second == 'Z' || rel1[0].second == 'z'));
    REQUIRE(tracker.size() == 1);

    tracker.clear();
    REQUIRE(tracker.size() == 0);
}

TEST_CASE("Pass 1 Vim router: Mixer FX keys, PR Visual ergonomics, Ctrl-w center stack, arrows, gg/G, g<Space>, showcmd", "[vim][pass1]")
{
    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 8;
    ctx.patternLength = 16;
    ctx.pianoRollVisible = true;
    ctx.playlistVisible = true;
    ctx.gridSnapTicks = 240;
    ctx.playlistSnapTicks = kTicksPerBar;

    // Ctrl-w j / k walks visible center stack [ChannelRack, PianoRoll, Playlist]
    KeyInput ctrlW; ctrlW.ctrl = true; ctrlW.ch = 'w';
    router.handleKey(ctrlW, ctx);
    REQUIRE(router.pendingOperatorString() == "Ctrl-w");
    router.handleKey(KeyInput{'j'}, ctx);
    REQUIRE(router.focusedPane() == FocusedPane::PianoRoll);
    router.handleKey(ctrlW, ctx);
    router.handleKey(KeyInput{'j'}, ctx);
    REQUIRE(router.focusedPane() == FocusedPane::Playlist);
    router.handleKey(ctrlW, ctx);
    router.handleKey(KeyInput{'k'}, ctx);
    REQUIRE(router.focusedPane() == FocusedPane::PianoRoll);

    // When PianoRoll is hidden, Ctrl-w j jumps ChannelRack -> Playlist directly
    ctx.pianoRollVisible = false;
    router.syncFocusAndCursor(FocusedPane::ChannelRack, CursorPos{}, ctx);
    router.handleKey(ctrlW, ctx);
    router.handleKey(KeyInput{'j'}, ctx);
    REQUIRE(router.focusedPane() == FocusedPane::Playlist);
    ctx.pianoRollVisible = true;

    // Arrow keys + gg / G + g<Space>
    KeyInput down; down.isDown = true;
    KeyInput right; right.isRight = true;
    router.syncFocusAndCursor(FocusedPane::ChannelRack, CursorPos{}, ctx);
    router.handleKey(down, ctx);
    router.handleKey(right, ctx);
    REQUIRE(router.cursor().channel == 1);
    REQUIRE(router.cursor().step == 1);
    router.handleKey(KeyInput{'G'}, ctx);
    REQUIRE(router.cursor().channel == 7);
    router.handleKey(KeyInput{'g'}, ctx);
    REQUIRE(router.pendingOperatorString() == "g");
    router.handleKey(KeyInput{'g'}, ctx);
    REQUIRE(router.cursor().channel == 0);

    router.syncFocusAndCursor(FocusedPane::Playlist, CursorPos{0, 0, 1, 0, 60, 0, 0, 0, kTicksPerBar * 4}, ctx);
    router.handleKey(KeyInput{'g'}, ctx);
    auto gsp = router.handleKey(KeyInput{0, false, false, false, true}, ctx);
    REQUIRE(gsp.size() == 1);
    REQUIRE(std::holds_alternative<cmd::SetPlayheadTick>(gsp[0]));
    REQUIRE(std::get<cmd::SetPlayheadTick>(gsp[0]).tick == kTicksPerBar * 4);
    REQUIRE(std::get<cmd::SetPlayheadTick>(gsp[0]).startPlaying);

    // Overlap x delete & Pattern active-length stamping (durationTicks = 0)
    auto plEnter = router.handleKey(kEnter(), ctx);
    REQUIRE(std::get<cmd::TogglePlaylistClip>(plEnter[0]).durationTicks == 0);
    auto plX = router.handleKey(KeyInput{'x'}, ctx);
    REQUIRE(std::holds_alternative<cmd::DeleteClipAtCursor>(plX[0]));

    // Mixer FX keys: g1-g8, b, J, K, x
    router.syncFocusAndCursor(FocusedPane::Mixer, CursorPos{0, 0, 1, 0, 60, 0, 0}, ctx);
    router.handleKey(KeyInput{'g'}, ctx);
    router.handleKey(KeyInput{'2'}, ctx);
    REQUIRE(router.cursor().fxSlot == 1);
    auto mxB = router.handleKey(KeyInput{'b'}, ctx);
    REQUIRE(std::holds_alternative<cmd::ToggleFxBypass>(mxB[0]));
    REQUIRE(std::get<cmd::ToggleFxBypass>(mxB[0]).slot == 1);
    auto mxJ = router.handleKey(KeyInput{'J'}, ctx);
    REQUIRE(std::holds_alternative<cmd::ReorderMixerFx>(mxJ[0]));
    REQUIRE(std::get<cmd::ReorderMixerFx>(mxJ[0]).fromSlot == 1);
    REQUIRE(std::get<cmd::ReorderMixerFx>(mxJ[0]).toSlot == 2);
    REQUIRE(router.cursor().fxSlot == 2);
    auto mxX = router.handleKey(KeyInput{'x'}, ctx);
    REQUIRE(std::holds_alternative<cmd::RemoveFxPlugin>(mxX[0]));
    REQUIRE(std::get<cmd::RemoveFxPlugin>(mxX[0]).slot == 2);

    // Piano Roll: overlap x, VISUAL stay-in-mode transpose + count + velocity nudge, ]c / [c
    router.syncFocusAndCursor(FocusedPane::PianoRoll, CursorPos{0, 0, 1, 960, 60}, ctx);
    auto prX = router.handleKey(KeyInput{'x'}, ctx);
    REQUIRE(std::holds_alternative<cmd::DeleteNoteAtCursor>(prX[0]));
    router.handleKey(KeyInput{'v'}, ctx);
    router.handleKey(KeyInput{'3'}, ctx);
    auto tr3 = router.handleKey(KeyInput{'K'}, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(std::get<cmd::TransposePianoRollRange>(tr3[0]).semitones == 3);
    REQUIRE(router.cursor().midiNote == 63);
    router.handleKey(KeyInput{'2'}, ctx);
    auto vel = router.handleKey(KeyInput{'='}, ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(std::get<cmd::NudgePianoRollVelocityRange>(vel[0]).delta == Catch::Approx(0.10f).margin(1e-4f));
    router.handleKey(kEsc(), ctx);
    router.handleKey(KeyInput{']'}, ctx);
    REQUIRE(router.pendingOperatorString() == "]");
    router.handleKey(KeyInput{'c'}, ctx);
    REQUIRE(router.cursor().channel == 1);
    router.handleKey(KeyInput{'['}, ctx);
    router.handleKey(KeyInput{'c'}, ctx);
    REQUIRE(router.cursor().channel == 0);
}

TEST_CASE("Pass 2: workspace-wide bracket prefix (]p/[p/[[/]]), gn, mini-preview guard, and channel Ex-commands", "[vim][parser][pass2]")
{
    using namespace leeos;

    // CommandParser: :delch, :clonech, :movech
    {
        auto r = CommandParser::parse(":delch");
        REQUIRE(r.command.has_value());
        REQUIRE(std::holds_alternative<cmd::DeleteChannel>(*r.command));
        REQUIRE(std::get<cmd::DeleteChannel>(*r.command).useFocusedChannel);

        auto r2 = CommandParser::parse(":delch 3");
        REQUIRE(r2.command.has_value());
        REQUIRE_FALSE(std::get<cmd::DeleteChannel>(*r2.command).useFocusedChannel);
        REQUIRE(std::get<cmd::DeleteChannel>(*r2.command).channelIndex == 2);

        REQUIRE_FALSE(CommandParser::parse(":delch 0").command.has_value());
        REQUIRE_FALSE(CommandParser::parse(":delch 33").command.has_value());
        REQUIRE_FALSE(CommandParser::parse(":delch 1 2").command.has_value());

        auto c1 = CommandParser::parse(":clonech");
        REQUIRE(c1.command.has_value());
        REQUIRE(std::get<cmd::CloneChannel>(*c1.command).useFocusedChannel);

        auto c2 = CommandParser::parse(":clonech 2");
        REQUIRE(c2.command.has_value());
        REQUIRE(std::get<cmd::CloneChannel>(*c2.command).channelIndex == 1);
        REQUIRE_FALSE(CommandParser::parse(":clonech 99").command.has_value());

        auto m1 = CommandParser::parse(":movech 1 4");
        REQUIRE(m1.command.has_value());
        REQUIRE(std::get<cmd::MoveChannel>(*m1.command).fromIndex == 0);
        REQUIRE(std::get<cmd::MoveChannel>(*m1.command).toIndex == 3);
        REQUIRE_FALSE(CommandParser::parse(":movech 1").command.has_value());
        REQUIRE_FALSE(CommandParser::parse(":movech 0 2").command.has_value());
    }

    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;
    ctx.pianoRollVisible = true;
    ctx.playlistVisible = true;
    ctx.browserVisible = true;
    bool previewActive = false;
    ctx.channelShowsPianoRollPreview = [&previewActive](int ch) { return previewActive && ch == 0; };

    // ]p / [p across panes + counted 2]p + [[ / ]] pan nudge
    for (auto pane : {FocusedPane::ChannelRack, FocusedPane::Mixer, FocusedPane::PianoRoll, FocusedPane::Playlist, FocusedPane::Browser})
    {
        router.syncFocusAndCursor(pane, CursorPos{0, 0, 1}, ctx);
        REQUIRE(router.handleKey(KeyInput{']'}, ctx).empty());
        REQUIRE(router.pendingOperatorString() == "]");
        auto np = router.handleKey(KeyInput{'p'}, ctx);
        REQUIRE(np.size() == 1);
        REQUIRE(std::holds_alternative<cmd::CyclePattern>(np[0]));
        REQUIRE(std::get<cmd::CyclePattern>(np[0]).delta == 1);

        if (pane != FocusedPane::Mixer)
        {
            router.handleKey(KeyInput{'2'}, ctx);
            router.handleKey(KeyInput{'['}, ctx);
            auto pp = router.handleKey(KeyInput{'p'}, ctx);
            REQUIRE(pp.size() == 1);
            REQUIRE(std::holds_alternative<cmd::CyclePattern>(pp[0]));
            REQUIRE(std::get<cmd::CyclePattern>(pp[0]).delta == -2);
        }
        else
        {
            router.handleKey(KeyInput{'['}, ctx);
            auto pp = router.handleKey(KeyInput{'p'}, ctx);
            REQUIRE(pp.size() == 1);
            REQUIRE(std::holds_alternative<cmd::CyclePattern>(pp[0]));
            REQUIRE(std::get<cmd::CyclePattern>(pp[0]).delta == -1);
        }

        router.handleKey(KeyInput{']'}, ctx);
        auto panR = router.handleKey(KeyInput{']'}, ctx);
        REQUIRE(panR.size() == 1);
        REQUIRE(std::holds_alternative<cmd::NudgePan>(panR[0]));
        REQUIRE(std::get<cmd::NudgePan>(panR[0]).deltaPan > 0.0f);

        router.handleKey(KeyInput{'['}, ctx);
        auto panL = router.handleKey(KeyInput{'['}, ctx);
        REQUIRE(panL.size() == 1);
        REQUIRE(std::holds_alternative<cmd::NudgePan>(panL[0]));
        REQUIRE(std::get<cmd::NudgePan>(panL[0]).deltaPan < 0.0f);
    }

    // gn creates a new empty pattern
    router.syncFocusAndCursor(FocusedPane::ChannelRack, CursorPos{}, ctx);
    router.handleKey(KeyInput{'g'}, ctx);
    auto gn = router.handleKey(KeyInput{'n'}, ctx);
    REQUIRE(gn.size() == 1);
    REQUIRE(std::holds_alternative<cmd::CreateNewPattern>(gn[0]));

    // Mini-preview guard blocks i, F, gF when row shows Piano Roll preview
    previewActive = true;
    auto iGuard = router.handleKey(KeyInput{'i'}, ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(iGuard.size() == 1);
    REQUIRE(std::holds_alternative<cmd::ShowStatusMessage>(iGuard[0]));
    REQUIRE(std::get<cmd::ShowStatusMessage>(iGuard[0]).message.find("gv") != std::string::npos);

    auto fGuard = router.handleKey(KeyInput{'F'}, ctx);
    REQUIRE(fGuard.size() == 1);
    REQUIRE(std::holds_alternative<cmd::ShowStatusMessage>(fGuard[0]));

    router.handleKey(KeyInput{'g'}, ctx);
    auto gfGuard = router.handleKey(KeyInput{'F'}, ctx);
    REQUIRE(gfGuard.size() == 1);
    REQUIRE(std::holds_alternative<cmd::ShowStatusMessage>(gfGuard[0]));

    // Turning off preview (gv) restores normal i / F behavior
    previewActive = false;
    auto fOk = router.handleKey(KeyInput{'F'}, ctx);
    REQUIRE(fOk.size() == 1);
    REQUIRE(std::holds_alternative<cmd::FillChannelSteps>(fOk[0]));
    router.handleKey(KeyInput{'i'}, ctx);
    REQUIRE(router.mode() == InputMode::InsertStep);
}

TEST_CASE("Pass 3 CommandParser and ModalInputRouter: clip cmds, rmsend, ghost, dialogs, history", "[vim][pass3]")
{
    // 1. Cursor-targeted vs explicit-ID :stretch, :cliproute, :clipgain
    {
        auto r = CommandParser::parse(":stretch on 1.25 2 120");
        REQUIRE(r.ok());
        const auto& c = std::get<cmd::SetClipStretch>(*r.command);
        REQUIRE(c.useCursorClip);
        REQUIRE(c.enabled);
        REQUIRE(c.stretchRatio == Catch::Approx(1.25f));
        REQUIRE(c.pitchSemitones == Catch::Approx(2.0f));
        REQUIRE(c.originalBpm == Catch::Approx(120.0));

        auto rExp = CommandParser::parse(":stretch 4 off");
        REQUIRE(rExp.ok());
        const auto& ce = std::get<cmd::SetClipStretch>(*rExp.command);
        REQUIRE_FALSE(ce.useCursorClip);
        REQUIRE(ce.clipId == 4);
        REQUIRE_FALSE(ce.enabled);

        auto rRoute = CommandParser::parse(":cliproute ins5");
        REQUIRE(rRoute.ok());
        REQUIRE(std::get<cmd::SetClipRoute>(*rRoute.command).useCursorClip);
        REQUIRE(std::get<cmd::SetClipRoute>(*rRoute.command).targetInsert == 5);

        auto rRouteExp = CommandParser::parse(":cliproute 7 master");
        REQUIRE(rRouteExp.ok());
        REQUIRE_FALSE(std::get<cmd::SetClipRoute>(*rRouteExp.command).useCursorClip);
        REQUIRE(std::get<cmd::SetClipRoute>(*rRouteExp.command).clipId == 7);
        REQUIRE(std::get<cmd::SetClipRoute>(*rRouteExp.command).targetInsert == 0);

        auto rGain = CommandParser::parse(":clipgain -3.5");
        REQUIRE(rGain.ok());
        REQUIRE(std::get<cmd::SetClipGain>(*rGain.command).useCursorClip);
        REQUIRE(std::get<cmd::SetClipGain>(*rGain.command).gainDb == Catch::Approx(-3.5f));

        auto rGainBad = CommandParser::parse(":clipgain 18");
        REQUIRE_FALSE(rGainBad.ok());
    }

    // 2. :rmsend and :ghost
    {
        auto rRm = CommandParser::parse(":rmsend ins1 ins5");
        REQUIRE(rRm.ok());
        REQUIRE(std::get<cmd::RemoveMixerSend>(*rRm.command).fromNode == 1);
        REQUIRE(std::get<cmd::RemoveMixerSend>(*rRm.command).toNode == 5);

        auto rGh = CommandParser::parse(":ghost off");
        REQUIRE(rGh.ok());
        REQUIRE(std::get<cmd::SetGhostNotes>(*rGh.command).action == CutSelfAction::Off);

        auto rGhT = CommandParser::parse(":ghost");
        REQUIRE(rGhT.ok());
        REQUIRE(std::get<cmd::SetGhostNotes>(*rGhT.command).action == CutSelfAction::Toggle);
    }

    // 3. Dialog Ex-command variants (:w!, :e, :e!, :export, :export!)
    {
        auto rwBang = CommandParser::parse(":w!");
        REQUIRE(rwBang.ok());
        REQUIRE(std::get<cmd::SaveProject>(*rwBang.command).forceDialog);

        auto re = CommandParser::parse(":e");
        REQUIRE(re.ok());
        REQUIRE(std::get<cmd::LoadProject>(*re.command).forceDialog);

        auto rePath = CommandParser::parse(":e /tmp/test.leeos");
        REQUIRE(rePath.ok());
        REQUIRE_FALSE(std::get<cmd::LoadProject>(*rePath.command).forceDialog);

        auto rx = CommandParser::parse(":export");
        REQUIRE(rx.ok());
        REQUIRE(std::get<cmd::ExportAudio>(*rx.command).forceDialog);

        auto rx16 = CommandParser::parse(":export! 16b");
        REQUIRE(rx16.ok());
        REQUIRE(std::get<cmd::ExportAudio>(*rx16.command).forceDialog);
        REQUIRE(std::get<cmd::ExportAudio>(*rx16.command).format == ExportFormat::Wav16PcmTpdf);
    }

    // 4. gG toggles ghost notes and CommandBar Up/Down history preserves draft
    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;

    router.handleKey(KeyInput{'g'}, ctx);
    auto ggCmds = router.handleKey(KeyInput{'G'}, ctx);
    REQUIRE(ggCmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::SetGhostNotes>(ggCmds[0]));

    auto runEx = [&](const std::string& s) {
        router.handleKey(KeyInput{':'}, ctx);
        for (char c : s)
            router.handleKey(KeyInput{c}, ctx);
        router.handleKey(kEnter(), ctx);
    };

    runEx("bpm 128");
    runEx("bpm 128"); // consecutive duplicate suppressed
    runEx("mode song");

    router.handleKey(KeyInput{':'}, ctx);
    for (char c : std::string("vol 1"))
        router.handleKey(KeyInput{c}, ctx);

    KeyInput up; up.isUp = true;
    KeyInput down; down.isDown = true;
    router.handleKey(up, ctx);
    REQUIRE(router.commandBuffer() == "mode song");
    router.handleKey(up, ctx);
    REQUIRE(router.commandBuffer() == "bpm 128");
    router.handleKey(down, ctx);
    REQUIRE(router.commandBuffer() == "mode song");
    router.handleKey(down, ctx);
    REQUIRE(router.commandBuffer() == "vol 1");
}

TEST_CASE("Pass 3 pure geometry seams: AutomationClipGeometry and VelocityLaneGeometry", "[model][pass3]")
{
    AutomationClipGeometry ag{100.0f, 20.0f, 200.0f, 50.0f, 5.0f, 3840 * 4};
    std::vector<AutomationPoint> pts = {{0, 0.0f}, {3840 * 4, 1.0f}};
    pts = AutomationClipGeometry::insertAutomationPoint(pts, {3840 * 2, 0.5f}, 3840 * 4);
    REQUIRE(pts.size() == 3);
    REQUIRE(pts[1].tickOffset == 3840 * 2);

    const auto px = ag.pointToPixel(pts[1]);
    REQUIRE(ag.hitTestPoint(pts, px.x, px.y, 7.0f) == 1);

    pts = AutomationClipGeometry::moveAutomationPoint(pts, 1, 3840 * 3, 1.5f, 3840 * 4);
    REQUIRE(pts[1].value == Catch::Approx(1.0f));
    pts = AutomationClipGeometry::deleteAutomationPoint(pts, 0, 3840 * 4); // endpoint protected
    REQUIRE(pts.size() == 3);
    pts = AutomationClipGeometry::deleteAutomationPoint(pts, 1, 3840 * 4);
    REQUIRE(pts.size() == 2);

    VelocityLaneGeometry vg{48, 200, 400, 44, 0, 3840};
    std::vector<PianoRollNote> notes = {{1, 0, 240, 60, 0.85f, false}, {2, 960, 240, 64, 0.4f, false}};
    const int sx = vg.tickToX(960);
    REQUIRE(vg.hitTestStalk(notes, sx, 6) == 2);
    REQUIRE(vg.yToVelocity(vg.velocityToY(0.5f)) == Catch::Approx(0.5f).margin(0.05f));
}

TEST_CASE("Vim word motions w/b/e and W/B work across all 5 panes with Visual support and preserve Mixer b bypass", "[vim][motions]")
{
    ModalInputRouter router;
    GridContext ctx;
    ctx.numChannels = 4;
    ctx.patternLength = 16;
    ctx.browserItemCount = 20;
    ctx.pianoRollVisible = true;
    ctx.playlistVisible = true;
    ctx.browserVisible = true;
    ctx.gridSnapTicks = 240;
    ctx.playlistSnapTicks = kTicksPerBar;
    ctx.readStep = [](int, int step) {
        return step == 0 || step == 1 || step == 6 || step == 10;
    };
    ctx.findPianoRollToken = [](int, int64_t tick, int dir, bool toEnd) -> std::optional<std::pair<int64_t, int>> {
        // Two notes: [480..960) pitch 64, [1920..2400) pitch 72
        struct N { int64_t s; int64_t e; int p; };
        const std::array<N, 2> ns = {{{480, 720, 64}, {1920, 2160, 72}}};
        if (toEnd)
        {
            for (const auto& n : ns)
                if (n.e > tick) return std::make_pair(n.e, n.p);
        }
        else if (dir > 0)
        {
            for (const auto& n : ns)
                if (n.s > tick) return std::make_pair(n.s, n.p);
        }
        else
        {
            for (int i = static_cast<int>(ns.size()) - 1; i >= 0; --i)
                if (ns[static_cast<std::size_t>(i)].s < tick)
                    return std::make_pair(ns[static_cast<std::size_t>(i)].s, ns[static_cast<std::size_t>(i)].p);
        }
        return std::nullopt;
    };
    ctx.findPlaylistClipToken = [](int, int64_t tick, int dir, bool toEnd) -> std::optional<int64_t> {
        const std::array<std::pair<int64_t, int64_t>, 2> cs = {{{kTicksPerBar, kTicksPerBar * 2}, {kTicksPerBar * 5, kTicksPerBar * 7}}};
        if (toEnd)
        {
            for (const auto& c : cs)
                if (c.second - kTicksPerBar > tick) return c.second - kTicksPerBar;
        }
        else if (dir > 0)
        {
            for (const auto& c : cs)
                if (c.first > tick) return c.first;
        }
        else
        {
            for (int i = static_cast<int>(cs.size()) - 1; i >= 0; --i)
                if (cs[static_cast<std::size_t>(i)].first < tick)
                    return cs[static_cast<std::size_t>(i)].first;
        }
        return std::nullopt;
    };

    auto sendKey = [&](char ch, bool shift = false) {
        KeyInput k;
        k.ch = ch;
        k.shift = shift;
        return router.handleKey(k, ctx);
    };

    // Channel Rack: steps active at 0, 1, 6, 10
    CursorPos c;
    c.channel = 0; c.step = 0;
    router.syncFocusAndCursor(FocusedPane::ChannelRack, c, ctx);
    sendKey('e'); REQUIRE(router.cursor().step == 1);
    sendKey('w'); REQUIRE(router.cursor().step == 6);
    sendKey('w'); REQUIRE(router.cursor().step == 10);
    sendKey('w'); REQUIRE(router.cursor().step == 12); // fallback to next beat boundary
    sendKey('b'); REQUIRE(router.cursor().step == 10);
    sendKey('B', true); REQUIRE(router.cursor().step == 6);
    sendKey('W', true); REQUIRE(router.cursor().step == 10);

    // Visual selection extends with 'w'
    sendKey('v');
    sendKey('w');
    REQUIRE(router.visualSelection().active);
    REQUIRE(router.visualSelection().endStep == router.cursor().step);
    KeyInput esc; esc.isEscape = true; router.handleKey(esc, ctx);

    // Piano Roll pitch snapping & bar chunking (use 2-bar pattern so W advances full bar)
    ctx.patternLength = 32;
    c.noteTick = 0; c.midiNote = 60;
    router.syncFocusAndCursor(FocusedPane::PianoRoll, c, ctx);
    sendKey('w');
    REQUIRE(router.cursor().noteTick == 480);
    REQUIRE(router.cursor().midiNote == 64);
    sendKey('w');
    REQUIRE(router.cursor().noteTick == 1920);
    REQUIRE(router.cursor().midiNote == 72);
    sendKey('b');
    REQUIRE(router.cursor().noteTick == 480);
    REQUIRE(router.cursor().midiNote == 64);
    sendKey('W', true);
    REQUIRE(router.cursor().noteTick == 480 + kTicksPerBar);

    // Playlist clip tokens + T / { / }
    c.playlistTrack = 0; c.playlistTick = 0;
    router.syncFocusAndCursor(FocusedPane::Playlist, c, ctx);
    sendKey('w'); REQUIRE(router.cursor().playlistTick == kTicksPerBar);
    sendKey('w'); REQUIRE(router.cursor().playlistTick == kTicksPerBar * 5);
    sendKey('b'); REQUIRE(router.cursor().playlistTick == kTicksPerBar);
    sendKey('W', true); REQUIRE(router.cursor().playlistTick == kTicksPerBar * 5);
    sendKey('B', true); REQUIRE(router.cursor().playlistTick == kTicksPerBar);

    auto tCmds = sendKey('T', true);
    REQUIRE(tCmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::TogglePlaylistStretchMode>(tCmds[0]));

    sendKey('2');
    auto stretchUp = sendKey('}', true);
    REQUIRE(stretchUp.size() == 1);
    REQUIRE(std::holds_alternative<cmd::StretchPlaylistClip>(stretchUp[0]));
    REQUIRE(std::get<cmd::StretchPlaylistClip>(stretchUp[0]).deltaTicks == 2 * kTicksPerBar);

    // Browser 5-row jumps
    c.browserIndex = 0;
    router.syncFocusAndCursor(FocusedPane::Browser, c, ctx);
    sendKey('w'); REQUIRE(router.cursor().browserIndex == 5);
    sendKey('b'); REQUIRE(router.cursor().browserIndex == 0);

    // Mixer bare 'b' remains ToggleFxBypass; w/W/B jump 4 strips
    c.mixerStrip = 0;
    router.syncFocusAndCursor(FocusedPane::Mixer, c, ctx);
    auto bCmds = sendKey('b');
    REQUIRE(bCmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::ToggleFxBypass>(bCmds[0]));
    sendKey('w'); REQUIRE(router.cursor().mixerStrip == 4);
    sendKey('B', true); REQUIRE(router.cursor().mixerStrip == 0);
}

TEST_CASE("snapTickToNearest and ModalInputRouter::resnapCursorToGrid", "[vim][snap]")
{
    REQUIRE(snapTickToNearest(1234, GridSnap::None) == 1234);
    REQUIRE(snapTickToNearest(1920, GridSnap::Bar) == 3840);
    REQUIRE(snapTickToNearest(1919, GridSnap::Bar) == 0);
    REQUIRE(snapTickToNearest(1000, GridSnap::Quarter) == 960);
    REQUIRE(snapTickToNearest(125, GridSnap::ThirtySecond) == 120);

    ModalInputRouter router;
    GridContext ctx = makeCtx(4, 16);
    CursorPos c;
    c.playlistTick = 1950;
    router.syncFocusAndCursor(FocusedPane::Playlist, c, ctx);
    router.resnapCursorToGrid(FocusedPane::Playlist, GridSnap::Bar, ctx);
    REQUIRE(router.cursor().playlistTick == 3840);

    router.resnapCursorToGrid(FocusedPane::Playlist, GridSnap::None, ctx);
    REQUIRE(router.cursor().playlistTick == 3840);

    c.noteTick = 1000;
    router.syncFocusAndCursor(FocusedPane::PianoRoll, c, ctx);
    router.handleKey(kChar('v'), ctx);
    router.resnapCursorToGrid(FocusedPane::PianoRoll, GridSnap::Quarter, ctx);
    REQUIRE(router.cursor().noteTick == 960);
    REQUIRE(router.visualSelection().endTick == 960);
}

TEST_CASE("z-prefix and Ctrl zoom commands on Playlist and PianoRoll", "[vim][zoom]")
{
    ModalInputRouter router;
    GridContext ctx = makeCtx(4, 16);
    router.syncFocusAndCursor(FocusedPane::Playlist, CursorPos{}, ctx);

    REQUIRE(router.handleKey(kChar('z'), ctx).empty());
    REQUIRE(router.pendingOperatorString() == "z");
    auto zi = router.handleKey(kChar('i'), ctx);
    REQUIRE(zi.size() == 1);
    REQUIRE(std::get<cmd::ViewportZoom>(zi[0]).action == ViewportZoomAction::ZoomIn);

    router.handleKey(kChar('z'), ctx);
    REQUIRE(std::get<cmd::ViewportZoom>(router.handleKey(kChar('o'), ctx)[0]).action == ViewportZoomAction::ZoomOut);
    router.handleKey(kChar('z'), ctx);
    REQUIRE(std::get<cmd::ViewportZoom>(router.handleKey(kChar('0'), ctx)[0]).action == ViewportZoomAction::Reset);
    router.handleKey(kChar('z'), ctx);
    REQUIRE(std::get<cmd::ViewportZoom>(router.handleKey(kChar('f'), ctx)[0]).action == ViewportZoomAction::Fit);
    router.handleKey(kChar('z'), ctx);
    REQUIRE(std::get<cmd::ViewportZoom>(router.handleKey(kChar('z'), ctx)[0]).action == ViewportZoomAction::CenterOnCursor);

    KeyInput ctrlEq{'='}; ctrlEq.ctrl = true;
    KeyInput ctrlMinus{'-'}; ctrlMinus.ctrl = true;
    KeyInput ctrlZero{'0'}; ctrlZero.ctrl = true;
    REQUIRE(std::get<cmd::ViewportZoom>(router.handleKey(ctrlEq, ctx)[0]).action == ViewportZoomAction::ZoomIn);
    REQUIRE(std::get<cmd::ViewportZoom>(router.handleKey(ctrlMinus, ctx)[0]).action == ViewportZoomAction::ZoomOut);
    REQUIRE(std::get<cmd::ViewportZoom>(router.handleKey(ctrlZero, ctx)[0]).action == ViewportZoomAction::Reset);
}

TEST_CASE("H/L, Ctrl-d/Ctrl-u, Visual g-prefix, and Mixer counts/shortcuts", "[vim][nav][mixer]")
{
    ModalInputRouter router;
    GridContext ctx = makeCtx(32, 32);
    ctx.browserItemCount = 40;
    ctx.browserVisibleRows = 12;
    ctx.channelRackVisibleRows = 12;

    // Playlist H/L
    router.syncFocusAndCursor(FocusedPane::Playlist, CursorPos{}, ctx);
    router.handleKey(kChar('2'), ctx);
    router.handleKey(kChar('L'), ctx);
    REQUIRE(router.cursor().playlistTick == 2 * kTicksPerBar);
    router.handleKey(kChar('H'), ctx);
    REQUIRE(router.cursor().playlistTick == kTicksPerBar);

    // PianoRoll H/L + Ctrl-d/Ctrl-u + Visual g-prefix
    CursorPos pr{}; pr.midiNote = 60; pr.noteTick = 0;
    router.syncFocusAndCursor(FocusedPane::PianoRoll, pr, ctx);
    router.handleKey(kChar('L'), ctx);
    REQUIRE(router.cursor().noteTick == kPpqn);
    KeyInput ctrlU{'u'}; ctrlU.ctrl = true;
    KeyInput ctrlD{'d'}; ctrlD.ctrl = true;
    router.handleKey(ctrlU, ctx);
    REQUIRE(router.cursor().midiNote == 72);
    router.handleKey(ctrlD, ctx);
    REQUIRE(router.cursor().midiNote == 60);
    router.handleKey(kChar('v'), ctx);
    router.handleKey(kChar('g'), ctx);
    auto vgs = router.handleKey(kChar('s'), ctx);
    REQUIRE(router.mode() == InputMode::Visual);
    REQUIRE(std::holds_alternative<cmd::SetGridSnap>(vgs[0]));

    // ChannelRack half-page Ctrl-d
    router.syncFocusAndCursor(FocusedPane::ChannelRack, CursorPos{}, ctx);
    router.handleKey(ctrlD, ctx);
    REQUIRE(router.cursor().channel == 6);

    // Mixer counts unobstructed + g1-g8 + r/M/</>/C
    router.handleKey(kEsc(), ctx);
    router.syncFocusAndCursor(FocusedPane::Mixer, CursorPos{0, 0, 1, 0, 60, 0, 0}, ctx);
    router.handleKey(kChar('g'), ctx);
    router.handleKey(kChar('3'), ctx);
    REQUIRE(router.cursor().fxSlot == 2);

    router.handleKey(kChar('2'), ctx);
    router.handleKey(kChar('0'), ctx);
    auto f20 = router.handleKey(kChar('j'), ctx);
    REQUIRE(std::holds_alternative<cmd::NudgeFaderDb>(f20[0]));
    REQUIRE(std::get<cmd::NudgeFaderDb>(f20[0]).deltaDb == Catch::Approx(-10.0f));

    REQUIRE(std::get<cmd::NudgeFaderDb>(router.handleKey(ctrlU, ctx)[0]).deltaDb == Catch::Approx(6.0f));
    REQUIRE(std::get<cmd::SetFaderDb>(router.handleKey(kChar('r'), ctx)[0]).gainDb == Catch::Approx(0.0f));
    REQUIRE(std::get<cmd::SetFaderDb>(router.handleKey(kChar('M'), ctx)[0]).gainDb == Catch::Approx(-60.0f));
    REQUIRE(std::get<cmd::NudgePan>(router.handleKey(kChar('>'), ctx)[0]).deltaPan == Catch::Approx(0.25f));
    REQUIRE(std::get<cmd::NudgePan>(router.handleKey(kChar('<'), ctx)[0]).deltaPan == Catch::Approx(-0.25f));
    REQUIRE(std::get<cmd::SetPan>(router.handleKey(kChar('C'), ctx)[0]).pan == Catch::Approx(0.0f));
}

TEST_CASE("PlaylistGrab interactive lifecycle: t/r/M, T flip, gs, Enter commit, Esc rollback", "[vim][grab]")
{
    ModalInputRouter router;
    GridContext ctx = makeCtx(4, 16);
    ctx.playlistSnapTicks = kTicksPerBar;
    PlaylistGrabTarget audioClip{7, PlaylistClipKind::Audio, 1, kTicksPerBar, kTicksPerBar, 1.0f};
    ctx.findPlaylistClipAt = [audioClip](int track, int64_t tick) -> std::optional<PlaylistGrabTarget> {
        if (track == 1 && tick >= audioClip.startTick && tick < audioClip.startTick + audioClip.durationTicks)
            return audioClip;
        return std::nullopt;
    };

    CursorPos c{};
    c.playlistTrack = 1;
    c.playlistTick = kTicksPerBar;
    router.syncFocusAndCursor(FocusedPane::Playlist, c, ctx);

    // Enter Grab-Stretch via 't', stretch by 1 bar, commit with Enter
    auto enterGrab = router.handleKey(kChar('t'), ctx);
    REQUIRE(router.mode() == InputMode::PlaylistGrab);
    REQUIRE(router.grabKind() == GrabKind::StretchEnd);
    REQUIRE(std::holds_alternative<cmd::BeginUndoTransaction>(enterGrab[0]));

    auto stretchCmds = router.handleKey(kChar('l'), ctx);
    REQUIRE(std::holds_alternative<cmd::ResizeOrStretchPlaylistClipById>(stretchCmds[0]));
    REQUIRE(std::get<cmd::ResizeOrStretchPlaylistClipById>(stretchCmds[0]).stretch == true);
    REQUIRE(std::get<cmd::ResizeOrStretchPlaylistClipById>(stretchCmds[0]).newDurationTicks == 2 * kTicksPerBar);
    REQUIRE(router.grabStatusText().find("GRAB STRETCH") != std::string::npos);

    auto commit = router.handleKey(kEnter(), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(std::holds_alternative<cmd::CommitUndoTransaction>(commit[0]));

    // Enter Grab-Resize via 'r', flip to Stretch via 'T', cancel with Esc
    router.syncFocusAndCursor(FocusedPane::Playlist, c, ctx);
    router.handleKey(kChar('r'), ctx);
    REQUIRE(router.mode() == InputMode::PlaylistGrab);
    REQUIRE(router.grabKind() == GrabKind::ResizeEnd);
    auto flip = router.handleKey(kChar('T'), ctx);
    REQUIRE(router.grabKind() == GrabKind::StretchEnd);
    REQUIRE(std::get<cmd::ResizeOrStretchPlaylistClipById>(flip[0]).stretch == true);
    auto esc = router.handleKey(kEsc(), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(std::holds_alternative<cmd::CancelUndoTransaction>(esc[0]));
    REQUIRE(router.cursor().playlistTick == kTicksPerBar);

    // Enter Grab-Move via 'M', move down 1 track, cycle snap with gs
    router.handleKey(kChar('M'), ctx);
    REQUIRE(router.mode() == InputMode::PlaylistGrab);
    REQUIRE(router.grabKind() == GrabKind::Move);
    auto mv = router.handleKey(kChar('j'), ctx);
    REQUIRE(std::get<cmd::MovePlaylistClip>(mv[0]).newTrack == 2);
    REQUIRE(router.grabStatusText().find("GRAB MOVE Trk 3") != std::string::npos);
    router.handleKey(kChar('g'), ctx);
    auto gs = router.handleKey(kChar('s'), ctx);
    REQUIRE(router.mode() == InputMode::PlaylistGrab);
    REQUIRE(std::holds_alternative<cmd::SetGridSnap>(gs[0]));
    router.handleKey(kEnter(), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
}

TEST_CASE("CommandParser parses :editor attach, detach, toggle, and rejects invalid args", "[parser][editor]")
{
    auto pAttach = CommandParser::parse("editor attach");
    REQUIRE(pAttach.ok());
    REQUIRE(std::holds_alternative<cmd::SetPluginEditorAttached>(*pAttach.command));
    REQUIRE(std::get<cmd::SetPluginEditorAttached>(*pAttach.command).action == cmd::EditorAttachAction::Attach);

    auto pDetach = CommandParser::parse("editor detach");
    REQUIRE(pDetach.ok());
    REQUIRE(std::holds_alternative<cmd::SetPluginEditorAttached>(*pDetach.command));
    REQUIRE(std::get<cmd::SetPluginEditorAttached>(*pDetach.command).action == cmd::EditorAttachAction::Detach);

    auto pToggle = CommandParser::parse("editor TOGGLE");
    REQUIRE(pToggle.ok());
    REQUIRE(std::holds_alternative<cmd::SetPluginEditorAttached>(*pToggle.command));
    REQUIRE(std::get<cmd::SetPluginEditorAttached>(*pToggle.command).action == cmd::EditorAttachAction::Toggle);

    auto pMissing = CommandParser::parse("editor");
    REQUIRE_FALSE(pMissing.ok());
    REQUIRE(pMissing.error.find("Usage: :editor") != std::string::npos);

    auto pBad = CommandParser::parse("editor float");
    REQUIRE_FALSE(pBad.ok());
    REQUIRE(pBad.error.find("attach, detach, or toggle") != std::string::npos);
}

TEST_CASE("ModalInputRouter logs executed Ex commands (INFO cmd) and parse errors (WARN cmd)",
          "[router][logger][cmd]")
{
    const auto logDir = std::filesystem::temp_directory_path() / "leeos_ex_cmd_log_test";
    std::error_code ec;
    std::filesystem::remove_all(logDir, ec);
    REQUIRE(Logger::instance().init(logDir, 2));

    ModalInputRouter router;
    auto ctx = makeCtx(4, 16);

    auto runEx = [&](const std::string& text) {
        router.handleKey(kChar(':'), ctx);
        for (char c : text)
            router.handleKey(kChar(c), ctx);
        return router.handleKey(kEnter(), ctx);
    };

    auto okCmds = runEx("clearpr");
    REQUIRE_FALSE(okCmds.empty());
    REQUIRE(std::holds_alternative<cmd::ClearPianoRollChannel>(okCmds[0]));

    auto badCmds = runEx("cleapr");
    REQUIRE_FALSE(badCmds.empty());
    REQUIRE(std::holds_alternative<cmd::ShowStatusMessage>(badCmds[0]));

    const auto logPath = Logger::instance().logFilePath();
    std::ifstream in(logPath);
    const std::string logText((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    REQUIRE(logText.find("[INFO ] [cmd] Ex command: :clearpr") != std::string::npos);
    REQUIRE(logText.find("[WARN ] [cmd] Ex parse error for ':cleapr'") != std::string::npos);

    Logger::instance().shutdown();
    std::filesystem::remove_all(logDir, ec);
}

TEST_CASE("QWERTY Piano FL-style 2-row layout, Ctrl+T toggle, octave/velocity, scale lock, and Ex commands",
          "[vim][qwerty][router]")
{
    auto ctx = makeCtx(4, 16);
    ModalInputRouter router;

    auto ctrlKey = [](char c) {
        KeyInput k;
        k.ch = c;
        k.ctrl = true;
        return k;
    };
    auto keyUp = [](char c) {
        KeyInput k;
        k.ch = c;
        k.isKeyUp = true;
        return k;
    };

    // 1. Ctrl+T toggles PlayQwerty on and off (with AllNotesOff on exit)
    REQUIRE(router.mode() == InputMode::Normal);
    router.handleKey(ctrlKey('t'), ctx);
    REQUIRE(router.mode() == InputMode::PlayQwerty);

    // 2. Full plugin-aligned piano-row chromatic layout at default baseOctave=4 (C4=60 .. E5=76)
    auto playNote = [&](char c) -> int {
        auto cmds = router.handleKey(kChar(c), ctx);
        REQUIRE(cmds.size() == 1);
        const auto& tn = std::get<cmd::TriggerLiveNote>(cmds[0]);
        REQUIRE(tn.isNoteOn);
        return tn.midiNote;
    };
    REQUIRE(playNote('a') == 60); // C4
    REQUIRE(playNote('w') == 61); // C#4
    REQUIRE(playNote('s') == 62); // D4
    REQUIRE(playNote('e') == 63); // D#4
    REQUIRE(playNote('d') == 64); // E4
    REQUIRE(playNote('f') == 65); // F4
    REQUIRE(playNote('t') == 66); // F#4
    REQUIRE(playNote('g') == 67); // G4
    REQUIRE(playNote('y') == 68); // G#4
    REQUIRE(playNote('h') == 69); // A4
    REQUIRE(playNote('u') == 70); // A#4
    REQUIRE(playNote('j') == 71); // B4
    REQUIRE(playNote('k') == 72); // C5
    REQUIRE(playNote('o') == 73); // C#5
    REQUIRE(playNote('l') == 74); // D5
    REQUIRE(playNote('p') == 75); // D#5
    REQUIRE(playNote(';') == 76); // E5
    REQUIRE(router.handleKey(kChar('q'), ctx).empty());
    REQUIRE(router.handleKey(kChar('c'), ctx).empty());
    REQUIRE(router.qwertyConfig().formatStatusBadge(false).find("C4-E5") != std::string::npos);

    // Exit with Ctrl+T emits AllNotesOff
    auto exitCmds = router.handleKey(ctrlKey('t'), ctx);
    REQUIRE(router.mode() == InputMode::Normal);
    REQUIRE(exitCmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::AllNotesOff>(exitCmds[0]));

    // 3. Octave shift (z / x in Chromatic, [ / ] and Left / Right in all modes) clamps to [0, 8] and releases held notes cleanly
    router.handleKey(kChar('P'), ctx); // Shift+P enters PlayQwerty
    REQUIRE(router.mode() == InputMode::PlayQwerty);
    auto holdA = router.handleKey(kChar('a'), ctx);
    REQUIRE(std::get<cmd::TriggerLiveNote>(holdA[0]).midiNote == 60);

    // Shifting octave up with 'x' while holding 'a' must emit NoteOff for MIDI 60 before shifting
    auto octUpX = router.handleKey(kChar('x'), ctx);
    REQUIRE(router.qwertyConfig().baseOctave == 5);
    REQUIRE(octUpX.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(octUpX[0]).midiNote == 60);
    REQUIRE_FALSE(std::get<cmd::TriggerLiveNote>(octUpX[0]).isNoteOn);

    // New 'a' press now maps to C5 (72)
    REQUIRE(playNote('a') == 72);
    // Shifting octave down with 'z' while holding 'a' must emit NoteOff for MIDI 72 before shifting
    auto octDownZ = router.handleKey(kChar('z'), ctx);
    REQUIRE(router.qwertyConfig().baseOctave == 4);
    REQUIRE(octDownZ.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(octDownZ[0]).midiNote == 72);
    REQUIRE_FALSE(std::get<cmd::TriggerLiveNote>(octDownZ[0]).isNoteOn);

    // Shifting octave up with ']' while holding 'a' still works
    auto holdA2 = router.handleKey(kChar('a'), ctx);
    REQUIRE(std::get<cmd::TriggerLiveNote>(holdA2[0]).midiNote == 60);
    auto octUp = router.handleKey(kChar(']'), ctx);
    REQUIRE(router.qwertyConfig().baseOctave == 5);
    REQUIRE(octUp.size() == 1);
    REQUIRE(std::get<cmd::TriggerLiveNote>(octUp[0]).midiNote == 60);
    REQUIRE_FALSE(std::get<cmd::TriggerLiveNote>(octUp[0]).isNoteOn);

    // New 'a' press now maps to C5 (72)
    REQUIRE(playNote('a') == 72);
    router.handleKey(keyUp('a'), ctx);

    // Clamp lower [0] and upper [8]
    for (int i = 0; i < 12; ++i)
    {
        KeyInput left;
        left.isLeft = true;
        router.handleKey(left, ctx);
    }
    REQUIRE(router.qwertyConfig().baseOctave == 0);
    for (int i = 0; i < 12; ++i)
    {
        KeyInput right;
        right.isRight = true;
        router.handleKey(right, ctx);
    }
    REQUIRE(router.qwertyConfig().baseOctave == 8);

    // Reset to octave 4 via [
    for (int i = 0; i < 4; ++i)
        router.handleKey(kChar('['), ctx);
    REQUIRE(router.qwertyConfig().baseOctave == 4);

    // 4. Velocity control (Up/Down and =/-) clamps [10, 127] and drives TriggerLiveNote::velocity
    REQUIRE(router.qwertyConfig().velocity == 100);
    router.handleKey(kChar('='), ctx);
    REQUIRE(router.qwertyConfig().velocity == 110);
    KeyInput up; up.isUp = true;
    router.handleKey(up, ctx);
    router.handleKey(up, ctx);
    REQUIRE(router.qwertyConfig().velocity == 127);

    for (int i = 0; i < 20; ++i)
        router.handleKey(kChar('-'), ctx);
    REQUIRE(router.qwertyConfig().velocity == 10);

    auto velCmd = router.handleKey(kChar('a'), ctx);
    REQUIRE(std::get<cmd::TriggerLiveNote>(velCmd[0]).velocity == Catch::Approx(10.0f / 127.0f).margin(1e-4f));
    router.handleKey(keyUp('a'), ctx);

    // 5. Scale lock presets (Tab cycles scale, Shift+Tab cycles root) map strictly in-key
    KeyInput tab; tab.isTab = true;
    router.handleKey(tab, ctx); // Chromatic -> Major
    REQUIRE(router.qwertyConfig().scale == QwertyScale::Major);
    // C Major lower row: z=C4(60), x=D4(62), c=E4(64), v=F4(65), b=G4(67), n=A4(69), m=B4(71), ,=C5(72)
    REQUIRE(playNote('z') == 60);
    REQUIRE(playNote('x') == 62);
    REQUIRE(playNote('c') == 64);
    REQUIRE(playNote('v') == 65);
    REQUIRE(playNote('b') == 67);
    REQUIRE(playNote('n') == 69);
    REQUIRE(playNote('m') == 71);
    REQUIRE(playNote(',') == 72);
    // Black-key row 's' is ignored in scale-locked mode
    REQUIRE(router.handleKey(kChar('s'), ctx).empty());

    // Shift+Tab cycles root C -> C# (1), so 'z' becomes C#4 (61)
    KeyInput shiftTab; shiftTab.isTab = true; shiftTab.shift = true;
    router.handleKey(shiftTab, ctx);
    REQUIRE(router.qwertyConfig().rootNote == 1);
    REQUIRE(playNote('z') == 61);

    // Status badge reflects scale, root, octave, velocity, and REC flag
    const std::string badge = router.qwertyConfig().formatStatusBadge(true);
    REQUIRE(badge.find("C# Major") != std::string::npos);
    REQUIRE(badge.find("REC") != std::string::npos);

    // 6. Ctrl+R in PLAY mode emits ToggleMidiRecording
    auto recCmds = router.handleKey(ctrlKey('r'), ctx);
    REQUIRE(recCmds.size() == 1);
    REQUIRE(std::holds_alternative<cmd::ToggleMidiRecording>(recCmds[0]));

    // 7. Ex commands :qwerty and :midirec parse cleanly
    {
        auto pToggle = CommandParser::parse(":qwerty");
        REQUIRE(pToggle.ok());
        REQUIRE(std::holds_alternative<cmd::TogglePlayQwerty>(*pToggle.command));

        auto pScale = CommandParser::parse(":qwerty scale pentatonic_minor");
        REQUIRE(pScale.ok());
        REQUIRE(std::get<cmd::ConfigureQwertyPiano>(*pScale.command).scale == QwertyScale::PentatonicMinor);

        auto pRoot = CommandParser::parse(":qwerty root F#");
        REQUIRE(pRoot.ok());
        REQUIRE(std::get<cmd::ConfigureQwertyPiano>(*pRoot.command).rootNote == 6);

        auto pOct = CommandParser::parse(":qwerty oct 3");
        REQUIRE(pOct.ok());
        REQUIRE(std::get<cmd::ConfigureQwertyPiano>(*pOct.command).baseOctave == 3);

        auto pVel = CommandParser::parse(":qwerty vel 90");
        REQUIRE(pVel.ok());
        REQUIRE(std::get<cmd::ConfigureQwertyPiano>(*pVel.command).velocity == 90);

        auto pRec = CommandParser::parse(":midirec on");
        REQUIRE(pRec.ok());
        REQUIRE(std::get<cmd::ToggleMidiRecording>(*pRec.command).setState == true);
    }
}



