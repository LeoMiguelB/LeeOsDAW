#include "ui/PathsManagerOverlay.h"
#include "ui/Theme.h"
#include "ui/Utf8Text.h"

#include <algorithm>
#include <filesystem>

namespace leeos
{
namespace
{

bool pathExistsSafe(const std::string& p)
{
    if (p.empty())
        return false;
    std::error_code ec;
    return std::filesystem::exists(p, ec);
}

} // namespace

PathsManagerOverlay::PathsManagerOverlay(Callbacks callbacks)
    : callbacks_(std::move(callbacks))
{
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(true, false);
}

void PathsManagerOverlay::setViewData(const PathsManagerModel& model,
                                      const std::string& resolvedRecordingsDir,
                                      const std::string& resolvedExportDir,
                                      const std::vector<std::string>& blacklistedPlugins,
                                      int totalIndexedSamples,
                                      int totalDiscoveredPlugins)
{
    activeTab_ = model.activeTab();
    selectedRow_ = model.selectedRow();
    scrollOffset_ = model.scrollOffset();
    showingBlacklist_ = model.showingBlacklist();
    pluginPaths_ = model.pluginPaths();
    sampleRoots_ = model.sampleRoots();
    recordingsDir_ = model.recordingsDir();
    exportDir_ = model.exportDir();
    resolvedRecordingsDir_ = resolvedRecordingsDir;
    resolvedExportDir_ = resolvedExportDir;
    blacklistedPlugins_ = blacklistedPlugins;
    totalIndexedSamples_ = totalIndexedSamples;
    totalDiscoveredPlugins_ = totalDiscoveredPlugins;
    repaint();
}

PathsManagerOverlay::HitRegions PathsManagerOverlay::computeLayout() const
{
    HitRegions hr;
    const auto bounds = getLocalBounds();
    const int modalW = std::min(820, std::max(460, bounds.getWidth() - 80));
    const int modalH = std::min(480, std::max(300, bounds.getHeight() - 100));
    hr.modal = juce::Rectangle<int>(
        (bounds.getWidth() - modalW) / 2,
        (bounds.getHeight() - modalH) / 2,
        modalW,
        modalH);

    auto area = hr.modal;
    auto header = area.removeFromTop(34).reduced(10, 6);
    hr.closeBtn = header.removeFromRight(58);

    auto tabBar = area.removeFromTop(30).reduced(10, 4);
    const int tabW = 165;
    for (int i = 0; i < 3; ++i)
    {
        hr.tabButtons[static_cast<std::size_t>(i)] = tabBar.removeFromLeft(tabW);
        tabBar.removeFromLeft(6);
    }
    if (activeTab_ == PathsManagerTab::PluginPaths)
        hr.blacklistBtn = tabBar.removeFromRight(120);

    auto footer = area.removeFromBottom(40).reduced(10, 8);
    hr.footerActionBtn = footer.removeFromRight(130);

    hr.listArea = area.reduced(10, 6);
    hr.rowHeight = 28;
    hr.visibleRows = std::max(1, hr.listArea.getHeight() / hr.rowHeight);
    return hr;
}

void PathsManagerOverlay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(juce::Colour(0x940a0b10));
    g.fillRect(bounds);

    const HitRegions hr = computeLayout();
    const auto modal = hr.modal;

    g.setColour(juce::Colour(0xf7161923));
    g.fillRoundedRectangle(modal.toFloat(), 6.0f);
    g.setColour(theme::kAccent);
    g.drawRoundedRectangle(modal.toFloat().reduced(1.0f), 6.0f, 2.0f);

    // Header
    auto header = modal.withHeight(34);
    g.setColour(theme::kBgHeader);
    g.fillRoundedRectangle(header.toFloat(), 5.0f);
    g.setColour(theme::kAccent);
    g.setFont(juce::FontOptions(13.0f).withStyle("Bold"));
    g.drawText(showingBlacklist_ ? ui_text::fromUtf8("PATHS MANAGER — QUARANTINED BLACKLIST")
                                 : juce::String("PATHS MANAGER"),
               header.getX() + 12, header.getY(), 360, header.getHeight(),
               juce::Justification::centredLeft);

