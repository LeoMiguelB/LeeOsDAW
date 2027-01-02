#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
#include "model/CommandParser.h"
#include "model/ExitConfirmModel.h"
#include "model/ProjectState.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <variant>

using namespace leeos;

namespace
{

KeyInput keyChar(char ch, bool shift = false)
{
    KeyInput k;
    k.ch = ch;
    k.shift = shift;
    return k;
}

KeyInput keyEsc()
{
    KeyInput k;
    k.isEscape = true;
    return k;
}

KeyInput keyEnter()
{
    KeyInput k;
    k.isEnter = true;
    return k;
}

KeyInput keySpace()
{
    KeyInput k;
    k.isSpace = true;
    return k;
}

KeyInput keyTab(bool shift = false)
{
    KeyInput k;
    k.isTab = true;
    k.shift = shift;
    return k;
}

struct TempDir
{
    std::filesystem::path path;

    explicit TempDir(const std::string& name)
    {
        path = std::filesystem::temp_directory_path() / name;
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }

    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

} // namespace

TEST_CASE("CommandParser parses :q, :q!, and :wq with strict validation", "[exit][parser]")
{
    {
        const auto res = CommandParser::parse(":q");
        REQUIRE(res.ok());
        REQUIRE(std::holds_alternative<cmd::Quit>(*res.command));
        REQUIRE_FALSE(std::get<cmd::Quit>(*res.command).force);
    }
    {
        const auto res = CommandParser::parse(":quit");
        REQUIRE(res.ok());
        REQUIRE(std::holds_alternative<cmd::Quit>(*res.command));
        REQUIRE_FALSE(std::get<cmd::Quit>(*res.command).force);
    }
    {
        const auto res = CommandParser::parse(":q!");
        REQUIRE(res.ok());
        REQUIRE(std::holds_alternative<cmd::Quit>(*res.command));
        REQUIRE(std::get<cmd::Quit>(*res.command).force);
    }
    {
        const auto res = CommandParser::parse(":quit!");
        REQUIRE(res.ok());
        REQUIRE(std::holds_alternative<cmd::Quit>(*res.command));
        REQUIRE(std::get<cmd::Quit>(*res.command).force);
    }
    {
        const auto res = CommandParser::parse(":wq");
        REQUIRE(res.ok());
        REQUIRE(std::holds_alternative<cmd::WriteAndQuit>(*res.command));
    }

    REQUIRE_FALSE(CommandParser::parse(":q extra").ok());
    REQUIRE_FALSE(CommandParser::parse(":q! extra").ok());
    REQUIRE_FALSE(CommandParser::parse(":wq extra").ok());
}

TEST_CASE("ProjectState dirty flag tracks mutations, save, load, and undo/redo", "[exit][state]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 256);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);

    REQUIRE_FALSE(state.isDirty());

    // Non-mutating commands leave state clean
    state.applyCommand(cmd::MoveCursor{FocusedPane::ChannelRack, 0, 1, 1, 0, 60, 0});
    state.applyCommand(cmd::FocusPane{FocusedPane::Mixer});
    state.applyCommand(cmd::TogglePlay{});
    state.applyCommand(cmd::TogglePianoRoll{});
    state.applyCommand(cmd::ShowStatusMessage{"hello", false});
    REQUIRE_FALSE(state.isDirty());

    // Mutating command marks dirty
    state.applyCommand(cmd::SetBpm{140.0});
    REQUIRE(state.isDirty());

    // Save to valid project folder/file clears dirty
    TempDir tmp("leeos_exit_confirm_dirty_test");
    const std::string projFile = (tmp.path / "session" / "session.leeos").string();
    std::filesystem::create_directories(tmp.path / "session");
    const auto saveRes = state.saveToFile(projFile);
    REQUIRE(saveRes.ok);
    REQUIRE_FALSE(state.isDirty());

    // Failed save preserves dirty state
    state.applyCommand(cmd::ToggleStep{0, 0});
    REQUIRE(state.isDirty());
    const std::string blockerPath = (tmp.path / "not_a_dir").string();
    {
        std::ofstream f(blockerPath);
        f << "block";
    }
    const auto badSave = state.saveToFile(blockerPath + "/nested/project.leeos");
    REQUIRE_FALSE(badSave.ok);
    REQUIRE(state.isDirty());

    // Failed load preserves dirty state
    const auto badLoad = state.loadFromFile((tmp.path / "missing.leeos").string());
    REQUIRE_FALSE(badLoad.ok());
    REQUIRE(state.isDirty());

    // Successful load clears dirty state
    const auto goodLoad = state.loadFromFile(projFile);
    REQUIRE(goodLoad.ok());
    REQUIRE_FALSE(state.isDirty());

    // Structural mutator marks dirty
    REQUIRE(state.createNewPattern("Verse"));
    REQUIRE(state.isDirty());
    REQUIRE(state.saveToFile(projFile).ok);
    REQUIRE_FALSE(state.isDirty());

    // Undo/redo after mutation marks dirty
    state.applyCommand(cmd::SetBpm{128.0});
    REQUIRE(state.saveToFile(projFile).ok);
    REQUIRE_FALSE(state.isDirty());
    REQUIRE(state.undo());
    REQUIRE(state.isDirty());
    REQUIRE(state.redo());
    REQUIRE(state.isDirty());

    engine.clearActivePlanForTeardown();
}

TEST_CASE("ProjectState handles :q, :q!, and :wq flows deterministically", "[exit][state]")
{
    AudioEngine engine;
    engine.prepareToPlay(48000.0, 256);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);

