#pragma once

#include "model/FuzzyPalette.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace leeos
{

class FuzzyPaletteOverlay : public juce::Component
{
public:
    using ActivateCallback = std::function<void(const FuzzyEntry&)>;

    explicit FuzzyPaletteOverlay(ActivateCallback onActivate);

    void setEntries(std::vector<FuzzyEntry> entries);
    void setQuery(const std::string& query);
    void setContextTitle(const std::string& title);
    void setEmptyHint(const std::string& hint);
    void setTabFilterEnabled(bool enabled);
    void cycleTab(int delta = 1);
    void moveSelection(int delta);
    void pageSelection(int direction);
    void scrollBy(int delta);
    bool activateSelected();
    bool simulateRowClick(int row);

    const FuzzyPaletteModel& model() const noexcept { return model_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    int computeVisibleRows() const noexcept;
    int rowAtY(int y) const noexcept;
    FuzzyPaletteModel model_;
    ActivateCallback onActivate_;
};

} // namespace leeos