    const auto drawBtn = [&](const juce::Rectangle<int>& r, const juce::String& label, bool active, juce::Colour accent) {
        g.setColour(active ? accent.withAlpha(0.20f) : theme::kBgControl);
        g.fillRoundedRectangle(r.toFloat(), 3.0f);
        g.setColour(active ? accent : theme::kBorderUnfocused);
        g.drawRoundedRectangle(r.toFloat(), 3.0f, 1.0f);
        g.setColour(active ? accent : theme::kTextMuted);
        g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
        g.drawText(label, r, juce::Justification::centred);
    };

    drawBtn(hr.closeBtn, "Esc", false, theme::kTextMuted);

    // Tab bar
    const char* tabLabels[3] = {
        "[1] Plugin Paths",
        "[2] Sample Roots",
        "[3] Recordings & Export"
    };
    for (int i = 0; i < 3; ++i)
    {
        const bool isAct = (!showingBlacklist_ && static_cast<int>(activeTab_) == i);
        drawBtn(hr.tabButtons[static_cast<std::size_t>(i)], tabLabels[i], isAct, theme::kAccent);
    }
    if (activeTab_ == PathsManagerTab::PluginPaths)
    {
        const juce::String blLabel = showingBlacklist_
            ? "B: Back"
            : ("B: Blacklist (" + juce::String(static_cast<int>(blacklistedPlugins_.size())) + ")");
        drawBtn(hr.blacklistBtn, blLabel, showingBlacklist_ || !blacklistedPlugins_.empty(),
                blacklistedPlugins_.empty() ? theme::kTextMuted : theme::kModeCommand);
    }

