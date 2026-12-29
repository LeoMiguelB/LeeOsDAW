#pragma once

#include "model/BrowserModel.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

class BrowserPane : public juce::Component
{
public:
    using CommandCallback = std::function<void(const ProjectCommand&)>;
    using FocusSyncCallback = std::function<void(FocusedPane, CursorPos)>;

    BrowserPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus);

    void setSampleDirectory(const std::string& dir);
    void setLibraryRoots(const std::vector<std::string>& roots);
    void setPluginItems(std::vector<BrowserItem> plugins);
    void updateViewState(const ProjectState& state, const ModalInputRouter& router);

    int itemCount() const noexcept { return model_.itemCount(); }
    int scrollOffset() const noexcept { return model_.scrollOffset(); }
    const BrowserModel& model() const noexcept { return model_; }

    void auditionItem(int index);
    void activateItem(int index);
    bool descendIfDirectory(int index);
    bool ascendToParent();

    void simulateRowSingleClick(int row);
    void simulateRowDoubleClick(int row);
    void simulateWheelScroll(float deltaY);
    juce::Rectangle<int> pathsButtonBounds() const noexcept;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    static constexpr int kHeaderHeight = 26;
    static constexpr int kRowHeight = 22;

    int visibleRowCount() const noexcept;
    void syncCursorToDirectory();

    CommandCallback dispatchCommand_;
    FocusSyncCallback onSyncFocus_;
    BrowserModel model_;

    bool focused_ = false;
    CursorPos cursor_{};
    int pressedRow_ = -1;
    juce::Point<int> pressPos_{};
    bool didDrag_ = false;
};

} // namespace leeos
