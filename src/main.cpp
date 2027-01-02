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
#include <vector>

#ifndef LEEOS_SCANNER_EXECUTABLE
#define LEEOS_SCANNER_EXECUTABLE "leeos_plugin_scanner"
#endif

#ifndef LEEOS_PLUGIN_HOST_EXECUTABLE
#define LEEOS_PLUGIN_HOST_EXECUTABLE "leeos_plugin_host"
#endif

namespace leeos
{

namespace
{

std::string resolveHelperExecutable(const char* baseName,
                                    const char* envOverrideVar,
                                    const char* compileTimeFallback)
{
    if (envOverrideVar != nullptr)
    {
        if (const char* envPath = std::getenv(envOverrideVar); envPath != nullptr && envPath[0] != '\0')
        {
            std::error_code ec;
            if (std::filesystem::is_regular_file(envPath, ec))
                return envPath;
        }
    }

#if defined(_WIN32)
    const std::string fileName = std::string(baseName) + ".exe";
#else
    const std::string fileName = baseName;
#endif

    const auto rawExePath = std::filesystem::path(
        juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getFullPathName()
            .toStdString());
    std::error_code exeEc;
    const auto resolvedExePath = std::filesystem::weakly_canonical(rawExePath, exeEc);
    const auto exeDir = (exeEc ? rawExePath : resolvedExePath).parent_path();
    const auto rawExeDir = rawExePath.parent_path();

    std::vector<std::filesystem::path> candidates = {
        exeDir / fileName,
        rawExeDir / fileName,
        rawExeDir / "usr" / "bin" / fileName,
        exeDir / ".." / "libexec" / "leeos" / fileName,
        exeDir / ".." / "lib" / "leeos" / fileName,
    };

    if (const char* appDir = std::getenv("APPDIR"); appDir != nullptr && appDir[0] != '\0')
        candidates.insert(candidates.begin(), std::filesystem::path(appDir) / "usr" / "bin" / fileName);

    for (const auto& candidate : candidates)
    {
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            const auto canonical = std::filesystem::weakly_canonical(candidate, ec);
            return ec ? candidate.string() : canonical.string();
        }
    }

    if (compileTimeFallback != nullptr && compileTimeFallback[0] != '\0')
        return compileTimeFallback;

    return fileName;
}

} // namespace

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
            workspace->setOnTitleStateChangedCallback([this](bool isDirty, const std::string& projectPath) {
                updateWindowTitle(isDirty, projectPath);
            });
            updateWindowTitle(state.isDirty(), state.currentProjectPath());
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

        WorkspaceComponent* workspace() const noexcept { return workspace_; }

        void updateWindowTitle(bool isDirty, const std::string& projectPath)
        {
            juce::String title = "LeeOsDAW";
            if (!projectPath.empty())
            {
                const std::string fileName = std::filesystem::path(projectPath).filename().string();
                if (!fileName.empty())
                    title += " - " + juce::String(fileName);
            }
            if (isDirty)
                title += "*";
            setName(title);
        }

    private:
        WorkspaceComponent* workspace_ = nullptr;
    };

    const juce::String getApplicationName() override { return "LeeOsDAW"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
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

        const std::string scannerExecutable = resolveHelperExecutable(
            "leeos_plugin_scanner", "LEEOS_SCANNER_EXECUTABLE", LEEOS_SCANNER_EXECUTABLE);
        const std::string pluginHostExecutable = resolveHelperExecutable(
            "leeos_plugin_host", "LEEOS_PLUGIN_HOST_EXECUTABLE", LEEOS_PLUGIN_HOST_EXECUTABLE);

        Logger::instance().init(logDir, 5);
        Logger::instance().installCrashHandlers(logDir / "crash.log");
        Logger::instance().logInfo("app",
            "Starting LeeOsDAW v" + getApplicationVersion().toStdString()
            + " | configDir=" + configDir.getFullPathName().toStdString()
            + " | logDir=" + logDir.string()
            + " | scanner=" + scannerExecutable
            + " | pluginHost=" + pluginHostExecutable);
        pluginCatalog_ = std::make_unique<PluginCatalog>(
            std::filesystem::path(configDir.getChildFile("plugin_cache.json").getFullPathName().toStdString()),
            std::filesystem::path(configDir.getChildFile("plugin_blacklist.json").getFullPathName().toStdString()),
            std::make_unique<SubprocessPluginScanner>(scannerExecutable));
        pluginCatalog_->loadCacheFromDisk();

        state_.sandboxManager().setWorkerExecutablePath(pluginHostExecutable);
        const auto legacyRootsPath =
            std::filesystem::path(configDir.getChildFile("browser_roots.json").getFullPathName().toStdString());
        const auto pathsJsonPath =
            std::filesystem::path(configDir.getChildFile("paths.json").getFullPathName().toStdString());
        std::vector<std::string> defaultPluginPaths;
        for (const auto& p : PluginCatalog::defaultLinuxSearchPaths())
            defaultPluginPaths.push_back(p.string());
        state_.setLibraryRootsFilePath(legacyRootsPath);
        state_.setPathsFilePath(pathsJsonPath, legacyRootsPath, defaultPluginPaths);
        state_.configureAutoSave(
            std::filesystem::path(configDir.getChildFile("autosave.json").getFullPathName().toStdString()),
            std::filesystem::path(configDir.getChildFile("autosaves").getFullPathName().toStdString()));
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
        if (mainWindow_ != nullptr && mainWindow_->workspace() != nullptr)
            mainWindow_->workspace()->requestQuit();
        else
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
