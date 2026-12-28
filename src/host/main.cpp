#include "engine/ClapPluginHost.h"
#include "engine/JucePluginHost.h"
#include "engine/PluginHostProtocol.h"
#include "engine/TestPluginNode.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <linux/futex.h>
#include <memory>
#include <mutex>
#include <poll.h>
#include <pthread.h>
#include <string>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{

using namespace leeos;

int futexWaitBitsetShared(uint32_t* addr,
                          uint32_t expected,
                          const struct timespec* absDeadline) noexcept
{
    return static_cast<int>(::syscall(SYS_futex,
                                      addr,
                                      FUTEX_WAIT_BITSET,
                                      expected,
                                      absDeadline,
                                      nullptr,
                                      FUTEX_BITSET_MATCH_ANY));
}

int futexWakeShared(uint32_t* addr, int numWaiters) noexcept
{
    return static_cast<int>(::syscall(SYS_futex,
                                      addr,
                                      FUTEX_WAKE,
                                      numWaiters,
                                      nullptr,
                                      nullptr,
                                      0));
}

struct timespec computeAbsDeadline(uint64_t timeoutNs) noexcept
{
    struct timespec ts{};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    const uint64_t totalNs = static_cast<uint64_t>(ts.tv_nsec) + timeoutNs;
    ts.tv_sec += static_cast<time_t>(totalNs / 1'000'000'000ull);
    ts.tv_nsec = static_cast<long>(totalNs % 1'000'000'000ull);
    return ts;
}

bool writeAllFd(int fd, const void* data, size_t len) noexcept
{
    const auto* ptr = reinterpret_cast<const uint8_t*>(data);
    size_t written = 0u;
    while (written < len)
    {
        const ssize_t n = ::send(fd, ptr + written, len - written, MSG_NOSIGNAL);
        if (n > 0)
        {
            written += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        return false;
    }
    return true;
}

bool readAllFd(int fd, void* data, size_t len) noexcept
{
    auto* ptr = reinterpret_cast<uint8_t*>(data);
    size_t got = 0u;
    while (got < len)
    {
        const ssize_t n = ::recv(fd, ptr + got, len - got, 0);
        if (n > 0)
        {
            got += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        return false;
    }
    return true;
}

int recvShmFd(int sockFd) noexcept
{
    char marker = 0;
    struct iovec iov{};
    iov.iov_base = &marker;
    iov.iov_len = 1u;

    alignas(struct cmsghdr) char cmsgBuf[CMSG_SPACE(sizeof(int))] = {};
    struct msghdr msg{};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cmsgBuf;
    msg.msg_controllen = sizeof(cmsgBuf);

    while (true)
    {
        const ssize_t n = ::recvmsg(sockFd, &msg, MSG_CMSG_CLOEXEC);
        if (n == 1)
            break;
        if (n < 0 && errno == EINTR)
            continue;
        return -1;
    }

    for (struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr; cmsg = CMSG_NXTHDR(&msg, cmsg))
    {
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS)
        {
            int fd = -1;
            std::memcpy(&fd, CMSG_DATA(cmsg), sizeof(fd));
            return fd;
        }
    }
    return -1;
}

void triggerDeliberateCrash() noexcept
{
    volatile int* bad = nullptr;
    *bad = 0xDEAD;
    std::abort();
}

int parseTestLatency(const PluginDescriptor& desc)
{
    static constexpr std::string_view kPrefix = "latency:";
    if (desc.vendor.rfind(kPrefix, 0) == 0)
    {
        const int v = std::atoi(desc.vendor.c_str() + kPrefix.size());
        return std::max(0, v);
    }
    return 0;
}

class WorkerEditorWindow final : public juce::DocumentWindow,
                                 private juce::KeyListener
{
public:
    WorkerEditorWindow(const juce::String& title,
                       juce::Component* editorComp,
                       std::function<void()> onClosed)
        : DocumentWindow(title,
                         juce::Colour(0xFF1E1E24),
                         DocumentWindow::closeButton)
        , onClosed_(std::move(onClosed))
    {
        setUsingNativeTitleBar(true);
        if (editorComp != nullptr)
        {
            const int w = std::max(200, editorComp->getWidth());
            const int h = std::max(120, editorComp->getHeight());
            editorComp->setSize(w, h);
            setContentOwned(editorComp, true);

            bool allowResize = false;
            if (auto* ape = dynamic_cast<juce::AudioProcessorEditor*>(editorComp))
                allowResize = ape->isResizable();
            setResizable(allowResize, allowResize);
            editorComp->addKeyListener(this);
        }
        addKeyListener(this);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
        toFront(true);
    }

    ~WorkerEditorWindow() override
    {
        removeKeyListener(this);
        if (auto* content = getContentComponent())
            content->removeKeyListener(this);
    }

    void closeButtonPressed() override
    {
        notifyClosed();
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey && key.getModifiers().isCtrlDown())
        {
            notifyClosed();
            return true;
        }
        return false;
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey && key.getModifiers().isCtrlDown())
        {
            notifyClosed();
            return true;
        }
        return false;
    }

private:
    void notifyClosed()
    {
        if (closed_)
            return;
        closed_ = true;
        if (onClosed_)
            onClosed_();
    }

    bool closed_ = false;
    std::function<void()> onClosed_;
};

struct SlotRuntime
{
    std::shared_ptr<IPluginNode> pluginOwner;
    std::atomic<IPluginNode*> activePlugin{nullptr};
    std::atomic<bool> audioInFlight{false};
    std::atomic<bool> crashAudioOnProcess{false};
    std::atomic<bool> hangAudioOnProcess{false};
    bool crashGuiOnOpen = false;
    std::unique_ptr<WorkerEditorWindow> editorWindow;
};

struct WorkerAppState
{
    int controlFd = -1;
    uint32_t maxSlots = 1u;
    ShmWorkerHeader* shmHeader = nullptr;
    size_t shmBytes = 0u;
    bool selfTestCrashAudio = false;
    bool selfTestCrashGui = false;
    bool selfTestHangAudio = false;

