#include "ui/WorkspaceComponent.h"
#include "ui/Theme.h"

#include <variant>

namespace leeos
{

WorkspaceComponent::WorkspaceComponent(AudioEngine& engine,
                                       ProjectState& state,
                                       DeviceController* deviceController)
    : engine_(engine)
    , state_(state)
    , deviceController_(deviceController)
    , transportBar_([this](const ProjectCommand& cmd) { dispatchCommand(cmd); })
    , channelRackPane_(
          [this](const ProjectCommand& cmd) { dispatchCommand(cmd); },
          [this](FocusedPane pane, CursorPos cursor) { syncFocusFromMouse(pane, cursor); })
    , mixerPane_(
          [this](const ProjectCommand& cmd) { dispatchCommand(cmd); },
          [this](FocusedPane pane, CursorPos cursor) { syncFocusFromMouse(pane, cursor); })
{
    setWantsKeyboardFocus(true);

    addAndMakeVisible(transportBar_);
    addAndMakeVisible(channelRackPane_);
    addAndMakeVisible(mixerPane_);
    addAndMakeVisible(statuslineBar_);

    refreshViews();
    startTimerHz(30);
}

WorkspaceComponent::~WorkspaceComponent()
{
    stopTimer();
}

void WorkspaceComponent::resized()
{
    auto area = getLocalBounds();
    transportBar_.setBounds(area.removeFromTop(40));
    statuslineBar_.setBounds(area.removeFromBottom(28));

    const int rackWidth = static_cast<int>(static_cast<float>(area.getWidth()) * 0.52f);
    channelRackPane_.setBounds(area.removeFromLeft(rackWidth));
    mixerPane_.setBounds(area);
}

void WorkspaceComponent::paint(juce::Graphics& g)
{
    g.fillAll(theme::kBgWindow);
}

bool WorkspaceComponent::keyPressed(const juce::KeyPress& key)
{
    KeyInput input;
    input.ctrl = key.getModifiers().isCtrlDown();
    input.shift = key.getModifiers().isShiftDown();

    if (key == juce::KeyPress::escapeKey)
        input.isEscape = true;
    else if (key == juce::KeyPress::returnKey)
        input.isEnter = true;
    else if (key == juce::KeyPress::backspaceKey)
        input.isBackspace = true;
    else if (key == juce::KeyPress::spaceKey)
    {
        input.isSpace = true;
        input.ch = ' ';
    }
    else if (key == juce::KeyPress::tabKey)
        input.isTab = true;
    else if (input.ctrl && (key.getKeyCode() == 'W' || key.getKeyCode() == 'w'))
        input.ch = 'w';
    else
    {
        const auto textChar = key.getTextCharacter();
        if (textChar >= 32 && textChar < 127)
            input.ch = static_cast<char>(textChar);
        else if (key.getKeyCode() >= 32 && key.getKeyCode() < 127)
            input.ch = static_cast<char>(key.getKeyCode());
    }

    handleKeyInput(input);
    return true;
}

void WorkspaceComponent::handleKeyInput(const KeyInput& key)
{
    const auto cmds = router_.handleKey(key, makeGridContext());
    for (const auto& cmd : cmds)
        dispatchCommand(cmd);
    refreshViews();
}

void WorkspaceComponent::dispatchCommand(const ProjectCommand& cmd)
{
    state_.applyCommand(cmd);

    if (std::holds_alternative<cmd::Quit>(cmd))
    {
        if (onQuitRequested_)
            onQuitRequested_();
        else if (auto* app = juce::JUCEApplication::getInstance())
            app->quit();
    }

    refreshViews();
}

void WorkspaceComponent::simulateStepClick(int channel, int step)
{
    channelRackPane_.simulateStepClick(channel, step);
}

void WorkspaceComponent::simulateMixerFaderDrag(int stripIndex, float gainDb)
{
    mixerPane_.simulateFaderDrag(stripIndex, gainDb);
}

void WorkspaceComponent::refreshViews()
{
    const DeviceStatus devStatus = (deviceController_ != nullptr)
        ? deviceController_->status()
        : DeviceStatus{};

    transportBar_.updateFromState(state_, engine_.telemetry());
    channelRackPane_.updateViewState(state_, router_, engine_.telemetry());
    mixerPane_.updateViewState(state_, router_, engine_.telemetry());
    statuslineBar_.updateViewState(router_, state_, devStatus);
}

void WorkspaceComponent::setOnQuitCallback(std::function<void()> cb)
{
    onQuitRequested_ = std::move(cb);
}

void WorkspaceComponent::timerCallback()
{
    state_.reapTrashQueue();
    state_.pollSampleLoader();
    refreshViews();
}

GridContext WorkspaceComponent::makeGridContext() const
{
    GridContext ctx;
    ctx.numChannels = state_.channelCount();
    ctx.patternLength = state_.patternLength();
    ctx.readStep = [this](int ch, int step) { return state_.stepAt(ch, step); };
    return ctx;
}

void WorkspaceComponent::syncFocusFromMouse(FocusedPane pane, CursorPos cursor)
{
    router_.syncFocusAndCursor(pane, cursor, makeGridContext());
    refreshViews();
}

} // namespace leeos
