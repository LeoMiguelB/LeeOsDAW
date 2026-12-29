#pragma once

#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

struct BrowserItem
{
    bool isPlugin = false;
    bool isInstrument = false;
    std::string label;
    std::string pathOrId;
};

class BrowserPane : public juce::Component
{
public:
    using CommandCallback = std::function<void(const ProjectCommand&)>;
    using FocusSyncCallback = std::function<void(FocusedPane, CursorPos)>;

    BrowserPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus);

    void setSampleDirectory(const std::string& dir);
    void setPluginItems(std::vector<BrowserItem> plugins);
    void updateViewState(const ProjectState& state, const ModalInputRouter& router);

    int itemCount() const noexcept { return static_cast<int>(items_.size()); }
    void activateItem(int index);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    static constexpr int kHeaderHeight = 26;
    static constexpr int kRowHeight = 22;

    void rebuildItemList();

    CommandCallback dispatchCommand_;
    FocusSyncCallback onSyncFocus_;

    std::string sampleDir_;
    std::vector<BrowserItem> sampleItems_;
    std::vector<BrowserItem> pluginItems_;
    std::vector<BrowserItem> items_;

    bool focused_ = false;
    CursorPos cursor_{};
    int pressedRow_ = -1;
    juce::Point<int> pressPos_{};
    bool didDrag_ = false;
};

} // namespace leeos
