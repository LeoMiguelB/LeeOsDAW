#include "engine/ClapPluginHost.h"

#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <unordered_map>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#if defined(__linux__)
#include <poll.h>
#endif
#endif

namespace leeos
{

namespace
{

thread_local bool gInClapAudioThread = false;

struct ScopedClapAudioThread
{
    bool prev;
    ScopedClapAudioThread() noexcept
        : prev(gInClapAudioThread)
    {
        gInClapAudioThread = true;
    }
    ~ScopedClapAudioThread() noexcept
    {
        gInClapAudioThread = prev;
    }
};

void* openDynamicLibrary(const std::string& path, std::string& outError)
{
#if defined(_WIN32)
    HMODULE mod = LoadLibraryA(path.c_str());
    if (mod == nullptr)
        outError = "LoadLibrary failed for: " + path;
    return static_cast<void*>(mod);
#else
    dlerror();
    void* handle = dlopen(path.c_str(), RTLD_LOCAL | RTLD_NOW);
    if (handle == nullptr)
    {
        const char* err = dlerror();
        outError = std::string("dlopen failed for ") + path + ": " + (err != nullptr ? err : "unknown error");
    }
    return handle;
#endif
}

void* resolveSymbol(void* handle, const char* symbolName)
{
    if (handle == nullptr)
        return nullptr;
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle), symbolName));
#else
    return dlsym(handle, symbolName);
#endif
}

void closeDynamicLibrary(void* handle)
{
    if (handle == nullptr)
        return;
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(handle));
#else
    dlclose(handle);
#endif
}

int64_t getFileMtimeSeconds(const std::string& path)
{
    std::error_code ec;
    const auto ftime = std::filesystem::last_write_time(path, ec);
    if (ec)
        return 0;
    const auto sctp = std::chrono::time_point_cast<std::chrono::seconds>(
        ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    return static_cast<int64_t>(sctp.time_since_epoch().count());
}

bool descriptorHasInstrumentFeature(const clap_plugin_descriptor_t* desc) noexcept
{
    if (desc == nullptr || desc->features == nullptr)
        return false;

    for (const char* const* f = desc->features; *f != nullptr; ++f)
    {
        if (std::strcmp(*f, CLAP_PLUGIN_FEATURE_INSTRUMENT) == 0)
            return true;
    }
    return false;
}

// Host extension callbacks (shared static instances)
void CLAP_ABI hostParamsRescan(const clap_host_t* /*host*/, clap_param_rescan_flags /*flags*/) noexcept {}
void CLAP_ABI hostParamsClear(const clap_host_t* /*host*/, clap_id /*paramId*/, clap_param_clear_flags /*flags*/) noexcept {}
void CLAP_ABI hostParamsRequestFlush(const clap_host_t* /*host*/) noexcept {}

const clap_host_params_t kHostParamsExt = {
    &hostParamsRescan,
    &hostParamsClear,
    &hostParamsRequestFlush
};

void CLAP_ABI hostLatencyChanged(const clap_host_t* host) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        static_cast<ClapPluginNode*>(host->host_data)->onLatencyChanged();
}

const clap_host_latency_t kHostLatencyExt = {
    &hostLatencyChanged
};

void CLAP_ABI hostStateMarkDirty(const clap_host_t* /*host*/) noexcept {}

const clap_host_state_t kHostStateExt = {
    &hostStateMarkDirty
};

void CLAP_ABI hostGuiResizeHintsChanged(const clap_host_t* host) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        static_cast<ClapPluginNode*>(host->host_data)->onGuiResizeHintsChanged();
}

bool CLAP_ABI hostGuiRequestResize(const clap_host_t* host, uint32_t width, uint32_t height) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onGuiRequestResize(width, height);
    return false;
}

bool CLAP_ABI hostGuiRequestShow(const clap_host_t* host) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onGuiRequestShow();
    return false;
}

bool CLAP_ABI hostGuiRequestHide(const clap_host_t* host) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onGuiRequestHide();
    return false;
}

void CLAP_ABI hostGuiClosed(const clap_host_t* host, bool wasDestroyed) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        static_cast<ClapPluginNode*>(host->host_data)->onGuiClosed(wasDestroyed);
}

const clap_host_gui_t kHostGuiExt = {
    &hostGuiResizeHintsChanged,
    &hostGuiRequestResize,
    &hostGuiRequestShow,
    &hostGuiRequestHide,
    &hostGuiClosed
};

bool CLAP_ABI hostTimerRegister(const clap_host_t* host, uint32_t periodMs, clap_id* timerId) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onTimerRegister(periodMs, timerId);
    return false;
}

bool CLAP_ABI hostTimerUnregister(const clap_host_t* host, clap_id timerId) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onTimerUnregister(timerId);
    return false;
}

const clap_host_timer_support_t kHostTimerExt = {
    &hostTimerRegister,
    &hostTimerUnregister
};

#if defined(__linux__)
bool CLAP_ABI hostPosixFdRegister(const clap_host_t* host, int fd, clap_posix_fd_flags_t flags) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onPosixFdRegister(fd, flags);
    return false;
}

bool CLAP_ABI hostPosixFdModify(const clap_host_t* host, int fd, clap_posix_fd_flags_t flags) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onPosixFdModify(fd, flags);
    return false;
}

bool CLAP_ABI hostPosixFdUnregister(const clap_host_t* host, int fd) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<ClapPluginNode*>(host->host_data)->onPosixFdUnregister(fd);
    return false;
}

const clap_host_posix_fd_support_t kHostPosixFdExt = {
    &hostPosixFdRegister,
    &hostPosixFdModify,
    &hostPosixFdUnregister
};

short clapFlagsToPollMask(clap_posix_fd_flags_t flags) noexcept
{
    short mask = 0;
    if ((flags & CLAP_POSIX_FD_READ) != 0u)
        mask = static_cast<short>(mask | POLLIN);
    if ((flags & CLAP_POSIX_FD_WRITE) != 0u)
        mask = static_cast<short>(mask | POLLOUT);
    if ((flags & CLAP_POSIX_FD_ERROR) != 0u)
        mask = static_cast<short>(mask | POLLERR);
    return mask;
}
#endif

bool CLAP_ABI hostIsMainThread(const clap_host_t* host) noexcept
{
    if (gInClapAudioThread)
        return false;
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
        return mm->isThisTheMessageThread();
    if (host != nullptr && host->host_data != nullptr)
        return static_cast<const ClapPluginNode*>(host->host_data)->isConstructingThread();
    return true;
}

bool CLAP_ABI hostIsAudioThread(const clap_host_t* /*host*/) noexcept
{
    return gInClapAudioThread;
}

const clap_host_thread_check_t kHostThreadCheckExt = {
    &hostIsMainThread,
    &hostIsAudioThread
};

const void* CLAP_ABI hostGetExtension(const clap_host_t* /*host*/, const char* extensionId) noexcept
{
    if (extensionId == nullptr)
        return nullptr;
    if (std::strcmp(extensionId, CLAP_EXT_PARAMS) == 0)
        return &kHostParamsExt;
    if (std::strcmp(extensionId, CLAP_EXT_LATENCY) == 0)
        return &kHostLatencyExt;
    if (std::strcmp(extensionId, CLAP_EXT_STATE) == 0)
        return &kHostStateExt;
    if (std::strcmp(extensionId, CLAP_EXT_GUI) == 0)
        return &kHostGuiExt;
    if (std::strcmp(extensionId, CLAP_EXT_TIMER_SUPPORT) == 0)
        return &kHostTimerExt;
#if defined(__linux__)
    if (std::strcmp(extensionId, CLAP_EXT_POSIX_FD_SUPPORT) == 0)
        return &kHostPosixFdExt;
#endif
    if (std::strcmp(extensionId, CLAP_EXT_THREAD_CHECK) == 0)
        return &kHostThreadCheckExt;
    return nullptr;
}

void CLAP_ABI hostRequestRestart(const clap_host_t* /*host*/) noexcept {}
void CLAP_ABI hostRequestProcess(const clap_host_t* /*host*/) noexcept {}
void CLAP_ABI hostRequestCallback(const clap_host_t* host) noexcept
{
    if (host != nullptr && host->host_data != nullptr)
        static_cast<ClapPluginNode*>(host->host_data)->onRequestCallback();
}

