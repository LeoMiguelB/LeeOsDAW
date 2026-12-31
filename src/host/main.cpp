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
#include <dlfcn.h>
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

void applyX11WindowHints(juce::ComponentPeer* peer,
                         uint64_t parentWindowHandle,
                         bool attached,
                         bool isMapped = true,
                         bool remap = false) noexcept
{
#if defined(__linux__)
    if (peer == nullptr)
        return;
    void* childPtr = peer->getNativeHandle();
    if (childPtr == nullptr)
        return;
    const unsigned long childWin = static_cast<unsigned long>(reinterpret_cast<uintptr_t>(childPtr));
    if (childWin == 0ul)
        return;

    void* x11 = ::dlopen("libX11.so.6", RTLD_NOLOAD | RTLD_LAZY);
    bool shouldCloseLib = false;
    if (x11 == nullptr)
    {
        x11 = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        shouldCloseLib = (x11 != nullptr);
    }
    if (x11 == nullptr)
        return;

    using OpenDisplayFn = void* (*)(const char*);
    using CloseDisplayFn = int (*)(void*);
    using SetTransientFn = int (*)(void*, unsigned long, unsigned long);
    using InternAtomFn = unsigned long (*)(void*, const char*, int);
    using ChangePropFn = int (*)(void*, unsigned long, unsigned long, unsigned long, int, int, const unsigned char*, int);
    using DeletePropFn = int (*)(void*, unsigned long, unsigned long);
    using DefaultScreenFn = int (*)(void*);
    using RootWindowFn = unsigned long (*)(void*, int);
    using SendEventFn = int (*)(void*, unsigned long, int, long, void*);
    using SyncFn = int (*)(void*, int);
    using FlushFn = int (*)(void*);
    using WithdrawWindowFn = int (*)(void*, unsigned long, int);
    using MapWindowFn = int (*)(void*, unsigned long);

    auto openDisplay = reinterpret_cast<OpenDisplayFn>(::dlsym(x11, "XOpenDisplay"));
    auto closeDisplay = reinterpret_cast<CloseDisplayFn>(::dlsym(x11, "XCloseDisplay"));
    auto setTransient = reinterpret_cast<SetTransientFn>(::dlsym(x11, "XSetTransientForHint"));
    auto internAtom = reinterpret_cast<InternAtomFn>(::dlsym(x11, "XInternAtom"));
    auto changeProp = reinterpret_cast<ChangePropFn>(::dlsym(x11, "XChangeProperty"));
    auto deleteProp = reinterpret_cast<DeletePropFn>(::dlsym(x11, "XDeleteProperty"));
    auto defaultScreen = reinterpret_cast<DefaultScreenFn>(::dlsym(x11, "XDefaultScreen"));
    auto rootWindow = reinterpret_cast<RootWindowFn>(::dlsym(x11, "XRootWindow"));
    auto sendEvent = reinterpret_cast<SendEventFn>(::dlsym(x11, "XSendEvent"));
    auto syncFn = reinterpret_cast<SyncFn>(::dlsym(x11, "XSync"));
    auto flushFn = reinterpret_cast<FlushFn>(::dlsym(x11, "XFlush"));
    auto withdrawWindow = reinterpret_cast<WithdrawWindowFn>(::dlsym(x11, "XWithdrawWindow"));
    auto mapWindow = reinterpret_cast<MapWindowFn>(::dlsym(x11, "XMapWindow"));

    constexpr unsigned long kXaAtom = 4ul;
    constexpr int kPropModeReplace = 0;

    if (openDisplay != nullptr && closeDisplay != nullptr)
    {
        if (void* dpy = openDisplay(nullptr))
        {
            const bool doRemap = remap && isMapped
                && withdrawWindow != nullptr && defaultScreen != nullptr && mapWindow != nullptr;
            if (doRemap)
            {
                // ICCCM withdraw-reconfigure-remap on the same X11 Window ID so tiling WMs
                // (i3, bspwm, awesome, etc.) re-evaluate WM_TRANSIENT_FOR / _NET_WM_WINDOW_TYPE
                // without destroying embedded CLAP/VST3 child windows.
                withdrawWindow(dpy, childWin, defaultScreen(dpy));
                if (syncFn != nullptr)
                    syncFn(dpy, 0);
                isMapped = false;
            }

            if (attached && parentWindowHandle != 0u && setTransient != nullptr)
            {
                setTransient(dpy, childWin, static_cast<unsigned long>(parentWindowHandle));
            }
            else if (!attached && internAtom != nullptr && deleteProp != nullptr)
            {
                const unsigned long atom = internAtom(dpy, "WM_TRANSIENT_FOR", 1);
                if (atom != 0ul)
                    deleteProp(dpy, childWin, atom);
            }

            // Set _NET_WM_WINDOW_TYPE so tiling WMs (e.g. i3) float attached overlays at map time
            // and treat detached editors as normal windows.
            if (internAtom != nullptr && changeProp != nullptr)
            {
                const unsigned long wmWinType = internAtom(dpy, "_NET_WM_WINDOW_TYPE", 0);
                const unsigned long typeVal = internAtom(
                    dpy,
                    attached ? "_NET_WM_WINDOW_TYPE_DIALOG" : "_NET_WM_WINDOW_TYPE_NORMAL",
                    0);
                if (wmWinType != 0ul && typeVal != 0ul)
                {
                    changeProp(dpy, childWin, wmWinType, kXaAtom, 32, kPropModeReplace,
                               reinterpret_cast<const unsigned char*>(&typeVal), 1);
                }
            }

            // Set _NET_WM_STATE_ABOVE directly on the property before mapping, and via
            // ClientMessage once mapped so we never recreate the X11 peer.
            if (internAtom != nullptr)
            {
                const unsigned long wmState = internAtom(dpy, "_NET_WM_STATE", 0);
                const unsigned long wmStateAbove = internAtom(dpy, "_NET_WM_STATE_ABOVE", 0);
                if (wmState != 0ul && wmStateAbove != 0ul)
                {
                    if (!isMapped)
                    {
                        if (attached && changeProp != nullptr)
                        {
                            changeProp(dpy, childWin, wmState, kXaAtom, 32, kPropModeReplace,
                                       reinterpret_cast<const unsigned char*>(&wmStateAbove), 1);
                        }
                        else if (!attached && deleteProp != nullptr)
                        {
                            deleteProp(dpy, childWin, wmState);
                        }
                    }
                    else if (defaultScreen != nullptr && rootWindow != nullptr && sendEvent != nullptr)
                    {
                        struct X11ClientMessageEvent
                        {
                            int type;
                            unsigned long serial;
                            int send_event;
                            void* display;
                            unsigned long window;
                            unsigned long message_type;
                            int format;
                            long data[5];
                        };
                        union X11Event
                        {
                            X11ClientMessageEvent xclient;
                            long pad[24];
                        };

                        X11Event ev{};
                        ev.xclient.type = 33; // ClientMessage
                        ev.xclient.send_event = 1;
                        ev.xclient.display = dpy;
                        ev.xclient.window = childWin;
                        ev.xclient.message_type = wmState;
                        ev.xclient.format = 32;
                        ev.xclient.data[0] = attached ? 1L : 0L; // _NET_WM_STATE_ADD / _NET_WM_STATE_REMOVE
                        ev.xclient.data[1] = static_cast<long>(wmStateAbove);
                        ev.xclient.data[2] = 0L;
                        ev.xclient.data[3] = 1L; // Normal application source indication
                        ev.xclient.data[4] = 0L;

                        const unsigned long root = rootWindow(dpy, defaultScreen(dpy));
                        constexpr long kSubstructureMask = (1L << 19) | (1L << 20);
                        sendEvent(dpy, root, 0, kSubstructureMask, &ev);
                    }
                }
            }

            if (doRemap)
            {
                mapWindow(dpy, childWin);
                if (syncFn != nullptr)
                    syncFn(dpy, 0);
            }
            else if (syncFn != nullptr)
                syncFn(dpy, 0);
            else if (flushFn != nullptr)
                flushFn(dpy);
            closeDisplay(dpy);
        }
    }

    if (shouldCloseLib)
        ::dlclose(x11);
#else
    (void)peer;
    (void)parentWindowHandle;
    (void)attached;
    (void)isMapped;
#endif
}

