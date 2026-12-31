#pragma once

#include "ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_core/juce_core.h>

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

class HelpWindow : public juce::DocumentWindow
{
public:
    using CloseCallback = std::function<void()>;

    HelpWindow(const std::string& title,
               CloseCallback onClose,
               const std::vector<std::string>& helpPages,
               int initialPageIndex = 0);

    ~HelpWindow() override;

    void closeButtonPressed() override;
    void otherButtonPressed(int buttonId);

    // Open/close help window
    static void toggleHelp(AudioEngine& engine, ProjectState& state, const std::string& title);

private:
    void paint(juce::Graphics& g) override;
    void resized() override;
    void handleHelpKey(const juce::KeyPress& key);

    // Help navigation
    void prevPage();
    void nextPage();
    void goToPage(int index);

    // Content drawing helpers
    void drawHelpHeader(juce::Graphics& g);
    void drawHelpContent(juce::Graphics& g, const std::string& page);
    void drawTableOfContents(juce::Graphics& g);
    void drawNavigationBar(juce::Graphics& g);

    // The help content pages (markdown-like text)
    std::vector<std::string> helpPages_;
    int currentPageIndex_;

    CloseCallback onClose_;

    // UI bounds
    static constexpr int kTitleBarHeight = 28;
    static constexpr int kNavBarHeight = 24;
    static constexpr int kMinWidth = 600;
    static constexpr int kMinHeight = 400;
    static constexpr int kTOCWidth = 180;
};

} // namespace leeos