clap_host_t makeClapHost(void* hostData) noexcept
{
    clap_host_t host{};
    host.clap_version = CLAP_VERSION_INIT;
    host.host_data = hostData;
    host.name = "LeeOsDAW";
    host.vendor = "LeeOsDAW";
    host.url = "https://github.com/LeeOsDAW";
    host.version = "0.2.0";
    host.get_extension = &hostGetExtension;
    host.request_restart = &hostRequestRestart;
    host.request_process = &hostRequestProcess;
    host.request_callback = &hostRequestCallback;
    return host;
}

struct VectorOStream
{
    clap_ostream_t stream;
    std::vector<uint8_t>* bytes;
};

int64_t CLAP_ABI vectorWrite(const clap_ostream_t* stream, const void* buffer, uint64_t size) noexcept
{
    if (stream == nullptr || stream->ctx == nullptr || buffer == nullptr)
        return -1;
    auto* bytes = static_cast<std::vector<uint8_t>*>(stream->ctx);
    const auto* src = static_cast<const uint8_t*>(buffer);
    bytes->insert(bytes->end(), src, src + size);
    return static_cast<int64_t>(size);
}

struct VectorIStream
{
    clap_istream_t stream;
    const std::vector<uint8_t>* bytes;
    std::size_t pos;
};

int64_t CLAP_ABI vectorRead(const clap_istream_t* stream, void* buffer, uint64_t size) noexcept
{
    if (stream == nullptr || stream->ctx == nullptr || buffer == nullptr)
        return -1;
    auto* state = static_cast<VectorIStream*>(stream->ctx);
    const std::size_t remaining = state->bytes->size() - state->pos;
    const std::size_t toRead = static_cast<std::size_t>(std::min<uint64_t>(size, remaining));
    if (toRead > 0)
    {
        std::memcpy(buffer, state->bytes->data() + state->pos, toRead);
        state->pos += toRead;
    }
    return static_cast<int64_t>(toRead);
}

} // namespace

// ============================================================================
// ClapPluginNode::GuiBridge & ClapGuiComponent
// ============================================================================

struct ClapPluginNode::HostState
{
    std::mutex mutex;
    const clap_plugin_t* plugin = nullptr;
    const clap_plugin_timer_support_t* extTimer = nullptr;
#if defined(__linux__)
    const clap_plugin_posix_fd_support_t* extPosixFd = nullptr;
    std::unordered_map<int, clap_posix_fd_flags_t> registeredFds;
#endif
    std::unordered_map<clap_id, std::unique_ptr<juce::Timer>> timers;
    clap_id nextTimerId = 1u;
    std::atomic<bool> alive{true};
    std::atomic<bool> callbackPending{false};
};

struct ClapPluginNode::GuiBridge
{
    std::mutex mutex;
    const clap_plugin_t* plugin = nullptr;
    const clap_plugin_gui_t* extGui = nullptr;
    juce::Component* component = nullptr;
    bool guiCreated = false;
    bool guiShown = false;
    bool attachedToPeer = false;
    uintptr_t attachedNativeHandle = 0;
    bool canResize = false;
    bool inHostResize = false;
    std::string lastError;
};

namespace
{

class ClapHostTimer final : public juce::Timer
{
public:
    ClapHostTimer(std::weak_ptr<ClapPluginNode::HostState> state, clap_id id)
        : state_(std::move(state))
        , timerId_(id)
    {
    }

    ~ClapHostTimer() override
    {
        stopTimer();
    }

    void timerCallback() override
    {
        auto state = state_.lock();
        if (!state || !state->alive.load(std::memory_order_acquire))
            return;

        const clap_plugin_t* plugin = nullptr;
        const clap_plugin_timer_support_t* extTimer = nullptr;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (!state->alive.load(std::memory_order_acquire))
                return;
            plugin = state->plugin;
            extTimer = state->extTimer;
        }
        if (plugin != nullptr && extTimer != nullptr && extTimer->on_timer != nullptr)
            extTimer->on_timer(plugin, timerId_);
    }

private:
    std::weak_ptr<ClapPluginNode::HostState> state_;
    clap_id timerId_ = CLAP_INVALID_ID;
};

void destroyClapGuiSafely(const std::shared_ptr<ClapPluginNode::GuiBridge>& bridge,
                          juce::Component* expectedComp = nullptr,
                          bool clearPluginRefs = false) noexcept
{
    if (!bridge)
        return;

    const clap_plugin_t* plugin = nullptr;
    const clap_plugin_gui_t* extGui = nullptr;
    bool shouldDestroy = false;
    bool wasShown = false;

    {
        std::lock_guard<std::mutex> lock(bridge->mutex);
        if (expectedComp != nullptr && bridge->component == expectedComp)
            bridge->component = nullptr;

        if (bridge->guiCreated && bridge->plugin != nullptr && bridge->extGui != nullptr)
        {
            plugin = bridge->plugin;
            extGui = bridge->extGui;
            wasShown = bridge->guiShown;
            shouldDestroy = true;
            bridge->guiCreated = false;
            bridge->guiShown = false;
            bridge->attachedToPeer = false;
            bridge->attachedNativeHandle = 0;
        }

        if (clearPluginRefs)
        {
            bridge->plugin = nullptr;
            bridge->extGui = nullptr;
        }
    }

    if (shouldDestroy)
    {
        if (wasShown && extGui->hide != nullptr)
            extGui->hide(plugin);
        if (extGui->destroy != nullptr)
            extGui->destroy(plugin);
    }
}

class ClapGuiComponent final : public juce::Component
{
public:
    ClapGuiComponent(std::shared_ptr<ClapPluginNode::GuiBridge> bridge,
                     const char* api,
                     int initialWidth,
                     int initialHeight)
        : bridge_(std::move(bridge))
        , api_(api)
    {
        setOpaque(true);
        setSize(std::max(100, initialWidth), std::max(80, initialHeight));
    }

    ~ClapGuiComponent() override
    {
        destroyClapGuiSafely(bridge_, this, false);
        destroyX11Container(true);
    }

    void parentHierarchyChanged() override
    {
        tryAttachToPeer();
        updateX11ContainerBounds();
    }

    void visibilityChanged() override
    {
        tryAttachToPeer();
        updateX11ContainerBounds();
    }

    void moved() override
    {
        updateX11ContainerBounds();
    }

    void resized() override
    {
        updateX11ContainerBounds();

        if (!bridge_)
            return;

        const clap_plugin_t* plugin = nullptr;
        const clap_plugin_gui_t* extGui = nullptr;
        {
            std::lock_guard<std::mutex> lock(bridge_->mutex);
            // CLAP spec forbids calling adjust_size()/set_size() on non-resizable GUIs.
            if (!bridge_->guiCreated || !bridge_->attachedToPeer || !bridge_->canResize ||
                bridge_->inHostResize || bridge_->plugin == nullptr || bridge_->extGui == nullptr)
            {
                return;
            }
            plugin = bridge_->plugin;
            extGui = bridge_->extGui;
        }

        if (extGui->set_size == nullptr)
            return;

        const int curW = getWidth();
        const int curH = getHeight();
        if (curW <= 0 || curH <= 0)
            return;

        uint32_t w = static_cast<uint32_t>(curW);
        uint32_t h = static_cast<uint32_t>(curH);
        if (extGui->adjust_size != nullptr)
            extGui->adjust_size(plugin, &w, &h);
        extGui->set_size(plugin, w, h);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xFF141418));
    }

