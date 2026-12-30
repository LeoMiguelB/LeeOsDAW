#include "engine/OutOfProcessPluginNode.h"

#include <algorithm>
#include <cstring>

namespace leeos
{
namespace
{

void zeroStereo(float* left, float* right, int count) noexcept
{
    if (left != nullptr)
        std::fill_n(left, count, 0.0f);
    if (right != nullptr)
        std::fill_n(right, count, 0.0f);
}

std::string stringFromPayload(const std::vector<uint8_t>& payload)
{
    if (payload.empty())
        return {};
    return std::string(reinterpret_cast<const char*>(payload.data()), payload.size());
}

} // namespace

SandboxWorkerSession::SandboxWorkerSession(std::shared_ptr<IPluginHostTransport> transport,
                                           uint32_t maxSlots)
    : transport_(std::move(transport))
    , maxSlots_(std::clamp(maxSlots, 1u, kMaxSandboxSlotsPerWorker))
    , slotUsed_(maxSlots_, false)
{
    for (uint32_t i = 0; i < kMaxSandboxSlotsPerWorker; ++i)
    {
        editorClosed_[i].store(false, std::memory_order_relaxed);
        pendingAttached_[i].store(true, std::memory_order_relaxed);
        hasPendingAttached_[i].store(false, std::memory_order_relaxed);
        pendingLatency_[i].store(0, std::memory_order_relaxed);
        hasPendingLatency_[i].store(false, std::memory_order_relaxed);
    }
}

SandboxWorkerSession::~SandboxWorkerSession()
{
    if (transport_)
        transport_->terminate();
}

int SandboxWorkerSession::allocateSlot()
{
    std::lock_guard<std::mutex> lock(slotMutex_);
    for (uint32_t i = 0; i < maxSlots_; ++i)
    {
        if (!slotUsed_[i])
        {
            slotUsed_[i] = true;
            editorClosed_[i].store(false, std::memory_order_relaxed);
            hasPendingAttached_[i].store(false, std::memory_order_relaxed);
            hasPendingLatency_[i].store(false, std::memory_order_relaxed);
            return static_cast<int>(i);
        }
    }
    return -1;
}

void SandboxWorkerSession::releaseSlot(uint32_t slotIndex)
{
    std::lock_guard<std::mutex> lock(slotMutex_);
    if (slotIndex < slotUsed_.size())
        slotUsed_[slotIndex] = false;
}

bool SandboxWorkerSession::hasFreeSlot() const noexcept
{
    std::lock_guard<std::mutex> lock(slotMutex_);
    for (bool used : slotUsed_)
    {
        if (!used)
            return true;
    }
    return false;
}

size_t SandboxWorkerSession::activeSlotCount() const noexcept
{
    std::lock_guard<std::mutex> lock(slotMutex_);
    size_t count = 0u;
    for (bool used : slotUsed_)
    {
        if (used)
            ++count;
    }
    return count;
}

void SandboxWorkerSession::handleUnsolicitedLocked(const ControlMessage& msg)
{
    const uint32_t idx = msg.header.slotIndex;
    if (msg.header.kind == ControlMsgKind::EditorClosed && idx < kMaxSandboxSlotsPerWorker)
    {
        editorClosed_[idx].store(true, std::memory_order_release);
    }
    else if (msg.header.kind == ControlMsgKind::EditorAttachedChanged &&
             idx < kMaxSandboxSlotsPerWorker &&
             msg.payload.size() >= sizeof(EditorAttachedChangedPayload))
    {
        EditorAttachedChangedPayload p{};
        std::memcpy(&p, msg.payload.data(), sizeof(p));
        pendingAttached_[idx].store(p.attached != 0u, std::memory_order_release);
        hasPendingAttached_[idx].store(true, std::memory_order_release);
    }
    else if (msg.header.kind == ControlMsgKind::LatencyChanged &&
             idx < kMaxSandboxSlotsPerWorker &&
             msg.payload.size() >= sizeof(LatencyChangedPayload))
    {
        LatencyChangedPayload p{};
        std::memcpy(&p, msg.payload.data(), sizeof(p));
        pendingLatency_[idx].store(p.latencySamples, std::memory_order_release);
        hasPendingLatency_[idx].store(true, std::memory_order_release);
    }
    else if (msg.header.kind == ControlMsgKind::WorkerError)
    {
        setLastError(stringFromPayload(msg.payload));
    }
}

bool SandboxWorkerSession::sendControlOnly(const ControlMessage& req)
{
    if (!transport_)
        return false;
    std::lock_guard<std::mutex> lock(controlMutex_);
    return transport_->sendControl(req);
}

bool SandboxWorkerSession::sendAndWaitReply(const ControlMessage& req,
                                            ControlMsgKind expectedReply,
                                            ControlMessage& outReply,
                                            int timeoutMs)
{
    if (!transport_)
        return false;

    std::lock_guard<std::mutex> lock(controlMutex_);
    if (!transport_->sendControl(req))
    {
        setLastError(transport_->lastError());
        return false;
    }

    // Drain any queued unsolicited events while waiting for the matching reply.
    for (int attempts = 0; attempts < 64; ++attempts)
    {
        ControlMessage msg{};
        if (!transport_->recvControl(msg, timeoutMs))
        {
            setLastError(transport_->lastError().empty()
                             ? "Timed out waiting for plugin worker reply"
                             : transport_->lastError());
            return false;
        }
        if (msg.header.kind == expectedReply && msg.header.slotIndex == req.header.slotIndex)
        {
            outReply = std::move(msg);
            return true;
        }
        handleUnsolicitedLocked(msg);
    }

    setLastError("Too many unsolicited messages while awaiting worker reply");
    return false;
}

void SandboxWorkerSession::drainUnsolicited()
{
    if (!transport_)
        return;
    std::lock_guard<std::mutex> lock(controlMutex_);
    ControlMessage msg{};
    for (int i = 0; i < 64 && transport_->pollControl(msg); ++i)
        handleUnsolicitedLocked(msg);
}

bool SandboxWorkerSession::takeEditorClosed(uint32_t slotIndex) noexcept
{
    if (slotIndex >= kMaxSandboxSlotsPerWorker)
        return false;
    return editorClosed_[slotIndex].exchange(false, std::memory_order_acq_rel);
}

bool SandboxWorkerSession::takeEditorAttachedChanged(uint32_t slotIndex, bool& outAttached) noexcept
{
    if (slotIndex >= kMaxSandboxSlotsPerWorker)
        return false;
    if (!hasPendingAttached_[slotIndex].exchange(false, std::memory_order_acq_rel))
        return false;
    outAttached = pendingAttached_[slotIndex].load(std::memory_order_acquire);
    return true;
}

bool SandboxWorkerSession::takeLatencyUpdate(uint32_t slotIndex, int32_t& outLatency) noexcept
{
    if (slotIndex >= kMaxSandboxSlotsPerWorker)
        return false;
    if (!hasPendingLatency_[slotIndex].exchange(false, std::memory_order_acq_rel))
        return false;
    outLatency = pendingLatency_[slotIndex].load(std::memory_order_acquire);
    return true;
}

std::string SandboxWorkerSession::lastError() const
{
    std::lock_guard<std::mutex> lock(errorMutex_);
    return lastError_;
}

void SandboxWorkerSession::setLastError(std::string err)
{
    std::lock_guard<std::mutex> lock(errorMutex_);
    lastError_ = std::move(err);
}

OutOfProcessPluginNode::OutOfProcessPluginNode(PluginDescriptor desc,
                                               std::shared_ptr<SandboxWorkerSession> session,
                                               uint32_t slotIndex)
    : descriptor_(std::move(desc))
    , session_(std::move(session))
    , slotIndex_(slotIndex)
    , logger_(&Logger::instance())
{
    if (session_)
        rtTransport_.store(&session_->transport(), std::memory_order_release);

    for (uint32_t i = 0; i < kMaxSandboxParams; ++i)
    {
        paramIds_[i].store(i, std::memory_order_relaxed);
        paramValues_[i].store(0.0f, std::memory_order_relaxed);
        paramDirty_[i].store(0u, std::memory_order_relaxed);
    }
}

OutOfProcessPluginNode::~OutOfProcessPluginNode()
{
    unloadRemote();
}

std::shared_ptr<SandboxWorkerSession> OutOfProcessPluginNode::session() const noexcept
{
    std::lock_guard<std::mutex> lock(sessionMutex_);
    return session_;
}

bool OutOfProcessPluginNode::loadRemote(double sampleRate, int maxBlockSize, std::string& outError)
{
    return loadIntoCurrentSession(sampleRate, maxBlockSize, {}, outError);
}

bool OutOfProcessPluginNode::loadIntoCurrentSession(double sampleRate,
                                                    int maxBlockSize,
                                                    const std::vector<uint8_t>& restoreState,
                                                    std::string& outError)
{
    auto sess = session();
    if (!sess)
    {
        outError = "No sandbox worker session attached";
        markCrashed(outError);
        return false;
    }

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int bs = std::clamp(maxBlockSize, 16, kDefaultMaxBlockSize);
    sampleRate_.store(sr, std::memory_order_relaxed);
    maxBlockSize_.store(bs, std::memory_order_relaxed);
    liveRtTimeoutNs_.store(computeLiveRtTimeoutNs(sr, bs), std::memory_order_relaxed);

    ControlMessage loadReq{};
    loadReq.header.kind = ControlMsgKind::LoadPlugin;
    loadReq.header.slotIndex = slotIdx;
    loadReq.payload = encodeLoadPluginPayload(descriptor_);

    ControlMessage loadReply{};
    if (!sess->sendAndWaitReply(loadReq, ControlMsgKind::LoadPluginReply, loadReply, 15000))
    {
        outError = sess->lastError().empty() ? "Worker failed during LoadPlugin" : sess->lastError();
        markCrashed(outError);
        return false;
    }

    if (loadReply.header.statusCode != 0)
    {
        outError = stringFromPayload(loadReply.payload);
        if (outError.empty())
            outError = "Worker rejected LoadPlugin (status " + std::to_string(loadReply.header.statusCode) + ")";
        markCrashed(outError);
        return false;
    }

    if (loadReply.payload.size() >= sizeof(LoadPluginReplyPayload))
    {
        LoadPluginReplyPayload info{};
        std::memcpy(&info, loadReply.payload.data(), sizeof(info));
        latencySamples_.store(std::max(0, info.latencySamples), std::memory_order_release);
        paramCount_.store(std::min(info.paramCount, kMaxSandboxParams), std::memory_order_release);
        hasEditor_.store(info.hasEditor != 0u, std::memory_order_release);
    }

    // Prepare worker slot for RT audio processing.
    ControlMessage prepReq{};
    prepReq.header.kind = ControlMsgKind::Prepare;
    prepReq.header.slotIndex = slotIdx;
    PrepareMsgPayload prepPayload{};
    prepPayload.sampleRate = sampleRate_.load(std::memory_order_relaxed);
    prepPayload.maxBlockSize = maxBlockSize_.load(std::memory_order_relaxed);
    appendPod(prepReq.payload, &prepPayload, sizeof(prepPayload));

    ControlMessage ack{};
    if (!sess->sendAndWaitReply(prepReq, ControlMsgKind::Ack, ack, 5000) || ack.header.statusCode != 0)
    {
        outError = sess->lastError().empty() ? "Worker failed during Prepare" : sess->lastError();
        markCrashed(outError);
        return false;
    }

    // Restore cached state if reloading after a crash.
    if (!restoreState.empty())
    {
        ControlMessage stateReq{};
        stateReq.header.kind = ControlMsgKind::LoadState;
        stateReq.header.slotIndex = slotIdx;
        stateReq.payload = restoreState;
        ControlMessage stateAck{};
        if (!sess->sendAndWaitReply(stateReq, ControlMsgKind::Ack, stateAck, 10000))
        {
            outError = sess->lastError().empty() ? "Worker failed during LoadState" : sess->lastError();
            markCrashed(outError);
            return false;
        }
    }

    // Fetch parameter metadata and sync initial normalized mirror.
    ControlMessage paramReq{};
    paramReq.header.kind = ControlMsgKind::GetParamInfos;
    paramReq.header.slotIndex = slotIdx;
    ControlMessage paramReply{};
    if (sess->sendAndWaitReply(paramReq, ControlMsgKind::GetParamInfosReply, paramReply, 5000) &&
        paramReply.header.statusCode == 0)
    {
        std::vector<PluginParamInfo> infos;
        if (decodeParamInfosPayload(paramReply.payload, infos))
        {
            const uint32_t count = static_cast<uint32_t>(std::min(infos.size(), size_t{kMaxSandboxParams}));
            for (uint32_t i = 0; i < count; ++i)
            {
                paramIds_[i].store(infos[i].id, std::memory_order_relaxed);
                paramValues_[i].store(infos[i].currentNormalized, std::memory_order_relaxed);
                paramDirty_[i].store(0u, std::memory_order_relaxed);
            }
            if (auto* s = sess->transport().slot(slotIdx))
            {
                s->paramCount = count;
                for (uint32_t i = 0; i < count; ++i)
                {
                    s->paramIds[i] = infos[i].id;
                    s->paramValues[i] = infos[i].currentNormalized;
                    s->paramDirty[i] = 0u;
                }
            }
            std::lock_guard<std::mutex> lock(metaMutex_);
            paramInfos_ = std::move(infos);
            paramCount_.store(count, std::memory_order_release);
        }
    }

    // Cache initial valid state bytes if we are not restoring an already known snapshot.
    if (restoreState.empty())
        refreshStateCache();

    consecutiveTimeouts_.store(0, std::memory_order_release);
    needsReset_.store(false, std::memory_order_release);
    if (auto* s = sess->transport().slot(slotIdx))
    {
        s->sampleRate = sampleRate_.load(std::memory_order_relaxed);
        s->maxBlockSize = maxBlockSize_.load(std::memory_order_relaxed);
        s->reportedLatencySamples = latencySamples_.load(std::memory_order_relaxed);
        std::atomic_ref<uint32_t>(s->state).store(
            static_cast<uint32_t>(ShmSlotState::Ready), std::memory_order_release);
    }

    {
        std::lock_guard<std::mutex> lock(metaMutex_);
        lastCrashReason_.clear();
    }
    rtTransport_.store(&sess->transport(), std::memory_order_release);
    health_.store(PluginHealthState::Healthy, std::memory_order_release);
    return true;
}

void OutOfProcessPluginNode::unloadRemote()
{
    std::shared_ptr<SandboxWorkerSession> sess;
    {
        std::lock_guard<std::mutex> lock(sessionMutex_);
        sess = std::move(session_);
    }
    rtTransport_.store(nullptr, std::memory_order_release);

    if (!sess)
        return;

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    if (sess->transport().isProcessAlive())
    {
        if (editorOpen_.exchange(false, std::memory_order_acq_rel))
        {
            ControlMessage closeReq{};
            closeReq.header.kind = ControlMsgKind::CloseEditor;
            closeReq.header.slotIndex = slotIdx;
            (void)sess->sendControlOnly(closeReq);
        }

        ControlMessage unloadReq{};
        unloadReq.header.kind = ControlMsgKind::UnloadPlugin;
        unloadReq.header.slotIndex = slotIdx;
        ControlMessage ack{};
        (void)sess->sendAndWaitReply(unloadReq, ControlMsgKind::Ack, ack, 1000);
    }
    sess->releaseSlot(slotIdx);
}

bool OutOfProcessPluginNode::rebindWorker(std::shared_ptr<SandboxWorkerSession> newSession,
                                          uint32_t newSlotIndex,
                                          double sampleRate,
                                          int maxBlockSize,
                                          std::string& outError)
{
    health_.store(PluginHealthState::Reloading, std::memory_order_release);
    editorOpen_.store(false, std::memory_order_release);

    const std::vector<uint8_t> saved = cachedStateBytes();

    std::shared_ptr<SandboxWorkerSession> oldSession;
    const uint32_t oldSlot = slotIndex_.load(std::memory_order_acquire);
    {
        std::lock_guard<std::mutex> lock(sessionMutex_);
        oldSession = std::move(session_);
        session_ = std::move(newSession);
        slotIndex_.store(newSlotIndex, std::memory_order_release);
        rtTransport_.store(session_ ? &session_->transport() : nullptr, std::memory_order_release);
    }
    if (oldSession)
    {
        if (oldSession->transport().isProcessAlive())
        {
            ControlMessage unloadReq{};
            unloadReq.header.kind = ControlMsgKind::UnloadPlugin;
            unloadReq.header.slotIndex = oldSlot;
            ControlMessage ack{};
            (void)oldSession->sendAndWaitReply(unloadReq, ControlMsgKind::Ack, ack, 500);
        }
        oldSession->releaseSlot(oldSlot);
    }

    if (!loadIntoCurrentSession(sampleRate, maxBlockSize, saved, outError))
        return false;

    if (!saved.empty())
        setCachedStateBytes(saved);
    return true;
}

void OutOfProcessPluginNode::refreshStateCache()
{
    if (health_.load(std::memory_order_acquire) != PluginHealthState::Healthy)
        return;
    auto sess = session();
    if (!sess || !sess->transport().isProcessAlive())
        return;

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    ControlMessage req{};
    req.header.kind = ControlMsgKind::SaveState;
    req.header.slotIndex = slotIdx;
    ControlMessage reply{};
    if (sess->sendAndWaitReply(req, ControlMsgKind::SaveStateReply, reply, 5000) &&
        reply.header.statusCode == 0 && !reply.payload.empty())
    {
        std::lock_guard<std::mutex> lock(metaMutex_);
        lastKnownStateBytes_ = std::move(reply.payload);
    }
}

void OutOfProcessPluginNode::markCrashed(std::string reason)
{
    editorOpen_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(metaMutex_);
        lastCrashReason_ = std::move(reason);
    }
    health_.store(PluginHealthState::Crashed, std::memory_order_release);
}