    // List body
    const auto listArea = hr.listArea;
    g.setColour(theme::kBgPane);
    g.fillRoundedRectangle(listArea.toFloat(), 4.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawRoundedRectangle(listArea.toFloat(), 4.0f, 1.0f);

    const auto drawRowBg = [&](int visIdx, bool selected) -> juce::Rectangle<int> {
        const juce::Rectangle<int> rowRect(
            listArea.getX() + 4,
            listArea.getY() + 2 + visIdx * hr.rowHeight,
            listArea.getWidth() - 8,
            hr.rowHeight - 2);
        if (selected)
        {
            g.setColour(theme::kBorderFocused.withAlpha(0.28f));
            g.fillRoundedRectangle(rowRect.toFloat(), 3.0f);
            g.setColour(theme::kBorderFocused);
            g.drawRoundedRectangle(rowRect.toFloat(), 3.0f, 1.0f);
        }
        return rowRect;
    };

    if (showingBlacklist_)
    {
        if (blacklistedPlugins_.empty())
        {
            g.setColour(theme::kTextMuted);
            g.setFont(juce::FontOptions(11.5f));
            g.drawText("No quarantined plugins. Press B or Esc to return.",
                       listArea.reduced(12), juce::Justification::centred);
        }
        else
        {
            const int endIdx = std::min(static_cast<int>(blacklistedPlugins_.size()), scrollOffset_ + hr.visibleRows);
            for (int i = scrollOffset_; i < endIdx; ++i)
            {
                auto r = drawRowBg(i - scrollOffset_, i == selectedRow_);
                g.setColour(theme::kModeCommand);
                g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
                g.drawText("QUARANTINED", r.removeFromRight(92), juce::Justification::centredRight);
                g.setColour(theme::kTextPrimary);
                g.setFont(juce::FontOptions(11.0f));
                g.drawText(juce::String(blacklistedPlugins_[static_cast<std::size_t>(i)]),
                           r.reduced(8, 0), juce::Justification::centredLeft, true);
            }
        }
    }
    else if (activeTab_ == PathsManagerTab::PluginPaths)
    {
        const int endIdx = std::min(static_cast<int>(pluginPaths_.size()), scrollOffset_ + hr.visibleRows);
        for (int i = scrollOffset_; i < endIdx; ++i)
        {
            const auto& entry = pluginPaths_[static_cast<std::size_t>(i)];
            auto r = drawRowBg(i - scrollOffset_, i == selectedRow_);
            const bool exists = pathExistsSafe(entry.path);

            g.setColour(entry.enabled ? theme::kMeterLow : theme::kTextMuted);
            g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
            g.drawText(entry.enabled ? "[x]" : "[ ]", r.removeFromLeft(34), juce::Justification::centred);

            g.setColour(exists ? theme::kMeterLow : theme::kTextMuted);
            g.setFont(juce::FontOptions(9.5f).withStyle("Bold"));
            g.drawText(exists ? "exists" : "missing", r.removeFromRight(58), juce::Justification::centredRight);

            if (entry.isDefault)
            {
                g.setColour(theme::kModeVisual);
                g.drawText("[DEFAULT]", r.removeFromRight(72), juce::Justification::centredRight);
            }

            g.setColour(entry.enabled ? theme::kTextPrimary : theme::kTextMuted);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(juce::String(entry.path), r.reduced(6, 0), juce::Justification::centredLeft, true);
        }
    }
    else if (activeTab_ == PathsManagerTab::SampleRoots)
    {
        if (sampleRoots_.empty())
        {
            g.setColour(theme::kTextMuted);
            g.setFont(juce::FontOptions(11.5f));
            g.drawText("No sample roots configured. Press 'a' to add a folder.",
                       listArea.reduced(12), juce::Justification::centred);
        }
        else
        {
            const int endIdx = std::min(static_cast<int>(sampleRoots_.size()), scrollOffset_ + hr.visibleRows);
            for (int i = scrollOffset_; i < endIdx; ++i)
            {
                const auto& root = sampleRoots_[static_cast<std::size_t>(i)];
                auto r = drawRowBg(i - scrollOffset_, i == selectedRow_);
                const bool exists = pathExistsSafe(root);

                g.setColour(theme::kModePalette);
                g.setFont(juce::FontOptions(10.5f).withStyle("Bold"));
                g.drawText("[" + juce::String(i + 1) + "]", r.removeFromLeft(34), juce::Justification::centred);

                g.setColour(exists ? theme::kMeterLow : theme::kTextMuted);
                g.setFont(juce::FontOptions(9.5f).withStyle("Bold"));
                g.drawText(exists ? "exists" : "missing", r.removeFromRight(58), juce::Justification::centredRight);

                g.setColour(theme::kTextPrimary);
                g.setFont(juce::FontOptions(11.0f));
                g.drawText(juce::String(root), r.reduced(6, 0), juce::Justification::centredLeft, true);
            }
        }
    }
    else
    {
        const struct DirRow { const char* label; std::string custom; std::string resolved; } rows[2] = {
            { "Recordings Directory", recordingsDir_, resolvedRecordingsDir_ },
            { "Export Directory",     exportDir_,     resolvedExportDir_ }
        };
        for (int i = 0; i < 2; ++i)
        {
            auto r = drawRowBg(i, i == selectedRow_);
            g.setColour(theme::kAccent);
            g.setFont(juce::FontOptions(10.5f).withStyle("Bold"));
            g.drawText(rows[i].label, r.removeFromLeft(155).reduced(8, 0), juce::Justification::centredLeft);

            g.setColour(rows[i].custom.empty() ? theme::kModeVisual : theme::kMeterLow);
            g.setFont(juce::FontOptions(9.5f).withStyle("Bold"));
            g.drawText(rows[i].custom.empty() ? "[DEFAULT]" : "[CUSTOM]",
                       r.removeFromRight(76), juce::Justification::centredRight);

            g.setColour(theme::kTextPrimary);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText(juce::String(rows[i].resolved.empty() ? "(project / cwd)" : rows[i].resolved),
                       r.reduced(6, 0), juce::Justification::centredLeft, true);
        }
    }

    // Footer hints
    auto footer = juce::Rectangle<int>(modal.getX(), modal.getBottom() - 40, modal.getWidth(), 40);
    g.setColour(theme::kBgHeader);
    g.fillRoundedRectangle(footer.toFloat(), 5.0f);

    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(10.0f));
    std::string hint;
    juce::String actionLabel;
    if (showingBlacklist_)
    {
        hint = "c/Enter clear blacklist · B/Esc back";
        actionLabel = "Clear Blacklist";
    }
    else if (activeTab_ == PathsManagerTab::PluginPaths)
    {
        hint = "j/k nav · Space toggle · a add · d/x rm custom · s/Enter scan all · S scan one · B blacklist ("
             + std::to_string(totalDiscoveredPlugins_) + " plugins)";
        actionLabel = "Add Plugin Path";
    }
    else if (activeTab_ == PathsManagerTab::SampleRoots)
    {
        hint = "j/k nav · a add · d/x remove · r re-index · Enter open in Browser ("
             + std::to_string(totalIndexedSamples_) + " samples)";
        actionLabel = "Add Sample Root";
    }
    else
    {
        hint = "j/k nav · a/Enter change directory · d/x/BS reset to default";
        actionLabel = "Change Folder";
    }
    g.drawText(ui_text::fromUtf8(hint), footer.getX() + 12, footer.getY(), footer.getWidth() - 160, footer.getHeight(),
               juce::Justification::centredLeft, true);
    drawBtn(hr.footerActionBtn, actionLabel, true, theme::kMeterLow);
}

