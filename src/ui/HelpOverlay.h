#pragma once

#include "model/HelpModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

class HelpOverlay : public juce::Component
{
public:
    struct VisualRow
    {
        HelpBlockKind kind = HelpBlockKind::Paragraph;
        int headingLevel = 0;
        int listDepth = 0;
        int listOrdinal = 0;
        bool listOrdered = false;
        bool listContinuation = false;
        bool tableHeader = false;
        bool tableFirst = false;
        bool tableLast = false;
        bool spacer = false;
        std::vector<HelpInline> inlines;
        std::vector<std::vector<HelpInline>> cells;
    };

    struct Callbacks
    {
        std::function<void()> onClose;
        std::function<void(int deltaRows, int visibleRows)> onScrollBy;
    };

    explicit HelpOverlay(Callbacks callbacks = {});

    void setViewData(const HelpModel& model);
    int visibleLines() const;
    int visualRowCount() const noexcept { return static_cast<int>(rows_.size()); }
    const std::vector<VisualRow>& visualRows() const noexcept { return rows_; }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    void simulateWheelScroll(float deltaY);

private:
    struct Layout
    {
        juce::Rectangle<int> modal;
        juce::Rectangle<int> content;
        int headerHeight = 32;
        int footerHeight = 44;
        int lineHeight = 20;
        int visibleRows = 1;
    };

    Layout computeLayout() const;
    void buildVisualRows(const HelpPage* page, int contentWidth);

    Callbacks callbacks_;
    std::string title_;
    std::string pageIndicator_ = "Page 0/0 - Help";
    std::vector<VisualRow> rows_;
    int scrollOffset_ = 0;
    int pendingCount_ = 0;
    bool gPending_ = false;
};

} // namespace leeos
