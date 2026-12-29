#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/IPluginHostTransport.h"
#include "engine/OutOfProcessPluginNode.h"
#include "engine/SampleLoader.h"
#include "engine/TestPluginNode.h"
#include "model/PaneLayout.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectState.h"
#include "ui/WorkspaceComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <string>

namespace
{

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

    // Open Playlist via ga and toggle Song mode via Ctrl-t
    REQUIRE(workspace.keyPressed(juce::KeyPress('g', juce::ModifierKeys{}, 'g')));
    REQUIRE(workspace.keyPressed(juce::KeyPress('a', juce::ModifierKeys{}, 'a')));
    REQUIRE(state.playlistVisible());
    REQUIRE(workspace.router().focusedPane() == leeos::FocusedPane::Playlist);

    REQUIRE(workspace.keyPressed(juce::KeyPress('t', juce::ModifierKeys::ctrlModifier, 0)));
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