void PathsManagerOverlay::mouseDown(const juce::MouseEvent& event)
{
    const HitRegions hr = computeLayout();
    const auto pos = event.getPosition();

    if (!hr.modal.contains(pos) || hr.closeBtn.contains(pos))
    {
        if (callbacks_.onClose)
            callbacks_.onClose();
        return;
    }
    for (int i = 0; i < 3; ++i)
    {
        if (hr.tabButtons[static_cast<std::size_t>(i)].contains(pos))
        {
            if (callbacks_.onSelectTab)
                callbacks_.onSelectTab(static_cast<PathsManagerTab>(i));
            return;
        }
    }
    if (activeTab_ == PathsManagerTab::PluginPaths && hr.blacklistBtn.contains(pos))
    {
        if (callbacks_.onToggleBlacklist)
            callbacks_.onToggleBlacklist();
        return;
    }
    if (hr.footerActionBtn.contains(pos))
    {
        if (showingBlacklist_)
        {
            if (callbacks_.onClearBlacklist)
                callbacks_.onClearBlacklist();
        }
        else if (callbacks_.onAddDirectory)
        {
            callbacks_.onAddDirectory();
        }
        return;
    }
    if (hr.listArea.contains(pos))
    {
        const int visRow = (pos.y - hr.listArea.getY() - 2) / hr.rowHeight;
        const int rowIdx = scrollOffset_ + visRow;
        if (rowIdx >= 0 && callbacks_.onSelectRow)
            callbacks_.onSelectRow(rowIdx);
        if (!showingBlacklist_ && activeTab_ == PathsManagerTab::PluginPaths && pos.x < hr.listArea.getX() + 38)
        {
            if (callbacks_.onTogglePluginPath)
                callbacks_.onTogglePluginPath(rowIdx);
        }
    }
}

void PathsManagerOverlay::mouseDoubleClick(const juce::MouseEvent& event)
{
    const HitRegions hr = computeLayout();
    const auto pos = event.getPosition();
    if (!hr.listArea.contains(pos))
        return;
    const int visRow = (pos.y - hr.listArea.getY() - 2) / hr.rowHeight;
    const int rowIdx = scrollOffset_ + visRow;
    if (rowIdx >= 0 && callbacks_.onActivateRow)
        callbacks_.onActivateRow(rowIdx);
}

void PathsManagerOverlay::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    simulateWheelScroll(wheel.deltaY);
}

void PathsManagerOverlay::simulateWheelScroll(float deltaY)
{
    if (std::abs(deltaY) < 1e-4f)
        return;
    const auto hr = computeLayout();
    const int deltaRows = (deltaY > 0.0f) ? -3 : 3;
    if (callbacks_.onScrollBy)
        callbacks_.onScrollBy(deltaRows, hr.visibleRows);
}

} // namespace leeos
