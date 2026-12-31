#include "ui/PluginEditorWindow.h"
#include "engine/PluginHostProtocol.h"
#include "ui/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

namespace leeos
{

namespace
{

void applyWindowHints(juce::ComponentPeer* peer,
                      uint64_t parentWindowHandle,
                      bool attached,
                      bool isMapped = true) noexcept
{
    if (peer == nullptr)
        return;
    void* childPtr = peer->getNativeHandle();
    if (childPtr == nullptr)
        return;

#if defined(_WIN32)
    (void)attached;
    (void)isMapped;
    HWND childHwnd = reinterpret_cast<HWND>(childPtr);
    SetWindowLongPtrW(childHwnd, GWLP_HWNDPARENT, static_cast<LONG_PTR>(parentWindowHandle));
#elif defined(__linux__)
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

    constexpr unsigned long kXaAtom = 4ul;
    constexpr int kPropModeReplace = 0;

    if (openDisplay != nullptr && closeDisplay != nullptr)
    {
        if (void* dpy = openDisplay(nullptr))
        {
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

            // Set _NET_WM_WINDOW_TYPE so tiling WMs (e.g. i3) float attached overlays at map time.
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

            // Set _NET_WM_STATE_ABOVE directly before mapping, and via ClientMessage once mapped.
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
                        ev.xclient.data[3] = 1L;
                        ev.xclient.data[4] = 0L;

                        const unsigned long root = rootWindow(dpy, defaultScreen(dpy));
                        constexpr long kSubstructureMask = (1L << 19) | (1L << 20);
                        sendEvent(dpy, root, 0, kSubstructureMask, &ev);
                    }
                }
            }

            if (syncFn != nullptr)
                syncFn(dpy, 0);
            else if (flushFn != nullptr)
                flushFn(dpy);
            closeDisplay(dpy);
        }
    }

    if (shouldCloseLib)
        ::dlclose(x11);
#else
    (void)parentWindowHandle;
    (void)attached;
    (void)isMapped;
#endif
}

// Clean dark-theme fallback parameter view when a plugin has no native GUI (e.g., TestPluginNode)
class HeadlessPluginParamsView : public juce::Component
{
public:
    explicit HeadlessPluginParamsView(IPluginNode* plugin)
        : plugin_(plugin)
    {
        setSize(360, std::max(120, 48 + (plugin_ != nullptr ? plugin_->paramCount() : 0) * 34));
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::kBgPane);
        g.setColour(theme::kTextPrimary);
        g.setFont(juce::FontOptions(13.0f).withStyle("Bold"));
        const std::string name = (plugin_ != nullptr) ? plugin_->descriptor().name : "Plugin";
        g.drawText(name + " (Headless Parameters — Ctrl+Esc to return)",
                   getLocalBounds().removeFromTop(32).reduced(10, 0),
                   juce::Justification::centredLeft);

        if (plugin_ == nullptr)
            return;

        auto area = getLocalBounds().withTrimmedTop(36).reduced(10, 4);
        const int count = plugin_->paramCount();
        for (int i = 0; i < count; ++i)
        {
            const auto info = plugin_->paramInfo(i);
            auto row = area.removeFromTop(28);
            g.setColour(theme::kBgControl);
            g.fillRoundedRectangle(row.toFloat(), 3.0f);

            const float fillW = static_cast<float>(row.getWidth()) * std::clamp(info.currentNormalized, 0.0f, 1.0f);
            g.setColour(theme::kBorderFocused.withAlpha(0.45f));
            g.fillRoundedRectangle(static_cast<float>(row.getX()),
                                   static_cast<float>(row.getY()),
                                   fillW,
                                   static_cast<float>(row.getHeight()),
                                   3.0f);

            g.setColour(theme::kTextPrimary);
            g.setFont(juce::FontOptions(12.0f));
            g.drawText(juce::String(info.name) + ": " + juce::String(info.formattedValue),
                       row.reduced(8, 0),
                       juce::Justification::centredLeft);
            area.removeFromTop(6);
        }
    }

