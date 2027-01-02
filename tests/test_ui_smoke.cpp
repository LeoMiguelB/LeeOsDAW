#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/IPluginHostTransport.h"
#include "engine/OutOfProcessPluginNode.h"
#include "engine/SampleLoader.h"
#include "engine/TestPluginNode.h"
#include "model/CommandParser.h"
#include "model/PaneLayout.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectState.h"
#include "ui/IFileDialogBackend.h"
#include "ui/PlaylistPane.h"
#include "ui/WorkspaceComponent.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>

namespace
{

struct CountingInstrument final : leeos::IPluginNode
{
    leeos::PluginDescriptor desc{"count:ui-inst", "UI Counter", "Test", "", leeos::PluginFormat::Test, true, 0, 2, 0};
    int noteOnCount = 0;

    const leeos::PluginDescriptor& descriptor() const noexcept override { return desc; }
    void prepare(double, int) override {}
    void reset() noexcept override {}
    void processBlock(float* left, float* right, int numSamples, const leeos::PluginEventSlice& events) noexcept override
    {
        std::fill_n(left, numSamples, 0.0f);
        std::fill_n(right, numSamples, 0.0f);
        for (int i = 0; i < events.count; ++i)
            if (events.events[i].kind == leeos::PluginEventKind::NoteOn)
                ++noteOnCount;
    }
    int ownLatencySamples() const noexcept override { return 0; }
    bool isBypassed() const noexcept override { return false; }
    void setBypassed(bool) noexcept override {}
    int paramCount() const noexcept override { return 0; }
    leeos::PluginParamInfo paramInfo(int) const override { return {}; }
    void setParamNormalized(uint32_t, float) noexcept override {}
    float getParamNormalized(uint32_t) const noexcept override { return 0.0f; }
    std::vector<uint8_t> saveStateBytes() const override { return {}; }
    bool loadStateBytes(const std::vector<uint8_t>&) override { return true; }
};

void sendVimString(leeos::ModalInputRouter& router,
                   leeos::ProjectState& state,
                   const std::string& text)
{
    for (char c : text)
    {
        leeos::KeyInput k;
        k.ch = c;
        k.shift = (c >= 'A' && c <= 'Z') || c == ':';
        leeos::GridContext ctx;
        ctx.numChannels = state.channelCount();
        ctx.patternLength = state.patternLength();
        ctx.readStep = [&state](int ch, int st) { return state.stepAt(ch, st); };
        for (const auto& cmd : router.handleKey(k, ctx))
            state.applyCommand(cmd);
    }
}

} // namespace

TEST_CASE("WorkspaceComponent renders offscreen and routes top-level Vim keys", "[ui][smoke]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    juce::Image img(juce::Image::ARGB, 1280, 720, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }
    REQUIRE(img.isValid());

    REQUIRE(workspace.keyPressed(juce::KeyPress('w', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.keyPressed(juce::KeyPress('l')));
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::Mixer);

    REQUIRE(workspace.keyPressed(juce::KeyPress('w', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.keyPressed(juce::KeyPress('h')));
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::ChannelRack);

    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);

    for (char c : std::string(":bpm 135"))
        REQUIRE(workspace.keyPressed(juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));

    REQUIRE(state.bpm() == 135.0);
}

TEST_CASE("Mouse interactions maintain exact command parity with Vim keystrokes", "[ui][parity]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine mouseEngine;
    mouseEngine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader mouseLoader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState mouseState(mouseEngine, mouseLoader);

    leeos::WorkspaceComponent workspace(mouseEngine, mouseState, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    workspace.simulateStepClick(0, 4);
    workspace.simulateMixerFaderDrag(1, -6.0f);

    leeos::AudioEngine vimEngine;
    vimEngine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader vimLoader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState vimState(vimEngine, vimLoader);
    leeos::ModalInputRouter vimRouter;

    sendVimString(vimRouter, vimState, "4l");
    {
        leeos::KeyInput enter;
        enter.isEnter = true;
        leeos::GridContext ctx;
        ctx.numChannels = vimState.channelCount();
        ctx.patternLength = vimState.patternLength();
        ctx.readStep = [&vimState](int ch, int st) { return vimState.stepAt(ch, st); };
        for (const auto& cmd : vimRouter.handleKey(enter, ctx))
            vimState.applyCommand(cmd);
    }

    {
        leeos::KeyInput ctrlW;
        ctrlW.ctrl = true;
        ctrlW.ch = 'w';
        leeos::GridContext ctx;
        ctx.numChannels = vimState.channelCount();
        ctx.patternLength = vimState.patternLength();
        vimRouter.handleKey(ctrlW, ctx);
        leeos::KeyInput lKey;
        lKey.ch = 'l';
        for (const auto& cmd : vimRouter.handleKey(lKey, ctx))
            vimState.applyCommand(cmd);
    }

    sendVimString(vimRouter, vimState, ":vol ins1 -6.0");
    {
        leeos::KeyInput enter;
        enter.isEnter = true;
        leeos::GridContext ctx;
        ctx.numChannels = vimState.channelCount();
        ctx.patternLength = vimState.patternLength();
        for (const auto& cmd : vimRouter.handleKey(enter, ctx))
            vimState.applyCommand(cmd);
    }

    REQUIRE(mouseState.stepAt(0, 4) == vimState.stepAt(0, 4));
    REQUIRE(mouseState.stepAt(0, 4));
    REQUIRE(mouseState.mixerNodes()[1].gainLinear == vimState.mixerNodes()[1].gainLinear);
    REQUIRE(mouseState.mixerNodes()[1].gainLinear == leeos::dbToLinear(-6.0f));
    REQUIRE(workspace.router().focusedPane() == vimRouter.focusedPane());
    REQUIRE(workspace.router().cursor().channel == vimRouter.cursor().channel);
    REQUIRE(workspace.router().cursor().step == vimRouter.cursor().step);
    REQUIRE(workspace.router().cursor().mixerStrip == vimRouter.cursor().mixerStrip);
}

TEST_CASE("Step fill presets: mouse menu path and Vim F key reach identical step masks", "[ui][fill][parity]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine mouseEngine;
    mouseEngine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader mouseLoader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState mouseState(mouseEngine, mouseLoader);

    leeos::WorkspaceComponent workspace(mouseEngine, mouseState, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // Mouse path: the same dispatch the right-click "Fill each 2 steps" menu item uses.
    workspace.simulateFillSteps(0, 2, leeos::StepFillMode::Replace);
    REQUIRE(mouseState.channels()[0].stepMask == 0x5555u);
    REQUIRE(mouseState.lastStatusMessage().find("Fill every 2") != std::string::npos);

    leeos::AudioEngine vimEngine;
    vimEngine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader vimLoader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState vimState(vimEngine, vimLoader);
    leeos::ModalInputRouter vimRouter;

    leeos::GridContext ctx;
    ctx.numChannels = vimState.channelCount();
    ctx.patternLength = vimState.patternLength();
    ctx.readStep = [&vimState](int ch, int st) { return vimState.stepAt(ch, st); };

    leeos::KeyInput fKey;
    fKey.ch = 'F';
    fKey.shift = true;
    for (const auto& cmd : vimRouter.handleKey(fKey, ctx))
        vimState.applyCommand(cmd);

    REQUIRE(vimState.channels()[0].stepMask == mouseState.channels()[0].stepMask);

    // <count>F parity: 3F == simulateFillSteps(..., 3, ...).
    workspace.simulateFillSteps(1, 3, leeos::StepFillMode::Replace);

    leeos::KeyInput three;
    three.ch = '3';
    for (const auto& cmd : vimRouter.handleKey(three, ctx))
        vimState.applyCommand(cmd);
    for (const auto& cmd : vimRouter.handleKey(fKey, ctx))
        vimState.applyCommand(cmd);

    REQUIRE(vimState.channels()[0].stepMask == 0x9249u);
    REQUIRE(mouseState.channels()[1].stepMask == 0x9249u);
}

TEST_CASE("Piano Roll renders Channel Rack steps as editable step-notes with note-first precedence",
          "[ui][pr][steps][parity]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // Step 1 active on Ch 1; open the Piano Roll; render with the step-note visible.
    workspace.simulateStepClick(0, 0);
    REQUIRE(state.stepAt(0, 0));
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('p', juce::ModifierKeys{}, 'p')));
    REQUIRE(state.pianoRollVisible());
    workspace.refreshViews();

    juce::Image img(juce::Image::ARGB, 1280, 720, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }
    REQUIRE(img.isValid());

    // Click the step-note at tick 0 / pitch 60 -> toggles the step off (no authored note there).
    workspace.simulatePianoRollClick(0, 60);
    REQUIRE_FALSE(state.stepAt(0, 0));

    // Click empty cell at (240, 64) -> authored note added; second click removes it.
    workspace.refreshViews();
    workspace.simulatePianoRollClick(240, 64);
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(240, 64) != nullptr);
    workspace.refreshViews();
    workspace.simulatePianoRollClick(240, 64);
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(240, 64) == nullptr);

    // Authored note elsewhere (pitch 67) does not block toggling step 2 at (240, 60).
    workspace.refreshViews();
    workspace.simulatePianoRollClick(240, 67);
    state.applyCommand(leeos::cmd::SetStep{0, 1, true});
    workspace.refreshViews();
    workspace.simulatePianoRollClick(240, 60);
    REQUIRE_FALSE(state.stepAt(0, 1));
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(240, 67) != nullptr);

    engine.clearActivePlanForTeardown();
}

