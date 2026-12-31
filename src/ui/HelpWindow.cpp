#include "ui/HelpWindow.h"
#include "ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <sstream>

namespace leeos
{

HelpWindow::HelpWindow(const std::string& title,
                       CloseCallback onClose,
                       const std::vector<std::string>& helpPages,
                       int initialPageIndex)
    : DocumentWindow(juce::String(title.empty() ? "LeeOsDAW Help" : title),
                     theme::kBgWindow,
                     DocumentWindow::closeButton)
    , helpPages_(helpPages)
    , currentPageIndex_(std::max(0, std::min(initialPageIndex, (int)helpPages_.size() - 1)))
    , onClose_(std::move(onClose))
{
    setUsingNativeTitleBar(true);
    setResizable(true, true);
    setResizeLimits(kMinWidth, kMinHeight, 4096, 4096);
    setWantsKeyboardFocus(true);
    setVisible(true);

    // Center the window
    centreWithSize(kMinWidth, kMinHeight);
    grabKeyboardFocus();
}

HelpWindow::~HelpWindow()
{
    // Window will be deleted when setVisible(false) is called
}

void HelpWindow::closeButtonPressed()
{
    setVisible(false);
    if (onClose_)
        onClose_();
}

void HelpWindow::paint(juce::Graphics& g)
{
    // Fill background
    g.fillAll(theme::kBgWindow);

    // Draw title bar area
    g.setColour(theme::kBgHeader);
    g.fillRect(0, 0, getWidth(), kTitleBarHeight);

    // Draw border accent line
    g.setColour(theme::kBorderUnfocused);
    g.drawHorizontalLine(kTitleBarHeight - 1, 0.0f, static_cast<float>(getWidth()));

    // Draw help content
    drawHelpHeader(g);
    if (!helpPages_.empty())
        drawHelpContent(g, helpPages_[static_cast<size_t>(currentPageIndex_)]);
    drawNavigationBar(g);
}

void HelpWindow::resized()
{
    // Layout is handled in paint; size limits are set in the constructor.
}

bool HelpWindow::keyPressed(const juce::KeyPress& key)
{
    return handleHelpKey(key);
}

bool HelpWindow::handleHelpKey(const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    const bool isCtrl = key.getModifiers().isCtrlDown();
    const bool isShift = key.getModifiers().isShiftDown();

    // Q or Escape to close
    if (code == juce::KeyPress::escapeKey || (code == 'q' && !isCtrl))
    {
        closeButtonPressed();
        return true;
    }

    if (code == juce::KeyPress::F1Key)
    {
        closeButtonPressed();
        return true;
    }

    // Page forward/backward
    if (code == juce::KeyPress::leftKey)
    {
        prevPage();
        return true;
    }
    if (code == juce::KeyPress::rightKey)
    {
        nextPage();
        return true;
    }

    // Number keys with Ctrl for jumping to page (e.g., Ctrl-1 = page 1)
    if (isCtrl && code >= '1' && code <= '9')
    {
        int pageNum = code - '1'; // 0-indexed
        if (pageNum >= 0 && pageNum < (int)helpPages_.size())
        {
            goToPage(pageNum);
        }
        return true;
    }

    // Tab to cycle focus (basic)
    if (code == juce::KeyPress::tabKey)
    {
        // Could cycle between TOC and content
        return true;
    }

    return false;
}

void HelpWindow::drawHelpHeader(juce::Graphics& g)
{
    // Title text
    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(13.0f).withStyle("Bold"));
    juce::String titleText = juce::String("LeeOsDAW Help");
    juce::Rectangle<int> titleArea(8, 4, getWidth() - 16, kTitleBarHeight - 8);
    g.drawText(titleText, titleArea, juce::Justification::centredLeft);

    // Close button area (X) - draw in top right
    g.setColour(theme::kTextMuted);
    juce::Rectangle<int> closeBtnArea(getWidth() - 24, 4, 20, 20);
    g.drawText("X", closeBtnArea, juce::Justification::centred);

    // Navigation hint at bottom of header
    g.setFont(juce::FontOptions(10.0f));
    g.drawText("Press Q/Esc to close, ←/→ to navigate pages", getWidth() - 200, getHeight() - 20, 200, 20,
               juce::Justification::centredRight, false);
}