private:
#if defined(__linux__)
    static int ignoreX11Error(void*, void*) noexcept { return 0; }

    struct X11Rect
    {
        int x = 0;
        int y = 0;
        unsigned int w = 1;
        unsigned int h = 1;
    };

    X11Rect computePeerRelativeRect(juce::ComponentPeer* peer) const
    {
        X11Rect r{};
        if (peer == nullptr)
            return r;
        const double scale = std::max(1.0, peer->getPlatformScaleFactor());
        const auto rel = peer->getComponent().getLocalArea(this, getLocalBounds());
        r.x = static_cast<int>(std::lround(static_cast<double>(rel.getX()) * scale));
        r.y = static_cast<int>(std::lround(static_cast<double>(rel.getY()) * scale));
        r.w = static_cast<unsigned int>(std::max(1, static_cast<int>(std::lround(static_cast<double>(rel.getWidth()) * scale))));
        r.h = static_cast<unsigned int>(std::max(1, static_cast<int>(std::lround(static_cast<double>(rel.getHeight()) * scale))));
        return r;
    }

    // Create a child X11 Window positioned at this component's exact peer-relative offset
    // (below the 28px Attach/Detach/Close header bar) so plugins that create their window at (0,0)
    // inside set_parent() never cover the host header bar.
    unsigned long createX11Container(unsigned long parentWin, const X11Rect& rect) noexcept
    {
        destroyX11Container(false);
        if (parentWin == 0ul)
            return 0ul;

        x11Lib_ = ::dlopen("libX11.so.6", RTLD_NOLOAD | RTLD_LAZY);
        x11ShouldCloseLib_ = false;
        if (x11Lib_ == nullptr)
        {
            x11Lib_ = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
            x11ShouldCloseLib_ = (x11Lib_ != nullptr);
        }
        if (x11Lib_ == nullptr)
            return 0ul;

        using OpenDisplayFn = void* (*)(const char*);
        using CreateSimpleWindowFn = unsigned long (*)(void*, unsigned long, int, int, unsigned int, unsigned int, unsigned int, unsigned long, unsigned long);
        using MapWindowFn = int (*)(void*, unsigned long);
        using SyncFn = int (*)(void*, int);

        auto openDisplay = reinterpret_cast<OpenDisplayFn>(::dlsym(x11Lib_, "XOpenDisplay"));
        auto createSimpleWin = reinterpret_cast<CreateSimpleWindowFn>(::dlsym(x11Lib_, "XCreateSimpleWindow"));
        auto mapWindow = reinterpret_cast<MapWindowFn>(::dlsym(x11Lib_, "XMapWindow"));
        auto syncFn = reinterpret_cast<SyncFn>(::dlsym(x11Lib_, "XSync"));

        if (openDisplay == nullptr || createSimpleWin == nullptr || mapWindow == nullptr)
        {
            destroyX11Container(false);
            return 0ul;
        }

        // Keep x11Display_ open for the lifetime of x11ContainerWindow_ because closing an X11
        // Display connection immediately destroys all Windows created on it.
        x11Display_ = openDisplay(nullptr);
        if (x11Display_ == nullptr)
        {
            destroyX11Container(false);
            return 0ul;
        }

        x11ContainerWindow_ = createSimpleWin(
            x11Display_, parentWin,
            rect.x, rect.y, rect.w, rect.h,
            0u, 0ul, 0x141418ul);

        if (x11ContainerWindow_ == 0ul)
        {
            destroyX11Container(false);
            return 0ul;
        }

        mapWindow(x11Display_, x11ContainerWindow_);
        // XSync ensures the server has created and mapped the child container Window before
        // the plugin opens its own X11 connection inside extGui->set_parent().
        if (syncFn != nullptr)
            syncFn(x11Display_, 0);
        return x11ContainerWindow_;
    }

    void updateX11ContainerBounds() noexcept
    {
        if (x11Display_ == nullptr || x11ContainerWindow_ == 0ul || x11Lib_ == nullptr)
            return;
        auto* peer = getPeer();
        if (peer == nullptr)
            return;

        using MoveResizeFn = int (*)(void*, unsigned long, int, int, unsigned int, unsigned int);
        using FlushFn = int (*)(void*);

        auto moveResize = reinterpret_cast<MoveResizeFn>(::dlsym(x11Lib_, "XMoveResizeWindow"));
        auto flushFn = reinterpret_cast<FlushFn>(::dlsym(x11Lib_, "XFlush"));
        if (moveResize == nullptr)
            return;

        const auto rect = computePeerRelativeRect(peer);
        moveResize(x11Display_, x11ContainerWindow_, rect.x, rect.y, rect.w, rect.h);
        if (flushFn != nullptr)
            flushFn(x11Display_);
    }

    void destroyX11Container(bool destroyWindow) noexcept
    {
        if (x11Display_ != nullptr && x11Lib_ != nullptr)
        {
            using DestroyWindowFn = int (*)(void*, unsigned long);
            using SyncFn = int (*)(void*, int);
            using CloseDisplayFn = int (*)(void*);
            using X11ErrorHandler = int (*)(void*, void*);
            using SetErrorHandlerFn = X11ErrorHandler (*)(X11ErrorHandler);

            auto destroyWin = reinterpret_cast<DestroyWindowFn>(::dlsym(x11Lib_, "XDestroyWindow"));
            auto syncFn = reinterpret_cast<SyncFn>(::dlsym(x11Lib_, "XSync"));
            auto closeDisplay = reinterpret_cast<CloseDisplayFn>(::dlsym(x11Lib_, "XCloseDisplay"));
            auto setErrHandler = reinterpret_cast<SetErrorHandlerFn>(::dlsym(x11Lib_, "XSetErrorHandler"));

            if (destroyWindow && x11ContainerWindow_ != 0ul && destroyWin != nullptr)
            {
                X11ErrorHandler prev = (setErrHandler != nullptr) ? setErrHandler(&ignoreX11Error) : nullptr;
                destroyWin(x11Display_, x11ContainerWindow_);
                if (syncFn != nullptr)
                    syncFn(x11Display_, 0);
                if (setErrHandler != nullptr)
                    setErrHandler(prev);
            }
            if (closeDisplay != nullptr)
                closeDisplay(x11Display_);
        }

        x11Display_ = nullptr;
        x11ContainerWindow_ = 0ul;
        if (x11ShouldCloseLib_ && x11Lib_ != nullptr)
            ::dlclose(x11Lib_);
        x11Lib_ = nullptr;
        x11ShouldCloseLib_ = false;
    }

    void* x11Lib_ = nullptr;
    bool x11ShouldCloseLib_ = false;
    void* x11Display_ = nullptr;
    unsigned long x11ContainerWindow_ = 0ul;
#else
    void updateX11ContainerBounds() noexcept {}
    void destroyX11Container(bool) noexcept {}
#endif

    void tryAttachToPeer()
    {
        // Wait until the host window is showing so X11 window flags (resizable/always-on-top)
        // have finalized the native peer before extGui->set_parent() embeds a child window.
        if (!bridge_ || api_ == nullptr || !isShowing())
            return;

        auto* peer = getPeer();
        if (peer == nullptr)
            return;
        void* nativeHandle = peer->getNativeHandle();
        if (nativeHandle == nullptr)
            return;

        const auto handleValue = reinterpret_cast<uintptr_t>(nativeHandle);
        if (handleValue == 0)
            return;

        const clap_plugin_t* plugin = nullptr;
        const clap_plugin_gui_t* extGui = nullptr;
        bool canResize = false;
        bool peerChanged = false;
        {
            std::lock_guard<std::mutex> lock(bridge_->mutex);
            if (!bridge_->guiCreated || bridge_->plugin == nullptr || bridge_->extGui == nullptr)
                return;

            if (bridge_->attachedToPeer)
            {
                if (bridge_->attachedNativeHandle == handleValue)
                    return;

                // The host's native peer was recreated; tear down and re-create on the new handle.
                peerChanged = true;
                bridge_->attachedToPeer = false;
                bridge_->guiShown = false;
                bridge_->attachedNativeHandle = 0;
            }

            plugin = bridge_->plugin;
            extGui = bridge_->extGui;
            canResize = bridge_->canResize;
        }

        if (peerChanged)
        {
            if (extGui->destroy != nullptr)
                extGui->destroy(plugin);
            destroyX11Container(false);
            if (extGui->create == nullptr || !extGui->create(plugin, api_, false))
            {
                std::lock_guard<std::mutex> lock(bridge_->mutex);
                bridge_->guiCreated = false;
                bridge_->lastError = "CLAP extGui->create() failed after peer recreation";
                return;
            }
        }

        clap_window_t win{};
        win.api = api_;
#if defined(_WIN32)
        win.win32 = nativeHandle;
#elif defined(__linux__)
        const unsigned long containerWin = createX11Container(
            static_cast<unsigned long>(handleValue),
            computePeerRelativeRect(peer));
        win.x11 = static_cast<clap_xwnd>(containerWin != 0ul ? containerWin : static_cast<unsigned long>(handleValue));
#else
        win.ptr = nativeHandle;
#endif

        if (extGui->set_parent != nullptr && !extGui->set_parent(plugin, &win))
        {
            std::lock_guard<std::mutex> lock(bridge_->mutex);
            bridge_->lastError = "CLAP extGui->set_parent() failed";
            return;
        }

        if (canResize && extGui->set_size != nullptr && getWidth() > 0 && getHeight() > 0)
            extGui->set_size(plugin, static_cast<uint32_t>(getWidth()), static_cast<uint32_t>(getHeight()));

        bool shown = false;
        if (extGui->show != nullptr)
            shown = extGui->show(plugin);

        {
            std::lock_guard<std::mutex> lock(bridge_->mutex);
            bridge_->attachedToPeer = true;
            bridge_->attachedNativeHandle = handleValue;
            bridge_->guiShown = shown || (extGui->show == nullptr);
        }
    }

    std::shared_ptr<ClapPluginNode::GuiBridge> bridge_;
    const char* api_ = nullptr;
};

} // namespace