TEST_CASE("Phase 2 UI: PianoRollPane, BrowserPane, FuzzyPaletteOverlay offscreen render and mouse-to-Vim parity", "[ui][phase2][smoke]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // Toggle Piano Roll via gp and Browser via gb
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('p', juce::ModifierKeys{}, 'p')));
    REQUIRE(state.pianoRollVisible());
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::PianoRoll);

    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('b', juce::ModifierKeys{}, 'b')));
    REQUIRE(state.browserVisible());
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::Browser);

    // Mouse-to-Vim parity on Piano Roll: click note at tick 240, midiNote 64
    workspace.simulatePianoRollClick(240, 64);
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::PianoRoll);
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(240, 64) != nullptr);

    // Open Fuzzy Palette with '/', type "play", render offscreen, press Enter to toggle play
    REQUIRE(workspace.keyPressed(juce::KeyPress('/', juce::ModifierKeys{}, '/')));
    REQUIRE(workspace.router().mode() == leeos::InputMode::FuzzyPalette);
    for (char c : std::string("play"))
        REQUIRE(workspace.keyPressed(juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));

    juce::Image img(juce::Image::ARGB, 1280, 720, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }
    REQUIRE(img.isValid());

    REQUIRE_FALSE(state.isPlaying());
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);
    REQUIRE(state.isPlaying());
}

TEST_CASE("Phase 3 UI: PlaylistPane offscreen render, ga/Ctrl-t routing, and mouse-to-Vim parity", "[ui][phase3][smoke]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // Open Playlist via ga, verify Ctrl-t toggles QWERTY Piano mode, and switch to Song mode
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('a', juce::ModifierKeys{}, 'a')));
    REQUIRE(state.playlistVisible());
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::Playlist);

    REQUIRE(workspace.keyPressed(juce::KeyPress('t', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::PlayQwerty);
    REQUIRE(workspace.keyPressed(juce::KeyPress('t', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);

    state.applyCommand(leeos::cmd::SetTransportMode{leeos::TransportMode::Song});
    REQUIRE(state.transportMode() == leeos::TransportMode::Song);

    // Mouse-to-Vim parity on Playlist: click track 0, bar 1 (tick 0)
    workspace.simulatePlaylistClick(0, 0);
    REQUIRE(state.playlist().findClipAt(0, 0) != nullptr);

    juce::Image img(juce::Image::ARGB, 1280, 720, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }
    REQUIRE(img.isValid());
}

TEST_CASE("Value adjustment readouts, sticky error clearing, and PluginEditorWindow lifecycle", "[ui][readouts][editor]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // Invalid command sets sticky error; subsequent valid adjustment must clear it and show formatted value.
    state.applyCommand(leeos::cmd::SetCutSelf{0, leeos::CutSelfAction::On});
    REQUIRE(state.lastStatusMessage().find("Cut Self: ON") != std::string::npos);

    state.applyCommand(leeos::cmd::ShowStatusMessage{"Simulated error", true});
    REQUIRE_FALSE(state.lastError().empty());

    state.applyCommand(leeos::cmd::NudgeFaderDb{leeos::CommandTarget{leeos::TargetKind::Channel, 0}, -3.5f});
    REQUIRE(state.lastError().empty());
    REQUIRE(state.lastStatusMessage().find("-3.5 dB") != std::string::npos);

    state.applyCommand(leeos::cmd::NudgePan{leeos::CommandTarget{leeos::TargetKind::Channel, 0}, 0.25f});
    REQUIRE(state.lastStatusMessage().find("Pan: R 25%") != std::string::npos);

    state.applyCommand(leeos::cmd::CycleChannelInsert{0, 1});
    REQUIRE(state.lastStatusMessage().find("Route -> INS 2") != std::string::npos);

    state.applyCommand(leeos::cmd::SetBpm{128.5});
    REQUIRE(state.lastStatusMessage().find("BPM: 128.5") != std::string::npos);

    state.applyCommand(leeos::cmd::ToggleMute{leeos::CommandTarget{leeos::TargetKind::Channel, 0}});
    REQUIRE(state.lastStatusMessage().find("Mute: ON") != std::string::npos);

    // Piano Roll note velocity adjustment readout
    state.applyCommand(leeos::cmd::TogglePianoRollNote{0, 0, 60, 240, 0.80f});
    state.applyCommand(leeos::cmd::NudgeNoteVelocity{0, 0, 60, 0.10f});
    REQUIRE(state.lastStatusMessage().find("Vel: 90%") != std::string::npos);

    // Load TestPluginNode instrument on Ch 1, open editor via `go`, render offscreen, then replace plugin cleanly.
    auto synth = std::make_shared<leeos::TestPluginNode>(leeos::TestPluginMode::Synth, "MockSynth", 0);
    state.setChannelInstrumentPlugin(0, synth);

    // Open editor via `go`
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('o', juce::ModifierKeys{}, 'o')));

    // Render workspace with plugin indicator + live readouts + mixer pill
    REQUIRE(workspace.keyPressed(juce::KeyPress('w', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.keyPressed(juce::KeyPress('l')));
    workspace.simulateMixerFaderDrag(1, -2.0f);
    juce::Image img(juce::Image::ARGB, 1280, 720, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }
    REQUIRE(img.isValid());

    // Replacing/clearing plugin must safely invoke CloseEditorCallback without dangling pointer crashes.
    state.setChannelInstrumentPlugin(0, nullptr);
    engine.clearActivePlanForTeardown();
}

TEST_CASE("Returning to the main window restores PLAY-mode plugin input", "[ui][editor][qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    auto synth = std::make_shared<CountingInstrument>();
    REQUIRE(state.setChannelInstrumentPlugin(0, synth));

    // PLAY-mode notes still reach a plugin before any editor window has been opened.
    REQUIRE(workspace.keyPressed(juce::KeyPress('t', juce::ModifierKeys::ctrlModifier, 0)));
    const int midiNote = workspace.router().qwertyConfig().mapKeyToMidiNote('a');
    REQUIRE(midiNote >= 0);
    REQUIRE(workspace.keyPressed(juce::KeyPress('a')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('a'))); // Suppressed OS key auto-repeat.
    std::array<float, 128> outL{};
    std::array<float, 128> outR{};
    engine.processBlock(outL.data(), outR.data(), static_cast<int>(outL.size()));
    REQUIRE(synth->noteOnCount == 1);
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));

    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('o', juce::ModifierKeys{}, 'o')));

    REQUIRE(workspace.keyPressed(juce::KeyPress('t', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::PlayQwerty);
    // A rack interaction returns keyboard ownership without closing the editor or leaving PLAY mode.
    workspace.channelRackPane().simulateStepClick(0, 0);
    REQUIRE(workspace.router().mode() == leeos::InputMode::PlayQwerty);
    REQUIRE(workspace.keyPressed(juce::KeyPress('a')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('a')));
    engine.processBlock(outL.data(), outR.data(), static_cast<int>(outL.size()));
    REQUIRE(synth->noteOnCount == 2);

    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);
    state.setChannelInstrumentPlugin(0, nullptr);
    engine.clearActivePlanForTeardown();
}