class WorkerEditorHeader final : public juce::Component
{
public:
    static constexpr int kHeight = 28;

    WorkerEditorHeader(const juce::String& title,
                       bool initialAttached,
                       std::function<void()> onToggleAttach,
                       std::function<void()> onClose)
        : title_(title)
        , attached_(initialAttached)
        , onToggleAttach_(std::move(onToggleAttach))
        , onClose_(std::move(onClose))
    {
        attachBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF2B2D38));
        attachBtn_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFE6E8F0));
        attachBtn_.onClick = [this]() {
            if (onToggleAttach_)
                onToggleAttach_();
        };
        addAndMakeVisible(attachBtn_);

        closeBtn_.setButtonText("Close");
        closeBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF4A252B));
        closeBtn_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFFFD6DB));
        closeBtn_.onClick = [this]() {
            if (onClose_)
                onClose_();
        };
        addAndMakeVisible(closeBtn_);

        setAttached(initialAttached);
    }

    void setAttached(bool attached)
    {
        attached_ = attached;
        attachBtn_.setButtonText(attached_ ? "Detach" : "Attach");
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xFF181A22));
        g.setColour(juce::Colour(0xFF2F3342));
        g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));

        auto textArea = getLocalBounds().reduced(8, 0).withTrimmedRight(146);
        g.setColour(juce::Colour(0xFFE6E8F0));
        g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
        const juce::String modeTag = attached_ ? " [ATTACHED]" : " [DETACHED]";
        g.drawText(title_ + modeTag, textArea, juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(6, 4);
        closeBtn_.setBounds(area.removeFromRight(62));
        area.removeFromRight(6);
        attachBtn_.setBounds(area.removeFromRight(68));
    }

