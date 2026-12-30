#pragma once

#include "engine/EngineConstants.h"
#include "engine/PluginHostProtocol.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

namespace leeos
{

enum class RtWaitStatus : uint8_t
{
    Ok = 0,
    Timeout = 1,
    Crashed = 2
};

struct TransportSpawnConfig
{
    std::string executablePath;
    uint32_t maxSlots = 1u;
    std::vector<std::string> extraArgs;
};

/**
 * @brief Cross-platform transport seam isolating OS shared memory, RT wake/wait,
 *        framed control messaging, and subprocess lifecycle from engine/UI code.
 *
 * Linux implementation: PosixPluginHostTransport (memfd_create + mmap, SYS_futex
 * FUTEX_WAIT_BITSET, AF_UNIX SOCK_STREAM + SCM_RIGHTS, fork/execv + PR_SET_PDEATHSIG).
 *
 * Future Windows drop-in mapping (Win32PluginHostTransport):
 *   - Shared memory: CreateFileMappingW(INVALID_HANDLE_VALUE) + MapViewOfFile
 *   - Bounded RT sync: WaitOnAddress / WakeByAddressSingle
 *   - Control channel + crash detect: Named Pipe + WaitForSingleObject(hProcess, 0)
 *   - Subprocess spawn/reap: CreateProcessW + GetExitCodeProcess
 *   - Worker RT thread priority: AvSetMmThreadCharacteristicsW("Pro Audio")
 */
class IPluginHostTransport
{
public:
    virtual ~IPluginHostTransport() = default;

    virtual bool spawn(const TransportSpawnConfig& config) = 0;
    virtual void terminate() = 0;
    virtual bool isProcessAlive() noexcept = 0;
    virtual int32_t lastExitStatus() const noexcept = 0;
    virtual std::string lastError() const = 0;

    virtual uint32_t maxSlots() const noexcept = 0;
    virtual ShmWorkerHeader* workerHeader() noexcept = 0;
    virtual ShmSlotHeader* slot(uint32_t slotIndex) noexcept = 0;

    /**
     * @brief Signals slot reqSeq + worker globalReqSeq and waits until ackSeq == reqSeq,
     *        timeout expires, or the worker crashes.
     *
     * Must perform zero heap allocations and never take a mutex.
     */
    virtual RtWaitStatus signalAndWaitRt(uint32_t slotIndex,
                                         uint32_t reqSeq,
                                         uint64_t timeoutNs) noexcept = 0;

    virtual bool sendControl(const ControlMessage& msg) = 0;
    virtual bool recvControl(ControlMessage& out, int timeoutMs) = 0;
    virtual bool pollControl(ControlMessage& out) = 0;
};

/**
 * @brief Deterministic in-memory IPluginHostTransport for unit, RADSan, soak,
 *        and offscreen UI tests. Uses zero OS sockets, zero subprocesses, and zero display.
 */
class MockPluginHostTransport final : public IPluginHostTransport
{
public:
    using ProcessHook = std::function<void(uint32_t slotIndex, ShmSlotHeader& slot)>;

    MockPluginHostTransport() = default;
    ~MockPluginHostTransport() override = default;

    bool spawn(const TransportSpawnConfig& config) override
    {
        if (config.maxSlots == 0u || config.maxSlots > kMaxSandboxSlotsPerWorker)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            lastError_ = "Invalid maxSlots";
            return false;
        }
        if (failNextSpawn_)
        {
            failNextSpawn_ = false;
            std::lock_guard<std::mutex> lock(mutex_);
            lastError_ = "Injected spawn failure";
            alive_.store(false, std::memory_order_release);
            return false;
        }

        maxSlots_ = config.maxSlots;
        const size_t totalBytes = computeShmTotalBytes(maxSlots_);
        shmStorage_.assign(totalBytes, 0u);
        auto* hdr = reinterpret_cast<ShmWorkerHeader*>(shmStorage_.data());
        hdr->magic = kPluginHostMagic;
        hdr->protocolVersion = kPluginHostProtocolVersion;
        hdr->maxSlots = maxSlots_;
        hdr->globalReqSeq = 0u;
        hdr->workerStop = 0u;

        for (uint32_t i = 0; i < maxSlots_; ++i)
        {
            auto* s = shmSlotAt(hdr, i);
            s->state = static_cast<uint32_t>(ShmSlotState::Ready);
            s->reportedLatencySamples = simulatedLatency_;
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            while (!inboundQueue_.empty())
                inboundQueue_.pop();
            lastError_.clear();
            loadedSlots_.assign(maxSlots_, PluginDescriptor{});
            slotHasPlugin_.assign(maxSlots_, false);
            slotStates_.assign(maxSlots_, {});
            slotLatency_.assign(maxSlots_, simulatedLatency_);
        }

