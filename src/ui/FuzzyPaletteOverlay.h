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

    const FuzzyPaletteModel& model() const noexcept { return model_; }

    void paint(juce::Graphics& g) override;

private:
    FuzzyPaletteModel model_;
    ActivateCallback onActivate_;
};

} // namespace leeos