private:
    juce::String title_;
    bool attached_ = true;
    juce::TextButton attachBtn_;
    juce::TextButton closeBtn_;
    std::function<void()> onToggleAttach_;
    std::function<void()> onClose_;
};

class WorkerEditorContainer final : public juce::Component
{
public:
    WorkerEditorContainer(const juce::String& title,
                          bool initialAttached,
                          std::unique_ptr<juce::Component> editorComp,
                          std::function<void()> onToggleAttach,
                          std::function<void()> onClose)
        : header_(title, initialAttached, std::move(onToggleAttach), std::move(onClose))
        , editor_(std::move(editorComp))
    {
        addAndMakeVisible(header_);
        const int ew = (editor_ != nullptr) ? std::max(240, editor_->getWidth()) : 420;
        const int eh = (editor_ != nullptr) ? std::max(140, editor_->getHeight()) : 240;
        if (editor_ != nullptr)
        {
            editor_->setSize(ew, eh);
            addAndMakeVisible(*editor_);
        }
        setSize(ew, eh + WorkerEditorHeader::kHeight);
    }

    juce::Component* editorComponent() const noexcept { return editor_.get(); }

    void setAttached(bool attached)
    {
        header_.setAttached(attached);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        header_.setBounds(area.removeFromTop(WorkerEditorHeader::kHeight));
        if (editor_ != nullptr)
            editor_->setBounds(area);
    }

    void childBoundsChanged(juce::Component* child) override
    {
        if (child != nullptr && child == editor_.get() && !inResize_)
        {
            inResize_ = true;
            const int targetW = std::max(240, child->getWidth());
            const int targetH = std::max(140, child->getHeight()) + WorkerEditorHeader::kHeight;
            setSize(targetW, targetH);
            if (auto* top = findParentComponentOfClass<juce::ResizableWindow>())
                top->setContentComponentSize(targetW, targetH);
            inResize_ = false;
        }
    }

private:
    WorkerEditorHeader header_;
    std::unique_ptr<juce::Component> editor_;
    bool inResize_ = false;
};