        alive_.store(true, std::memory_order_release);
        crashed_.store(false, std::memory_order_release);
        exitStatus_.store(0, std::memory_order_release);
        timeoutNextCount_.store(0, std::memory_order_release);
        return true;
    }

    void terminate() override
    {
        alive_.store(false, std::memory_order_release);
        if (auto* hdr = workerHeader())
            std::atomic_ref<uint32_t>(hdr->workerStop).store(1u, std::memory_order_release);
    }

    bool isProcessAlive() noexcept override
    {
        return alive_.load(std::memory_order_acquire) && !crashed_.load(std::memory_order_acquire);
    }

    int32_t lastExitStatus() const noexcept override
    {
        return exitStatus_.load(std::memory_order_acquire);
    }

    std::string lastError() const override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return lastError_;
    }

    uint32_t maxSlots() const noexcept override { return maxSlots_; }

    ShmWorkerHeader* workerHeader() noexcept override
    {
        if (shmStorage_.size() < sizeof(ShmWorkerHeader))
            return nullptr;
        return reinterpret_cast<ShmWorkerHeader*>(shmStorage_.data());
    }

    ShmSlotHeader* slot(uint32_t slotIndex) noexcept override
    {
        return shmSlotAt(workerHeader(), slotIndex);
    }

    RtWaitStatus signalAndWaitRt(uint32_t slotIndex,
                                 uint32_t reqSeq,
                                 uint64_t timeoutNs) noexcept LEEOS_NONBLOCKING override
    {
        lastRtTimeoutNs_.store(timeoutNs, std::memory_order_relaxed);
        if (!alive_.load(std::memory_order_acquire) || crashed_.load(std::memory_order_acquire))
            return RtWaitStatus::Crashed;

        ShmSlotHeader* s = slot(slotIndex);
        if (s == nullptr)
            return RtWaitStatus::Crashed;

        const int remainingTimeouts = timeoutNextCount_.load(std::memory_order_acquire);
        if (remainingTimeouts > 0)
        {
            timeoutNextCount_.fetch_sub(1, std::memory_order_acq_rel);
            return RtWaitStatus::Timeout;
        }

        if (crashOnNextAudio_.exchange(false, std::memory_order_acq_rel))
        {
            crashed_.store(true, std::memory_order_release);
            alive_.store(false, std::memory_order_release);
            exitStatus_.store(11, std::memory_order_release); // SIGSEGV
            std::atomic_ref<uint32_t>(s->state).store(
                static_cast<uint32_t>(ShmSlotState::Crashed), std::memory_order_release);
            return RtWaitStatus::Crashed;
        }

        std::atomic_ref<uint32_t>(s->reqSeq).store(reqSeq, std::memory_order_release);
        if (processHook_)
        {
            processHook_(slotIndex, *s);
        }
        else if (passthroughGain_ != 1.0f)
        {
            const int n = s->numSamples;
            for (int i = 0; i < n; ++i)
            {
                s->audioL[i] *= passthroughGain_;
                s->audioR[i] *= passthroughGain_;
            }
        }
        s->reportedLatencySamples = slotLatencyValue(slotIndex);
        std::atomic_ref<uint32_t>(s->ackSeq).store(reqSeq, std::memory_order_release);
        return RtWaitStatus::Ok;
    }

    bool sendControl(const ControlMessage& msg) override
    {
        if (!isProcessAlive())
            return false;

        std::lock_guard<std::mutex> lock(mutex_);
        const uint32_t idx = msg.header.slotIndex;
        if (idx >= maxSlots_ && msg.header.kind != ControlMsgKind::Ping &&
            msg.header.kind != ControlMsgKind::Shutdown)
        {
            return false;
        }

        switch (msg.header.kind)
        {
            case ControlMsgKind::LoadPlugin:
            {
                PluginDescriptor desc{};
                if (!decodeLoadPluginPayload(msg.payload, desc))
                {
                    pushReplyLocked(ControlMsgKind::LoadPluginReply, idx, -1, {});
                    return true;
                }
                loadedSlots_[idx] = desc;
                slotHasPlugin_[idx] = true;
                LoadPluginReplyPayload reply{};
                reply.latencySamples = slotLatency_[idx];
                reply.paramCount = 2u;
                reply.hasEditor = 1u;
                std::vector<uint8_t> bytes;
                appendPod(bytes, &reply, sizeof(reply));
                pushReplyLocked(ControlMsgKind::LoadPluginReply, idx, 0, std::move(bytes));
                return true;
            }
            case ControlMsgKind::UnloadPlugin:
                slotHasPlugin_[idx] = false;
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            case ControlMsgKind::Prepare:
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            case ControlMsgKind::Reset:
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            case ControlMsgKind::SaveState:
                pushReplyLocked(ControlMsgKind::SaveStateReply, idx, 0, slotStates_[idx]);
                return true;
            case ControlMsgKind::LoadState:
                slotStates_[idx] = msg.payload;
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            case ControlMsgKind::GetParamInfos:
            {
                std::vector<PluginParamInfo> infos;
                PluginParamInfo p0{0u, "Gain", 0.7f, 0.7f, "0.70"};
                PluginParamInfo p1{1u, "Drive", 0.5f, 0.5f, "0.50"};
                if (auto* s = slot(idx); s != nullptr)
                {
                    for (size_t i = 0; i < infos.size() && i < kMaxSandboxParams; ++i)
                        infos[i].currentNormalized = s->paramValues[i];
                }
                infos.push_back(std::move(p0));
                infos.push_back(std::move(p1));
                pushReplyLocked(ControlMsgKind::GetParamInfosReply, idx, 0,
                                encodeParamInfosPayload(infos));
                return true;
            }
            case ControlMsgKind::OpenEditor:
                if (crashOnNextGui_)
                {
                    crashOnNextGui_ = false;
                    crashed_.store(true, std::memory_order_release);
                    alive_.store(false, std::memory_order_release);
                    exitStatus_.store(11, std::memory_order_release);
                    lastError_ = "Injected GUI crash";
                    return false;
                }
                if (!openEditorError_.empty())
                {
                    const std::string err = openEditorError_;
                    std::vector<uint8_t> errBytes(err.begin(), err.end());
                    pushReplyLocked(ControlMsgKind::Ack, idx, -1, std::move(errBytes));
                    return true;
                }
                {
                    OpenEditorRequest req{};
                    if (decodeOpenEditorPayload(msg.payload, req))
                    {
                        lastOpenEditorRequest_ = req;
                        lastEditorBounds_ = req.hostBounds;
                        lastEditorAttached_ = req.attached;
                    }
                }
                editorOpen_ = true;
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            case ControlMsgKind::CloseEditor:
                editorOpen_ = false;
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            case ControlMsgKind::SetEditorBounds:
            {
                EditorHostBounds b{};
                if (decodeSetEditorBoundsPayload(msg.payload, b))
                {
                    lastEditorBounds_ = b;
                    ++editorBoundsUpdateCount_;
                }
                return true;
            }
            case ControlMsgKind::SetEditorAttached:
            {
                SetEditorAttachedPayload p{};
                if (decodeSetEditorAttachedPayload(msg.payload, p))
                {
                    lastEditorAttached_ = (p.attached != 0u);
                    if (p.hostBounds.valid())
                        lastEditorBounds_ = p.hostBounds;
                }
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            }
            case ControlMsgKind::SetParam:
            {
                SetParamMsgPayload p{};
                if (msg.payload.size() >= sizeof(p))
                {
                    std::memcpy(&p, msg.payload.data(), sizeof(p));
                    if (auto* s = slot(idx); s != nullptr && p.paramId < kMaxSandboxParams)
                        s->paramValues[p.paramId] = p.normalizedValue;
                }
                pushReplyLocked(ControlMsgKind::Ack, idx, 0, {});
                return true;
            }
            case ControlMsgKind::Ping:
                pushReplyLocked(ControlMsgKind::Pong, 0u, 0, {});
                return true;
            case ControlMsgKind::Shutdown:
                alive_.store(false, std::memory_order_release);
                pushReplyLocked(ControlMsgKind::Ack, 0u, 0, {});
                return true;
            default:
                return true;
        }
    }

    bool recvControl(ControlMessage& out, int /*timeoutMs*/) override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (inboundQueue_.empty())
            return false;
        out = std::move(inboundQueue_.front());
        inboundQueue_.pop();
        return true;
    }

    bool pollControl(ControlMessage& out) override
    {
        return recvControl(out, 0);
    }

    // --- Deterministic fault / behavior injection helpers ---

    void injectTimeoutOnNextBlock(int blockCount = 1) noexcept
    {
        timeoutNextCount_.store(blockCount, std::memory_order_release);
    }

    void injectCrashNow(int32_t exitSignal = 11)
    {
        crashed_.store(true, std::memory_order_release);
        alive_.store(false, std::memory_order_release);
        exitStatus_.store(exitSignal, std::memory_order_release);
        std::lock_guard<std::mutex> lock(mutex_);
        lastError_ = "Injected crash (signal " + std::to_string(exitSignal) + ")";
        for (uint32_t i = 0; i < maxSlots_; ++i)
        {
            if (auto* s = slot(i))
            {
                std::atomic_ref<uint32_t>(s->state).store(
                    static_cast<uint32_t>(ShmSlotState::Crashed), std::memory_order_release);
            }
        }
    }

    void injectCrashOnNextAudio() noexcept
    {
        crashOnNextAudio_.store(true, std::memory_order_release);
    }

    void injectCrashOnNextGui() noexcept
    {
        std::lock_guard<std::mutex> lock(mutex_);
        crashOnNextGui_ = true;
    }

    void injectFailNextSpawn() noexcept
    {
        failNextSpawn_ = true;
    }

    void injectEditorClosed(uint32_t slotIndex)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        editorOpen_ = false;
        pushReplyLocked(ControlMsgKind::EditorClosed, slotIndex, 0, {});
    }

    void injectEditorAttachedChanged(uint32_t slotIndex, bool attached)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        lastEditorAttached_ = attached;
        EditorAttachedChangedPayload p{};
        p.attached = attached ? 1u : 0u;
        std::vector<uint8_t> bytes(sizeof(p));
        std::memcpy(bytes.data(), &p, sizeof(p));
        pushReplyLocked(ControlMsgKind::EditorAttachedChanged, slotIndex, 0, std::move(bytes));
    }

    void injectOpenEditorError(std::string errorMessage)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        openEditorError_ = std::move(errorMessage);
    }

    uint64_t lastRtTimeoutNs() const noexcept
    {
        return lastRtTimeoutNs_.load(std::memory_order_relaxed);
    }

    OpenEditorRequest lastOpenEditorRequest() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return lastOpenEditorRequest_;
    }

    EditorHostBounds lastEditorBounds() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return lastEditorBounds_;
    }

    bool lastEditorAttached() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return lastEditorAttached_;
    }

    int editorBoundsUpdateCount() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return editorBoundsUpdateCount_;
    }

    void setSimulatedLatency(int32_t samples, uint32_t slotIndex = 0u)
    {
        simulatedLatency_ = samples;
        std::lock_guard<std::mutex> lock(mutex_);
        if (slotIndex < slotLatency_.size())
            slotLatency_[slotIndex] = samples;
        if (auto* s = slot(slotIndex))
            s->reportedLatencySamples = samples;
    }

    void setPassthroughGain(float gain) noexcept { passthroughGain_ = gain; }

    void setProcessHook(ProcessHook hook) { processHook_ = std::move(hook); }

    bool isEditorOpen() const noexcept
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return editorOpen_;
    }

    std::vector<uint8_t> storedState(uint32_t slotIndex) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (slotIndex >= slotStates_.size())
            return {};
        return slotStates_[slotIndex];
    }