std::vector<uint8_t> OutOfProcessPluginNode::cachedStateBytes() const
{
    std::lock_guard<std::mutex> lock(metaMutex_);
    return lastKnownStateBytes_;
}

void OutOfProcessPluginNode::setCachedStateBytes(std::vector<uint8_t> bytes)
{
    std::lock_guard<std::mutex> lock(metaMutex_);
    lastKnownStateBytes_ = std::move(bytes);
}

const PluginDescriptor& OutOfProcessPluginNode::descriptor() const noexcept
{
    return descriptor_;
}

uint64_t OutOfProcessPluginNode::effectiveLiveRtTimeoutNs() const noexcept
{
    const uint64_t overrideNs = testRtTimeoutOverrideNs_.load(std::memory_order_relaxed);
    if (overrideNs > 0ull)
        return overrideNs;
    return liveRtTimeoutNs_.load(std::memory_order_relaxed);
}

void OutOfProcessPluginNode::setLiveRtTimeoutOverrideNsForTest(uint64_t overrideNs) noexcept
{
    testRtTimeoutOverrideNs_.store(overrideNs, std::memory_order_relaxed);
}

void OutOfProcessPluginNode::prepare(double sampleRate, int maxBlockSize)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int bs = std::clamp(maxBlockSize, 16, kDefaultMaxBlockSize);
    sampleRate_.store(sr, std::memory_order_relaxed);
    maxBlockSize_.store(bs, std::memory_order_relaxed);
    liveRtTimeoutNs_.store(computeLiveRtTimeoutNs(sr, bs), std::memory_order_relaxed);

    auto sess = session();
    if (!sess || health_.load(std::memory_order_acquire) != PluginHealthState::Healthy)
        return;
    if (!sess->transport().isProcessAlive())
    {
        markCrashed("Plugin worker exited before Prepare");
        return;
    }

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    ControlMessage req{};
    req.header.kind = ControlMsgKind::Prepare;
    req.header.slotIndex = slotIdx;
    PrepareMsgPayload payload{};
    payload.sampleRate = sr;
    payload.maxBlockSize = bs;
    appendPod(req.payload, &payload, sizeof(payload));

    ControlMessage ack{};
    if (!sess->sendAndWaitReply(req, ControlMsgKind::Ack, ack, 5000))
        markCrashed(sess->lastError().empty() ? "Worker failed during Prepare" : sess->lastError());
}