TEST_CASE("Sandbox UI: CRASHED badges, :sandbox, :reload, gr, and external EditorClosed focus restore",
          "[ui][plugin_sandbox][smoke]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    std::vector<std::shared_ptr<leeos::MockPluginHostTransport>> mocks;
    state.sandboxManager().setTransportFactory([&mocks]() -> std::shared_ptr<leeos::IPluginHostTransport> {
        auto m = std::make_shared<leeos::MockPluginHostTransport>();
        mocks.push_back(m);
        return m;
    });
    state.sandboxManager().setSandboxTestPlugins(true);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // :sandbox command updates policy via CommandBar
    for (char c : std::string(":sandbox shared"))
        REQUIRE(workspace.keyPressed(juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(state.sandboxManager().mode() == leeos::SandboxMode::Shared);

    for (char c : std::string(":sandbox per-plugin"))
        REQUIRE(workspace.keyPressed(juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(state.sandboxManager().mode() == leeos::SandboxMode::PerPlugin);

    // Load mocked out-of-process instrument on Ch 1 and FX on Ins 1 (zero real X11 windows created).
    leeos::PluginDescriptor instDesc{"test:sb_inst", "SbSynth", "Test", "builtin", leeos::PluginFormat::Test, true, 0, 2, 0};
    leeos::PluginDescriptor fxDesc{"test:sb_fx", "SbFx", "Test", "builtin", leeos::PluginFormat::Test, false, 2, 2, 0};
    auto instRes = state.sandboxManager().loadPlugin(instDesc, 48000.0, 128);
    auto fxRes = state.sandboxManager().loadPlugin(fxDesc, 48000.0, 128);
    REQUIRE(instRes.ok());
    REQUIRE(fxRes.ok());
    REQUIRE(state.setChannelInstrumentPlugin(0, instRes.plugin));
    REQUIRE(state.appendMixerFxPlugin(1, fxRes.plugin));
    REQUIRE(mocks.size() == 2u);

    // Open worker-owned editor via go and simulate EditorClosed IPC -> Normal mode preserved.
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('o', juce::ModifierKeys{}, 'o')));
    REQUIRE(mocks[0]->isEditorOpen());
    mocks[0]->injectEditorClosed(0u);
    workspace.pollPluginHealth();
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);
    REQUIRE(workspace.keyPressed(juce::KeyPress('t', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::PlayQwerty);
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);

    // Crash both workers -> render offscreen with CRASHED badges on Channel Rack, Mixer, and Statusline.
    mocks[0]->injectCrashNow(11);
    mocks[1]->injectCrashNow(11);
    workspace.pollPluginHealth();
    REQUIRE(state.lastError().find("CRASHED") != std::string::npos);

    juce::Image img(juce::Image::ARGB, 1280, 720, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }
    REQUIRE(img.isValid());

    // Press gr on Channel Rack Ch 1 -> reloads Ch 1 instrument.
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('r', juce::ModifierKeys{}, 'r')));
    REQUIRE(instRes.plugin->healthState() == leeos::PluginHealthState::Healthy);

    // Move to Mixer Ins 1 and press gr -> reloads Ins 1 FX and clears crash alert.
    REQUIRE(workspace.keyPressed(juce::KeyPress('w', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.keyPressed(juce::KeyPress('l')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('r', juce::ModifierKeys{}, 'r')));
    REQUIRE(fxRes.plugin->healthState() == leeos::PluginHealthState::Healthy);
    REQUIRE(state.lastError().empty());

    engine.clearActivePlanForTeardown();
}

TEST_CASE("PaneLayout clamping, splitter hit-testing, drag resize, and equalize", "[ui][layout]")
{
    leeos::PaneLayout layout;
    const auto r0 = layout.computeRects(0, 40, 1280, 652, true, true, true);
    REQUIRE_FALSE(r0.browser.empty());
    REQUIRE_FALSE(r0.channelRack.empty());
    REQUIRE_FALSE(r0.pianoRoll.empty());
    REQUIRE_FALSE(r0.playlist.empty());
    REQUIRE_FALSE(r0.mixer.empty());

    // Hit-test vertical center/mixer splitter
    REQUIRE(layout.hitTestSplitter(r0.centerMixerSplitter.x + 2, r0.centerMixerSplitter.y + 10, r0) ==
            leeos::PaneSplitterId::CenterMixer);

    // Drag beyond extreme right clamps cleanly
    layout.dragSplitter(leeos::PaneSplitterId::CenterMixer, 5000, 100, 0, 40, 1280, 652, true, true, true);
    REQUIRE(layout.leftRatio() <= leeos::PaneLayout::kMaxLeftRatio);

    layout.applyResize(leeos::PaneResizeAction::GrowHeight, leeos::FocusedPane::PianoRoll, 2);
    REQUIRE(layout.pianoRollWeight() > 1.0f);

    layout.applyResize(leeos::PaneResizeAction::Equalize, leeos::FocusedPane::ChannelRack, 1);
    REQUIRE(layout.leftRatio() == leeos::PaneLayout::kDefaultLeftRatio);
    REQUIRE(layout.pianoRollWeight() == 1.0f);
    REQUIRE(layout.rackWeight() == 1.0f);
    REQUIRE(layout.playlistWeight() == 1.0f);
}

TEST_CASE("FL workflow & Vim ergonomics UI smoke: Ctrl+Space, :snap, :rename, resize, PR mini-preview, gv",
          "[ui][ergonomics][smoke]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // Ctrl+Space pauses/resumes; Space stops and rewinds
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::ctrlModifier, ' ')));
    REQUIRE(state.isPlaying());
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::ctrlModifier, ' ')));
    REQUIRE_FALSE(state.isPlaying());

    // :snap 1/8 updates Piano Roll snap and renders on Transport Bar
    for (char c : std::string(":snap 1/8"))
        REQUIRE(workspace.keyPressed(juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(state.pianoRollSnap() == leeos::GridSnap::Eighth);

    // R prefill + rename channel 1
    REQUIRE(workspace.keyPressed(juce::KeyPress('R', juce::ModifierKeys::shiftModifier, 'R')));
    REQUIRE(workspace.router().mode() == leeos::InputMode::CommandBar);
    for (char c : std::string("Lead"))
        REQUIRE(workspace.keyPressed(juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(state.channels()[0].name == "Lead");

    // Keyboard resize & splitter drag
    const float initialRatio = workspace.paneLayout().leftRatio();
    REQUIRE(workspace.keyPressed(juce::KeyPress('w', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.keyPressed(juce::KeyPress('>', juce::ModifierKeys::shiftModifier, '>')));
    REQUIRE(workspace.paneLayout().leftRatio() > initialRatio);
    REQUIRE(workspace.keyPressed(juce::KeyPress('w', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.keyPressed(juce::KeyPress('=', juce::ModifierKeys{}, '=')));
    REQUIRE(workspace.paneLayout().leftRatio() == leeos::PaneLayout::kDefaultLeftRatio);
    workspace.simulateSplitterDrag(leeos::PaneSplitterId::CenterMixer, 820, 200);
    REQUIRE(workspace.paneLayout().leftRatio() > leeos::PaneLayout::kDefaultLeftRatio);

    // Add Piano Roll note to Ch 0 -> renders mini-preview on Channel Rack; click opens & focuses Piano Roll
    state.applyCommand(leeos::cmd::TogglePianoRollNote{0, 0, 60, 480, 0.9f});
    state.applyCommand(leeos::cmd::TogglePianoRollNote{0, 480, 67, 240, 0.8f});
    workspace.refreshViews();

    juce::Image img(juce::Image::ARGB, 1280, 720, true);
    {
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
    }
    REQUIRE(img.isValid());

    workspace.simulateMiniPreviewClick(0);
    REQUIRE(state.pianoRollVisible());
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::PianoRoll);

    // gv toggles step-view override
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('v', juce::ModifierKeys{}, 'v')));
    REQUIRE(state.stepViewOverride());

    engine.clearActivePlanForTeardown();
}

namespace
{

class MockFileDialogBackend final : public leeos::IFileDialogBackend
{
public:
    std::optional<std::string> nextFile;
    std::optional<std::string> nextDir;
    std::optional<std::string> nextSaveProject;
    std::optional<std::string> nextOpenProject;
    std::optional<std::string> nextExportWav;
    int fileCalls = 0;
    int dirCalls = 0;
    int saveProjectCalls = 0;
    int openProjectCalls = 0;
    int exportWavCalls = 0;

    void openAudioFile(const std::string&, Callback onComplete) override
    {
        ++fileCalls;
        if (onComplete)
            onComplete(nextFile);
    }

    void openDirectory(const std::string&, Callback onComplete) override
    {
        ++dirCalls;
        if (onComplete)
            onComplete(nextDir);
    }

    void saveProjectFile(const std::string&, Callback onComplete) override
    {
        ++saveProjectCalls;
        if (onComplete)
            onComplete(nextSaveProject);
    }

    void openProjectFile(const std::string&, Callback onComplete) override
    {
        ++openProjectCalls;
        if (onComplete)
            onComplete(nextOpenProject);
    }

    void saveExportWavFile(const std::string&, Callback onComplete) override
    {
        ++exportWavCalls;
        if (onComplete)
            onComplete(nextExportWav);
    }

    bool isActive() const noexcept override { return false; }
};

} // namespace

TEST_CASE("WorkspaceComponent clipboard paste, SamplePickerOverlay offscreen paint, and mock OS dialog", "[ui][sample_picker]")
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    namespace fs = std::filesystem;
    const auto tmpDir = fs::temp_directory_path() / "leeos_ui_picker_smoke";
    std::error_code initEc;
    fs::remove_all(tmpDir, initEc);
    const auto drumsDir = tmpDir / "Drums";
    fs::create_directories(drumsDir);
    const auto samplePath = drumsDir / "Snare_Tight_03.wav";
    {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(new juce::FileOutputStream(juce::File(samplePath.string())));
        REQUIRE(fos->openedOk());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 48000.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(2, 1024);
        buf.clear();
        for (int i = 0; i < 1024; ++i)
            buf.setSample(0, i, 0.5f);
        writer->writeFromAudioSampleBuffer(buf, 0, 1024);
    }

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    state.replaceSampleIndexExecutor(std::make_unique<leeos::ManualSampleIndexExecutor>());
    state.setLibraryRootsFilePath(tmpDir / "browser_roots.json");

    leeos::WorkspaceComponent workspace(engine, state);
    workspace.setSize(1280, 720);

    std::string clipboardText = "file://" + samplePath.string() + "\nignored";
    workspace.setClipboardReader([&clipboardText]() { return clipboardText; });

    auto mockPtr = std::make_unique<MockFileDialogBackend>();
    MockFileDialogBackend* mockDialog = mockPtr.get();
    mockDialog->nextFile = samplePath.string();
    mockDialog->nextDir = drumsDir.string();
    workspace.setFileDialogBackend(std::move(mockPtr));

    // Ctrl+V inside CommandBar pastes sanitized path without leaking 'v'
    REQUIRE(workspace.keyPressed(juce::KeyPress(':', juce::ModifierKeys{}, ':')));
    for (char c : std::string("load 1 "))
        REQUIRE(workspace.keyPressed(juce::KeyPress(c, juce::ModifierKeys{}, static_cast<juce::juce_wchar>(c))));
    REQUIRE(workspace.keyPressed(juce::KeyPress('V', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.router().commandBuffer().find(samplePath.string()) != std::string::npos);
    REQUIRE(workspace.router().commandBuffer().find(":v") == std::string::npos);
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));

    // Ctrl+V inside FuzzyPalette pastes text cleanly
    REQUIRE(workspace.keyPressed(juce::KeyPress('/', juce::ModifierKeys{}, '/')));
    clipboardText = "kick";
    REQUIRE(workspace.keyPressed(juce::KeyPress('v', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(workspace.router().fuzzyQuery() == "kick");
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));

    // gf opens floating SamplePickerOverlay (zero-root defaults to Tree); Tab switches to Fuzzy, then Ctrl+b opens mock OS folder dialog
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('f', juce::ModifierKeys{}, 'f')));
    REQUIRE(workspace.router().mode() == leeos::InputMode::SamplePicker);
    REQUIRE(workspace.samplePickerOverlay().isVisible());
    REQUIRE(workspace.samplePickerModel().mode() == leeos::SamplePickerMode::Tree);
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
    REQUIRE(workspace.samplePickerModel().mode() == leeos::SamplePickerMode::Fuzzy);

    REQUIRE(workspace.keyPressed(juce::KeyPress('B', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(mockDialog->dirCalls == 1);
    REQUIRE(state.libraryRoots().size() == 1);
    state.sampleLibraryIndex().pumpExecutor();
    REQUIRE(state.pollLibraryIndex());
    workspace.refreshViews();

    // Paint Fuzzy mode offscreen with waveform & playhead
    state.requestSamplePreview(samplePath.string(), false);
    loader.pumpExecutor();
    state.pollSampleLoader();
    engine.telemetry().auditionProgress.store(0.35f, std::memory_order_relaxed);
    workspace.refreshViews();
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    // Tab switches to Tree mode; paint offscreen
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
    REQUIRE(workspace.samplePickerModel().mode() == leeos::SamplePickerMode::Tree);
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    // Ctrl+o invokes mock OS file picker and loads sample cleanly
    REQUIRE(workspace.keyPressed(juce::KeyPress('O', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(mockDialog->fileCalls == 1);
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE(state.channels()[0].samplePath == samplePath.string());
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);

    // Cancel path leaves existing channel sample unchanged
    mockDialog->nextFile = std::nullopt;
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('f', juce::ModifierKeys{}, 'f')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('O', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(mockDialog->fileCalls == 2);
    REQUIRE(state.channels()[0].samplePath == samplePath.string());

    engine.clearActivePlanForTeardown();
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
}

TEST_CASE("Playlist/ChannelRack DnD, waveforms, clip drag-to-move, pure click preservation, and Playlist gf/Ctrl+o", "[ui][playlist][dnd]")
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    namespace fs = std::filesystem;
    const auto tmpDir = fs::temp_directory_path() / "leeos_ui_playlist_dnd_smoke";
    fs::create_directories(tmpDir);
    const auto writeTestWav = [](const fs::path& path, int frames, float amp) {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(new juce::FileOutputStream(juce::File(path.string())));
        REQUIRE(fos->openedOk());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 48000.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(2, frames);
        for (int i = 0; i < frames; ++i)
        {
            const float v = amp * (1.0f - static_cast<float>(i) / static_cast<float>(frames));
            buf.setSample(0, i, v);
            buf.setSample(1, i, v);
        }
        writer->writeFromAudioSampleBuffer(buf, 0, frames);
    };

    const auto kickWav = tmpDir / "Kick_Drop.wav";
    const auto snareWav = tmpDir / "Snare_Drop.wav";
    const auto hatWav = tmpDir / "Hat_NewRow.wav";
    const auto txtFile = tmpDir / "ignore_me.txt";
    writeTestWav(kickWav, 24000, 0.8f);
    writeTestWav(snareWav, 24000, 0.6f);
    writeTestWav(hatWav, 12000, 0.5f);
    {
        std::ofstream ofs(txtFile);
        ofs << "not audio";
    }

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    state.replaceSampleIndexExecutor(std::make_unique<leeos::ManualSampleIndexExecutor>());
    state.setLibraryRootsFilePath(tmpDir / "browser_roots.json");

    leeos::WorkspaceComponent workspace(engine, state);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    auto mockPtr = std::make_unique<MockFileDialogBackend>();
    MockFileDialogBackend* mockDialog = mockPtr.get();
    mockDialog->nextFile = snareWav.string();
    workspace.setFileDialogBackend(std::move(mockPtr));

    // Open and focus Playlist via ga
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('a', juce::ModifierKeys{}, 'a')));
    REQUIRE(state.playlistVisible());
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::Playlist);

    // Multi-file drop onto Playlist stacks consecutive tracks and ignores .txt
    workspace.simulatePlaylistFileDrop({kickWav.string(), txtFile.string(), snareWav.string()}, 1, leeos::kTicksPerBar);
    REQUIRE(state.playlist().clips().size() == 2);
    REQUIRE(state.playlist().clips()[0].trackIndex == 1);
    REQUIRE(state.playlist().clips()[0].targetInsert == leeos::kMasterNodeId);
    REQUIRE(state.playlist().clips()[0].pendingDecode);
    REQUIRE(state.playlist().clips()[1].trackIndex == 2);
    REQUIRE(state.playlist().clips()[1].targetInsert == leeos::kMasterNodeId);

    // Offscreen paint while pending decode is shown
    workspace.refreshViews();
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    // Resolve async decode and verify waveform peaks paint cleanly
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE_FALSE(state.playlist().clips()[0].pendingDecode);
    REQUIRE(state.playlist().clips()[0].hasWaveformPeaks);
    workspace.refreshViews();
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    // Clip drag-to-move relocates clip and is undoable
    const uint32_t kickClipId = state.playlist().clips()[0].id;
    workspace.simulatePlaylistClipDrag(kickClipId, 4, leeos::kTicksPerBar * 3);
    REQUIRE(state.playlist().findClipById(kickClipId)->trackIndex == 4);
    REQUIRE(state.playlist().findClipById(kickClipId)->startTick == leeos::kTicksPerBar * 3);
    REQUIRE(state.undo());
    REQUIRE(state.playlist().findClipById(kickClipId)->trackIndex == 1);
    REQUIRE(state.playlist().findClipById(kickClipId)->startTick == leeos::kTicksPerBar);

    // Pure mouse click on an existing clip in PlaylistPane selects without deleting
    {
        int dispatched = 0;
        int focusCalls = 0;
        leeos::PlaylistPane standalone(
            [&dispatched](const leeos::ProjectCommand&) { ++dispatched; },
            [&focusCalls](leeos::FocusedPane, leeos::CursorPos) { ++focusCalls; });
        standalone.setBounds(0, 0, 800, 400);
        standalone.updateViewState(state, workspace.router(), engine.telemetry());
        const auto geom = standalone.currentGridGeometry();
        const float px = static_cast<float>(geom.x + geom.width / 8 + 10);
        const float py = static_cast<float>(geom.y + geom.height / geom.visibleTracks + 10);
        const auto pos = juce::Point<float>(px, py);
        const auto now = juce::Time::getCurrentTime();
        auto mouse = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent ev(mouse, pos, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &standalone, &standalone, now, pos, now, 1, false);
        standalone.mouseDown(ev);
        standalone.mouseUp(ev);
        REQUIRE(focusCalls == 1);
        REQUIRE(dispatched == 0);
    }

    // Channel Rack drop replaces row 0 and appends new channel from stem below last row
    const int initialCh = state.channelCount();
    workspace.simulateChannelRackFileDrop({kickWav.string()}, 0);
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE(state.channels()[0].samplePath == kickWav.string());

    workspace.simulateChannelRackFileDrop({txtFile.string(), hatWav.string()}, initialCh);
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE(state.channelCount() == initialCh + 1);
    REQUIRE(state.channels().back().name == "Hat_NewRow");
    REQUIRE(state.channels().back().samplePath == hatWav.string());

    // Re-focus Playlist (Channel Rack drop focused ChannelRack) and verify gf / Ctrl+o
    workspace.simulatePlaylistClipDrag(kickClipId, 1, leeos::kTicksPerBar);
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::Playlist);
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('f', juce::ModifierKeys{}, 'f')));
    REQUIRE(workspace.router().mode() == leeos::InputMode::SamplePicker);
    REQUIRE(workspace.samplePickerModel().targetKind() == leeos::SamplePickerTargetKind::Playlist);
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    const std::size_t beforeDialogClips = state.playlist().clips().size();
    REQUIRE(workspace.keyPressed(juce::KeyPress('O', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(mockDialog->fileCalls == 1);
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE(state.playlist().clips().size() == beforeDialogClips + 1);
    REQUIRE(state.playlist().clips().back().targetInsert == leeos::kMasterNodeId);
    REQUIRE(state.playlist().clips().back().samplePath == snareWav.string());
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);

    // Cancel path leaves Playlist clip count unchanged
    mockDialog->nextFile = std::nullopt;
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('f', juce::ModifierKeys{}, 'f')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('O', juce::ModifierKeys::ctrlModifier, 0)));
    REQUIRE(mockDialog->fileCalls == 2);
    REQUIRE(state.playlist().clips().size() == beforeDialogClips + 1);

    engine.clearActivePlanForTeardown();
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
}

TEST_CASE("Pass 1 offscreen UI smoke: viewport scroll/zoom, ruler seek, FX inspector, undo coalescing, audition, fuzzy palette", "[ui][pass1]")
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    state.setPluginFactory([](const std::string& id, bool isInst, std::string&) -> std::shared_ptr<leeos::IPluginNode> {
        return std::make_shared<leeos::TestPluginNode>(
            isInst ? leeos::TestPluginMode::Synth : leeos::TestPluginMode::Effect, id, 0);
    });

    // Add extra channels so Channel Rack must scroll
    for (int i = 0; i < 12; ++i)
        state.applyCommand(leeos::cmd::AddChannel{"Extra " + std::to_string(i + 1)});
    REQUIRE(state.channelCount() == 16);

    // 2-bar pattern length stamping
    state.applyCommand(leeos::cmd::SetPatternLength{32});

    leeos::WorkspaceComponent workspace(engine, state);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    // Open Piano Roll and Playlist
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('p', juce::ModifierKeys{}, 'p')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('a', juce::ModifierKeys{}, 'a')));

    // Playlist: stamp 2-bar Pattern clip via click (durationTicks = 0 sentinel)
    workspace.simulatePlaylistClick(0, 0);
    REQUIRE(state.playlist().clips().size() == 1);
    REQUIRE(state.playlist().clips()[0].durationTicks == 32 * leeos::kTicksPerSixteenth);

    // Overlap x delete from bar 2 of the 2-bar clip
    state.applyCommand(leeos::cmd::DeleteClipAtCursor{0, leeos::kTicksPerBar});
    REQUIRE(state.playlist().clips().empty());

    // Playlist scroll/zoom + ruler seek
    workspace.playlistPane().simulateWheelScroll(-1.0f, false, true); // zoom out 8 -> 16
    REQUIRE(workspace.playlistPane().viewport().visibleBars == 16);
    workspace.playlistPane().simulateWheelScroll(-1.0f, true, false); // scroll right
    REQUIRE(workspace.playlistPane().viewport().firstVisibleBar == 1);
    workspace.playlistPane().simulateRulerClick(leeos::kTicksPerBar * 4);
    std::vector<float> bufL(512), bufR(512);
    engine.processBlock(bufL.data(), bufR.data(), 512);
    REQUIRE(engine.telemetry().songTick.load() == Catch::Approx(leeos::kTicksPerBar * 4).margin(1e-2));

    // Channel Rack vertical scroll follows cursor & wheel
    workspace.channelRackPane().simulateWheelScroll(-1.0f);
    REQUIRE(workspace.channelRackPane().scrollRow() >= 1);

    // Piano Roll audition auto-release, drag move/resize, right-click delete, scroll/zoom, ruler seek
    workspace.pianoRollPane().simulateKeyStripClick(67);
    REQUIRE(workspace.pendingAuditionCount() == 1);
    workspace.simulateAuditionTicks(6);
    REQUIRE(workspace.pendingAuditionCount() == 0);
    workspace.simulatePianoRollClick(0, 60);
    REQUIRE(state.channels()[0].pianoRoll.size() == 1);
    const uint32_t noteId = state.channels()[0].pianoRoll.notes()[0].id;
    workspace.pianoRollPane().simulateNoteDragMove(noteId, 480, 64);
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(480, 64) != nullptr);
    workspace.pianoRollPane().simulateNoteResizeDrag(480, 64, 480);
    REQUIRE(state.channels()[0].pianoRoll.findNoteAt(480, 64)->durationTicks == 720);
    workspace.pianoRollPane().simulateRightClickDelete(600, 64);
    REQUIRE(state.channels()[0].pianoRoll.empty());

    // Mixer 8-slot FX inspector + reorder + single-undo fader drag
    state.applyCommand(leeos::cmd::AppendFxPlugin{leeos::CommandTarget{leeos::TargetKind::MixerInsert, 1}, "CompFX"});
    state.applyCommand(leeos::cmd::AppendFxPlugin{leeos::CommandTarget{leeos::TargetKind::MixerInsert, 1}, "RevFX"});
    workspace.refreshViews();
    workspace.mixerPane().simulateFxBypassClick(0);
    REQUIRE(state.mixerFxSlots()[1][0].bypassed);
    state.applyCommand(leeos::cmd::ReorderMixerFx{leeos::CommandTarget{leeos::TargetKind::MixerInsert, 1}, 0, 1});
    REQUIRE(state.mixerFxSlots()[1][0].pluginName == "RevFX");
    REQUIRE(state.mixerFxSlots()[1][1].pluginName == "CompFX");

    const size_t undoBeforeFader = state.undoDepth();
    workspace.mixerPane().simulateFaderDragSequence(1, {-3.0f, -6.0f, -9.0f, -12.0f});
    REQUIRE(state.undoDepth() == undoBeforeFader + 1);
    REQUIRE(state.undo());
    REQUIRE(state.mixerNodes()[1].gainLinear == Catch::Approx(1.0f).margin(1e-3f));

    // TransportBar single-undo BPM drag
    const double startBpm = state.bpm();
    const size_t undoBeforeBpm = state.undoDepth();
    workspace.transportBar().simulateBpmDragSequence({125.0, 130.0, 135.0, 140.0});
    REQUIRE(state.undoDepth() == undoBeforeBpm + 1);
    REQUIRE(state.undo());
    REQUIRE(state.bpm() == Catch::Approx(startBpm).margin(1e-3));

    // StatuslineBar fuzzyQuery & showcmd + FuzzyPalette mouse click
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.statuslineBar().displayedPendingOp() == "g");
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));

    REQUIRE(workspace.keyPressed(juce::KeyPress('/', juce::ModifierKeys{}, '/')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('p', juce::ModifierKeys{}, 'p')));
    REQUIRE(workspace.statuslineBar().displayedFuzzyQuery() == "p");
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));

    // Offscreen paint check of entire 1280x720 workspace with all panes + FX inspector visible
    workspace.refreshViews();
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    engine.clearActivePlanForTeardown();
}