private:
    int32_t slotLatencyValue(uint32_t slotIndex) const noexcept
    {
        if (slotIndex >= maxSlots_)
            return simulatedLatency_;
        return simulatedLatency_;
    }

    void pushReplyLocked(ControlMsgKind kind,
                         uint32_t slotIndex,
                         int32_t statusCode,
                         std::vector<uint8_t> payload)
    {
        ControlMessage msg{};
        msg.header.magic = kPluginHostMagic;
        msg.header.protocolVersion = kPluginHostProtocolVersion;
        msg.header.kind = kind;
        msg.header.slotIndex = slotIndex;
        msg.header.statusCode = statusCode;
        msg.header.payloadBytes = static_cast<uint32_t>(payload.size());
        msg.payload = std::move(payload);
        inboundQueue_.push(std::move(msg));
    }

    uint32_t maxSlots_ = 0u;
    std::vector<uint8_t> shmStorage_;
    std::atomic<bool> alive_{false};
    std::atomic<bool> crashed_{false};
    std::atomic<int32_t> exitStatus_{0};
    std::atomic<int> timeoutNextCount_{0};
    std::atomic<bool> crashOnNextAudio_{false};
    std::atomic<uint64_t> lastRtTimeoutNs_{0ull};
    bool crashOnNextGui_ = false;
    bool failNextSpawn_ = false;
    bool editorOpen_ = false;
    int32_t simulatedLatency_ = 0;
    float passthroughGain_ = 1.0f;
    ProcessHook processHook_;

    mutable std::mutex mutex_;
    std::queue<ControlMessage> inboundQueue_;
    std::string lastError_;
    std::string openEditorError_;
    OpenEditorRequest lastOpenEditorRequest_{};
    EditorHostBounds lastEditorBounds_{};
    bool lastEditorAttached_ = true;
    int editorBoundsUpdateCount_ = 0;
    std::vector<PluginDescriptor> loadedSlots_;
    std::vector<bool> slotHasPlugin_;
    std::vector<std::vector<uint8_t>> slotStates_;
    std::vector<int32_t> slotLatency_;
};

} // namespace leeos