private:
    IPluginNode* plugin_ = nullptr;
};

class PluginEditorHeaderBar final : public juce::Component
{
public:
    static constexpr int kHeight = 28;

    PluginEditorHeaderBar(const juce::String& title,
                          bool initialAttached,
                          std::function<void()> onToggleAttach,
                          std::function<void()> onClose)
        : title_(title)
        , attached_(initialAttached)
        , onToggleAttach_(std::move(onToggleAttach))
        , onClose_(std::move(onClose))
    {
        attachBtn_.setColour(juce::TextButton::buttonColourId, theme::kBgControl);
        attachBtn_.setColour(juce::TextButton::textColourOffId, theme::kTextPrimary);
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
        g.fillAll(theme::kBgWindow);
        g.setColour(theme::kBorderUnfocused);
        g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));

        auto textArea = getLocalBounds().reduced(8, 0).withTrimmedRight(146);
        g.setColour(theme::kTextPrimary);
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

} // namespace

class PluginEditorWindow::ContentContainer final : public juce::Component
{
public:
    ContentContainer(const juce::String& title,
                     bool initialAttached,
                     std::unique_ptr<juce::Component> editorComp,
                     std::function<void()> onToggleAttach,
                     std::function<void()> onClose)
        : header_(title, initialAttached, std::move(onToggleAttach), std::move(onClose))
        , editor_(std::move(editorComp))
    {
        addAndMakeVisible(header_);
        const int ew = (editor_ != nullptr) ? std::max(240, editor_->getWidth()) : 360;
        const int eh = (editor_ != nullptr) ? std::max(120, editor_->getHeight()) : 160;
        if (editor_ != nullptr)
        {
            editor_->setSize(ew, eh);
            addAndMakeVisible(*editor_);
        }
        setSize(ew, eh + PluginEditorHeaderBar::kHeight);
    }

    juce::Component* editorComponent() const noexcept { return editor_.get(); }

    void setAttached(bool attached)
    {
        header_.setAttached(attached);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        header_.setBounds(area.removeFromTop(PluginEditorHeaderBar::kHeight));
        if (editor_ != nullptr)
            editor_->setBounds(area);
    }

    void childBoundsChanged(juce::Component* child) override
    {
        if (child != nullptr && child == editor_.get() && !inResize_)
        {
            inResize_ = true;
            const int targetW = std::max(240, child->getWidth());
            const int targetH = std::max(120, child->getHeight()) + PluginEditorHeaderBar::kHeight;
            setSize(targetW, targetH);
            if (auto* top = findParentComponentOfClass<juce::ResizableWindow>())
                top->setContentComponentSize(targetW, targetH);
            inResize_ = false;
        }
    }

private:
    PluginEditorHeaderBar header_;
    std::unique_ptr<juce::Component> editor_;
    bool inResize_ = false;
};