void OutOfProcessPluginNode::reset() noexcept
{
    needsReset_.store(true, std::memory_order_release);
}

void OutOfProcessPluginNode::processBlock(float* left,
                                          float* right,
                                          int numSamples,
                                          const PluginEventSlice& events) noexcept
{
    if (numSamples <= 0 || left == nullptr || right == nullptr)
        return;

    if (bypassed_.load(std::memory_order_relaxed))
    {
        if (descriptor_.isInstrument)
            zeroStereo(left, right, numSamples);
        return;
    }

    IPluginHostTransport* transport = rtTransport_.load(std::memory_order_acquire);
    if (transport == nullptr || health_.load(std::memory_order_acquire) != PluginHealthState::Healthy)
    {
        zeroStereo(left, right, numSamples);
        return;
    }

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    ShmSlotHeader* s = transport->slot(slotIdx);
    if (s == nullptr)
    {
        zeroStereo(left, right, numSamples);
        return;
    }

    const bool offline = offlineBounceMode_.load(std::memory_order_relaxed);
    const uint64_t timeoutNs = offline ? kOfflineRtTimeoutNs : effectiveLiveRtTimeoutNs();
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const int maxBlock = maxBlockSize_.load(std::memory_order_relaxed);
    const uint32_t numParams = paramCount_.load(std::memory_order_relaxed);

    int offset = 0;
    while (offset < numSamples)
    {
        const int chunk = std::min(numSamples - offset, kDefaultMaxBlockSize);

        s->sampleRate = sr;
        s->maxBlockSize = maxBlock;
        s->numSamples = chunk;
        s->bypassed = 0u;
        s->needsReset = needsReset_.exchange(false, std::memory_order_acq_rel) ? 1u : 0u;

        std::memcpy(s->audioL, left + offset, static_cast<size_t>(chunk) * sizeof(float));
        std::memcpy(s->audioR, right + offset, static_cast<size_t>(chunk) * sizeof(float));

        if (events.sidechainL != nullptr && events.sidechainR != nullptr)
        {
            s->hasSidechain = 1u;
            std::memcpy(s->sidechainL, events.sidechainL + offset, static_cast<size_t>(chunk) * sizeof(float));
            std::memcpy(s->sidechainR, events.sidechainR + offset, static_cast<size_t>(chunk) * sizeof(float));
        }
        else
        {
            s->hasSidechain = 0u;
        }

        int outEventCount = 0;
        if (events.events != nullptr && events.count > 0)
        {
            for (int i = 0; i < events.count && outEventCount < static_cast<int>(kMaxSandboxEvents); ++i)
            {
                const PluginEvent& ev = events.events[i];
                if (ev.sampleOffset >= offset && ev.sampleOffset < offset + chunk)
                {
                    PluginEvent copy = ev;
                    copy.sampleOffset -= offset;
                    s->events[outEventCount++] = copy;
                }
            }
        }
        s->eventCount = outEventCount;

        for (uint32_t p = 0; p < numParams && p < kMaxSandboxParams; ++p)
        {
            if (paramDirty_[p].exchange(0u, std::memory_order_acq_rel) != 0u)
            {
                s->paramIds[p] = paramIds_[p].load(std::memory_order_relaxed);
                s->paramValues[p] = paramValues_[p].load(std::memory_order_relaxed);
                s->paramDirty[p] = 1u;
            }
        }

        uint32_t reqSeq = seqCounter_.fetch_add(1u, std::memory_order_relaxed) + 1u;
        if (reqSeq == 0u)
            reqSeq = seqCounter_.fetch_add(1u, std::memory_order_relaxed) + 1u;

        const RtWaitStatus status = transport->signalAndWaitRt(slotIdx, reqSeq, timeoutNs);
        if (status == RtWaitStatus::Ok)
        {
            consecutiveTimeouts_.store(0, std::memory_order_relaxed);
            std::memcpy(left + offset, s->audioL, static_cast<size_t>(chunk) * sizeof(float));
            std::memcpy(right + offset, s->audioR, static_cast<size_t>(chunk) * sizeof(float));
            latencySamples_.store(
                std::max(0, std::atomic_ref<int32_t>(s->reportedLatencySamples).load(std::memory_order_acquire)),
                std::memory_order_release);
        }
        else if (status == RtWaitStatus::Timeout)
        {
            zeroStereo(left + offset, right + offset, numSamples - offset);
            if (logger_ != nullptr)
            {
                logger_->pushRtEvent(RtDiagEvent{
                    RtDiagKind::PluginWorkerTimeout,
                    static_cast<int32_t>(slotIdx),
                    static_cast<int32_t>(timeoutNs / 1000ull)
                });
            }
            const int streak = consecutiveTimeouts_.fetch_add(1, std::memory_order_acq_rel) + 1;
            if (offline || streak >= kMaxConsecutiveRtTimeouts)
            {
                health_.store(PluginHealthState::Crashed, std::memory_order_release);
                if (logger_ != nullptr)
                {
                    logger_->pushRtEvent(RtDiagEvent{
                        RtDiagKind::PluginWorkerCrashed,
                        static_cast<int32_t>(slotIdx),
                        -2 // timeout threshold exceeded
                    });
                }
            }
            return;
        }
        else // RtWaitStatus::Crashed
        {
            zeroStereo(left + offset, right + offset, numSamples - offset);
            const PluginHealthState prev =
                health_.exchange(PluginHealthState::Crashed, std::memory_order_acq_rel);
            if (prev == PluginHealthState::Healthy && logger_ != nullptr)
            {
                logger_->pushRtEvent(RtDiagEvent{
                    RtDiagKind::PluginWorkerCrashed,
                    static_cast<int32_t>(slotIdx),
                    transport->lastExitStatus()
                });
            }
            return;
        }

        offset += chunk;
    }
}