TEST_CASE("Pass 2 offscreen UI: TransportBar pattern selector, ChannelRack drag/label/insert/badges, Browser audition/scroll, SamplePicker wheel", "[ui][smoke][pass2]")
{
    using namespace leeos;

    const auto tmpDir = std::filesystem::temp_directory_path() / "leeos_ui_pass2";
    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
    const auto subDir = tmpDir / "Sub";
    std::filesystem::create_directories(subDir, ec);
    const auto wavPath = tmpDir / "Kick_Test.wav";
    {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(new juce::FileOutputStream(juce::File(wavPath.string())));
        REQUIRE(fos->openedOk());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 48000.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(2, 2048);
        buf.clear();
        writer->writeFromAudioSampleBuffer(buf, 0, 2048);
    }

    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, true);
    WorkspaceComponent workspace(engine, state);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();
    workspace.refreshViews();

    // TransportBar pattern click & wheel cycle live patterns without creating empty patterns
    REQUIRE(state.createNewPattern("Pat Two"));
    REQUIRE(state.livePatternCount() == 2);
    workspace.refreshViews();
    workspace.transportBar().simulatePatternClick(false);
    REQUIRE(state.activePatternIndex() == 0);
    REQUIRE(state.livePatternCount() == 2);
    workspace.transportBar().simulatePatternWheel(-1.0f);
    REQUIRE(state.activePatternIndex() == 1);
    workspace.transportBar().simulatePatternWheel(1.0f);
    REQUIRE(state.activePatternIndex() == 0);

    // ChannelRack left-drag paint & right-drag erase coalesce to 1 undo each
    const size_t undoBeforePaint = state.undoDepth();
    workspace.channelRackPane().simulateStepDragPaint(0, 0, 3, false);
    REQUIRE(state.undoDepth() == undoBeforePaint + 1);
    for (int s = 0; s <= 3; ++s)
        REQUIRE(state.stepAt(0, s));
    workspace.channelRackPane().simulateStepDragPaint(0, 1, 2, true);
    REQUIRE(state.undoDepth() == undoBeforePaint + 2);
    REQUIRE(state.stepAt(0, 0));
    REQUIRE_FALSE(state.stepAt(0, 1));
    REQUIRE_FALSE(state.stepAt(0, 2));
    REQUIRE(state.stepAt(0, 3));
    REQUIRE(state.undo());
    REQUIRE(state.stepAt(0, 1));
    REQUIRE(state.undo());
    REQUIRE_FALSE(state.stepAt(0, 0));

    // ChannelRack label click selects row and auditions with 30 Hz auto-release
    workspace.channelRackPane().simulateLabelClick(2);
    REQUIRE(workspace.router().cursor().channel == 2);
    REQUIRE(workspace.pendingAuditionCount() == 1);
    workspace.simulateAuditionTicks(6);
    REQUIRE(workspace.pendingAuditionCount() == 0);

    // ChannelRack insert badge click & wheel cycle insert without scrolling rack
    const int startInsert = state.channels()[0].targetInsert;
    const int startScroll = workspace.channelRackPane().scrollRow();
    workspace.channelRackPane().simulateInsertBadgeClick(0, 1);
    REQUIRE(state.channels()[0].targetInsert == startInsert + 1);
    workspace.channelRackPane().simulateInsertBadgeWheel(0, -1.0f);
    REQUIRE(state.channels()[0].targetInsert == startInsert);
    REQUIRE(workspace.channelRackPane().scrollRow() == startScroll);

    // Load sample + non-zero pitch and paint full 1280x720 workspace offscreen
    state.applyCommand(cmd::LoadSample{0, wavPath.string()});
    loader.pumpExecutor();
    state.pollSampleLoader();
    state.applyCommand(cmd::SetChannelPitch{0, false, 3});
    state.applyCommand(cmd::ToggleBrowser{tmpDir.string()});
    workspace.resized();
    workspace.refreshViews();

    // BrowserPane single-click auditions without overwriting channel 1
    int wavRow = -1;
    for (int i = 0; i < workspace.browserPane().itemCount(); ++i)
    {
        if (workspace.browserPane().model().itemAt(i)->label == "Kick_Test.wav")
        {
            wavRow = i;
            break;
        }
    }
    REQUIRE(wavRow >= 0);
    workspace.channelRackPane().simulateLabelClick(1);
    workspace.browserPane().simulateRowSingleClick(wavRow);
    REQUIRE(state.channels()[1].samplePath.empty());
    // Double-click loads into channel 1
    workspace.browserPane().simulateRowDoubleClick(wavRow);
    loader.pumpExecutor();
    state.pollSampleLoader();
    REQUIRE(state.channels()[1].samplePath == wavPath.string());

    // SamplePickerOverlay zero-root Tree default & wheel scroll
    workspace.handleKeyInput(KeyInput{'g'});
    workspace.handleKeyInput(KeyInput{'f'});
    REQUIRE(workspace.router().mode() == InputMode::SamplePicker);
    REQUIRE(workspace.samplePickerModel().mode() == SamplePickerMode::Tree);
    workspace.samplePickerOverlay().simulateWheelScroll(-1.0f);
    workspace.handleKeyInput(KeyInput{0, true});

    // Cursor clamps cleanly after DeleteChannel
    state.setFocusedCursorForReload(CursorPos{state.channelCount() - 1, 0, 1});
    workspace.channelRackPane().simulateLabelClick(state.channelCount() - 1);
    workspace.dispatchCommand(cmd::DeleteChannel{state.channelCount() - 1, false});
    REQUIRE(workspace.router().cursor().channel < state.channelCount());

    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    engine.clearActivePlanForTeardown();
    std::filesystem::remove_all(tmpDir, ec);
}

