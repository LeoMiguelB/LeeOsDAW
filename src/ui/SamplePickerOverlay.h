#pragma once

#include "model/SamplePickerModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

class SamplePickerOverlay : public juce::Component
{
public:
    struct Callbacks
    {
        std::function<void(SamplePickerMode)> onSwitchMode;
        std::function<void()> onOpenOsDialog;
        std::function<void()> onToggleAutoAudition;
        std::function<void(int)> onSelectRootScope;
        std::function<void()> onAddRoot;
        std::function<void()> onConfirmCurrentDir;
        std::function<void(int)> onSelectRow;
        std::function<void(int)> onActivateRow;
        std::function<void(int, int)> onScrollBy;
        std::function<void()> onClose;
    };

    explicit SamplePickerOverlay(Callbacks callbacks = {});

    void setViewData(const SamplePickerModel& model,
                     const std::string& targetChannelLabel,
                     float auditionProgress);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    void simulateWheelScroll(float deltaY);

private:
    struct HitRegions
    {
        juce::Rectangle<int> modal;
        juce::Rectangle<int> fuzzyPill;
        juce::Rectangle<int> treePill;
        juce::Rectangle<int> selectDirBtn;
        juce::Rectangle<int> osButton;
        juce::Rectangle<int> auditionPill;
        juce::Rectangle<int> listArea;
        juce::Rectangle<int> addRootBtn;
        std::vector<std::pair<int, juce::Rectangle<int>>> rootButtons;
        int rowHeight = 24;
        int visibleRows = 1;
    };

    HitRegions computeLayout() const;

    Callbacks callbacks_;
    SamplePickerMode mode_ = SamplePickerMode::Fuzzy;
    SamplePickerTargetKind targetKind_ = SamplePickerTargetKind::Channel;
    DirectoryPickPurpose directoryPurpose_ = DirectoryPickPurpose::AddSampleRoot;
    DirectoryInfo directoryInfo_;
    std::string targetChannelLabel_ = "Ch 1";
    std::string fuzzyQuery_;
    std::string treeDir_;
    std::string treeFilter_;
    bool treeFilterActive_ = false;
    bool autoAudition_ = true;
    int activeRootScope_ = 0;
    std::vector<std::string> roots_;
    std::size_t totalIndexed_ = 0;
    std::vector<PickerRow> rows_;
    int selectedIndex_ = 0;
    int scrollOffset_ = 0;
    std::optional<SamplePreviewInfo> previewInfo_;
    float auditionProgress_ = -1.0f;
};

} // namespace leeos