int OutOfProcessPluginNode::ownLatencySamples() const noexcept
{
    return latencySamples_.load(std::memory_order_acquire);
}

bool OutOfProcessPluginNode::isBypassed() const noexcept
{
    return bypassed_.load(std::memory_order_relaxed);
}

void OutOfProcessPluginNode::setBypassed(bool bypassed) noexcept
{
    bypassed_.store(bypassed, std::memory_order_relaxed);
}

int OutOfProcessPluginNode::paramCount() const noexcept
{
    return static_cast<int>(paramCount_.load(std::memory_order_acquire));
}

PluginParamInfo OutOfProcessPluginNode::paramInfo(int index) const
{
    if (index < 0)
        return {};
    std::lock_guard<std::mutex> lock(metaMutex_);
    if (static_cast<size_t>(index) >= paramInfos_.size())
        return {};
    PluginParamInfo info = paramInfos_[static_cast<size_t>(index)];
    if (static_cast<uint32_t>(index) < kMaxSandboxParams)
        info.currentNormalized = paramValues_[static_cast<uint32_t>(index)].load(std::memory_order_relaxed);
    return info;
}

int OutOfProcessPluginNode::findParamSlot(uint32_t paramId) const noexcept
{
    const uint32_t count = std::min(paramCount_.load(std::memory_order_acquire), kMaxSandboxParams);
    if (paramId < count && paramIds_[paramId].load(std::memory_order_relaxed) == paramId)
        return static_cast<int>(paramId);
    for (uint32_t i = 0; i < count; ++i)
    {
        if (paramIds_[i].load(std::memory_order_relaxed) == paramId)
            return static_cast<int>(i);
    }
    return -1;
}

