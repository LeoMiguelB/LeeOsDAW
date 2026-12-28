#pragma once

#include "engine/IPluginHostTransport.h"
#include "engine/OutOfProcessPluginNode.h"
#include "engine/PluginNode.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace leeos
{

struct HealthPollSummary
{
    std::vector<OutOfProcessPluginNode*> crashedNodes;
    std::vector<OutOfProcessPluginNode*> editorClosedNodes;
};

/**
 * @brief Manages isolated plugin host worker subprocesses across three modes:
 *        PerPlugin (default), Shared (single worker), and Off (in-process).
 *
 * Lives in leeos_engine with zero dependency on juce_audio_processors; in-process
 * fallback delegates to an injected InProcessLoader callback.
 */
class PluginSandboxManager
{
public:
    using TransportFactory = std::function<std::shared_ptr<IPluginHostTransport>()>;
    using InProcessLoader = std::function<PluginLoadResult(
        const PluginDescriptor& desc, double sampleRate, int maxBlockSize)>;

    explicit PluginSandboxManager(std::string workerExecutablePath = {},
                                  TransportFactory transportFactory = nullptr);
    ~PluginSandboxManager();

    PluginSandboxManager(const PluginSandboxManager&) = delete;
    PluginSandboxManager& operator=(const PluginSandboxManager&) = delete;

    void setMode(SandboxMode mode) noexcept;
    SandboxMode mode() const noexcept;

    void setWorkerExecutablePath(std::string path);
    const std::string& workerExecutablePath() const noexcept;

    void setWorkerExtraArgs(std::vector<std::string> args);
    void setTransportFactory(TransportFactory factory);
    void setInProcessLoader(InProcessLoader loader);

    // Defaults to false so PluginFormat::Test stays fast and in-process unless tests opt in.
    void setSandboxTestPlugins(bool enabled) noexcept;
    bool sandboxTestPlugins() const noexcept;

    PluginLoadResult loadPlugin(const PluginDescriptor& desc,
                                double sampleRate,
                                int maxBlockSize);

    HealthPollSummary pollHealth();

    bool reloadNode(OutOfProcessPluginNode* node,
                    double sampleRate,
                    int maxBlockSize,
                    std::string& outError);

    size_t liveWorkerCount() const;
    size_t trackedNodeCount() const;
    void shutdownAll();

private:
    std::shared_ptr<SandboxWorkerSession> spawnWorkerLocked(uint32_t maxSlots,
                                                            std::string& outError);
    std::shared_ptr<SandboxWorkerSession> acquireSharedWorkerLocked(uint32_t& outSlotIndex,
                                                                    std::string& outError);

    mutable std::mutex mutex_;
    SandboxMode mode_ = SandboxMode::PerPlugin;
    bool sandboxTestPlugins_ = false;
    std::string workerExecutablePath_;
    std::vector<std::string> workerExtraArgs_;
    TransportFactory transportFactory_;
    InProcessLoader inProcessLoader_;

    std::shared_ptr<SandboxWorkerSession> sharedWorker_;
    std::vector<std::weak_ptr<SandboxWorkerSession>> workers_;
    std::vector<std::weak_ptr<OutOfProcessPluginNode>> nodes_;
};

} // namespace leeos