    std::atomic<bool> stopRequested{false};
    std::mutex sendMutex;
    std::vector<std::unique_ptr<SlotRuntime>> slots;

    bool sendMessage(ControlMsgKind kind,
                     uint32_t slotIndex,
                     int32_t statusCode,
                     const void* payloadData = nullptr,
                     size_t payloadSize = 0u)
    {
        std::lock_guard<std::mutex> lock(sendMutex);
        ControlMsgHeader hdr{};
        hdr.magic = kPluginHostMagic;
        hdr.protocolVersion = kPluginHostProtocolVersion;
        hdr.kind = kind;
        hdr.slotIndex = slotIndex;
        hdr.statusCode = statusCode;
        hdr.payloadBytes = static_cast<uint32_t>(payloadSize);
        if (!writeAllFd(controlFd, &hdr, sizeof(hdr)))
            return false;
        if (payloadSize > 0u && !writeAllFd(controlFd, payloadData, payloadSize))
            return false;
        return true;
    }

    bool sendMessageVec(ControlMsgKind kind,
                        uint32_t slotIndex,
                        int32_t statusCode,
                        const std::vector<uint8_t>& payload)
    {
        return sendMessage(kind, slotIndex, statusCode, payload.data(), payload.size());
    }
};

void tryElevateRealtimePriority() noexcept
{
    struct sched_param sp{};
    const int maxPrio = ::sched_get_priority_max(SCHED_FIFO);
    if (maxPrio <= 0)
        return;
    sp.sched_priority = std::min(50, std::max(1, maxPrio - 1));
    // Falls back silently to SCHED_OTHER when CAP_SYS_NICE / rtprio is absent.
    (void)::pthread_setschedparam(::pthread_self(), SCHED_FIFO, &sp);
}

void runAudioWorkerThread(WorkerAppState* state)
{
    tryElevateRealtimePriority();
    ShmWorkerHeader* hdr = state->shmHeader;
    std::atomic_ref<uint32_t> globalReq(hdr->globalReqSeq);
    std::atomic_ref<uint32_t> workerStop(hdr->workerStop);

    uint32_t seenGlobal = globalReq.load(std::memory_order_acquire);
    while (!state->stopRequested.load(std::memory_order_acquire) &&
           workerStop.load(std::memory_order_acquire) == 0u)
    {
        bool processedAny = false;
        for (uint32_t i = 0; i < state->maxSlots; ++i)
        {
            ShmSlotHeader* s = shmSlotAt(hdr, i);
            if (s == nullptr)
                continue;
            std::atomic_ref<uint32_t> slotReq(s->reqSeq);
            std::atomic_ref<uint32_t> slotAck(s->ackSeq);
            const uint32_t req = slotReq.load(std::memory_order_acquire);
            const uint32_t ack = slotAck.load(std::memory_order_acquire);
            if (req == ack)
                continue;

            processedAny = true;
            SlotRuntime& rt = *state->slots[i];

            if (state->selfTestCrashAudio || rt.crashAudioOnProcess.load(std::memory_order_acquire))
            {
                std::atomic_ref<uint32_t>(s->state).store(
                    static_cast<uint32_t>(ShmSlotState::Crashed), std::memory_order_release);
                triggerDeliberateCrash();
            }

            if (state->selfTestHangAudio || rt.hangAudioOnProcess.load(std::memory_order_acquire))
            {
                // Deliberately exceed the host RT deadline without acknowledging reqSeq.
                for (int k = 0; k < 200; ++k)
                {
                    if (state->stopRequested.load(std::memory_order_acquire) ||
                        workerStop.load(std::memory_order_acquire) != 0u)
                    {
                        break;
                    }
                    struct timespec sleepTs{0, 10'000'000L}; // 10 ms
                    ::nanosleep(&sleepTs, nullptr);
                }
                continue;
            }

            rt.audioInFlight.store(true, std::memory_order_seq_cst);
            IPluginNode* plugin = rt.activePlugin.load(std::memory_order_seq_cst);
            if (plugin != nullptr)
            {
                if (std::atomic_ref<uint32_t>(s->needsReset).exchange(0u, std::memory_order_acq_rel) != 0u)
                    plugin->reset();

                const uint32_t pCount = std::min(
                    std::atomic_ref<uint32_t>(s->paramCount).load(std::memory_order_acquire),
                    kMaxSandboxParams);
                for (uint32_t p = 0; p < pCount; ++p)
                {
                    if (std::atomic_ref<uint8_t>(s->paramDirty[p]).exchange(0u, std::memory_order_acq_rel) != 0u)
                        plugin->setParamNormalized(s->paramIds[p], s->paramValues[p]);
                }

                const int numSamples = std::clamp(s->numSamples, 0, kDefaultMaxBlockSize);
                const int eventCount = std::clamp(s->eventCount, 0, static_cast<int>(kMaxSandboxEvents));
                PluginEventSlice slice{};
                slice.events = (eventCount > 0) ? s->events : nullptr;
                slice.count = eventCount;
                if (s->hasSidechain != 0u)
                {
                    slice.sidechainL = s->sidechainL;
                    slice.sidechainR = s->sidechainR;
                }

                plugin->processBlock(s->audioL, s->audioR, numSamples, slice);
                std::atomic_ref<int32_t>(s->reportedLatencySamples).store(
                    plugin->ownLatencySamples(), std::memory_order_release);
            }
            else
            {
                const int numSamples = std::clamp(s->numSamples, 0, kDefaultMaxBlockSize);
                std::fill_n(s->audioL, numSamples, 0.0f);
                std::fill_n(s->audioR, numSamples, 0.0f);
            }
            rt.audioInFlight.store(false, std::memory_order_release);

            slotAck.store(req, std::memory_order_release);
            futexWakeShared(&s->ackSeq, 1);
        }

        if (processedAny)
        {
            seenGlobal = globalReq.load(std::memory_order_acquire);
            continue;
        }

        const uint32_t curGlobal = globalReq.load(std::memory_order_acquire);
        if (curGlobal != seenGlobal)
        {
            seenGlobal = curGlobal;
            continue;
        }

        const struct timespec deadline = computeAbsDeadline(5'000'000ull); // 5 ms
        (void)futexWaitBitsetShared(&hdr->globalReqSeq, curGlobal, &deadline);
        seenGlobal = globalReq.load(std::memory_order_acquire);
    }
}

void detachAndUnloadSlot(SlotRuntime& rt)
{
    rt.editorWindow.reset();
    rt.activePlugin.store(nullptr, std::memory_order_seq_cst);
    while (rt.audioInFlight.load(std::memory_order_seq_cst))
        std::this_thread::yield();
    rt.pluginOwner.reset();
    rt.crashAudioOnProcess.store(false, std::memory_order_release);
    rt.hangAudioOnProcess.store(false, std::memory_order_release);
    rt.crashGuiOnOpen = false;
}

class ControlPumpTimer final : public juce::Timer
{
public:
    explicit ControlPumpTimer(WorkerAppState& state) : state_(state) {}

