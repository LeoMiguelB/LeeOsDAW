#include "engine/AudioEngine.h"
#include "engine/DeviceController.h"
#include "engine/Logger.h"
#include "engine/SampleLoader.h"
#include "model/PluginCatalog.h"
#include "model/ProjectState.h"
#include "ui/Theme.h"
#include "ui/WorkspaceComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdlib>
#include <filesystem>
#include <memory>

#ifndef LEEOS_SCANNER_EXECUTABLE
#define LEEOS_SCANNER_EXECUTABLE "leeos_plugin_scanner"
#endif

#ifndef LEEOS_PLUGIN_HOST_EXECUTABLE
#define LEEOS_PLUGIN_HOST_EXECUTABLE "leeos_plugin_host"
#endif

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
                   DeviceController& deviceController,
                   PluginCatalog& pluginCatalog)
            : DocumentWindow(name, theme::kBgWindow, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar(true);
            auto* workspace = new WorkspaceComponent(engine, state, &deviceController, &pluginCatalog);
            workspace_ = workspace;
            workspace->setOnQuitCallback([]() { juce::JUCEApplication::getInstance()->quit(); });
            setContentOwned(workspace, true);
            setResizable(true, true);
            centreWithSize(1280, 720);
            setVisible(true);
            workspace->grabKeyboardFocus();
        }

        void moved() override
        {
            DocumentWindow::moved();
            if (workspace_ != nullptr)
                workspace_->notifyHostWindowMovedOrResized();
        }

        void resized() override
        {
            DocumentWindow::resized();
            if (workspace_ != nullptr)
                workspace_->notifyHostWindowMovedOrResized();
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        WorkspaceComponent* workspace_ = nullptr;
    };

    const juce::String getApplicationName() override { return "LeeOsDAW"; }
    const juce::String getApplicationVersion() override { return "0.2.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String&) override
    {
#if defined(__linux__)
        if (std::getenv("FONTCONFIG_FILE") == nullptr && std::filesystem::exists("/etc/fonts/fonts.conf"))
            ::setenv("FONTCONFIG_FILE", "/etc/fonts/fonts.conf", 0);
#endif

        auto configDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                             .getChildFile("LeeOsDAW");
        configDir.createDirectory();

        std::filesystem::path logDir;
        if (const char* xdgData = std::getenv("XDG_DATA_HOME"); xdgData != nullptr && xdgData[0] != '\0')
            logDir = std::filesystem::path(xdgData) / "LeeOsDAW" / "logs";
        else if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
            logDir = std::filesystem::path(home) / ".local" / "share" / "LeeOsDAW" / "logs";
        else
            logDir = std::filesystem::path(configDir.getFullPathName().toStdString()) / "logs";

        Logger::instance().init(logDir, 5);
        Logger::instance().installCrashHandlers(logDir / "crash.log");
        Logger::instance().logInfo("app",
            "Starting LeeOsDAW v" + getApplicationVersion().toStdString()
            + " | configDir=" + configDir.getFullPathName().toStdString()
            + " | logDir=" + logDir.string()
            + " | scanner=" + LEEOS_SCANNER_EXECUTABLE
            + " | pluginHost=" + LEEOS_PLUGIN_HOST_EXECUTABLE);
        pluginCatalog_ = std::make_unique<PluginCatalog>(
            std::filesystem::path(configDir.getChildFile("plugin_cache.json").getFullPathName().toStdString()),
            std::filesystem::path(configDir.getChildFile("plugin_blacklist.json").getFullPathName().toStdString()),
            std::make_unique<SubprocessPluginScanner>(LEEOS_SCANNER_EXECUTABLE));
        pluginCatalog_->loadCacheFromDisk();

        state_.sandboxManager().setWorkerExecutablePath(LEEOS_PLUGIN_HOST_EXECUTABLE);
        const auto legacyRootsPath =
            std::filesystem::path(configDir.getChildFile("browser_roots.json").getFullPathName().toStdString());
        const auto pathsJsonPath =
            std::filesystem::path(configDir.getChildFile("paths.json").getFullPathName().toStdString());
        std::vector<std::string> defaultPluginPaths;
        for (const auto& p : PluginCatalog::defaultLinuxSearchPaths())
            defaultPluginPaths.push_back(p.string());
        state_.setLibraryRootsFilePath(legacyRootsPath);
        state_.setPathsFilePath(pathsJsonPath, legacyRootsPath, defaultPluginPaths);
        state_.setClearBlacklistCallback([this]() {
            if (pluginCatalog_)
                pluginCatalog_->clearBlacklist();
        });
        state_.sandboxManager().setMode(SandboxMode::PerPlugin);
        state_.sandboxManager().setInProcessLoader(
            [this](const PluginDescriptor& desc, double sr, int bs) {
                return pluginCatalog_->instantiateInProcess(desc, sr, bs);
            });
        pluginCatalog_->setSandboxManager(&state_.sandboxManager());

        state_.setPluginFactory([this](const std::string& query, bool isInstrument, std::string& outError) -> std::shared_ptr<IPluginNode> {
            const auto desc = pluginCatalog_->findByQuery(query, isInstrument);
            if (!desc.has_value())
            {
                outError = "Plugin not found in catalog (run :scan): " + query;
                return nullptr;
            }
            auto loaded = pluginCatalog_->instantiate(*desc, engine_.sampleRate(), engine_.maxBlockSize());
            if (!loaded.ok())
            {
                outError = loaded.error;
                return nullptr;
            }
            return loaded.plugin;
        });

        state_.setPluginScanCallback([this](const std::string& dir) -> std::string {
            int found = 0;
            if (!dir.empty())
            {
                found += pluginCatalog_->scanDirectory(std::filesystem::path(dir));
            }
            else
            {
                for (const auto& searchDir : PluginCatalog::defaultLinuxSearchPaths())
                    found += pluginCatalog_->scanDirectory(searchDir);
            }
            return "Scanned plugins: " + std::to_string(found)
                 + " total (" + std::to_string(pluginCatalog_->blacklist().size()) + " blacklisted)";
        });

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
            getApplicationName(), engine_, state_, *deviceController_, *pluginCatalog_);
    }

    void shutdown() override
    {
        Logger::instance().logInfo("app", "Shutting down LeeOsDAW");
        mainWindow_.reset();
        if (deviceController_)
        {
            deviceController_->stop();
            deviceController_.reset();
        }
        engine_.clearActivePlanForTeardown();
        state_.reapTrashQueue();
        Logger::instance().drainRtEvents();
        Logger::instance().uninstallCrashHandlers();
        Logger::instance().shutdown();
    }

    void systemRequestedQuit() override
    {
        quit();
    }

private:
    AudioEngine engine_;
    SampleLoader loader_;
    ProjectState state_{engine_, loader_, false};
    std::unique_ptr<PluginCatalog> pluginCatalog_;
    std::unique_ptr<DeviceController> deviceController_;
    std::unique_ptr<MainWindow> mainWindow_;
};

} // namespace leeos

START_JUCE_APPLICATION(leeos::LeeOsDAWApplication)