void HelpWindow::drawHelpContent(juce::Graphics& g, const std::string& page)
{
    // Get the help page text and draw it
    juce::String content = juce::String(page);

    // Calculate content area - below the title bar, above the nav bar, with TOC on left
    int contentX = kTOCWidth + 16; // Start after TOC
    int contentY = kTitleBarHeight + 8;
    int contentW = getWidth() - kTOCWidth - 32;
    int contentH = getHeight() - kTitleBarHeight - kNavBarHeight - 24;

    // Draw a background for the content area
    g.setColour(theme::kBgPane);
    g.fillRect(contentX, contentY, contentW, contentH);

    // Split content into lines and display
    juce::StringArray widePage = juce::StringArray::fromLines(content);
    for (int i = 0; i < std::min((int)widePage.size(), 8); ++i) // Show first 8 lines
    {
        juce::String line = widePage[i];
        if (!line.trim().isEmpty())
        {
            // Simple header detection
            if (line.startsWithChar('#'))
            {
                g.setFont(juce::FontOptions(14.0f).withStyle("Bold"));
                g.drawText(line, contentX + 8, contentY + (i * 20), contentW - 16, 20,
                           juce::Justification::centredLeft, true);
            }
            else
            {
                g.setFont(juce::FontOptions(12.0f));
                g.drawText(line, contentX + 8, contentY + (i * 20), contentW - 16, 20,
                           juce::Justification::left, true);
            }
        }
    }

    // Draw TOC indicator on the left side
    drawTableOfContents(g);
}

void HelpWindow::drawTableOfContents(juce::Graphics& g)
{
    // Draw a narrow column on the left with section references
    int tocX = 8;
    int tocW = kTOCWidth;
    int tocH = getHeight() - kTitleBarHeight - kNavBarHeight - 16;

    g.setColour(theme::kBgPane);
    g.fillRect(tocX, kTitleBarHeight + 8, tocW, tocH);

    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(11.0f));

    // Parse the current page and extract headings for TOC
    // For now, show generic TOC items
    juce::StringArray tocItems;
    tocItems.add("Basic Navigation");
    tocItems.add("Using Plugins");
    tocItems.add("Keyboard Shortcuts");
    tocItems.add("Transport Controls");
    tocItems.add("File Operations");

    for (int i = 0; i < tocItems.size(); ++i)
    {
        juce::Rectangle<int> itemRect(tocX + 4, kTitleBarHeight + 12 + (i * 22), tocW - 8, 22);
        g.drawText(tocItems[i], itemRect, juce::Justification::centredLeft, true);

        // Highlight current section
        if (i == 0) // Always highlight first as "active"
        {
            g.setColour(theme::kBorderFocused);
            g.drawRect(itemRect.withSize(itemRect.getWidth(), itemRect.getHeight()));
        }
    }
}

void HelpWindow::drawNavigationBar(juce::Graphics& g)
{
    // Bottom navigation hints
    g.setColour(theme::kBgHeader);
    g.fillRect(0, getHeight() - kNavBarHeight, getWidth(), kNavBarHeight);

    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(11.0f));

    // Left side: navigation hints
    juce::String leftHint = "←/→: prev/next page   |   Q/Esc: close   |   F1: reopen";
    g.drawText(leftHint, 8, getHeight() - kNavBarHeight + 4, getWidth() / 2 - 16, kNavBarHeight - 8,
               juce::Justification::centredLeft, true);

    // Right side: page info
    juce::String pageInfo = juce::String("Page ") + juce::String(currentPageIndex_ + 1)
                           + "/" + juce::String(static_cast<int>(helpPages_.size()));
    juce::Rectangle<int> rightArea(getWidth() - 180, getHeight() - kNavBarHeight + 4, 180, kNavBarHeight - 8);
    g.drawText(pageInfo, rightArea, juce::Justification::centredRight, true);
}

void HelpWindow::prevPage()
{
    if (currentPageIndex_ > 0)
    {
        currentPageIndex_--;
        repaint();
    }
}

void HelpWindow::nextPage()
{
    if (currentPageIndex_ < (int)helpPages_.size() - 1)
    {
        currentPageIndex_++;
        repaint();
    }
}

void HelpWindow::goToPage(int index)
{
    if (index >= 0 && index < (int)helpPages_.size())
    {
        currentPageIndex_ = index;
        repaint();
    }
}

} // namespace leeos