#pragma once

#include "engine/PluginNode.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>

namespace leeos
{

class PluginEditorWindow : public juce::DocumentWindow,
                           private juce::KeyListener
{
public:
    using CloseCallback = std::function<void()>;
    using AttachChangedCallback = std::function<void(bool)>;

    PluginEditorWindow(IPluginNode* plugin,
                       const std::string& title,
                       CloseCallback onCloseRestoreFocus,
                       const EditorHostBounds& hostBounds = {},
                       bool initialAttached = true,
                       uint64_t parentWindowHandle = 0u,
                       AttachChangedCallback onAttachedChanged = nullptr);
    ~PluginEditorWindow() override;

    void setHostBounds(const EditorHostBounds& bounds);
    void setAttached(bool attached,
                     const EditorHostBounds& bounds = {},
                     uint64_t parentWindowHandle = 0u,
                     bool notifyCallback = false);
    bool isAttached() const noexcept { return attached_; }

    void closeButtonPressed() override;
    using juce::DocumentWindow::keyPressed;
    bool keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) override;

private:
    class ContentContainer;

    void recenterOverHost();

    ContentContainer* container_ = nullptr;
    EditorHostBounds hostBounds_{};
    uint64_t parentWindowHandle_ = 0u;
    bool attached_ = true;
    CloseCallback onCloseRestoreFocus_;
    AttachChangedCallback onAttachedChanged_;
    bool closed_ = false;
};

} // namespace leeos
