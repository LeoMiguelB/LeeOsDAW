#include "engine/AudioEngine.h"
#include "engine/DeviceController.h"
#include "engine/SampleLoader.h"
#include "model/ProjectState.h"
#include "ui/Theme.h"
#include "ui/WorkspaceComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

namespace leeos
{

class LeeOsDAWApplication final : public juce::JUCEApplication
{
public:
    class MainWindow final : public juce::DocumentWindow
    {
    public:
        MainWindow(const juce::String& name,
                   AudioEngine& engine,
                   ProjectState& state,
                   DeviceController& deviceController)
            : DocumentWindow(name, theme::kBgWindow, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar(true);
            auto* workspace = new WorkspaceComponent(engine, state, &deviceController);
            workspace->setOnQuitCallback([]() { juce::JUCEApplication::getInstance()->quit(); });
            setContentOwned(workspace, true);
            setResizable(true, true);
            centreWithSize(1280, 720);
            setVisible(true);
            workspace->grabKeyboardFocus();
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

    const juce::String getApplicationName() override { return "LeeOsDAW"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String&) override
    {
        deviceController_ = std::make_unique<DeviceController>(&engine_.midiQueue());
        deviceController_->setAudioCallbacks(
            [this](double sampleRate, int maxBlockSize)
            {
                engine_.prepareToPlay(sampleRate, maxBlockSize);
            },
            [this](float* outL, float* outR, int numSamples)
            {
                engine_.processBlock(outL, outR, numSamples);
            });

        if (!deviceController_->start(48000.0, 128))
        {
            const auto st = deviceController_->status();
            state_.applyCommand(cmd::ShowStatusMessage{
                st.lastError.empty() ? "Audio device unavailable (offline mode)" : st.lastError,
                true});
        }

        mainWindow_ = std::make_unique<MainWindow>(
            getApplicationName(), engine_, state_, *deviceController_);
    }

    void shutdown() override
    {
        mainWindow_.reset();
        if (deviceController_)
        {
            deviceController_->stop();
            deviceController_.reset();
        }
        engine_.clearActivePlanForTeardown();
        state_.reapTrashQueue();
    }

    void systemRequestedQuit() override
    {
        quit();
    }

private:
    AudioEngine engine_;
    SampleLoader loader_;
    ProjectState state_{engine_, loader_};
    std::unique_ptr<DeviceController> deviceController_;
    std::unique_ptr<MainWindow> mainWindow_;
};

} // namespace leeos

START_JUCE_APPLICATION(leeos::LeeOsDAWApplication)