TEST_CASE("Pass 3 offscreen UI smoke: automation, mixer pan/rmsend/scroll, REC, OS dialogs, ghost/velocity", "[ui][pass3]")
{
    using namespace leeos;
    juce::ScopedJuceInitialiser_GUI guiInit;

    namespace fs = std::filesystem;
    const auto tmpDir = fs::temp_directory_path() / "leeos_ui_pass3_smoke";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir);

    AudioEngine engine;
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader);
    WorkspaceComponent workspace(engine, state);
    workspace.setSize(1280, 720);

    auto mockDlg = std::make_unique<MockFileDialogBackend>();
    auto* mockPtr = mockDlg.get();
    workspace.setFileDialogBackend(std::move(mockDlg));

    // 1. OS Save/Open/Export dialogs via :w (untitled), :e, :export
    mockPtr->nextSaveProject = (tmpDir / "pass3.leeos").string();
    workspace.dispatchCommand(cmd::SaveProject{{}, false});
    REQUIRE(mockPtr->saveProjectCalls == 1);
    REQUIRE(state.currentProjectPath() == (tmpDir / "pass3.leeos").string());

    mockPtr->nextExportWav = (tmpDir / "pass3_out.wav").string();
    workspace.dispatchCommand(cmd::ExportAudio{{}, ExportFormat::Wav16PcmTpdf, true});
    REQUIRE(mockPtr->exportWavCalls == 1);
    workspace.refreshViews();
    if (state.isExporting())
        REQUIRE(workspace.exportProgressOverlay().isVisible());
    for (int i = 0; i < 200 && state.isExporting(); ++i)
    {
        if (state.pollExport())
            break;
        juce::Thread::sleep(10);
    }
    workspace.refreshViews();
    REQUIRE(!state.isExporting());
    REQUIRE(!workspace.exportProgressOverlay().isVisible());
    REQUIRE(fs::exists(tmpDir / "pass3_out.wav"));

    mockPtr->nextOpenProject = std::nullopt; // cancel leaves state intact
    workspace.dispatchCommand(cmd::LoadProject{{}, true});
    REQUIRE(mockPtr->openProjectCalls == 1);

    // 2. Mixer pan drag coalesced undo, fader/pan resets, :rmsend guard, and horizontal scroll
    state.applyCommand(cmd::AddMixerSend{1, 5, -6.0f, SendTapPoint::PostFader});
    REQUIRE(state.removeMixerSend(1, 5));
    REQUIRE(state.removeMixerSend(2, kMasterNodeId) == false); // sole Master route guard

    workspace.mixerPane().simulatePanDragSequence(1, {0.1f, 0.35f, 0.7f});
    REQUIRE(state.mixerNodes()[1].pan == Catch::Approx(0.7f));
    state.undo();
    REQUIRE(state.mixerNodes()[1].pan == Catch::Approx(0.0f));

    workspace.mixerPane().simulateFaderDrag(1, -12.0f);
    workspace.mixerPane().simulateFaderReset(1);
    REQUIRE(state.mixerNodes()[1].gainLinear == Catch::Approx(1.0f).margin(1e-3f));

    workspace.mixerPane().setSize(480, 260);
    workspace.mixerPane().simulateStripWheelScroll(-1.0f);
    REQUIRE(workspace.mixerPane().stripViewport().firstVisibleStrip > 0);
    workspace.resized();

    // 3. Create Automation Clip from Mixer strip & coalesced breakpoint drag
    REQUIRE_FALSE(state.playlistVisible());
    workspace.dispatchCommand(cmd::CreateAutomationClipForStrip{1, AutomationTargetKind::MixerGainDb, -1});
    REQUIRE(state.playlistVisible());
    REQUIRE(state.playlist().clips().size() == 1);
    const uint32_t autoId = state.playlist().clips()[0].id;
    workspace.refreshViews();
    workspace.playlistPane().simulateAutomationInsertPoint(autoId, kTicksPerBar * 2, 0.5f);
    workspace.playlistPane().simulateAutomationDragSequence(autoId, 1, {{kTicksPerBar * 2, 0.3f}, {kTicksPerBar * 2, 0.2f}});
    REQUIRE(state.playlist().findClipById(autoId)->autoPoints[1].value == Catch::Approx(0.2f));
    state.undo();
    REQUIRE(state.playlist().findClipById(autoId)->autoPoints[1].value == Catch::Approx(0.5f));

    // 4. TransportBar persistent REC click (error if unarmed)
    workspace.transportBar().simulateRecClick();
    REQUIRE_FALSE(state.isRecording());
    workspace.dispatchCommand(cmd::ArmMixerInsert{1});
    workspace.transportBar().simulateRecClick();
    REQUIRE(state.isRecording());
    workspace.transportBar().simulateRecClick();
    REQUIRE_FALSE(state.isRecording());

    // 5. Piano Roll Ghost Notes & Velocity Stalk Lane coalesced undo
    state.applyCommand(cmd::TogglePianoRollNote{0, 0, 60, 240, 0.85f});
    state.applyCommand(cmd::TogglePianoRollNote{1, 0, 64, 240, 0.8f});
    const uint32_t noteId = state.channels()[0].pianoRoll.notes()[0].id;
    state.applyCommand(cmd::TogglePianoRoll{});
    workspace.refreshViews();
    REQUIRE(workspace.pianoRollPane().ghostNotesVisible());
    REQUIRE(workspace.pianoRollPane().ghostNoteCount() >= 1);
    workspace.pianoRollPane().simulateVelocityStalkDrag(noteId, {0.6f, 0.35f});
    REQUIRE(state.channels()[0].pianoRoll.notes()[0].velocity == Catch::Approx(0.35f));
    state.undo();
    REQUIRE(state.channels()[0].pianoRoll.notes()[0].velocity == Catch::Approx(0.85f));

    // Offscreen 1280x720 paint with all panes visible
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    }

    // 6. Truthful Playlist Cut / Slice indicator + Right-Edge Drag Stretch coalesced undo
    {
        PlaylistClip aClip;
        aClip.kind = PlaylistClipKind::Audio;
        aClip.trackIndex = 1;
        aClip.startTick = 0;
        aClip.durationTicks = kTicksPerBar * 2;
        aClip.originalBpm = 0.0;
        const uint32_t aId = state.playlistMutable().addClip(aClip);

        REQUIRE(PlaylistPane::findSliceableClipAt(state.playlist().clips(), 1, 0) == nullptr);
        REQUIRE(PlaylistPane::findSliceableClipAt(state.playlist().clips(), 1, kTicksPerBar) != nullptr);
        REQUIRE(PlaylistPane::formatCutHeaderBadge(kTicksPerBar + kPpqn) == "Cut @ Bar 2.2 (S)");

        // Sync focus inside clip and paint offscreen with Cut caret & [STRETCH] badge
        state.applyCommand(cmd::TogglePlaylistStretchMode{});
        REQUIRE(state.playlistStretchMode());
        ModalInputRouter plRouter;
        GridContext plCtx;
        plCtx.playlistVisible = true;
        plCtx.playlistSnapTicks = kTicksPerBar;
        CursorPos plCur;
        plCur.playlistTrack = 1;
        plCur.playlistTick = kTicksPerBar;
        plRouter.syncFocusAndCursor(FocusedPane::Playlist, plCur, plCtx);
        workspace.playlistPane().updateViewState(state, plRouter, engine.telemetry());

        juce::Image imgCut(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics gCut(imgCut);
        workspace.paintEntireComponent(gCut, true);
        REQUIRE(imgCut.isValid());

        // Right-edge drag in Stretch mode coalesces into a single undo transaction
        workspace.playlistPane().simulateClipRightEdgeDrag(aId, {kTicksPerBar * 3, kTicksPerBar * 4});
        {
            const auto* c = state.playlist().findClipById(aId);
            REQUIRE(c != nullptr);
            REQUIRE(c->stretchEnabled);
            REQUIRE(c->durationTicks == kTicksPerBar * 4);
            REQUIRE(c->originalBpm == Catch::Approx(state.bpm()));
        }
        state.undo();
        {
            const auto* c = state.playlist().findClipById(aId);
            REQUIRE(c != nullptr);
            REQUIRE(c->durationTicks == kTicksPerBar * 2);
            REQUIRE_FALSE(c->stretchEnabled);
        }
    }

    engine.clearActivePlanForTeardown();
    fs::remove_all(tmpDir, ec);
}

