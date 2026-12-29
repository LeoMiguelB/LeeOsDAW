#pragma once

#include "model/PathsManagerModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace leeos
{

class PathsManagerOverlay : public juce::Component
{
public:
    struct Callbacks
    {
        std::function<void(PathsManagerTab)> onSelectTab;
        std::function<void(int)> onSelectRow;
        std::function<void(int)> onActivateRow;
        std::function<void(int)> onTogglePluginPath;
        std::function<void()> onAddDirectory;
        std::function<void()> onRemoveSelected;
        std::function<void()> onScanAll;
        std::function<void()> onReindexSamples;
        std::function<void()> onToggleBlacklist;
        std::function<void()> onClearBlacklist;
        std::function<void(int, int)> onScrollBy;
        std::function<void()> onClose;
    };

    explicit PathsManagerOverlay(Callbacks callbacks = {});

    void setViewData(const PathsManagerModel& model,
                     const std::string& resolvedRecordingsDir,
                     const std::string& resolvedExportDir,
                     const std::vector<std::string>& blacklistedPlugins,
                     int totalIndexedSamples,
                     int totalDiscoveredPlugins);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    void simulateWheelScroll(float deltaY);

private:
    struct HitRegions
    {
        juce::Rectangle<int> modal;
        std::array<juce::Rectangle<int>, 3> tabButtons;
        juce::Rectangle<int> closeBtn;
        juce::Rectangle<int> listArea;
        juce::Rectangle<int> footerActionBtn;
        juce::Rectangle<int> blacklistBtn;
        int rowHeight = 28;
        int visibleRows = 1;
    };

    HitRegions computeLayout() const;

    Callbacks callbacks_;
    PathsManagerTab activeTab_ = PathsManagerTab::PluginPaths;
    int selectedRow_ = 0;
    int scrollOffset_ = 0;
    bool showingBlacklist_ = false;
    std::vector<PluginPathEntry> pluginPaths_;
    std::vector<std::string> sampleRoots_;
    std::string recordingsDir_;
    std::string exportDir_;
    std::string resolvedRecordingsDir_;
    std::string resolvedExportDir_;
    std::vector<std::string> blacklistedPlugins_;
    int totalIndexedSamples_ = 0;
    int totalDiscoveredPlugins_ = 0;
};

} // namespace leeos
