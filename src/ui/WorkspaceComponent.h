#pragma once

#include "engine/AudioEngine.h"
#include "engine/DeviceController.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"
#include "ui/ChannelRackPane.h"
#include "ui/MixerPane.h"
#include "ui/StatuslineBar.h"
#include "ui/TransportBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace leeos
{

class WorkspaceComponent : public juce::Component,
                           private juce::Timer
{
public:
    WorkspaceComponent(AudioEngine& engine,
                       ProjectState& state,
                       DeviceController* deviceController = nullptr);
    ~WorkspaceComponent() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;

    void handleKeyInput(const KeyInput& key);
    void dispatchCommand(const ProjectCommand& cmd);

    void simulateStepClick(int channel, int step);
    void simulateMixerFaderDrag(int stripIndex, float gainDb);

    void refreshViews();
    void setOnQuitCallback(std::function<void()> cb);

    const ModalInputRouter& router() const noexcept { return router_; }
    const ProjectState& state() const noexcept { return state_; }
    const AudioEngine& engine() const noexcept { return engine_; }

private:
    void timerCallback() override;
    GridContext makeGridContext() const;
    void syncFocusFromMouse(FocusedPane pane, CursorPos cursor);

    AudioEngine& engine_;
    ProjectState& state_;
    DeviceController* deviceController_ = nullptr;
    ModalInputRouter router_;
    std::function<void()> onQuitRequested_;

    TransportBar transportBar_;
    ChannelRackPane channelRackPane_;
    MixerPane mixerPane_;
    StatuslineBar statuslineBar_;
};

} // namespace leeos