// ============================================================================
// ClapPluginNode
// ============================================================================

ClapPluginNode::ClapPluginNode(PluginDescriptor desc,
                               void* libraryHandle,
                               const clap_plugin_entry_t* entry,
                               const clap_plugin_t* plugin,
                               std::unique_ptr<clap_host_t> host)
    : descriptor_(std::move(desc))
    , libraryHandle_(libraryHandle)
    , entry_(entry)
    , plugin_(plugin)
    , host_(std::move(host))
    , guiBridge_(std::make_shared<GuiBridge>())
    , hostState_(std::make_shared<HostState>())
    , mainThreadId_(std::this_thread::get_id())
{
    if (!host_)
        host_ = std::make_unique<clap_host_t>(makeClapHost(this));
    else
        host_->host_data = this;

    inputEvents_.ctx = this;
    inputEvents_.size = &ClapPluginNode::inputEventsSize;
    inputEvents_.get = &ClapPluginNode::inputEventsGet;

    outputEvents_.ctx = this;
    outputEvents_.try_push = &ClapPluginNode::outputEventsTryPush;

    if (plugin_ != nullptr && plugin_->get_extension != nullptr)
    {
        extParams_ = static_cast<const clap_plugin_params_t*>(plugin_->get_extension(plugin_, CLAP_EXT_PARAMS));
        extLatency_ = static_cast<const clap_plugin_latency_t*>(plugin_->get_extension(plugin_, CLAP_EXT_LATENCY));
        extState_ = static_cast<const clap_plugin_state_t*>(plugin_->get_extension(plugin_, CLAP_EXT_STATE));
        extGui_ = static_cast<const clap_plugin_gui_t*>(plugin_->get_extension(plugin_, CLAP_EXT_GUI));
        extTimer_ = static_cast<const clap_plugin_timer_support_t*>(plugin_->get_extension(plugin_, CLAP_EXT_TIMER_SUPPORT));
#if defined(__linux__)
        extPosixFd_ = static_cast<const clap_plugin_posix_fd_support_t*>(
            plugin_->get_extension(plugin_, CLAP_EXT_POSIX_FD_SUPPORT));
#endif
    }

    {
        std::lock_guard<std::mutex> lock(hostState_->mutex);
        hostState_->plugin = plugin_;
        hostState_->extTimer = extTimer_;
#if defined(__linux__)
        hostState_->extPosixFd = extPosixFd_;
#endif
    }

    refreshParams();
}

ClapPluginNode::~ClapPluginNode()
{
    teardownGuiLockedOrSafe();
    teardownHostCallbacks();

    if (host_ != nullptr)
        host_->host_data = nullptr;

    if (plugin_ != nullptr)
    {
        if (isProcessing_.exchange(false, std::memory_order_acq_rel) && plugin_->stop_processing != nullptr)
        {
            ScopedClapAudioThread audioScope;
            plugin_->stop_processing(plugin_);
        }
        if (isActivated_.exchange(false, std::memory_order_acq_rel) && plugin_->deactivate != nullptr)
            plugin_->deactivate(plugin_);
        if (plugin_->destroy != nullptr)
            plugin_->destroy(plugin_);
        plugin_ = nullptr;
    }

    if (entry_ != nullptr && entry_->deinit != nullptr)
        entry_->deinit();
    entry_ = nullptr;

    closeDynamicLibrary(libraryHandle_);
    libraryHandle_ = nullptr;
}

const PluginDescriptor& ClapPluginNode::descriptor() const noexcept
{
    return descriptor_;
}

void ClapPluginNode::prepare(double sampleRate, int maxBlockSize)
{
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
    maxBlockSize_ = std::max(1, maxBlockSize);

    scratchInL_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
    scratchInR_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
    scratchOutL_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);
    scratchOutR_.assign(static_cast<std::size_t>(maxBlockSize_), 0.0f);

    if (plugin_ == nullptr)
        return;

    if (isProcessing_.exchange(false, std::memory_order_acq_rel) && plugin_->stop_processing != nullptr)
    {
        ScopedClapAudioThread audioScope;
        plugin_->stop_processing(plugin_);
    }
    if (isActivated_.exchange(false, std::memory_order_acq_rel) && plugin_->deactivate != nullptr)
        plugin_->deactivate(plugin_);

    if (plugin_->activate != nullptr)
    {
        const bool activated = plugin_->activate(plugin_,
                                                 sampleRate_,
                                                 1u,
                                                 static_cast<uint32_t>(maxBlockSize_));
        isActivated_.store(activated, std::memory_order_release);
    }

    // Per CLAP spec, start_processing() must be invoked on the audio thread;
    // processBlock() calls it lazily on the first active audio block.
    onLatencyChanged();
    steadyTime_ = 0;
}

void ClapPluginNode::reset() noexcept
{
    if (plugin_ != nullptr && plugin_->reset != nullptr)
    {
        ScopedClapAudioThread audioScope;
        plugin_->reset(plugin_);
    }
    steadyTime_ = 0;
}

uint32_t CLAP_ABI ClapPluginNode::inputEventsSize(const clap_input_events_t* list) noexcept
{
    if (list == nullptr || list->ctx == nullptr)
        return 0;
    return static_cast<const ClapPluginNode*>(list->ctx)->eventCount_;
}

const clap_event_header_t* CLAP_ABI ClapPluginNode::inputEventsGet(const clap_input_events_t* list,
                                                                   uint32_t index) noexcept
{
    if (list == nullptr || list->ctx == nullptr)
        return nullptr;
    const auto* self = static_cast<const ClapPluginNode*>(list->ctx);
    if (index >= self->eventCount_)
        return nullptr;
    return &self->eventStorage_[index].header;
}

bool CLAP_ABI ClapPluginNode::outputEventsTryPush(const clap_output_events_t* /*list*/,
                                                  const clap_event_header_t* /*event*/) noexcept
{
    return true;
}