void OutOfProcessPluginNode::setParamNormalized(uint32_t paramId, float normalizedValue) noexcept
{
    const float clamped = std::clamp(normalizedValue, 0.0f, 1.0f);
    const int slot = findParamSlot(paramId);
    if (slot >= 0)
    {
        const auto idx = static_cast<uint32_t>(slot);
        paramValues_[idx].store(clamped, std::memory_order_relaxed);
        paramDirty_[idx].store(1u, std::memory_order_release);
    }
}

float OutOfProcessPluginNode::getParamNormalized(uint32_t paramId) const noexcept
{
    const int slot = findParamSlot(paramId);
    if (slot >= 0)
        return paramValues_[static_cast<uint32_t>(slot)].load(std::memory_order_relaxed);
    return 0.0f;
}

std::vector<uint8_t> OutOfProcessPluginNode::saveStateBytes() const
{
    if (health_.load(std::memory_order_acquire) == PluginHealthState::Healthy)
    {
        auto sess = session();
        if (sess && sess->transport().isProcessAlive())
        {
            const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
            ControlMessage req{};
            req.header.kind = ControlMsgKind::SaveState;
            req.header.slotIndex = slotIdx;
            ControlMessage reply{};
            if (sess->sendAndWaitReply(req, ControlMsgKind::SaveStateReply, reply, 5000) &&
                reply.header.statusCode == 0)
            {
                if (!reply.payload.empty())
                {
                    std::lock_guard<std::mutex> lock(metaMutex_);
                    const_cast<OutOfProcessPluginNode*>(this)->lastKnownStateBytes_ = reply.payload;
                }
                return reply.payload;
            }
        }
    }
    return cachedStateBytes();
}