PluginEditorWindow::PluginEditorWindow(IPluginNode* plugin,
                                       const std::string& title,
                                       CloseCallback onCloseRestoreFocus,
                                       const EditorHostBounds& hostBounds,
                                       bool initialAttached,
                                       uint64_t parentWindowHandle,
                                       AttachChangedCallback onAttachedChanged)
    : DocumentWindow(juce::String(title.empty() ? "Plugin Editor" : title),
                     theme::kBgWindow,
                     DocumentWindow::closeButton)
    , hostBounds_(hostBounds)
    , parentWindowHandle_(parentWindowHandle)
    , attached_(initialAttached)
    , onCloseRestoreFocus_(std::move(onCloseRestoreFocus))
    , onAttachedChanged_(std::move(onAttachedChanged))
{
    setUsingNativeTitleBar(true);
    addKeyListener(this);

    juce::Component* editorComp = nullptr;
    if (plugin != nullptr)
        editorComp = static_cast<juce::Component*>(plugin->createJuceEditorComponent());

    const auto* audioEditor = dynamic_cast<juce::AudioProcessorEditor*>(editorComp);
    const bool canResize = (audioEditor != nullptr) ? audioEditor->isResizable() : true;

    if (editorComp == nullptr)
        editorComp = new HeadlessPluginParamsView(plugin);

    // Finalize window flags BEFORE setContentOwned() so JUCE does not recreate
    // the native X11 peer (and destroy an embedded CLAP child window) after set_parent().
    setResizable(canResize, false);
    setAlwaysOnTop(attached_);

    editorComp->addKeyListener(this);
    auto* container = new ContentContainer(
        juce::String(title.empty() ? "Plugin Editor" : title),
        attached_,
        std::unique_ptr<juce::Component>(editorComp),
        [this]() { setAttached(!attached_, hostBounds_, parentWindowHandle_, true); },
        [this]() { closeButtonPressed(); });
    container_ = container;

    setContentOwned(container, true);

    if (attached_ && hostBounds_.valid())
        recenterOverHost();
    else
        centreWithSize(std::max(100, getWidth()), std::max(80, getHeight()));

    // Apply WM_TRANSIENT_FOR, _NET_WM_WINDOW_TYPE, and _NET_WM_STATE BEFORE XMapWindow
    // (setVisible(true)) so tiling WMs like i3 float attached overlays at map time.
    applyWindowHints(getPeer(), attached_ ? parentWindowHandle_ : 0u, attached_, false);
    setVisible(true);
    applyWindowHints(getPeer(), attached_ ? parentWindowHandle_ : 0u, attached_, true);
    if (attached_ && hostBounds_.valid())
        recenterOverHost();
}

PluginEditorWindow::~PluginEditorWindow()
{
    removeKeyListener(this);
    if (container_ != nullptr && container_->editorComponent() != nullptr)
        container_->editorComponent()->removeKeyListener(this);
}

void PluginEditorWindow::setHostBounds(const EditorHostBounds& bounds)
{
    if (!bounds.valid())
        return;
    hostBounds_ = bounds;
    if (attached_)
        recenterOverHost();
}

void PluginEditorWindow::setAttached(bool attached,
                                     const EditorHostBounds& bounds,
                                     uint64_t parentWindowHandle,
                                     bool notifyCallback)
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
    applyWindowHints(getPeer(), attached_ ? parentWindowHandle_ : 0u, attached_, isVisible());
    if (attached_ && hostBounds_.valid())
        recenterOverHost();

    if (notifyCallback && changed && onAttachedChanged_)
        onAttachedChanged_(attached_);
}

void PluginEditorWindow::recenterOverHost()
{
    if (!hostBounds_.valid())
        return;
    const auto pos = computeCenteredOverlayPosition(hostBounds_, getWidth(), getHeight());
    setTopLeftPosition(pos.x, pos.y);
}

void PluginEditorWindow::closeButtonPressed()
{
    if (closed_)
        return;
    closed_ = true;
    setVisible(false);
    if (onCloseRestoreFocus_)
        onCloseRestoreFocus_();
}

bool PluginEditorWindow::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    // Ctrl+Escape immediately escapes focus back to WorkspaceComponent in Normal mode
    if (key == juce::KeyPress::escapeKey && key.getModifiers().isCtrlDown())
    {
        closeButtonPressed();
        return true;
    }
    // Ctrl+Shift+D toggles Attached (overlay) vs. Detached mode
    if ((key.getKeyCode() == 'd' || key.getKeyCode() == 'D') &&
        key.getModifiers().isCtrlDown() &&
        key.getModifiers().isShiftDown())
    {
        setAttached(!attached_, hostBounds_, parentWindowHandle_, true);
        return true;
    }
    return false;
}

} // namespace leeos