void ClapPluginNode::processBlock(float* left,
                                  float* right,
                                  int numSamples,
                                  const PluginEventSlice& events) noexcept
{
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    ScopedClapAudioThread audioThreadScope;

    if (bypassed_.load(std::memory_order_relaxed) || plugin_ == nullptr || !isActivated_.load(std::memory_order_acquire))
    {
        if (descriptor_.isInstrument)
        {
            std::fill(left, left + numSamples, 0.0f);
            std::fill(right, right + numSamples, 0.0f);
        }
        return;
    }

    // CLAP spec requires start_processing() to be called on the audio thread.
    if (!isProcessing_.load(std::memory_order_relaxed))
    {
        if (plugin_->start_processing != nullptr && !plugin_->start_processing(plugin_))
        {
            if (descriptor_.isInstrument)
            {
                std::fill(left, left + numSamples, 0.0f);
                std::fill(right, right + numSamples, 0.0f);
            }
            return;
        }
        isProcessing_.store(true, std::memory_order_release);
    }

    const int n = std::min(numSamples, maxBlockSize_);

    // Build pre-allocated CLAP input event list (zero heap allocations)
    eventCount_ = 0;
    if (events.events != nullptr)
    {
        for (int i = 0; i < events.count && eventCount_ < kMaxEventsPerBlock; ++i)
        {
            const auto& ev = events.events[i];
            const uint32_t time = static_cast<uint32_t>(std::clamp(ev.sampleOffset, 0, n - 1));
            auto& slot = eventStorage_[eventCount_];

            switch (ev.kind)
            {
                case PluginEventKind::NoteOn:
                {
                    slot.note = {};
                    slot.note.header.size = sizeof(clap_event_note_t);
                    slot.note.header.time = time;
                    slot.note.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.note.header.type = CLAP_EVENT_NOTE_ON;
                    slot.note.header.flags = 0;
                    slot.note.note_id = -1;
                    slot.note.port_index = 0;
                    slot.note.channel = 0;
                    slot.note.key = static_cast<int16_t>(std::clamp(ev.midiNote, 0, 127));
                    slot.note.velocity = static_cast<double>(std::clamp(ev.velocity, 0.0f, 1.0f));
                    ++eventCount_;
                    break;
                }
                case PluginEventKind::NoteOff:
                {
                    slot.note = {};
                    slot.note.header.size = sizeof(clap_event_note_t);
                    slot.note.header.time = time;
                    slot.note.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.note.header.type = CLAP_EVENT_NOTE_OFF;
                    slot.note.header.flags = 0;
                    slot.note.note_id = -1;
                    slot.note.port_index = 0;
                    slot.note.channel = 0;
                    slot.note.key = static_cast<int16_t>(std::clamp(ev.midiNote, 0, 127));
                    slot.note.velocity = 0.0;
                    ++eventCount_;
                    break;
                }
                case PluginEventKind::PitchSlide:
                {
                    slot.expression = {};
                    slot.expression.header.size = sizeof(clap_event_note_expression_t);
                    slot.expression.header.time = time;
                    slot.expression.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.expression.header.type = CLAP_EVENT_NOTE_EXPRESSION;
                    slot.expression.header.flags = 0;
                    slot.expression.expression_id = CLAP_NOTE_EXPRESSION_TUNING;
                    slot.expression.note_id = -1;
                    slot.expression.port_index = 0;
                    slot.expression.channel = 0;
                    slot.expression.key = -1;
                    slot.expression.value = static_cast<double>(ev.midiNote - 60);
                    ++eventCount_;
                    break;
                }
                case PluginEventKind::ParamChange:
                {
                    setParamNormalized(ev.paramId, ev.paramValue);
                    slot.param = {};
                    slot.param.header.size = sizeof(clap_event_param_value_t);
                    slot.param.header.time = time;
                    slot.param.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
                    slot.param.header.type = CLAP_EVENT_PARAM_VALUE;
                    slot.param.header.flags = 0;
                    slot.param.param_id = ev.paramId;
                    slot.param.cookie = nullptr;
                    slot.param.note_id = -1;
                    slot.param.port_index = -1;
                    slot.param.channel = -1;
                    slot.param.key = -1;
                    slot.param.value = normalizedToPlain(ev.paramId, ev.paramValue);
                    ++eventCount_;
                    break;
                }
            }
        }
    }

    if (descriptor_.isInstrument)
    {
        std::fill(scratchInL_.begin(), scratchInL_.begin() + n, 0.0f);
        std::fill(scratchInR_.begin(), scratchInR_.begin() + n, 0.0f);
    }
    else
    {
        std::memcpy(scratchInL_.data(), left, static_cast<std::size_t>(n) * sizeof(float));
        std::memcpy(scratchInR_.data(), right, static_cast<std::size_t>(n) * sizeof(float));
    }

    std::fill(scratchOutL_.begin(), scratchOutL_.begin() + n, 0.0f);
    std::fill(scratchOutR_.begin(), scratchOutR_.begin() + n, 0.0f);

    float* inPtrs[2] = {scratchInL_.data(), scratchInR_.data()};
    float* outPtrs[2] = {scratchOutL_.data(), scratchOutR_.data()};

    clap_audio_buffer_t inBuf{};
    inBuf.data32 = inPtrs;
    inBuf.data64 = nullptr;
    inBuf.channel_count = 2;
    inBuf.latency = 0;
    inBuf.constant_mask = 0;

    clap_audio_buffer_t outBuf{};
    outBuf.data32 = outPtrs;
    outBuf.data64 = nullptr;
    outBuf.channel_count = 2;
    outBuf.latency = 0;
    outBuf.constant_mask = 0;

    clap_process_t process{};
    process.steady_time = steadyTime_;
    process.frames_count = static_cast<uint32_t>(n);
    process.transport = nullptr;
    process.audio_inputs = descriptor_.isInstrument ? nullptr : &inBuf;
    process.audio_inputs_count = descriptor_.isInstrument ? 0u : 1u;
    process.audio_outputs = &outBuf;
    process.audio_outputs_count = 1u;
    process.in_events = &inputEvents_;
    process.out_events = &outputEvents_;

    if (plugin_->process != nullptr)
        plugin_->process(plugin_, &process);

    steadyTime_ += n;

    std::memcpy(left, scratchOutL_.data(), static_cast<std::size_t>(n) * sizeof(float));
    std::memcpy(right, scratchOutR_.data(), static_cast<std::size_t>(n) * sizeof(float));
}

int ClapPluginNode::ownLatencySamples() const noexcept
{
    if (bypassed_.load(std::memory_order_relaxed))
        return 0;
    return latencySamples_.load(std::memory_order_relaxed);
}

bool ClapPluginNode::isBypassed() const noexcept
{
    return bypassed_.load(std::memory_order_relaxed);
}

void ClapPluginNode::setBypassed(bool bypassed) noexcept
{
    bypassed_.store(bypassed, std::memory_order_relaxed);
}

void ClapPluginNode::onLatencyChanged() noexcept
{
    if (plugin_ != nullptr && extLatency_ != nullptr && extLatency_->get != nullptr)
    {
        latencySamples_.store(static_cast<int>(extLatency_->get(plugin_)), std::memory_order_relaxed);
    }
}

void ClapPluginNode::refreshParams()
{
    params_.clear();
    paramValues_.clear();

    if (plugin_ == nullptr || extParams_ == nullptr || extParams_->count == nullptr || extParams_->get_info == nullptr)
        return;

    const uint32_t count = extParams_->count(plugin_);
    params_.reserve(count);
    paramValues_.reserve(count);

    for (uint32_t i = 0; i < count; ++i)
    {
        clap_param_info_t info{};
        if (!extParams_->get_info(plugin_, i, &info))
            continue;

        ParamMeta meta;
        meta.id = info.id;
        meta.name = info.name;
        meta.minValue = info.min_value;
        meta.maxValue = info.max_value;
        meta.defaultValue = info.default_value;
        params_.push_back(meta);

        double val = info.default_value;
        if (extParams_->get_value != nullptr)
            extParams_->get_value(plugin_, info.id, &val);
        paramValues_.push_back(plainToNormalized(info.id, val));
    }
}

double ClapPluginNode::normalizedToPlain(uint32_t paramId, float normalized) const noexcept
{
    const float n = std::clamp(normalized, 0.0f, 1.0f);
    for (const auto& meta : params_)
    {
        if (meta.id == paramId)
            return meta.minValue + static_cast<double>(n) * (meta.maxValue - meta.minValue);
    }
    return static_cast<double>(n);
}

float ClapPluginNode::plainToNormalized(uint32_t paramId, double plain) const noexcept
{
    for (const auto& meta : params_)
    {
        if (meta.id == paramId)
        {
            const double span = meta.maxValue - meta.minValue;
            if (span <= 0.0)
                return 0.0f;
            return std::clamp(static_cast<float>((plain - meta.minValue) / span), 0.0f, 1.0f);
        }
    }
    return std::clamp(static_cast<float>(plain), 0.0f, 1.0f);
}

int ClapPluginNode::paramCount() const noexcept
{
    return static_cast<int>(params_.size());
}

PluginParamInfo ClapPluginNode::paramInfo(int index) const
{
    PluginParamInfo out;
    if (index < 0 || index >= static_cast<int>(params_.size()))
        return out;

    const auto idx = static_cast<std::size_t>(index);
    const auto& meta = params_[idx];
    out.id = meta.id;
    out.name = meta.name;
    out.defaultNormalized = plainToNormalized(meta.id, meta.defaultValue);
    out.currentNormalized = paramValues_[idx];

    if (plugin_ != nullptr && extParams_ != nullptr && extParams_->value_to_text != nullptr)
    {
        char textBuf[128] = {};
        const double plain = normalizedToPlain(meta.id, out.currentNormalized);
        if (extParams_->value_to_text(plugin_, meta.id, plain, textBuf, sizeof(textBuf)))
            out.formattedValue = textBuf;
    }

    if (out.formattedValue.empty())
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(out.currentNormalized));
        out.formattedValue = buf;
    }
    return out;
}