    void timerCallback() override
    {
        if (state_.stopRequested.load(std::memory_order_acquire) ||
            std::atomic_ref<uint32_t>(state_.shmHeader->workerStop).load(std::memory_order_acquire) != 0u)
        {
            stopTimer();
            juce::MessageManager::getInstance()->stopDispatchLoop();
            return;
        }

        for (int iter = 0; iter < 32; ++iter)
        {
            struct pollfd pfd{};
            pfd.fd = state_.controlFd;
            pfd.events = POLLIN;
            const int pr = ::poll(&pfd, 1, 0);
            if (pr <= 0)
                break;
            if ((pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0 && (pfd.revents & POLLIN) == 0)
            {
                state_.stopRequested.store(true, std::memory_order_release);
                stopTimer();
                juce::MessageManager::getInstance()->stopDispatchLoop();
                return;
            }
            if ((pfd.revents & POLLIN) == 0)
                break;

            ControlMsgHeader hdr{};
            if (!readAllFd(state_.controlFd, &hdr, sizeof(hdr)) ||
                hdr.magic != kPluginHostMagic ||
                hdr.protocolVersion != kPluginHostProtocolVersion ||
                hdr.payloadBytes > kMaxControlPayloadBytes)
            {
                state_.stopRequested.store(true, std::memory_order_release);
                stopTimer();
                juce::MessageManager::getInstance()->stopDispatchLoop();
                return;
            }

            std::vector<uint8_t> payload(hdr.payloadBytes);
            if (hdr.payloadBytes > 0u && !readAllFd(state_.controlFd, payload.data(), hdr.payloadBytes))
            {
                state_.stopRequested.store(true, std::memory_order_release);
                stopTimer();
                juce::MessageManager::getInstance()->stopDispatchLoop();
                return;
            }

            handleCommand(hdr, payload);
        }
    }

private:
    void handleCommand(const ControlMsgHeader& hdr, const std::vector<uint8_t>& payload)
    {
        if (hdr.kind == ControlMsgKind::Ping)
        {
            state_.sendMessage(ControlMsgKind::Pong, hdr.slotIndex, 0);
            return;
        }
        if (hdr.kind == ControlMsgKind::Shutdown)
        {
            state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
            state_.stopRequested.store(true, std::memory_order_release);
            stopTimer();
            juce::MessageManager::getInstance()->stopDispatchLoop();
            return;
        }

        if (hdr.slotIndex >= state_.maxSlots)
        {
            const char* msg = "Slot index out of range";
            state_.sendMessage(ControlMsgKind::WorkerError, hdr.slotIndex, -1, msg, std::strlen(msg));
            return;
        }

        SlotRuntime& rt = *state_.slots[hdr.slotIndex];
        ShmSlotHeader* shmSlot = shmSlotAt(state_.shmHeader, hdr.slotIndex);

        switch (hdr.kind)
        {
            case ControlMsgKind::LoadPlugin:
            {
                PluginDescriptor desc{};
                if (!decodeLoadPluginPayload(payload, desc))
                {
                    const char* err = "Malformed LoadPlugin payload";
                    state_.sendMessage(ControlMsgKind::LoadPluginReply, hdr.slotIndex, -1, err, std::strlen(err));
                    return;
                }

                detachAndUnloadSlot(rt);

                if (desc.path == "__self_test_crash_audio__")
                    rt.crashAudioOnProcess.store(true, std::memory_order_release);
                if (desc.path == "__self_test_hang_audio__")
                    rt.hangAudioOnProcess.store(true, std::memory_order_release);
                if (desc.path == "__self_test_crash_gui__")
                    rt.crashGuiOnOpen = true;

                PluginLoadResult res{};
                if (desc.format == PluginFormat::Test ||
                    desc.path == "__self_test_crash_audio__" ||
                    desc.path == "__self_test_hang_audio__" ||
                    desc.path == "__self_test_crash_gui__")
                {
                    const int lat = parseTestLatency(desc);
                    auto node = std::make_shared<TestPluginNode>(
                        desc.isInstrument ? TestPluginMode::Synth : TestPluginMode::Effect,
                        desc.name,
                        lat);
                    node->prepare(48000.0, 512);
                    res.plugin = std::move(node);
                }
                else if (desc.format == PluginFormat::Clap)
                {
                    res = ClapPluginHost::loadPlugin(desc, 48000.0, 512);
                }
                else
                {
                    res = JucePluginHost::loadPlugin(desc, 48000.0, 512);
                }

                if (!res.ok())
                {
                    state_.sendMessage(ControlMsgKind::LoadPluginReply,
                                       hdr.slotIndex,
                                       -1,
                                       res.error.data(),
                                       res.error.size());
                    return;
                }

                rt.pluginOwner = res.plugin;
                rt.activePlugin.store(res.plugin.get(), std::memory_order_release);

                LoadPluginReplyPayload reply{};
                reply.latencySamples = res.plugin->ownLatencySamples();
                reply.paramCount = static_cast<uint32_t>(std::max(0, res.plugin->paramCount()));
                reply.hasEditor = (res.plugin->hasEditor() || rt.crashGuiOnOpen || state_.selfTestCrashGui) ? 1u : 0u;
                if (shmSlot != nullptr)
                {
                    std::atomic_ref<int32_t>(shmSlot->reportedLatencySamples).store(
                        reply.latencySamples, std::memory_order_release);
                    const uint32_t mirrored = std::min(reply.paramCount, kMaxSandboxParams);
                    for (uint32_t i = 0; i < mirrored; ++i)
                        shmSlot->paramIds[i] = res.plugin->paramInfo(static_cast<int>(i)).id;
                    std::atomic_ref<uint32_t>(shmSlot->paramCount).store(
                        mirrored, std::memory_order_release);
                }
                state_.sendMessage(ControlMsgKind::LoadPluginReply, hdr.slotIndex, 0, &reply, sizeof(reply));
                return;
            }
            case ControlMsgKind::UnloadPlugin:
                detachAndUnloadSlot(rt);
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            case ControlMsgKind::Prepare:
            {
                PrepareMsgPayload p{};
                if (payload.size() >= sizeof(p) && rt.pluginOwner != nullptr)
                {
                    std::memcpy(&p, payload.data(), sizeof(p));
                    // Quiesce RT thread before prepare() may reallocate scratch buffers.
                    rt.activePlugin.store(nullptr, std::memory_order_seq_cst);
                    while (rt.audioInFlight.load(std::memory_order_seq_cst))
                        std::this_thread::yield();
                    rt.pluginOwner->prepare(p.sampleRate, p.maxBlockSize);
                    if (shmSlot != nullptr)
                    {
                        std::atomic_ref<int32_t>(shmSlot->reportedLatencySamples).store(
                            rt.pluginOwner->ownLatencySamples(), std::memory_order_release);
                    }
                    rt.activePlugin.store(rt.pluginOwner.get(), std::memory_order_seq_cst);
                }
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            }
            case ControlMsgKind::Reset:
                if (shmSlot != nullptr)
                    std::atomic_ref<uint32_t>(shmSlot->needsReset).store(1u, std::memory_order_release);
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            case ControlMsgKind::SaveState:
            {
                std::vector<uint8_t> bytes;
                if (rt.pluginOwner != nullptr)
                    bytes = rt.pluginOwner->saveStateBytes();
                state_.sendMessageVec(ControlMsgKind::SaveStateReply, hdr.slotIndex, 0, bytes);
                return;
            }
            case ControlMsgKind::LoadState:
            {
                bool ok = false;
                if (rt.pluginOwner != nullptr)
                    ok = rt.pluginOwner->loadStateBytes(payload);
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, ok ? 0 : -1);
                return;
            }
            case ControlMsgKind::GetParamInfos:
            {
                std::vector<PluginParamInfo> infos;
                if (rt.pluginOwner != nullptr)
                {
                    const int n = std::clamp(rt.pluginOwner->paramCount(), 0, static_cast<int>(kMaxSandboxParams));
                    infos.reserve(static_cast<size_t>(n));
                    for (int i = 0; i < n; ++i)
                        infos.push_back(rt.pluginOwner->paramInfo(i));
                }
                const auto encoded = encodeParamInfosPayload(infos);
                state_.sendMessageVec(ControlMsgKind::GetParamInfosReply, hdr.slotIndex, 0, encoded);
                return;
            }
            case ControlMsgKind::OpenEditor:
            {
                if (state_.selfTestCrashGui || rt.crashGuiOnOpen)
                    triggerDeliberateCrash();

                if (rt.pluginOwner == nullptr)
                {
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, -1);
                    return;
                }

                if (rt.editorWindow != nullptr)
                {
                    rt.editorWindow->toFront(true);
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                    return;
                }

                std::string title = rt.pluginOwner->descriptor().name;
                size_t offset = 0;
                std::string decodedTitle;
                if (!payload.empty() && readString(payload, offset, decodedTitle) && !decodedTitle.empty())
                    title = decodedTitle;

                void* rawComp = rt.pluginOwner->createJuceEditorComponent();
                if (rawComp == nullptr)
                {
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, -1);
                    return;
                }

                auto* comp = static_cast<juce::Component*>(rawComp);
                const uint32_t slotIdx = hdr.slotIndex;
                rt.editorWindow = std::make_unique<WorkerEditorWindow>(
                    juce::String(title),
                    comp,
                    [this, slotIdx]() {
                        state_.sendMessage(ControlMsgKind::EditorClosed, slotIdx, 0);
                        juce::MessageManager::callAsync([this, slotIdx]() {
                            if (slotIdx < state_.slots.size())
                                state_.slots[slotIdx]->editorWindow.reset();
                        });
                    });

                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            }
            case ControlMsgKind::CloseEditor:
                rt.editorWindow.reset();
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            case ControlMsgKind::SetParam:
            {
                SetParamMsgPayload p{};
                if (payload.size() >= sizeof(p) && rt.pluginOwner != nullptr)
                {
                    std::memcpy(&p, payload.data(), sizeof(p));
                    rt.pluginOwner->setParamNormalized(p.paramId, p.normalizedValue);
                }
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            }
            default:
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
        }
    }

    WorkerAppState& state_;
};

} // namespace