bool OutOfProcessPluginNode::loadStateBytes(const std::vector<uint8_t>& bytes)
{
    if (bytes.empty())
        return false;

    setCachedStateBytes(bytes);

    auto sess = session();
    if (!sess || health_.load(std::memory_order_acquire) != PluginHealthState::Healthy ||
        !sess->transport().isProcessAlive())
    {
        return false;
    }

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    ControlMessage req{};
    req.header.kind = ControlMsgKind::LoadState;
    req.header.slotIndex = slotIdx;
    req.payload = bytes;
    ControlMessage ack{};
    if (!sess->sendAndWaitReply(req, ControlMsgKind::Ack, ack, 10000) || ack.header.statusCode != 0)
        return false;
    return true;
}

bool OutOfProcessPluginNode::hasEditor() const noexcept
{
    return hasEditor_.load(std::memory_order_acquire);
}

std::string OutOfProcessPluginNode::lastEditorError() const
{
    std::lock_guard<std::mutex> lock(metaMutex_);
    return lastEditorError_;
}

bool OutOfProcessPluginNode::openExternalEditor(const std::string& title,
                                                const EditorHostBounds& hostBounds,
                                                bool attached,
                                                uint64_t parentWindowHandle)
{
    auto recordEditorError = [this](const std::string& msg) {
        {
            std::lock_guard<std::mutex> lock(metaMutex_);
            lastEditorError_ = msg;
        }
        if (logger_ != nullptr)
            logger_->logError("plugin", "OpenEditor failed (" + descriptor_.name + "): " + msg);
    };

    {
        std::lock_guard<std::mutex> lock(metaMutex_);
        lastEditorError_.clear();
    }

    auto sess = session();
    if (!sess)
    {
        recordEditorError("No sandbox worker session attached");
        return false;
    }
    if (health_.load(std::memory_order_acquire) != PluginHealthState::Healthy)
    {
        const std::string reason = lastCrashReason();
        recordEditorError(reason.empty() ? "Plugin worker is not healthy" : reason);
        return false;
    }

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    OpenEditorRequest openReq{};
    openReq.title = title;
    openReq.hostBounds = hostBounds;
    openReq.parentWindowHandle = parentWindowHandle;
    openReq.attached = attached;

    ControlMessage req{};
    req.header.kind = ControlMsgKind::OpenEditor;
    req.header.slotIndex = slotIdx;
    req.payload = encodeOpenEditorPayload(openReq);

    ControlMessage ack{};
    if (!sess->sendAndWaitReply(req, ControlMsgKind::Ack, ack, 5000))
    {
        std::string err = sess->lastError().empty()
                              ? "Timed out waiting for plugin worker OpenEditor Ack"
                              : sess->lastError();
        if (!sess->transport().isProcessAlive())
        {
            err = sess->lastError().empty()
                      ? "Plugin worker crashed while opening editor"
                      : sess->lastError();
            markCrashed(err);
        }
        recordEditorError(err);
        return false;
    }

    if (ack.header.statusCode != 0)
    {
        std::string err = stringFromPayload(ack.payload);
        if (err.empty())
            err = "Worker rejected OpenEditor (status " + std::to_string(ack.header.statusCode) + ")";
        if (!sess->transport().isProcessAlive())
            markCrashed(err);
        recordEditorError(err);
        return false;
    }

    editorOpen_.store(true, std::memory_order_release);
    return true;
}