void ClapPluginNode::setParamNormalized(uint32_t paramId, float normalizedValue) noexcept
{
    const float clamped = std::clamp(normalizedValue, 0.0f, 1.0f);
    for (std::size_t i = 0; i < params_.size(); ++i)
    {
        if (params_[i].id == paramId)
        {
            paramValues_[i] = clamped;
            break;
        }
    }
}

float ClapPluginNode::getParamNormalized(uint32_t paramId) const noexcept
{
    for (std::size_t i = 0; i < params_.size(); ++i)
    {
        if (params_[i].id == paramId)
            return paramValues_[i];
    }
    return 0.0f;
}

std::vector<uint8_t> ClapPluginNode::saveStateBytes() const
{
    std::vector<uint8_t> bytes;
    if (plugin_ == nullptr || extState_ == nullptr || extState_->save == nullptr)
        return bytes;

    VectorOStream os{};
    os.bytes = &bytes;
    os.stream.ctx = &bytes;
    os.stream.write = &vectorWrite;

    if (!extState_->save(plugin_, &os.stream))
        bytes.clear();
    return bytes;
}

bool ClapPluginNode::loadStateBytes(const std::vector<uint8_t>& bytes)
{
    if (plugin_ == nullptr || extState_ == nullptr || extState_->load == nullptr || bytes.empty())
        return false;

    VectorIStream is{};
    is.bytes = &bytes;
    is.pos = 0;
    is.stream.ctx = &is;
    is.stream.read = &vectorRead;

    const bool ok = extState_->load(plugin_, &is.stream);
    if (ok)
        refreshParams();
    return ok;
}

const char* ClapPluginNode::selectClapGuiApi() noexcept
{
#if defined(_WIN32)
    return CLAP_WINDOW_API_WIN32;
#elif defined(__linux__)
    return CLAP_WINDOW_API_X11;
#else
    return nullptr;
#endif
}

bool ClapPluginNode::hasEditor() const noexcept
{
    if (plugin_ == nullptr || extGui_ == nullptr)
        return false;
    const char* api = selectClapGuiApi();
    if (api == nullptr || extGui_->is_api_supported == nullptr)
        return false;
    return extGui_->is_api_supported(plugin_, api, false);
}

void* ClapPluginNode::createJuceEditorComponent()
{
    lastEditorError_.clear();
    if (guiBridge_)
    {
        std::lock_guard<std::mutex> lock(guiBridge_->mutex);
        guiBridge_->lastError.clear();
    }

    if (plugin_ == nullptr)
    {
        lastEditorError_ = "CLAP plugin instance is not loaded";
        return nullptr;
    }

    if (extGui_ == nullptr)
    {
        lastEditorError_ = "CLAP plugin '" + descriptor_.name + "' does not provide clap.gui extension";
        return nullptr;
    }

    const char* api = selectClapGuiApi();
    if (api == nullptr)
    {
        lastEditorError_ = "CLAP GUI window API unsupported on this platform";
        return nullptr;
    }

    if (extGui_->is_api_supported == nullptr || !extGui_->is_api_supported(plugin_, api, false))
    {
        lastEditorError_ = "CLAP GUI API '" + std::string(api) + "' unsupported by '" + descriptor_.name + "'";
        return nullptr;
    }

    // Tear down any previous GUI instance before creating a fresh one.
    destroyClapGuiSafely(guiBridge_, nullptr, false);

    if (extGui_->create == nullptr || !extGui_->create(plugin_, api, false))
    {
        lastEditorError_ = "CLAP extGui->create() failed for '" + descriptor_.name + "' (api=" + api + ")";
        return nullptr;
    }

    uint32_t width = 640u;
    uint32_t height = 480u;
    if (extGui_->get_size != nullptr)
    {
        uint32_t queriedW = 0u;
        uint32_t queriedH = 0u;
        if (extGui_->get_size(plugin_, &queriedW, &queriedH) && queriedW > 0u && queriedH > 0u)
        {
            width = queriedW;
            height = queriedH;
        }
    }

    const bool canResize = (extGui_->can_resize != nullptr) ? extGui_->can_resize(plugin_) : false;
    auto* comp = new ClapGuiComponent(guiBridge_, api, static_cast<int>(width), static_cast<int>(height));

    {
        std::lock_guard<std::mutex> lock(guiBridge_->mutex);
        guiBridge_->plugin = plugin_;
        guiBridge_->extGui = extGui_;
        guiBridge_->component = comp;
        guiBridge_->guiCreated = true;
        guiBridge_->guiShown = false;
        guiBridge_->attachedToPeer = false;
        guiBridge_->attachedNativeHandle = 0;
        guiBridge_->canResize = canResize;
        guiBridge_->inHostResize = false;
    }

    return static_cast<void*>(comp);
}

std::string ClapPluginNode::lastEditorError() const
{
    if (!lastEditorError_.empty())
        return lastEditorError_;
    if (guiBridge_)
    {
        std::lock_guard<std::mutex> lock(guiBridge_->mutex);
        return guiBridge_->lastError;
    }
    return {};
}

void ClapPluginNode::teardownGuiLockedOrSafe() noexcept
{
    destroyClapGuiSafely(guiBridge_, nullptr, true);
}

void ClapPluginNode::teardownHostCallbacks() noexcept
{
    if (!hostState_)
        return;

    hostState_->alive.store(false, std::memory_order_release);

    std::unordered_map<clap_id, std::unique_ptr<juce::Timer>> timersToStop;
#if defined(__linux__)
    std::unordered_map<int, clap_posix_fd_flags_t> fdsToUnregister;
#endif

    {
        std::lock_guard<std::mutex> lock(hostState_->mutex);
        hostState_->plugin = nullptr;
        hostState_->extTimer = nullptr;
        timersToStop.swap(hostState_->timers);
#if defined(__linux__)
        hostState_->extPosixFd = nullptr;
        fdsToUnregister.swap(hostState_->registeredFds);
#endif
    }

    for (auto& [id, timer] : timersToStop)
    {
        (void)id;
        if (timer != nullptr)
            timer->stopTimer();
    }
    timersToStop.clear();

#if defined(__linux__)
    for (const auto& [fd, flags] : fdsToUnregister)
    {
        (void)flags;
        juce::LinuxEventLoop::unregisterFdCallback(fd);
    }
    fdsToUnregister.clear();
#endif
}

void ClapPluginNode::onRequestCallback() noexcept
{
    if (!hostState_ || !hostState_->alive.load(std::memory_order_acquire))
        return;

    // Coalesce repeated audio-thread requests so at most one async callback is queued.
    if (hostState_->callbackPending.exchange(true, std::memory_order_acq_rel))
        return;

    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
    {
        hostState_->callbackPending.store(false, std::memory_order_release);
        return;
    }

    try
    {
        std::weak_ptr<HostState> weak = hostState_;
        juce::MessageManager::callAsync([weak]() {
            auto state = weak.lock();
            if (!state)
                return;
            // Clear pending before invoking on_main_thread so re-entrant requests are preserved.
            state->callbackPending.store(false, std::memory_order_release);
            if (!state->alive.load(std::memory_order_acquire))
                return;

            const clap_plugin_t* plugin = nullptr;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (!state->alive.load(std::memory_order_acquire))
                    return;
                plugin = state->plugin;
            }
            if (plugin != nullptr && plugin->on_main_thread != nullptr)
                plugin->on_main_thread(plugin);
        });
    }
    catch (...)
    {
        hostState_->callbackPending.store(false, std::memory_order_release);
    }
}

