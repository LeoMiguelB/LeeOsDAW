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
    void moveSelection(int delta);
    bool activateSelected();
    bool simulateRowClick(int row);

    const FuzzyPaletteModel& model() const noexcept { return model_; }

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    int rowAtY(int y) const noexcept;
    FuzzyPaletteModel model_;
    ActivateCallback onActivate_;
};

} // namespace leeos