void OutOfProcessPluginNode::closeExternalEditor()
{
    if (!editorOpen_.exchange(false, std::memory_order_acq_rel))
        return;

    refreshStateCache();

    auto sess = session();
    if (!sess || !sess->transport().isProcessAlive())
        return;

    ControlMessage req{};
    req.header.kind = ControlMsgKind::CloseEditor;
    req.header.slotIndex = slotIndex_.load(std::memory_order_acquire);
    ControlMessage ack{};
    (void)sess->sendAndWaitReply(req, ControlMsgKind::Ack, ack, 2000);
}

bool OutOfProcessPluginNode::setExternalEditorBounds(const EditorHostBounds& hostBounds)
{
    if (!editorOpen_.load(std::memory_order_acquire) || !hostBounds.valid())
        return false;

    auto sess = session();
    if (!sess || health_.load(std::memory_order_acquire) != PluginHealthState::Healthy ||
        !sess->transport().isProcessAlive())
    {
        return false;
    }

    ControlMessage req{};
    req.header.kind = ControlMsgKind::SetEditorBounds;
    req.header.slotIndex = slotIndex_.load(std::memory_order_acquire);
    req.payload = encodeSetEditorBoundsPayload(hostBounds);
    return sess->sendControlOnly(req);
}

bool OutOfProcessPluginNode::setExternalEditorAttached(bool attached,
                                                       const EditorHostBounds& hostBounds,
                                                       uint64_t parentWindowHandle)
{
    if (!editorOpen_.load(std::memory_order_acquire))
        return false;

    auto sess = session();
    if (!sess || health_.load(std::memory_order_acquire) != PluginHealthState::Healthy ||
        !sess->transport().isProcessAlive())
    {
        return false;
    }

    SetEditorAttachedPayload p{};
    p.hostBounds = hostBounds;
    p.parentWindowHandle = parentWindowHandle;
    p.attached = attached ? 1u : 0u;

    ControlMessage req{};
    req.header.kind = ControlMsgKind::SetEditorAttached;
    req.header.slotIndex = slotIndex_.load(std::memory_order_acquire);
    req.payload = encodeSetEditorAttachedPayload(p);
    ControlMessage ack{};
    return sess->sendAndWaitReply(req, ControlMsgKind::Ack, ack, 2000) && ack.header.statusCode == 0;
}