bool ClapPluginNode::onTimerRegister(uint32_t periodMs, clap_id* timerId) noexcept
{
    if (timerId == nullptr || !hostState_ || !hostState_->alive.load(std::memory_order_acquire))
        return false;

    try
    {
        const clap_plugin_timer_support_t* extTimer = extTimer_;
        if (extTimer == nullptr && plugin_ != nullptr && plugin_->get_extension != nullptr)
        {
            extTimer = static_cast<const clap_plugin_timer_support_t*>(
                plugin_->get_extension(plugin_, CLAP_EXT_TIMER_SUPPORT));
            extTimer_ = extTimer;
        }
        if (extTimer == nullptr || extTimer->on_timer == nullptr)
            return false;

        const int clampedMs = static_cast<int>(std::clamp<uint32_t>(periodMs, 1u, 600000u));
        clap_id assignedId = CLAP_INVALID_ID;
        juce::Timer* rawTimer = nullptr;

        {
            std::lock_guard<std::mutex> lock(hostState_->mutex);
            if (!hostState_->alive.load(std::memory_order_acquire))
                return false;
            hostState_->extTimer = extTimer;

            assignedId = hostState_->nextTimerId++;
            if (assignedId == CLAP_INVALID_ID)
                assignedId = hostState_->nextTimerId++;

            auto timer = std::make_unique<ClapHostTimer>(hostState_, assignedId);
            rawTimer = timer.get();
            hostState_->timers.emplace(assignedId, std::move(timer));
        }

        if (rawTimer != nullptr && juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            rawTimer->startTimer(clampedMs);

        *timerId = assignedId;
        return true;
    }
    catch (...)
    {
        return false;
    }
}

bool ClapPluginNode::onTimerUnregister(clap_id timerId) noexcept
{
    if (!hostState_)
        return false;

    std::unique_ptr<juce::Timer> removed;
    {
        std::lock_guard<std::mutex> lock(hostState_->mutex);
        const auto it = hostState_->timers.find(timerId);
        if (it == hostState_->timers.end())
            return false;
        removed = std::move(it->second);
        hostState_->timers.erase(it);
    }

    if (removed != nullptr)
        removed->stopTimer();
    return true;
}

#if defined(__linux__)
bool ClapPluginNode::onPosixFdRegister(int fd, clap_posix_fd_flags_t flags) noexcept
{
    if (fd < 0 || !hostState_ || !hostState_->alive.load(std::memory_order_acquire))
        return false;

    try
    {
        const clap_plugin_posix_fd_support_t* extFd = extPosixFd_;
        if (extFd == nullptr && plugin_ != nullptr && plugin_->get_extension != nullptr)
        {
            extFd = static_cast<const clap_plugin_posix_fd_support_t*>(
                plugin_->get_extension(plugin_, CLAP_EXT_POSIX_FD_SUPPORT));
            extPosixFd_ = extFd;
        }
        if (extFd == nullptr || extFd->on_fd == nullptr)
            return false;

        {
            std::lock_guard<std::mutex> lock(hostState_->mutex);
            if (!hostState_->alive.load(std::memory_order_acquire))
                return false;
            if (hostState_->registeredFds.find(fd) != hostState_->registeredFds.end())
                return false;
            hostState_->extPosixFd = extFd;
            hostState_->registeredFds.emplace(fd, flags);
        }

        std::weak_ptr<HostState> weak = hostState_;
        const short eventMask = clapFlagsToPollMask(flags);
        juce::LinuxEventLoop::registerFdCallback(
            fd,
            [weak](int firedFd) {
                auto state = weak.lock();
                if (!state || !state->alive.load(std::memory_order_acquire))
                    return;

                const clap_plugin_t* plugin = nullptr;
                const clap_plugin_posix_fd_support_t* ext = nullptr;
                clap_posix_fd_flags_t registeredFlags = 0u;
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if (!state->alive.load(std::memory_order_acquire))
                        return;
                    const auto it = state->registeredFds.find(firedFd);
                    if (it == state->registeredFds.end())
                        return;
                    plugin = state->plugin;
                    ext = state->extPosixFd;
                    registeredFlags = it->second;
                }

                if (plugin == nullptr || ext == nullptr || ext->on_fd == nullptr)
                    return;

                clap_posix_fd_flags_t readyFlags = 0u;
                struct pollfd pfd{};
                pfd.fd = firedFd;
                pfd.events = clapFlagsToPollMask(registeredFlags);
                if (::poll(&pfd, 1, 0) > 0)
                {
                    if ((pfd.revents & POLLIN) != 0 && (registeredFlags & CLAP_POSIX_FD_READ) != 0u)
                        readyFlags |= CLAP_POSIX_FD_READ;
                    if ((pfd.revents & POLLOUT) != 0 && (registeredFlags & CLAP_POSIX_FD_WRITE) != 0u)
                        readyFlags |= CLAP_POSIX_FD_WRITE;
                    if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 && (registeredFlags & CLAP_POSIX_FD_ERROR) != 0u)
                        readyFlags |= CLAP_POSIX_FD_ERROR;
                }
                if (readyFlags == 0u)
                    readyFlags = registeredFlags;

                ext->on_fd(plugin, firedFd, readyFlags);
            },
            eventMask);

        return true;
    }
    catch (...)
    {
        return false;
    }
}

bool ClapPluginNode::onPosixFdModify(int fd, clap_posix_fd_flags_t flags) noexcept
{
    if (fd < 0 || !hostState_ || !hostState_->alive.load(std::memory_order_acquire))
        return false;

    try
    {
        {
            std::lock_guard<std::mutex> lock(hostState_->mutex);
            if (!hostState_->alive.load(std::memory_order_acquire))
                return false;
            const auto it = hostState_->registeredFds.find(fd);
            if (it == hostState_->registeredFds.end())
                return false;
            it->second = flags;
        }

        juce::LinuxEventLoop::unregisterFdCallback(fd);

        std::weak_ptr<HostState> weak = hostState_;
        const short eventMask = clapFlagsToPollMask(flags);
        juce::LinuxEventLoop::registerFdCallback(
            fd,
            [weak](int firedFd) {
                auto state = weak.lock();
                if (!state || !state->alive.load(std::memory_order_acquire))
                    return;

                const clap_plugin_t* plugin = nullptr;
                const clap_plugin_posix_fd_support_t* ext = nullptr;
                clap_posix_fd_flags_t registeredFlags = 0u;
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if (!state->alive.load(std::memory_order_acquire))
                        return;
                    const auto it = state->registeredFds.find(firedFd);
                    if (it == state->registeredFds.end())
                        return;
                    plugin = state->plugin;
                    ext = state->extPosixFd;
                    registeredFlags = it->second;
                }

                if (plugin == nullptr || ext == nullptr || ext->on_fd == nullptr)
                    return;

                clap_posix_fd_flags_t readyFlags = 0u;
                struct pollfd pfd{};
                pfd.fd = firedFd;
                pfd.events = clapFlagsToPollMask(registeredFlags);
                if (::poll(&pfd, 1, 0) > 0)
                {
                    if ((pfd.revents & POLLIN) != 0 && (registeredFlags & CLAP_POSIX_FD_READ) != 0u)
                        readyFlags |= CLAP_POSIX_FD_READ;
                    if ((pfd.revents & POLLOUT) != 0 && (registeredFlags & CLAP_POSIX_FD_WRITE) != 0u)
                        readyFlags |= CLAP_POSIX_FD_WRITE;
                    if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 && (registeredFlags & CLAP_POSIX_FD_ERROR) != 0u)
                        readyFlags |= CLAP_POSIX_FD_ERROR;
                }
                if (readyFlags == 0u)
                    readyFlags = registeredFlags;

                ext->on_fd(plugin, firedFd, readyFlags);
            },
            eventMask);

        return true;
    }
    catch (...)
    {
        return false;
    }
}

bool ClapPluginNode::onPosixFdUnregister(int fd) noexcept
{
    if (fd < 0 || !hostState_)
        return false;

    {
        std::lock_guard<std::mutex> lock(hostState_->mutex);
        const auto it = hostState_->registeredFds.find(fd);
        if (it == hostState_->registeredFds.end())
            return false;
        hostState_->registeredFds.erase(it);
    }

    juce::LinuxEventLoop::unregisterFdCallback(fd);
    return true;
}
#endif

void ClapPluginNode::onGuiResizeHintsChanged() noexcept
{
    // No-op: resize bounds are negotiated dynamically via adjust_size / set_size.
}

