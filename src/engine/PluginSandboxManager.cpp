#include "engine/PluginSandboxManager.h"
#include "engine/Logger.h"
#include "engine/PosixPluginHostTransport.h"

#include <algorithm>
#include <set>

namespace leeos
{

PluginSandboxManager::PluginSandboxManager(std::string workerExecutablePath,
                                           TransportFactory transportFactory)
    : workerExecutablePath_(std::move(workerExecutablePath))
    , transportFactory_(std::move(transportFactory))
{
    if (workerExecutablePath_.empty())
    {
#if defined(LEEOS_PLUGIN_HOST_EXECUTABLE)
        workerExecutablePath_ = LEEOS_PLUGIN_HOST_EXECUTABLE;
#else
        workerExecutablePath_ = "leeos_plugin_host";
#endif
    }

    if (!transportFactory_)
    {
#if !defined(_WIN32)
        transportFactory_ = []() -> std::shared_ptr<IPluginHostTransport> {
            return std::make_shared<PosixPluginHostTransport>();
        };
#endif
    }
}

PluginSandboxManager::~PluginSandboxManager()
{
    shutdownAll();
}

void PluginSandboxManager::setMode(SandboxMode mode) noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    mode_ = mode;
}

SandboxMode PluginSandboxManager::mode() const noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    return mode_;
}

void PluginSandboxManager::setWorkerExecutablePath(std::string path)
{
    std::lock_guard<std::mutex> lock(mutex_);
    workerExecutablePath_ = std::move(path);
}

const std::string& PluginSandboxManager::workerExecutablePath() const noexcept
{
    return workerExecutablePath_;
}

void PluginSandboxManager::setWorkerExtraArgs(std::vector<std::string> args)
{
    std::lock_guard<std::mutex> lock(mutex_);
    workerExtraArgs_ = std::move(args);
}

void PluginSandboxManager::setTransportFactory(TransportFactory factory)
{
    std::lock_guard<std::mutex> lock(mutex_);
    transportFactory_ = std::move(factory);
}

void PluginSandboxManager::setInProcessLoader(InProcessLoader loader)
{
    std::lock_guard<std::mutex> lock(mutex_);
    inProcessLoader_ = std::move(loader);
}

void PluginSandboxManager::setSandboxTestPlugins(bool enabled) noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    sandboxTestPlugins_ = enabled;
}

bool PluginSandboxManager::sandboxTestPlugins() const noexcept
{
    std::lock_guard<std::mutex> lock(mutex_);
    return sandboxTestPlugins_;
}

std::shared_ptr<SandboxWorkerSession> PluginSandboxManager::spawnWorkerLocked(
    uint32_t maxSlots,
    std::string& outError)
{
    if (!transportFactory_)
    {
        outError = "No plugin host transport factory configured";
        return nullptr;
    }

    auto transport = transportFactory_();
    if (!transport)
    {
        outError = "Transport factory returned null";
        return nullptr;
    }

    TransportSpawnConfig cfg{};
    cfg.executablePath = workerExecutablePath_;
    cfg.maxSlots = maxSlots;
    cfg.extraArgs = workerExtraArgs_;

    if (!transport->spawn(cfg))
    {
        outError = transport->lastError().empty()
            ? "Failed to spawn plugin host worker"
            : transport->lastError();
        Logger::instance().logError("plugin", outError);
        return nullptr;
    }

    auto session = std::make_shared<SandboxWorkerSession>(std::move(transport), maxSlots);
    workers_.push_back(session);
    return session;
}