TEST_CASE("Paths Manager & Unified Directory Picker offscreen UI smoke (1280x720)", "[ui][paths][picker]")
{
    namespace fs = std::filesystem;
    juce::ScopedJuceInitialiser_GUI guiInit;

    const fs::path tmpDir = fs::temp_directory_path() / "leeos_ui_paths_smoke";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    const fs::path customDir = tmpDir / "my_plugins";
    fs::create_directories(customDir, ec);

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    state.setPathsFilePath(tmpDir / "paths.json", {}, {"/def/clap", "/def/vst3"});

    leeos::WorkspaceComponent workspace(engine, state);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    auto mockDialog = std::make_unique<MockFileDialogBackend>();
    auto* mockPtr = mockDialog.get();
    workspace.setFileDialogBackend(std::move(mockDialog));

    // Open Paths Manager via :paths command
    workspace.dispatchCommand(leeos::cmd::OpenPathsManager{0});
    REQUIRE(workspace.router().mode() == leeos::InputMode::PathsManager);
    REQUIRE(workspace.pathsManagerOverlay().isVisible());

    auto paintCheck = [&]() {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    };

    // Paint all 3 tabs + blacklist sub-view
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'2'});
    REQUIRE(state.pathsManager().activeTab() == leeos::PathsManagerTab::SampleRoots);
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'3'});
    REQUIRE(state.pathsManager().activeTab() == leeos::PathsManagerTab::RecordingsExport);
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'1'});
    workspace.handleKeyInput(leeos::KeyInput{'B'});
    REQUIRE(state.pathsManager().showingBlacklist());
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'B'});
    REQUIRE_FALSE(state.pathsManager().showingBlacklist());

    // Press 'a' on tab 1 -> opens Unified Directory Picker in DirectorySelect mode
    workspace.handleKeyInput(leeos::KeyInput{'a'});
    REQUIRE(workspace.router().mode() == leeos::InputMode::SamplePicker);
    REQUIRE(workspace.samplePickerModel().isDirectorySelectMode());
    paintCheck();

    // Ctrl-o triggers mocked OS folder dialog and returns to Paths Manager with new path added
    mockPtr->nextDir = customDir.string();
    leeos::KeyInput ctrlO;
    ctrlO.ctrl = true;
    ctrlO.ch = 'o';
    workspace.handleKeyInput(ctrlO);
    REQUIRE(mockPtr->dirCalls == 1);
    REQUIRE(workspace.router().mode() == leeos::InputMode::PathsManager);
    REQUIRE(state.pathsManager().pluginPaths().size() == 3);
    REQUIRE(state.pathsManager().pluginPaths()[2].path == customDir.string());

    // Esc closes Paths Manager cleanly back to Normal
    leeos::KeyInput esc;
    esc.isEscape = true;
    workspace.handleKeyInput(esc);
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);
    REQUIRE_FALSE(workspace.pathsManagerOverlay().isVisible());

    engine.clearActivePlanForTeardown();
    fs::remove_all(tmpDir, ec);
}

