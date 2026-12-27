#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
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
        leeos::GridContext ctx{
            state.channelCount(),
            state.patternLength(),
            [&state](int ch, int st) { return state.stepAt(ch, st); }};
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
        leeos::GridContext ctx{
            vimState.channelCount(),
            vimState.patternLength(),
            [&vimState](int ch, int st) { return vimState.stepAt(ch, st); }};
        for (const auto& cmd : vimRouter.handleKey(enter, ctx))
            vimState.applyCommand(cmd);
    }

    {
        leeos::KeyInput ctrlW;
        ctrlW.ctrl = true;
        ctrlW.ch = 'w';
        leeos::GridContext ctx{vimState.channelCount(), vimState.patternLength(), nullptr};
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
        leeos::GridContext ctx{vimState.channelCount(), vimState.patternLength(), nullptr};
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
