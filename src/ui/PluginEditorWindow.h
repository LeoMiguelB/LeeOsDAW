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

    PluginEditorWindow(IPluginNode* plugin,
                       const std::string& title,
                       CloseCallback onCloseRestoreFocus);
    ~PluginEditorWindow() override;

    void closeButtonPressed() override;
    using juce::DocumentWindow::keyPressed;
    bool keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) override;

private:
    CloseCallback onCloseRestoreFocus_;
    bool closed_ = false;
};

} // namespace leeos