TEST_CASE("FX/Instrument picker, window-aware transport, Playlist INSERT, and speed multiplier", "[ui][smoke][fx-picker][speed]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    auto paintCheck = [&]()
    {
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    };

    // 1. Speed multiplier cycling (f: 1x -> 4x -> 8x -> 12x -> 24x -> 1x) + Statusline display + momentary Alt+l
    REQUIRE(workspace.router().speedMultiplier() == 1);
    workspace.handleKeyInput(leeos::KeyInput{'f'});
    REQUIRE(workspace.router().speedMultiplier() == 4);
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'f'});
    REQUIRE(workspace.router().speedMultiplier() == 8);
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'f'});
    REQUIRE(workspace.router().speedMultiplier() == 12);
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'f'});
    REQUIRE(workspace.router().speedMultiplier() == 24);
    paintCheck();
    workspace.handleKeyInput(leeos::KeyInput{'f'});
    REQUIRE(workspace.router().speedMultiplier() == 1);

    // 2. Channel Rack 'a' opens Instrument picker
    workspace.handleKeyInput(leeos::KeyInput{'a'});
    workspace.refreshViews();
    REQUIRE(state.fuzzyPaletteFilter() == leeos::FuzzyPaletteFilter::InstrumentsOnly);
    REQUIRE(state.fuzzyPaletteRequested());
    state.clearFuzzyPaletteRequest();
    leeos::KeyInput esc;
    esc.isEscape = true;
    workspace.handleKeyInput(esc);
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);

    // 3. Window-aware transport mode: Playlist -> Song on Play
    workspace.handleKeyInput(leeos::KeyInput{'g'});
    workspace.handleKeyInput(leeos::KeyInput{'a'});
    REQUIRE(state.transportMode() == leeos::TransportMode::Pattern);
    state.applyCommand(leeos::cmd::TogglePlay{});
    REQUIRE(state.isPlaying());
    REQUIRE(state.transportMode() == leeos::TransportMode::Song);
    state.applyCommand(leeos::cmd::TogglePlay{});

    // 4. Playlist INSERT mode places a clip without mutating Channel Rack steps
    const auto beforeStep = state.stepAt(0, 0);
    workspace.handleKeyInput(leeos::KeyInput{'i'});
    REQUIRE(workspace.router().mode() == leeos::InputMode::InsertStep);
    leeos::KeyInput sp;
    sp.isSpace = true;
    workspace.handleKeyInput(sp);
    REQUIRE(state.stepAt(0, 0) == beforeStep);
    workspace.handleKeyInput(esc);
    paintCheck();

    engine.clearActivePlanForTeardown();
}

TEST_CASE("Plugin editor attach/detach Ex command, Fuzzy Palette action, bounds IPC, and statusline error",
          "[ui][editor][smoke]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    std::vector<std::shared_ptr<leeos::MockPluginHostTransport>> mocks;
    state.sandboxManager().setTransportFactory([&mocks]() -> std::shared_ptr<leeos::IPluginHostTransport> {
        auto m = std::make_shared<leeos::MockPluginHostTransport>();
        mocks.push_back(m);
        return m;
    });
    state.sandboxManager().setSandboxTestPlugins(true);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    auto paintCheck = [&]() {
        workspace.refreshViews();
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    };

    // Load a sandboxed plugin backed by MockPluginHostTransport (zero real X11 windows)
    leeos::PluginDescriptor desc{};
    desc.id = "test:clap_ui";
    desc.name = "Chopper";
    desc.format = leeos::PluginFormat::Test;
    desc.isInstrument = true;
    auto loaded = state.sandboxManager().loadPlugin(desc, 48000.0, 128);
    REQUIRE(loaded.ok());
    REQUIRE(mocks.size() == 1u);
    REQUIRE(state.setChannelInstrumentPlugin(0, loaded.plugin));

    // Default mode is Attached (overlay)
    REQUIRE(state.pluginEditorAttached());

    // Open external editor via cmd::OpenPluginEditor -> mock receives attached=true + bounds
    workspace.dispatchCommand(leeos::cmd::OpenPluginEditor{
        leeos::CommandTarget{leeos::TargetKind::Channel, 0}, 0});
    REQUIRE(mocks[0]->isEditorOpen());
    REQUIRE(mocks[0]->lastOpenEditorRequest().attached == true);
    REQUIRE(mocks[0]->lastOpenEditorRequest().hostBounds.width == 1280);

    // Resizing workspace forwards SetEditorBounds while attached
    workspace.setBounds(0, 0, 1440, 810);
    workspace.resized();
    REQUIRE(mocks[0]->editorBoundsUpdateCount() >= 1);
    REQUIRE(mocks[0]->lastEditorBounds().width == 1440);

    // :editor detach updates state and sends SetEditorAttached(false)
    auto detachParsed = leeos::CommandParser::parse("editor detach");
    REQUIRE(detachParsed.ok());
    workspace.dispatchCommand(*detachParsed.command);
    REQUIRE_FALSE(state.pluginEditorAttached());
    REQUIRE_FALSE(mocks[0]->lastEditorAttached());

    // :editor toggle flips back to attached
    auto toggleParsed = leeos::CommandParser::parse("editor toggle");
    REQUIRE(toggleParsed.ok());
    workspace.dispatchCommand(*toggleParsed.command);
    REQUIRE(state.pluginEditorAttached());
    REQUIRE(mocks[0]->lastEditorAttached());

    // Fuzzy Palette exposes "Plugin Editor: Detach Window" action
    workspace.handleKeyInput(leeos::KeyInput{'/'});
    for (char ch : std::string("Plugin Editor"))
        workspace.handleKeyInput(leeos::KeyInput{ch});
    REQUIRE(workspace.activateFuzzyPaletteSelection());
    REQUIRE_FALSE(state.pluginEditorAttached());
    paintCheck();

    // Non-silent OpenEditor error surfaces in statusline
    mocks[0]->injectOpenEditorError("CLAP GUI API 'x11' unsupported by 'Chopper'");
    workspace.dispatchCommand(leeos::cmd::OpenPluginEditor{
        leeos::CommandTarget{leeos::TargetKind::Channel, 0}, 0});
    REQUIRE(state.lastError().find("CLAP GUI API 'x11' unsupported") != std::string::npos);
    paintCheck();

    engine.clearActivePlanForTeardown();
}