    // Clean :q exits immediately without confirmation
    state.applyCommand(cmd::Quit{false});
    REQUIRE(state.quitRequested());
    REQUIRE_FALSE(state.exitConfirmationRequested());

    // Dirty :q requests confirmation without quitting
    ProjectState dirtyState(engine, loader, true);
    dirtyState.applyCommand(cmd::ToggleStep{0, 0});
    REQUIRE(dirtyState.isDirty());
    dirtyState.applyCommand(cmd::Quit{false});
    REQUIRE_FALSE(dirtyState.quitRequested());
    REQUIRE(dirtyState.exitConfirmationRequested());

    // :q! force quits immediately even when dirty
    dirtyState.applyCommand(cmd::Quit{true});
    REQUIRE(dirtyState.quitRequested());
    REQUIRE_FALSE(dirtyState.exitConfirmationRequested());

    // :wq on untitled project opens Save As and defers quit until save completes
    ProjectState untitledState(engine, loader, true);
    untitledState.applyCommand(cmd::SetBpm{132.0});
    untitledState.applyCommand(cmd::WriteAndQuit{});
    REQUIRE_FALSE(untitledState.quitRequested());
    REQUIRE(untitledState.pendingQuitAfterSave());
    const auto dlg = untitledState.consumeFileDialogRequest();
    REQUIRE(dlg.has_value());
    REQUIRE(dlg->kind == ProjectState::FileDialogRequest::Kind::SaveProject);

    // Cancelling Save As clears pending quit
    untitledState.cancelPendingQuitAfterSave();
    REQUIRE_FALSE(untitledState.pendingQuitAfterSave());
    REQUIRE_FALSE(untitledState.quitRequested());

    // :wq on saved project saves and sets quitRequested
    TempDir tmp("leeos_exit_confirm_wq_test");
    std::filesystem::create_directories(tmp.path / "proj");
    const std::string projFile = (tmp.path / "proj" / "proj.leeos").string();
    REQUIRE(untitledState.saveToFile(projFile).ok);
    untitledState.applyCommand(cmd::SetBpm{150.0});
    REQUIRE(untitledState.isDirty());
    untitledState.applyCommand(cmd::WriteAndQuit{});
    REQUIRE_FALSE(untitledState.isDirty());
    REQUIRE(untitledState.quitRequested());

    engine.clearActivePlanForTeardown();
}

TEST_CASE("ExitConfirmModel supports full keyboard navigation and shortcuts", "[exit][model]")
{
    ExitConfirmModel model;
    REQUIRE_FALSE(model.isOpen());

    model.open("beat.leeos");
    REQUIRE(model.isOpen());
    REQUIRE(model.projectLabel() == "beat.leeos");
    REQUIRE(model.selected() == ExitConfirmChoice::SaveAndQuit);

    // Tab cycles forward and wraps
    REQUIRE(model.handleKey(keyTab(false)) == ExitConfirmAction::None);
    REQUIRE(model.selected() == ExitConfirmChoice::DiscardAndQuit);
    REQUIRE(model.handleKey(keyTab(false)) == ExitConfirmAction::None);
    REQUIRE(model.selected() == ExitConfirmChoice::Cancel);
    REQUIRE(model.handleKey(keyTab(false)) == ExitConfirmAction::None);
    REQUIRE(model.selected() == ExitConfirmChoice::SaveAndQuit);

    // Shift+Tab cycles backward and wraps
    REQUIRE(model.handleKey(keyTab(true)) == ExitConfirmAction::None);
    REQUIRE(model.selected() == ExitConfirmChoice::Cancel);

    // h/l navigation
    REQUIRE(model.handleKey(keyChar('h')) == ExitConfirmAction::None);
    REQUIRE(model.selected() == ExitConfirmChoice::DiscardAndQuit);
    REQUIRE(model.handleKey(keyChar('l')) == ExitConfirmAction::None);
    REQUIRE(model.selected() == ExitConfirmChoice::Cancel);

    // Enter confirms focused choice
    REQUIRE(model.handleKey(keyEnter()) == ExitConfirmAction::Cancel);
    REQUIRE_FALSE(model.isOpen());

    // Direct shortcuts and Esc
    model.open("Untitled");
    REQUIRE(model.handleKey(keyChar('s')) == ExitConfirmAction::SaveAndQuit);
    REQUIRE_FALSE(model.isOpen());

    model.open("Untitled");
    REQUIRE(model.handleKey(keyChar('d')) == ExitConfirmAction::DiscardAndQuit);
    REQUIRE_FALSE(model.isOpen());

    model.open("Untitled");
    REQUIRE(model.handleKey(keyChar('c')) == ExitConfirmAction::Cancel);
    REQUIRE_FALSE(model.isOpen());

    model.open("Untitled");
    REQUIRE(model.handleKey(keyEsc()) == ExitConfirmAction::Cancel);
    REQUIRE_FALSE(model.isOpen());

    model.open("Untitled");
    REQUIRE(model.handleKey(keySpace()) == ExitConfirmAction::SaveAndQuit);
    REQUIRE_FALSE(model.isOpen());
}
