#include "ui/PluginEditorWindow.h"
#include "ui/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>

namespace leeos
{

namespace
{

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

} // namespace

PluginEditorWindow::PluginEditorWindow(IPluginNode* plugin,
                                       const std::string& title,
                                       CloseCallback onCloseRestoreFocus)
    : DocumentWindow(juce::String(title.empty() ? "Plugin Editor" : title),
                     theme::kBgWindow,
                     DocumentWindow::closeButton)
    , onCloseRestoreFocus_(std::move(onCloseRestoreFocus))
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

    setContentOwned(editorComp, true);
    setResizable(canResize, false);
    centreWithSize(std::max(100, getWidth()), std::max(80, getHeight()));
    setVisible(true);
}

PluginEditorWindow::~PluginEditorWindow()
{
    removeKeyListener(this);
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
    return false;
}

} // namespace leeos