bool OutOfProcessPluginNode::pollExternalEditorClosed()
{
    auto sess = session();
    if (!sess)
        return false;
    sess->drainUnsolicited();

    const uint32_t slotIdx = slotIndex_.load(std::memory_order_acquire);
    int32_t newLatency = 0;
    if (sess->takeLatencyUpdate(slotIdx, newLatency))
        latencySamples_.store(std::max(0, newLatency), std::memory_order_release);

    if (sess->takeEditorClosed(slotIdx))
    {
        editorOpen_.store(false, std::memory_order_release);
        refreshStateCache();
        return true;
    }
    return false;
}

bool OutOfProcessPluginNode::pollExternalEditorAttachedChanged(bool& outAttached)
{
    auto sess = session();
    if (!sess)
        return false;
    sess->drainUnsolicited();
    return sess->takeEditorAttachedChanged(slotIndex_.load(std::memory_order_acquire), outAttached);
}

void OutOfProcessPluginNode::setOfflineBounceMode(bool offline) noexcept
{
    offlineBounceMode_.store(offline, std::memory_order_release);
}

PluginHealthState OutOfProcessPluginNode::healthState() const noexcept
{
    return health_.load(std::memory_order_acquire);
}

std::string OutOfProcessPluginNode::lastCrashReason() const
{
    std::lock_guard<std::mutex> lock(metaMutex_);
    return lastCrashReason_;
}

} // namespace leeos