bool ClapPluginNode::onGuiRequestResize(uint32_t width, uint32_t height) noexcept
{
    if (width == 0u || height == 0u || !guiBridge_)
        return false;

    {
        std::lock_guard<std::mutex> lock(guiBridge_->mutex);
        if (!guiBridge_->guiCreated || guiBridge_->component == nullptr)
            return false;
    }

    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
        return true;

    std::weak_ptr<GuiBridge> weak = guiBridge_;
    juce::MessageManager::callAsync([weak, width, height]() {
        auto bridge = weak.lock();
        if (!bridge)
            return;
        juce::Component* comp = nullptr;
        {
            std::lock_guard<std::mutex> lock(bridge->mutex);
            if (!bridge->guiCreated || bridge->component == nullptr)
                return;
            bridge->inHostResize = true;
            comp = bridge->component;
        }
        comp->setSize(static_cast<int>(width), static_cast<int>(height));
        {
            std::lock_guard<std::mutex> lock(bridge->mutex);
            bridge->inHostResize = false;
        }
    });
    return true;
}

bool ClapPluginNode::onGuiRequestShow() noexcept
{
    if (!guiBridge_)
        return false;
    {
        std::lock_guard<std::mutex> lock(guiBridge_->mutex);
        if (!guiBridge_->guiCreated || guiBridge_->component == nullptr)
            return false;
    }
    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
        return true;

    std::weak_ptr<GuiBridge> weak = guiBridge_;
    juce::MessageManager::callAsync([weak]() {
        auto bridge = weak.lock();
        if (!bridge)
            return;
        juce::Component* comp = nullptr;
        {
            std::lock_guard<std::mutex> lock(bridge->mutex);
            comp = bridge->component;
        }
        if (comp != nullptr)
        {
            comp->setVisible(true);
            if (auto* top = comp->getTopLevelComponent())
                top->toFront(true);
        }
    });
    return true;
}

bool ClapPluginNode::onGuiRequestHide() noexcept
{
    if (!guiBridge_)
        return false;
    {
        std::lock_guard<std::mutex> lock(guiBridge_->mutex);
        if (!guiBridge_->guiCreated || guiBridge_->component == nullptr)
            return false;
    }
    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
        return true;

    std::weak_ptr<GuiBridge> weak = guiBridge_;
    juce::MessageManager::callAsync([weak]() {
        auto bridge = weak.lock();
        if (!bridge)
            return;
        juce::Component* comp = nullptr;
        {
            std::lock_guard<std::mutex> lock(bridge->mutex);
            comp = bridge->component;
        }
        if (comp != nullptr)
            comp->setVisible(false);
    });
    return true;
}

void ClapPluginNode::onGuiClosed(bool wasDestroyed) noexcept
{
    if (!guiBridge_)
        return;
    {
        std::lock_guard<std::mutex> lock(guiBridge_->mutex);
        if (wasDestroyed)
        {
            guiBridge_->guiCreated = false;
            guiBridge_->guiShown = false;
            guiBridge_->attachedToPeer = false;
            guiBridge_->attachedNativeHandle = 0;
        }
        else
        {
            guiBridge_->guiShown = false;
        }
    }
    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
        return;

    std::weak_ptr<GuiBridge> weak = guiBridge_;
    juce::MessageManager::callAsync([weak]() {
        auto bridge = weak.lock();
        if (!bridge)
            return;
        juce::Component* comp = nullptr;
        {
            std::lock_guard<std::mutex> lock(bridge->mutex);
            comp = bridge->component;
        }
        if (comp != nullptr)
        {
            if (auto* docWin = comp->findParentComponentOfClass<juce::DocumentWindow>())
                docWin->closeButtonPressed();
        }
    });
}

// ============================================================================
// ClapPluginHost
// ============================================================================

std::vector<PluginDescriptor> ClapPluginHost::probeBinary(const std::string& path,
                                                          std::string& outError)
{
    std::vector<PluginDescriptor> results;
    outError.clear();

    if (path.empty() || !std::filesystem::exists(path))
    {
        outError = "CLAP plugin file not found: " + path;
        return results;
    }

    void* handle = openDynamicLibrary(path, outError);
    if (handle == nullptr)
        return results;

    const auto* entry = static_cast<const clap_plugin_entry_t*>(resolveSymbol(handle, "clap_entry"));
    if (entry == nullptr)
    {
        outError = "Missing clap_entry symbol in: " + path;
        closeDynamicLibrary(handle);
        return results;
    }

    if (!clap_version_is_compatible(entry->clap_version))
    {
        outError = "Incompatible CLAP version in: " + path;
        closeDynamicLibrary(handle);
        return results;
    }

    if (entry->init == nullptr || !entry->init(path.c_str()))
    {
        outError = "clap_entry->init() failed for: " + path;
        closeDynamicLibrary(handle);
        return results;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*>(
        entry->get_factory != nullptr ? entry->get_factory(CLAP_PLUGIN_FACTORY_ID) : nullptr);

    if (factory == nullptr || factory->get_plugin_count == nullptr || factory->get_plugin_descriptor == nullptr)
    {
        outError = "CLAP binary has no plugin factory: " + path;
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return results;
    }

    const int64_t mtime = getFileMtimeSeconds(path);
    const uint32_t count = factory->get_plugin_count(factory);

    for (uint32_t i = 0; i < count; ++i)
    {
        const clap_plugin_descriptor_t* d = factory->get_plugin_descriptor(factory, i);
        if (d == nullptr || d->id == nullptr || d->name == nullptr)
            continue;

        PluginDescriptor desc;
        desc.id = d->id;
        desc.name = d->name;
        desc.vendor = (d->vendor != nullptr) ? d->vendor : "";
        desc.path = path;
        desc.format = PluginFormat::Clap;
        desc.isInstrument = descriptorHasInstrumentFeature(d);
        desc.numInputs = desc.isInstrument ? 0 : 2;
        desc.numOutputs = 2;
        desc.fileMtime = mtime;
        results.push_back(std::move(desc));
    }

    if (entry->deinit != nullptr)
        entry->deinit();
    closeDynamicLibrary(handle);

    if (results.empty())
        outError = "CLAP binary contained zero valid plugin descriptors: " + path;

    return results;
}

PluginLoadResult ClapPluginHost::loadPlugin(const PluginDescriptor& desc,
                                            double sampleRate,
                                            int maxBlockSize)
{
    PluginLoadResult result;

    if (desc.path.empty() || !std::filesystem::exists(desc.path))
    {
        result.error = "CLAP plugin file not found: " + desc.path;
        return result;
    }

    void* handle = openDynamicLibrary(desc.path, result.error);
    if (handle == nullptr)
        return result;

    const auto* entry = static_cast<const clap_plugin_entry_t*>(resolveSymbol(handle, "clap_entry"));
    if (entry == nullptr || !clap_version_is_compatible(entry->clap_version))
    {
        result.error = "Invalid or incompatible CLAP entry in: " + desc.path;
        closeDynamicLibrary(handle);
        return result;
    }

    if (entry->init == nullptr || !entry->init(desc.path.c_str()))
    {
        result.error = "clap_entry->init() failed for: " + desc.path;
        closeDynamicLibrary(handle);
        return result;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*>(
        entry->get_factory != nullptr ? entry->get_factory(CLAP_PLUGIN_FACTORY_ID) : nullptr);

    if (factory == nullptr || factory->create_plugin == nullptr)
    {
        result.error = "CLAP plugin factory missing create_plugin in: " + desc.path;
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return result;
    }

    // Create a stable per-instance heap-allocated host struct owned by ClapPluginNode
    auto host = std::make_unique<clap_host_t>(makeClapHost(nullptr));
    const clap_plugin_t* plugin = factory->create_plugin(factory, host.get(), desc.id.c_str());
    if (plugin == nullptr)
    {
        result.error = "CLAP factory failed to create plugin id '" + desc.id + "' from: " + desc.path;
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return result;
    }

    if (plugin->init == nullptr || !plugin->init(plugin))
    {
        result.error = "CLAP plugin->init() failed for: " + desc.id;
        if (plugin->destroy != nullptr)
            plugin->destroy(plugin);
        if (entry->deinit != nullptr)
            entry->deinit();
        closeDynamicLibrary(handle);
        return result;
    }

    auto node = std::make_shared<ClapPluginNode>(desc, handle, entry, plugin, std::move(host));
    node->prepare(sampleRate, maxBlockSize);
    result.plugin = std::move(node);
    return result;
}

} // namespace leeos