int main(int argc, char** argv)
{
    ::prctl(PR_SET_PDEATHSIG, SIGTERM);

#if defined(__linux__)
    if (std::getenv("FONTCONFIG_FILE") == nullptr &&
        std::filesystem::exists("/etc/fonts/fonts.conf"))
    {
        ::setenv("FONTCONFIG_FILE", "/etc/fonts/fonts.conf", 0);
    }
#endif

    WorkerAppState state;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--control-fd" && i + 1 < argc)
            state.controlFd = std::atoi(argv[++i]);
        else if (arg == "--max-slots" && i + 1 < argc)
            state.maxSlots = static_cast<uint32_t>(std::clamp(std::atoi(argv[++i]), 1, static_cast<int>(kMaxSandboxSlotsPerWorker)));
        else if (arg == "--self-test-crash-audio")
            state.selfTestCrashAudio = true;
        else if (arg == "--self-test-crash-gui")
            state.selfTestCrashGui = true;
        else if (arg == "--self-test-hang-audio")
            state.selfTestHangAudio = true;
    }

    if (state.controlFd < 0)
        return 2;

    const int shmFd = recvShmFd(state.controlFd);
    if (shmFd < 0)
        return 3;

    state.shmBytes = computeShmTotalBytes(state.maxSlots);
    void* mapped = ::mmap(nullptr, state.shmBytes, PROT_READ | PROT_WRITE, MAP_SHARED, shmFd, 0);
    ::close(shmFd);
    if (mapped == MAP_FAILED)
        return 4;

    state.shmHeader = reinterpret_cast<ShmWorkerHeader*>(mapped);
    if (state.shmHeader->magic != kPluginHostMagic ||
        state.shmHeader->protocolVersion != kPluginHostProtocolVersion ||
        state.shmHeader->maxSlots != state.maxSlots)
    {
        ::munmap(mapped, state.shmBytes);
        return 5;
    }

    state.slots.reserve(state.maxSlots);
    for (uint32_t i = 0; i < state.maxSlots; ++i)
        state.slots.push_back(std::make_unique<SlotRuntime>());

    // Initialize JUCE MessageManager without opening any X11 window until OpenEditor.
    juce::ScopedJuceInitialiser_GUI guiInit;

    const char ready = 'R';
    if (!writeAllFd(state.controlFd, &ready, 1u))
    {
        ::munmap(mapped, state.shmBytes);
        return 6;
    }

    std::thread audioThread(runAudioWorkerThread, &state);
    ControlPumpTimer pumpTimer(state);
    pumpTimer.startTimer(5);

    juce::MessageManager::getInstance()->runDispatchLoop();

    pumpTimer.stopTimer();
    state.stopRequested.store(true, std::memory_order_release);
    std::atomic_ref<uint32_t>(state.shmHeader->workerStop).store(1u, std::memory_order_release);
    std::atomic_ref<uint32_t>(state.shmHeader->globalReqSeq).fetch_add(1u, std::memory_order_acq_rel);
    futexWakeShared(&state.shmHeader->globalReqSeq, 1);

    if (audioThread.joinable())
        audioThread.join();

    for (auto& slot : state.slots)
        detachAndUnloadSlot(*slot);

    ::munmap(mapped, state.shmBytes);
    ::close(state.controlFd);
    return 0;
}