std::shared_ptr<SandboxWorkerSession> PluginSandboxManager::acquireSharedWorkerLocked(
    uint32_t& outSlotIndex,
    std::string& outError)
{
    if (sharedWorker_ && sharedWorker_->transport().isProcessAlive() && sharedWorker_->hasFreeSlot())
    {
        const int idx = sharedWorker_->allocateSlot();
        if (idx >= 0)
        {
            outSlotIndex = static_cast<uint32_t>(idx);
            return sharedWorker_;
        }
    }

    auto fresh = spawnWorkerLocked(kMaxSandboxSlotsPerWorker, outError);
    if (!fresh)
        return nullptr;

    const int idx = fresh->allocateSlot();
    if (idx < 0)
    {
        outError = "Fresh shared plugin worker has no free slot";
        return nullptr;
    }
    sharedWorker_ = fresh;
    outSlotIndex = static_cast<uint32_t>(idx);
    return fresh;
}

PluginLoadResult PluginSandboxManager::loadPlugin(const PluginDescriptor& desc,
                                                  double sampleRate,
                                                  int maxBlockSize)
{
    SandboxMode activeMode;
    bool sandboxTest;
    InProcessLoader fallback;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeMode = mode_;
        sandboxTest = sandboxTestPlugins_;
        fallback = inProcessLoader_;
    }

    const bool useSandbox = (activeMode != SandboxMode::Off) &&
                            (desc.format != PluginFormat::Test || sandboxTest);
    if (!useSandbox)
    {
        if (!fallback)
            return {nullptr, "No in-process plugin loader configured"};
        return fallback(desc, sampleRate, maxBlockSize);
    }

    std::shared_ptr<SandboxWorkerSession> session;
    uint32_t slotIndex = 0u;
    std::string err;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (activeMode == SandboxMode::PerPlugin)
        {
            session = spawnWorkerLocked(1u, err);
            if (session)
            {
                const int idx = session->allocateSlot();
                if (idx < 0)
                {
                    err = "Per-plugin worker failed to allocate slot 0";
                    session.reset();
                }
                else
                {
                    slotIndex = static_cast<uint32_t>(idx);
                }
            }
        }
        else // SandboxMode::Shared
        {
            session = acquireSharedWorkerLocked(slotIndex, err);
        }
    }

    if (!session)
        return {nullptr, err.empty() ? "Failed to create plugin worker" : err};

    auto node = std::make_shared<OutOfProcessPluginNode>(desc, session, slotIndex);
    if (!node->loadRemote(sampleRate, maxBlockSize, err))
    {
        Logger::instance().logError(
            "plugin",
            "Sandboxed load failed for '" + desc.name + "' (" + sandboxModeName(activeMode) + "): " + err);
        return {nullptr, err};
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        nodes_.push_back(node);
    }

    Logger::instance().logInfo(
        "plugin",
        "Loaded sandboxed plugin '" + desc.name + "' [mode=" + sandboxModeName(activeMode) +
            ", slot=" + std::to_string(slotIndex) + "]");
    return {node, {}};
}

HealthPollSummary PluginSandboxManager::pollHealth()
{
    HealthPollSummary summary;
    std::vector<std::shared_ptr<OutOfProcessPluginNode>> activeNodes;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        nodes_.erase(
            std::remove_if(nodes_.begin(), nodes_.end(), [](const std::weak_ptr<OutOfProcessPluginNode>& w) {
                return w.expired();
            }),
            nodes_.end());
        activeNodes.reserve(nodes_.size());
        for (const auto& w : nodes_)
        {
            if (auto sp = w.lock())
                activeNodes.push_back(std::move(sp));
        }

        workers_.erase(
            std::remove_if(workers_.begin(), workers_.end(), [](const std::weak_ptr<SandboxWorkerSession>& w) {
                return w.expired();
            }),
            workers_.end());
    }

    std::set<SandboxWorkerSession*> drainedSessions;
    for (const auto& node : activeNodes)
    {
        auto sess = node->session();
        if (sess && drainedSessions.insert(sess.get()).second)
            sess->drainUnsolicited();

        if (node->pollExternalEditorClosed())
            summary.editorClosedNodes.push_back(node.get());

        const bool workerDead = (sess != nullptr && !sess->transport().isProcessAlive());
        const bool nodeCrashed = (node->healthState() == PluginHealthState::Crashed);
        if ((workerDead || nodeCrashed) && node->healthState() != PluginHealthState::Reloading)
        {
            std::string reason = node->lastCrashReason();
            if (reason.empty())
            {
                if (sess && !sess->transport().lastError().empty())
                    reason = sess->transport().lastError();
                else if (sess)
                    reason = "Plugin worker exited (code/signal " +
                             std::to_string(sess->transport().lastExitStatus()) + ")";
                else
                    reason = "Plugin worker terminated unexpectedly";
            }

            const bool newlyMarked = (node->healthState() != PluginHealthState::Crashed);
            if (newlyMarked)
                node->markCrashed(reason);

            if (newlyMarked || (sess && sess->markCrashLogged()))
            {
                Logger::instance().logError(
                    "plugin",
                    "Plugin '" + node->descriptor().name + "' CRASHED: " + reason);
                summary.crashedNodes.push_back(node.get());
            }
        }
    }

    return summary;
}

