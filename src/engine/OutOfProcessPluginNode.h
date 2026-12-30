#pragma once

#include "engine/IPluginHostTransport.h"
#include "engine/Logger.h"
#include "engine/PluginHostProtocol.h"
#include "engine/PluginNode.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace leeos
{

/**
 * @brief Shared off-RT control session wrapper around an IPluginHostTransport.
 *
 * Serializes control socket reads/writes across slots sharing a single worker
 * process (in SandboxMode::Shared) and preserves unsolicited EditorClosed,
 * WorkerError, and LatencyChanged notifications so no event is dropped during
 * synchronous request/reply exchanges.
 */
class SandboxWorkerSession
{
public:
    explicit SandboxWorkerSession(std::shared_ptr<IPluginHostTransport> transport,
                                  uint32_t maxSlots = 1u);
    ~SandboxWorkerSession();

    SandboxWorkerSession(const SandboxWorkerSession&) = delete;
    SandboxWorkerSession& operator=(const SandboxWorkerSession&) = delete;

    IPluginHostTransport& transport() noexcept { return *transport_; }
    const IPluginHostTransport& transport() const noexcept { return *transport_; }
    std::shared_ptr<IPluginHostTransport> transportPtr() const noexcept { return transport_; }

    uint32_t maxSlots() const noexcept { return maxSlots_; }

    int allocateSlot();
    void releaseSlot(uint32_t slotIndex);
    bool hasFreeSlot() const noexcept;
    size_t activeSlotCount() const noexcept;

    bool sendAndWaitReply(const ControlMessage& req,
                          ControlMsgKind expectedReply,
                          ControlMessage& outReply,
                          int timeoutMs = 5000);
    bool sendControlOnly(const ControlMessage& req);
    void drainUnsolicited();

    bool takeEditorClosed(uint32_t slotIndex) noexcept;
    bool takeEditorAttachedChanged(uint32_t slotIndex, bool& outAttached) noexcept;
    bool takeLatencyUpdate(uint32_t slotIndex, int32_t& outLatency) noexcept;
    std::string lastError() const;
    void setLastError(std::string err);

    bool isCrashLogged() const noexcept { return crashLogged_.load(std::memory_order_acquire); }
    bool markCrashLogged() noexcept { return !crashLogged_.exchange(true, std::memory_order_acq_rel); }
    void resetCrashLogged() noexcept { crashLogged_.store(false, std::memory_order_release); }

private:
    void handleUnsolicitedLocked(const ControlMessage& msg);

    std::shared_ptr<IPluginHostTransport> transport_;
    uint32_t maxSlots_ = 1u;

    mutable std::mutex controlMutex_;
    mutable std::mutex slotMutex_;
    std::vector<bool> slotUsed_;

    std::array<std::atomic<bool>, kMaxSandboxSlotsPerWorker> editorClosed_{};
    std::array<std::atomic<bool>, kMaxSandboxSlotsPerWorker> pendingAttached_{};
    std::array<std::atomic<bool>, kMaxSandboxSlotsPerWorker> hasPendingAttached_{};
    std::array<std::atomic<int32_t>, kMaxSandboxSlotsPerWorker> pendingLatency_{};
    std::array<std::atomic<bool>, kMaxSandboxSlotsPerWorker> hasPendingLatency_{};
    std::atomic<bool> crashLogged_{false};

    mutable std::mutex errorMutex_;
    std::string lastError_;
};

/**
 * @brief Proxy IPluginNode executing a plugin inside an isolated worker subprocess.
 *
 * All RT calls in processBlock() run lock-free and allocation-free over shared memory
 * with a bounded monotonic wait deadline (dynamically scaled 2..18 ms live, 500 ms offline bounce).
 * Valid plugin state bytes are cached host-side for crash-recovery reloads.
 */
class OutOfProcessPluginNode final : public IPluginNode
{
public:
    OutOfProcessPluginNode(PluginDescriptor desc,
                           std::shared_ptr<SandboxWorkerSession> session,
                           uint32_t slotIndex);
    ~OutOfProcessPluginNode() override;

    OutOfProcessPluginNode(const OutOfProcessPluginNode&) = delete;
    OutOfProcessPluginNode& operator=(const OutOfProcessPluginNode&) = delete;

    // Off-RT lifecycle helpers used by PluginSandboxManager and tests
    bool loadRemote(double sampleRate, int maxBlockSize, std::string& outError);
    void unloadRemote();
    bool rebindWorker(std::shared_ptr<SandboxWorkerSession> newSession,
                      uint32_t newSlotIndex,
                      double sampleRate,
                      int maxBlockSize,
                      std::string& outError);
    void refreshStateCache();
    void markCrashed(std::string reason);

    std::shared_ptr<SandboxWorkerSession> session() const noexcept;
    uint32_t slotIndex() const noexcept { return slotIndex_.load(std::memory_order_acquire); }
    std::vector<uint8_t> cachedStateBytes() const;
    void setCachedStateBytes(std::vector<uint8_t> bytes);

    // Dynamic RT deadline inspection & deterministic test override (0 = use dynamic deadline)
    uint64_t effectiveLiveRtTimeoutNs() const noexcept;
    void setLiveRtTimeoutOverrideNsForTest(uint64_t overrideNs) noexcept;

    // IPluginNode interface
    const PluginDescriptor& descriptor() const noexcept override;
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void processBlock(float* left,
                      float* right,
                      int numSamples,
                      const PluginEventSlice& events) noexcept override;

    int ownLatencySamples() const noexcept override;
    bool isBypassed() const noexcept override;
    void setBypassed(bool bypassed) noexcept override;

    int paramCount() const noexcept override;
    PluginParamInfo paramInfo(int index) const override;
    void setParamNormalized(uint32_t paramId, float normalizedValue) noexcept override;
    float getParamNormalized(uint32_t paramId) const noexcept override;

    std::vector<uint8_t> saveStateBytes() const override;
    bool loadStateBytes(const std::vector<uint8_t>& bytes) override;

    bool hasEditor() const noexcept override;
    void* createJuceEditorComponent() override { return nullptr; }
    std::string lastEditorError() const override;

    PluginHealthState healthState() const noexcept override;
    bool usesExternalEditorWindow() const noexcept override { return true; }
    bool openExternalEditor(const std::string& title,
                            const EditorHostBounds& hostBounds = {},
                            bool attached = true,
                            uint64_t parentWindowHandle = 0) override;
    void closeExternalEditor() override;
    bool setExternalEditorBounds(const EditorHostBounds& hostBounds) override;
    bool setExternalEditorAttached(bool attached,
                                   const EditorHostBounds& hostBounds = {},
                                   uint64_t parentWindowHandle = 0) override;
    bool pollExternalEditorClosed() override;
    bool pollExternalEditorAttachedChanged(bool& outAttached) override;
    void setOfflineBounceMode(bool offline) noexcept override;
    std::string lastCrashReason() const override;

private:
    int findParamSlot(uint32_t paramId) const noexcept;
    bool loadIntoCurrentSession(double sampleRate,
                                int maxBlockSize,
                                const std::vector<uint8_t>& restoreState,
                                std::string& outError);

    PluginDescriptor descriptor_;
    mutable std::mutex sessionMutex_;
    std::shared_ptr<SandboxWorkerSession> session_;
    std::atomic<uint32_t> slotIndex_{0u};
    std::atomic<IPluginHostTransport*> rtTransport_{nullptr};

    Logger* logger_ = nullptr;
    std::atomic<PluginHealthState> health_{PluginHealthState::Healthy};
    std::atomic<bool> bypassed_{false};
    std::atomic<int> latencySamples_{0};
    std::atomic<uint32_t> seqCounter_{0u};
    std::atomic<bool> offlineBounceMode_{false};
    std::atomic<uint64_t> liveRtTimeoutNs_{kMinLiveRtTimeoutNs};
    std::atomic<uint64_t> testRtTimeoutOverrideNs_{0ull};
    std::atomic<int> consecutiveTimeouts_{0};
    std::atomic<bool> needsReset_{false};
    std::atomic<bool> hasEditor_{false};
    std::atomic<bool> editorOpen_{false};
    std::atomic<uint32_t> paramCount_{0u};
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<int> maxBlockSize_{512};

    std::array<std::atomic<uint32_t>, kMaxSandboxParams> paramIds_{};
    std::array<std::atomic<float>, kMaxSandboxParams> paramValues_{};
    std::array<std::atomic<uint8_t>, kMaxSandboxParams> paramDirty_{};

    mutable std::mutex metaMutex_;
    std::vector<PluginParamInfo> paramInfos_;
    std::vector<uint8_t> lastKnownStateBytes_;
    std::string lastCrashReason_;
    std::string lastEditorError_;
};

} // namespace leeos
