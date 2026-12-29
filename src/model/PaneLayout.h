#pragma once

#include <cstdint>

namespace leeos
{

enum class FocusedPane : uint8_t;

struct LayoutRect
{
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    bool empty() const noexcept { return w <= 0 || h <= 0; }
    bool contains(int px, int py) const noexcept
    {
        return !empty() && px >= x && px < x + w && py >= y && py < y + h;
    }
};

enum class PaneSplitterId : uint8_t
{
    None = 0,
    BrowserRight = 1,
    CenterMixer = 2,
    RackBelow = 3,
    PianoRollBelow = 4
};

enum class PaneResizeAction : uint8_t
{
    Widen = 0,
    Narrow = 1,
    GrowHeight = 2,
    ShrinkHeight = 3,
    Equalize = 4
};

struct WorkspacePaneRects
{
    LayoutRect browser;
    LayoutRect channelRack;
    LayoutRect pianoRoll;
    LayoutRect playlist;
    LayoutRect mixer;

    LayoutRect browserSplitter;
    LayoutRect centerMixerSplitter;
    LayoutRect rackBelowSplitter;
    LayoutRect pianoRollBelowSplitter;
};

/**
 * @brief Pure C++20 docked workspace geometry and splitter model (zero JUCE dependency).
 *
 * Computes pane bounds, splitter hit-test bars, mouse drag updates, and Vim resize
 * operations (`Ctrl-w < / > / + / - / =`) with safe minimum bounds clamping.
 */
class PaneLayout
{
public:
    static constexpr int kSplitterThicknessPx = 6;
    static constexpr float kDefaultBrowserWidthPx = 200.0f;
    static constexpr float kMinBrowserWidthPx = 120.0f;
    static constexpr float kMaxBrowserWidthPx = 420.0f;
    static constexpr float kDefaultLeftRatio = 0.52f;
    static constexpr float kMinLeftRatio = 0.25f;
    static constexpr float kMaxLeftRatio = 0.80f;
    static constexpr float kMinWeight = 0.25f;
    static constexpr float kMaxWeight = 4.0f;

    PaneLayout() = default;

    void equalize() noexcept;

    WorkspacePaneRects computeRects(int areaX,
                                    int areaY,
                                    int areaW,
                                    int areaH,
                                    bool browserVisible,
                                    bool pianoRollVisible,
                                    bool playlistVisible) const noexcept;

    PaneSplitterId hitTestSplitter(int px, int py, const WorkspacePaneRects& rects) const noexcept;

    void dragSplitter(PaneSplitterId splitter,
                      int px,
                      int py,
                      int areaX,
                      int areaY,
                      int areaW,
                      int areaH,
                      bool browserVisible,
                      bool pianoRollVisible,
                      bool playlistVisible) noexcept;

    void applyResize(PaneResizeAction action, FocusedPane focusedPane, int count = 1) noexcept;

    float browserWidthPx() const noexcept { return browserWidthPx_; }
    float leftRatio() const noexcept { return leftRatio_; }
    float rackWeight() const noexcept { return rackWeight_; }
    float pianoRollWeight() const noexcept { return pianoRollWeight_; }
    float playlistWeight() const noexcept { return playlistWeight_; }

private:
    float browserWidthPx_ = kDefaultBrowserWidthPx;
    float leftRatio_ = kDefaultLeftRatio;
    float rackWeight_ = 1.0f;
    float pianoRollWeight_ = 1.0f;
    float playlistWeight_ = 1.0f;
};

} // namespace leeos