class WorkerEditorWindow final : public juce::DocumentWindow,
                                 private juce::KeyListener
{
public:
    WorkerEditorWindow(const juce::String& title,
                       juce::Component* editorComp,
                       const EditorHostBounds& hostBounds,
                       bool initialAttached,
                       uint64_t parentWindowHandle,
                       std::function<void()> onClosed,
                       std::function<void(bool)> onAttachedChanged)
        : DocumentWindow(title,
                         juce::Colour(0xFF1E1E24),
                         DocumentWindow::closeButton)
        , hostBounds_(hostBounds)
        , parentWindowHandle_(parentWindowHandle)
        , attached_(initialAttached)
        , onClosed_(std::move(onClosed))
        , onAttachedChanged_(std::move(onAttachedChanged))
    {
        setUsingNativeTitleBar(true);

        bool allowResize = true;
        if (editorComp != nullptr)
        {
            if (auto* ape = dynamic_cast<juce::AudioProcessorEditor*>(editorComp))
                allowResize = ape->isResizable();
            editorComp->addKeyListener(this);
        }

        // Finalize window flags BEFORE setContentOwned() so JUCE does not recreate
        // the native X11 peer (and destroy an embedded CLAP child window) after set_parent().
        setResizable(allowResize, allowResize);
        setAlwaysOnTop(attached_);
        addKeyListener(this);

        auto* container = new WorkerEditorContainer(
            title,
            attached_,
            std::unique_ptr<juce::Component>(editorComp),
            [this]() { setAttached(!attached_, hostBounds_, parentWindowHandle_, true); },
            [this]() { notifyClosed(); });
        container_ = container;

        setContentOwned(container, true);
        if (attached_ && hostBounds_.valid())
            recenterOverHost();
        else
            centreWithSize(getWidth(), getHeight());

        // Apply WM_TRANSIENT_FOR, _NET_WM_WINDOW_TYPE, and _NET_WM_STATE BEFORE XMapWindow
        // (setVisible(true)) so tiling WMs like i3 float attached overlays at map time.
        applyX11WindowHints(getPeer(), attached_ ? parentWindowHandle_ : 0u, attached_, false);
        setVisible(true);
        applyX11WindowHints(getPeer(), attached_ ? parentWindowHandle_ : 0u, attached_, true);
        if (attached_ && hostBounds_.valid())
            recenterOverHost();
        toFront(true);
    }

    ~WorkerEditorWindow() override
    {
        removeKeyListener(this);
        if (container_ != nullptr && container_->editorComponent() != nullptr)
            container_->editorComponent()->removeKeyListener(this);
    }

    void setHostBounds(const EditorHostBounds& bounds)
    {
        if (!bounds.valid())
            return;
        hostBounds_ = bounds;
        if (attached_)
            recenterOverHost();
    }

    void setAttached(bool attached,
                     const EditorHostBounds& bounds,
                     uint64_t parentWindowHandle,
                     bool notifyHost)
    {
        if (bounds.valid())
            hostBounds_ = bounds;
        if (parentWindowHandle != 0u)
            parentWindowHandle_ = parentWindowHandle;

        const bool changed = (attached_ != attached);
        attached_ = attached;

        if (container_ != nullptr)
            container_->setAttached(attached_);

#if !defined(__linux__)
        setAlwaysOnTop(attached_);
#endif
        applyX11WindowHints(getPeer(), attached_ ? parentWindowHandle_ : 0u, attached_, isVisible(), changed && isVisible());
        if (attached_ && hostBounds_.valid())
            recenterOverHost();

        if (notifyHost && changed && onAttachedChanged_)
            onAttachedChanged_(attached_);
    }

    void closeButtonPressed() override
    {
        notifyClosed();
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override
    {
        return handleShortcut(key);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        return handleShortcut(key);
    }

private:
    bool handleShortcut(const juce::KeyPress& key)
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey && key.getModifiers().isCtrlDown())
        {
            notifyClosed();
            return true;
        }
        if ((key.getKeyCode() == 'd' || key.getKeyCode() == 'D') &&
            key.getModifiers().isCtrlDown() &&
            key.getModifiers().isShiftDown())
        {
            setAttached(!attached_, hostBounds_, parentWindowHandle_, true);
            return true;
        }
        return false;
    }

    void recenterOverHost()
    {
        if (!hostBounds_.valid())
            return;
        const auto pos = computeCenteredOverlayPosition(hostBounds_, getWidth(), getHeight());
        setTopLeftPosition(pos.x, pos.y);
    }

    void notifyClosed()
    {
        if (closed_)
            return;
        closed_ = true;
        if (onClosed_)
            onClosed_();
    }

    WorkerEditorContainer* container_ = nullptr;
    EditorHostBounds hostBounds_{};
    uint64_t parentWindowHandle_ = 0u;
    bool attached_ = true;
    bool closed_ = false;
    std::function<void()> onClosed_;
    std::function<void(bool)> onAttachedChanged_;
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
                    const char* err = "No plugin loaded in worker slot";
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, -1, err, std::strlen(err));
                    return;
                }

                OpenEditorRequest openReq{};
                if (!decodeOpenEditorPayload(payload, openReq))
                {
                    const char* err = "Malformed OpenEditor payload";
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, -1, err, std::strlen(err));
                    return;
                }

                if (rt.editorWindow != nullptr)
                {
                    rt.editorWindow->setAttached(
                        openReq.attached, openReq.hostBounds, openReq.parentWindowHandle, false);
                    rt.editorWindow->toFront(true);
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                    return;
                }

                std::string title = openReq.title.empty() ? rt.pluginOwner->descriptor().name : openReq.title;

                if (!rt.pluginOwner->hasEditor())
                {
                    std::string err = rt.pluginOwner->lastEditorError();
                    if (err.empty())
                        err = "Plugin '" + rt.pluginOwner->descriptor().name + "' has no native editor GUI";
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, -1, err.data(), err.size());
                    return;
                }

                void* rawComp = rt.pluginOwner->createJuceEditorComponent();
                if (rawComp == nullptr)
                {
                    std::string err = rt.pluginOwner->lastEditorError();
                    if (err.empty())
                        err = "Plugin '" + rt.pluginOwner->descriptor().name + "' failed to create editor component";
                    state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, -1, err.data(), err.size());
                    return;
                }

                auto* comp = static_cast<juce::Component*>(rawComp);
                const uint32_t slotIdx = hdr.slotIndex;
                rt.editorWindow = std::make_unique<WorkerEditorWindow>(
                    juce::String(title),
                    comp,
                    openReq.hostBounds,
                    openReq.attached,
                    openReq.parentWindowHandle,
                    [this, slotIdx]() {
                        state_.sendMessage(ControlMsgKind::EditorClosed, slotIdx, 0);
                        juce::MessageManager::callAsync([this, slotIdx]() {
                            if (slotIdx < state_.slots.size())
                                state_.slots[slotIdx]->editorWindow.reset();
                        });
                    },
                    [this, slotIdx](bool nowAttached) {
                        EditorAttachedChangedPayload ev{};
                        ev.attached = nowAttached ? 1u : 0u;
                        state_.sendMessage(ControlMsgKind::EditorAttachedChanged, slotIdx, 0, &ev, sizeof(ev));
                    });

                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            }
            case ControlMsgKind::CloseEditor:
                rt.editorWindow.reset();
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            case ControlMsgKind::SetEditorBounds:
            {
                EditorHostBounds bounds{};
                if (decodeSetEditorBoundsPayload(payload, bounds) && rt.editorWindow != nullptr)
                    rt.editorWindow->setHostBounds(bounds);
                return;
            }
            case ControlMsgKind::SetEditorAttached:
            {
                SetEditorAttachedPayload p{};
                if (decodeSetEditorAttachedPayload(payload, p) && rt.editorWindow != nullptr)
                    rt.editorWindow->setAttached(p.attached != 0u, p.hostBounds, p.parentWindowHandle, false);
                state_.sendMessage(ControlMsgKind::Ack, hdr.slotIndex, 0);
                return;
            }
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