TEST_CASE("Unified Piano Roll single source of truth UI smoke: step->PR edit/delete, :clearpr, palette clear, mini-preview",
          "[ui][pr][unified][smoke]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    workspace.setBounds(0, 0, 1280, 720);
    workspace.resized();

    auto paintCheck = [&]() {
        workspace.refreshViews();
        juce::Image img(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    };

    // 1. Toggling steps inserts isStepOneShot notes and keeps 16-step grid (not mini-preview)
    workspace.simulateStepClick(0, 0);
    workspace.simulateStepClick(0, 4);
    REQUIRE(state.stepAt(0, 0));
    REQUIRE(state.stepAt(0, 4));
    REQUIRE(state.channels()[0].pianoRoll.size() == 2u);
    REQUIRE_FALSE(state.channels()[0].pianoRoll.requiresPianoRollPreview(state.patternLength()));
    paintCheck();

    // 2. Adding a melodic note (pitch 64) switches channel to Piano Roll mini-preview
    workspace.dispatchCommand(leeos::cmd::TogglePianoRollNote{0, 240, 64, 240, 0.9f});
    REQUIRE(state.channels()[0].pianoRoll.requiresPianoRollPreview(state.patternLength()));
    paintCheck();

    // 3. Fuzzy Palette "Clear Piano Roll (:clearpr)" clears both melodic notes and step hits on focused channel
    workspace.handleKeyInput(leeos::KeyInput{'/'});
    for (char ch : std::string("Clear Piano Roll"))
        workspace.handleKeyInput(leeos::KeyInput{ch});
    REQUIRE(workspace.activateFuzzyPaletteSelection());
    REQUIRE(state.channels()[0].pianoRoll.empty());
    REQUIRE_FALSE(state.stepAt(0, 0));
    REQUIRE_FALSE(state.stepAt(0, 4));
    paintCheck();

    engine.clearActivePlanForTeardown();
}

TEST_CASE("Help overlay opens via ?, F1 and :help, scrolls, closes restoring mode", "[ui][smoke][help]")
{
    juce::ScopedJuceInitialiser_GUI juceGui;

    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 128);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader);

    leeos::WorkspaceComponent workspace(engine, state, nullptr);
    // Short viewport: the overlay shows ~12 lines, so page 1 (22 lines)
    // genuinely scrolls under 5j/G in this test.
    workspace.setBounds(0, 0, 1280, 420);
    workspace.resized();

    const auto sendChar = [&workspace](char c) {
        leeos::KeyInput k;
        k.ch = c;
        k.shift = (c >= 'A' && c <= 'Z') || c == '?' || c == ':';
        workspace.handleKeyInput(k);
    };
    const auto render = [&workspace]() {
        juce::Image img(juce::Image::ARGB, workspace.getWidth(), workspace.getHeight(), true);
        juce::Graphics g(img);
        workspace.paintEntireComponent(g, true);
        REQUIRE(img.isValid());
    };

    // Startup: no OS window, overlay hidden (not created eagerly).
    REQUIRE_FALSE(workspace.helpOverlay().isVisible());
    REQUIRE(workspace.helpModel().pageCount() == 5);
    REQUIRE(workspace.helpModel().pages()[0].title == "Basic Navigation");
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);

    // '?' in NORMAL opens the in-DAW overlay as a workspace child component.
    sendChar('?');
    REQUIRE(workspace.router().mode() == leeos::InputMode::Help);
    REQUIRE(workspace.helpOverlay().isVisible());
    REQUIRE(workspace.helpOverlay().getParentComponent() == &workspace);
    REQUIRE_FALSE(dynamic_cast<juce::DocumentWindow*>(&workspace.helpOverlay()) != nullptr);
    REQUIRE(workspace.helpModel().pageIndex() == 0);
    render();
    REQUIRE(workspace.helpOverlay().visualRowCount() > workspace.helpModel().currentBlockCount());
    REQUIRE(std::any_of(workspace.helpOverlay().visualRows().begin(),
                        workspace.helpOverlay().visualRows().end(),
                        [](const leeos::HelpOverlay::VisualRow& row) {
                            return row.kind == leeos::HelpBlockKind::Heading && row.headingLevel > 1;
                        }));
    REQUIRE(std::any_of(workspace.helpOverlay().visualRows().begin(),
                        workspace.helpOverlay().visualRows().end(),
                        [](const leeos::HelpOverlay::VisualRow& row) {
                            return row.kind == leeos::HelpBlockKind::ListItem
                                && std::any_of(row.inlines.begin(), row.inlines.end(),
                                    [](const leeos::HelpInline& run) { return run.bold; });
                        }));
    const int initialPageRows = workspace.helpOverlay().visualRowCount();
    workspace.setBounds(0, 0, 900, 420);
    workspace.resized();
    REQUIRE(workspace.helpModel().totalVisualRows() == workspace.helpOverlay().visualRowCount());
    REQUIRE(workspace.helpOverlay().visualRowCount() <= initialPageRows);

    // Vim motions: counts, gg/G, page keys; unknown keys never leak through.
    const auto cursorBefore = workspace.router().cursor();
    sendChar('x');
    REQUIRE(workspace.router().mode() == leeos::InputMode::Help);
    REQUIRE(workspace.router().cursor().step == cursorBefore.step);

    for (char c : std::string("5j"))
        sendChar(c);
    REQUIRE(workspace.helpModel().scrollOffset() == 5);

    sendChar('G');
    const int visible = workspace.helpOverlay().visibleLines();
    REQUIRE(visible > 0);
    REQUIRE(workspace.helpModel().scrollOffset() == workspace.helpModel().maxScrollOffset(visible));

    for (char c : std::string("gg"))
        sendChar(c);
    REQUIRE(workspace.helpModel().scrollOffset() == 0);

    sendChar('l');
    REQUIRE(workspace.helpModel().pageIndex() == 1);
    REQUIRE(workspace.helpModel().pageIndicator().rfind("Page 2/5", 0) == 0);
    REQUIRE(workspace.helpModel().totalVisualRows() == workspace.helpOverlay().visualRowCount());
    render();

    // Wheel scrolling through the overlay callback path.
    workspace.helpOverlay().simulateWheelScroll(-1.0f);
    REQUIRE(workspace.helpModel().scrollOffset() > 0);

    // q closes and restores NORMAL exactly.
    sendChar('q');
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);
    REQUIRE_FALSE(workspace.helpOverlay().isVisible());

    // :help 2 opens on page 2; Esc closes back to NORMAL.
    sendChar(':');
    for (char c : std::string("help 2"))
        sendChar(c);
    leeos::KeyInput enter;
    enter.isEnter = true;
    workspace.handleKeyInput(enter);
    REQUIRE(workspace.router().mode() == leeos::InputMode::Help);
    REQUIRE(workspace.helpModel().pageIndex() == 1);
    render();

    leeos::KeyInput esc;
    esc.isEscape = true;
    workspace.handleKeyInput(esc);
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);
    REQUIRE_FALSE(workspace.helpOverlay().isVisible());

    // F1 toggles from any mode and restores the exact prior mode (VISUAL).
    sendChar('v');
    REQUIRE(workspace.router().mode() == leeos::InputMode::Visual);
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Help);
    REQUIRE(workspace.helpOverlay().isVisible());
    render();

    sendChar('q');
    REQUIRE(workspace.router().mode() == leeos::InputMode::Visual);

    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Help);
    REQUIRE(workspace.keyPressed(juce::KeyPress(juce::KeyPress::F1Key)));
    REQUIRE(workspace.router().mode() == leeos::InputMode::Visual);
    REQUIRE_FALSE(workspace.helpOverlay().isVisible());

    leeos::HelpModel formattedModel;
    const std::string longText =
        "A long paragraph demonstrates width-sensitive wrapping across the available modal "
        "area while keeping **important keyboard names** bold and reachable through row scrolling. ";
    formattedModel.setPagesFromTexts({
        "# Formatting fixture\n## Section\n" + longText + longText + longText
        + "\n\n- Outer item\n  - Nested item with a long continuation that also wraps when the modal is narrow\n\n"
        + "| Key | Action |\n|-----|--------|\n| **j** | Move down through the rendered rows |\n"
    });
    formattedModel.open();
    leeos::HelpOverlay formattedOverlay;
    formattedOverlay.setBounds(0, 0, 520, 360);
    formattedOverlay.setViewData(formattedModel);
    const int narrowRows = formattedOverlay.visualRowCount();
    REQUIRE(narrowRows > formattedModel.currentBlockCount());
    REQUIRE(std::any_of(formattedOverlay.visualRows().begin(), formattedOverlay.visualRows().end(),
                        [](const leeos::HelpOverlay::VisualRow& row) {
                            return row.kind == leeos::HelpBlockKind::Heading && row.headingLevel == 2;
                        }));
    REQUIRE(std::any_of(formattedOverlay.visualRows().begin(), formattedOverlay.visualRows().end(),
                        [](const leeos::HelpOverlay::VisualRow& row) {
                            return row.kind == leeos::HelpBlockKind::ListItem && row.listDepth == 1;
                        }));
    REQUIRE(std::any_of(formattedOverlay.visualRows().begin(), formattedOverlay.visualRows().end(),
                        [](const leeos::HelpOverlay::VisualRow& row) {
                            return row.kind == leeos::HelpBlockKind::ListItem
                                && row.listDepth == 1 && row.listContinuation;
                        }));
    REQUIRE(std::count_if(formattedOverlay.visualRows().begin(), formattedOverlay.visualRows().end(),
                          [](const leeos::HelpOverlay::VisualRow& row) {
                              return row.kind == leeos::HelpBlockKind::Paragraph;
                          }) > 1);
    REQUIRE(std::any_of(formattedOverlay.visualRows().begin(), formattedOverlay.visualRows().end(),
                        [](const leeos::HelpOverlay::VisualRow& row) {
                            return row.kind == leeos::HelpBlockKind::TableRow && row.tableHeader;
                        }));
    REQUIRE(std::any_of(formattedOverlay.visualRows().begin(), formattedOverlay.visualRows().end(),
                        [](const leeos::HelpOverlay::VisualRow& row) {
                            return std::any_of(row.inlines.begin(), row.inlines.end(),
                                [](const leeos::HelpInline& run) { return run.bold; });
                        }));
    {
        juce::Image image(juce::Image::ARGB, 520, 360, true);
        juce::Graphics graphics(image);
        formattedOverlay.paintEntireComponent(graphics, true);
        REQUIRE(image.isValid());
    }

    formattedModel.setVisualRowCounts(narrowRows, formattedOverlay.visibleLines());
    for (const char c : std::string("9999j"))
    {
        leeos::KeyInput key;
        key.ch = c;
        formattedModel.handleKey(key, formattedOverlay.visibleLines());
    }
    REQUIRE(formattedModel.scrollOffset() == formattedModel.maxScrollOffset(formattedOverlay.visibleLines()));
    REQUIRE(formattedModel.scrollOffset() + formattedModel.visibleRows() == narrowRows);

    formattedOverlay.setBounds(0, 0, 900, 360);
    formattedOverlay.setViewData(formattedModel);
    REQUIRE(formattedOverlay.visualRowCount() < narrowRows);
    formattedModel.setVisualRowCounts(formattedOverlay.visualRowCount(), formattedOverlay.visibleLines());
    REQUIRE(formattedModel.scrollOffset()
            == formattedModel.maxScrollOffset(formattedOverlay.visibleLines()));

    engine.clearActivePlanForTeardown();
}

TEST_CASE("ExitConfirmOverlay guards dirty quit, updates title state, and aborts quit on Save As cancel", "[ui][exit]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 256);
    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    leeos::ProjectState state(engine, loader, true);
    leeos::WorkspaceComponent workspace(engine, state);
    workspace.setBounds(0, 0, 1280, 720);

    int quitCalls = 0;
    workspace.setOnQuitCallback([&quitCalls]() { ++quitCalls; });

    bool observedDirty = false;
    std::string observedPath;
    workspace.setOnTitleStateChangedCallback([&](bool dirty, const std::string& path) {
        observedDirty = dirty;
        observedPath = path;
    });
    REQUIRE_FALSE(observedDirty);
    REQUIRE(observedPath.empty());

    auto mockPtr = std::make_unique<MockFileDialogBackend>();
    MockFileDialogBackend* mockDialog = mockPtr.get();
    workspace.setFileDialogBackend(std::move(mockPtr));

    // Clean quit exits immediately without opening overlay
    workspace.requestQuit();
    REQUIRE(quitCalls == 1);
    REQUIRE_FALSE(workspace.exitConfirmOverlay().isVisible());

    // Mutate project -> title state becomes dirty
    workspace.dispatchCommand(leeos::cmd::SetBpm{135.0});
    REQUIRE(state.isDirty());
    REQUIRE(observedDirty);

    // Dirty quit opens ExitConfirmOverlay instead of quitting
    workspace.requestQuit();
    REQUIRE(quitCalls == 1);
    REQUIRE(workspace.router().mode() == leeos::InputMode::ExitConfirm);
    REQUIRE(workspace.exitConfirmOverlay().isVisible());

    // Offscreen paint succeeds cleanly
    {
        juce::Image image(juce::Image::ARGB, 1280, 720, true);
        juce::Graphics graphics(image);
        workspace.paintEntireComponent(graphics, true);
        REQUIRE(image.isValid());
    }

    // Esc dismisses modal and stays open
    leeos::KeyInput esc;
    esc.isEscape = true;
    workspace.handleKeyInput(esc);
    REQUIRE(workspace.router().mode() == leeos::InputMode::Normal);
    REQUIRE_FALSE(workspace.exitConfirmOverlay().isVisible());
    REQUIRE(quitCalls == 1);

    // Save & Quit on untitled project opens Save As; cancelling aborts quit
    mockDialog->nextSaveProject = std::nullopt;
    workspace.requestQuit();
    REQUIRE(workspace.exitConfirmOverlay().isVisible());
    leeos::KeyInput enter;
    enter.isEnter = true;
    workspace.handleKeyInput(enter);
    REQUIRE(mockDialog->saveProjectCalls == 1);
    REQUIRE_FALSE(state.pendingQuitAfterSave());
    REQUIRE(quitCalls == 1);
    REQUIRE_FALSE(workspace.exitConfirmOverlay().isVisible());

    engine.clearActivePlanForTeardown();
}