bool PluginSandboxManager::reloadNode(OutOfProcessPluginNode* node,
                                      double sampleRate,
                                      int maxBlockSize,
                                      std::string& outError)
{
    if (node == nullptr)
    {
        outError = "Cannot reload null plugin node";
        return false;
    }

    std::shared_ptr<SandboxWorkerSession> newSession;
    uint32_t newSlotIndex = 0u;
    SandboxMode activeMode;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeMode = mode_;
        if (activeMode == SandboxMode::Off)
            activeMode = SandboxMode::PerPlugin; // Reloading an OutOfProcessPluginNode uses a fresh worker.

        if (activeMode == SandboxMode::Shared)
        {
            newSession = acquireSharedWorkerLocked(newSlotIndex, outError);
        }
        else
        {
            newSession = spawnWorkerLocked(1u, outError);
            if (newSession)
            {
                const int idx = newSession->allocateSlot();
                if (idx < 0)
                {
                    outError = "Replacement worker failed to allocate slot 0";
                    newSession.reset();
                }
                else
                {
                    newSlotIndex = static_cast<uint32_t>(idx);
                }
            }
        }
    }

    if (!newSession)
        return false;

    if (!node->rebindWorker(newSession, newSlotIndex, sampleRate, maxBlockSize, outError))
    {
        Logger::instance().logError(
            "plugin",
            "Failed to reload plugin '" + node->descriptor().name + "': " + outError);
        return false;
    }

    Logger::instance().logInfo(
        "plugin",
        "Reloaded plugin '" + node->descriptor().name + "' from cached state [slot=" +
            std::to_string(newSlotIndex) + "]");
    return true;
}

size_t PluginSandboxManager::liveWorkerCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    size_t count = 0u;
    for (const auto& w : workers_)
    {
        if (auto sp = w.lock(); sp && sp->transport().isProcessAlive())
            ++count;
    }
    return count;
}

size_t PluginSandboxManager::trackedNodeCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    size_t count = 0u;
    for (const auto& w : nodes_)
    {
        if (!w.expired())
            ++count;
    }
    return count;
}

void PluginSandboxManager::shutdownAll()
{
    std::vector<std::shared_ptr<OutOfProcessPluginNode>> nodesCopy;
    std::vector<std::shared_ptr<SandboxWorkerSession>> workersCopy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& w : nodes_)
        {
            if (auto sp = w.lock())
                nodesCopy.push_back(std::move(sp));
        }
        nodes_.clear();
        for (const auto& w : workers_)
        {
            if (auto sp = w.lock())
                workersCopy.push_back(std::move(sp));
        }
        workers_.clear();
        sharedWorker_.reset();
    }

    for (auto& n : nodesCopy)
        n->unloadRemote();
    for (auto& w : workersCopy)
        w->transport().terminate();
}

} // namespace leeos
