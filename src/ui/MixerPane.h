#pragma once

#include "engine/EngineConstants.h"
#include "engine/EngineTelemetry.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace leeos
{

struct MixerFxInspectorLayout
{
    static constexpr int kDefaultWidth = 176;
    static constexpr int kSlotHeight = 24;
    static constexpr int kSlotGap = 3;
    static constexpr int kLedSize = 14;

    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool isVisible() const noexcept { return width >= 120 && height >= 40; }

    juce::Rectangle<int> slotBounds(int slot) const noexcept
    {
        const int sy = y + 22 + slot * (kSlotHeight + kSlotGap);
        return {x + 6, sy, std::max(40, width - 12), kSlotHeight};
    }

    juce::Rectangle<int> bypassLedBounds(int slot) const noexcept
    {
        const auto r = slotBounds(slot);
        return {r.getRight() - kLedSize - 5, r.getY() + (r.getHeight() - kLedSize) / 2, kLedSize, kLedSize};
    }
};

struct MixerStripViewport
{
    static constexpr int kMinStripWidth = 36;

    int firstVisibleStrip = 0;

    int visibleStripCount(int stripsAreaWidth) const noexcept
    {
        return std::clamp(stripsAreaWidth / kMinStripWidth, 1, kNumMixerNodes);
    }

    void clamp(int stripsAreaWidth) noexcept
    {
        const int vis = visibleStripCount(stripsAreaWidth);
        const int maxFirst = std::max(0, kNumMixerNodes - vis);
        firstVisibleStrip = std::clamp(firstVisibleStrip, 0, maxFirst);
    }

    void followSelectedStrip(int selectedStrip, int stripsAreaWidth) noexcept
    {
        const int vis = visibleStripCount(stripsAreaWidth);
        const int sel = std::clamp(selectedStrip, 0, kNumMixerNodes - 1);
        if (sel < firstVisibleStrip)
            firstVisibleStrip = sel;
        else if (sel >= firstVisibleStrip + vis)
            firstVisibleStrip = sel - vis + 1;
        clamp(stripsAreaWidth);
    }

    void scroll(int delta, int stripsAreaWidth) noexcept
    {
        firstVisibleStrip += delta;
        clamp(stripsAreaWidth);
    }
};

class MixerPane : public juce::Component
{
public:
    MixerPane(std::function<void(const ProjectCommand&)> dispatchCommand,
              std::function<void(FocusedPane, CursorPos)> onSyncFocus);

    void updateViewState(const ProjectState& state,
                         const ModalInputRouter& router,
                         const EngineTelemetry& telemetry);

    void simulateFaderDrag(int stripIndex, float gainDb);
    void simulateFaderDragSequence(int stripIndex, const std::vector<float>& gainDbs);
    void simulatePanDragSequence(int stripIndex, const std::vector<float>& pans);
    void simulateFaderReset(int stripIndex);
    void simulatePanReset(int stripIndex);
    void simulateStripWheelScroll(float deltaY);
    void simulateFxSlotClick(int slot);
    void simulateFxBypassClick(int slot);

    MixerFxInspectorLayout fxInspectorLayout() const noexcept;
    const MixerStripViewport& stripViewport() const noexcept { return stripViewport_; }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    struct FxSlotSnapshot
    {
        bool occupied = false;
        std::string name;
        bool bypassed = false;
        bool crashed = false;
    };

    struct StripSnapshot
    {
        float gainDb = 0.0f;
        float pan = 0.0f;
        bool mute = false;
        bool solo = false;
        float peakL = 0.0f;
        float peakR = 0.0f;
        int fxCount = 0;
        bool hasCrashedFx = false;
        bool armed = false;
        int primaryRouteTarget = 0;
        int sendCount = 0;
        bool hasSidechainOut = false;
        bool hasSidechainIn = false;
        std::vector<int> outgoingSendTargets;
        std::array<FxSlotSnapshot, kMaxFxSlotsPerInsert> fx{};
    };

    static constexpr int kHeaderHeight = 28;

    enum class DragTarget { None, Fader, Pan };

    static CommandTarget targetForStrip(int stripIndex) noexcept;
    int stripsAreaWidth() const noexcept;
    juce::Rectangle<int> stripBounds(int stripIndex) const noexcept;
    juce::Rectangle<int> faderTrackBounds(int stripIndex) const noexcept;
    juce::Rectangle<int> muteButtonBounds(int stripIndex) const noexcept;
    juce::Rectangle<int> soloButtonBounds(int stripIndex) const noexcept;
    juce::Rectangle<int> panBarBounds(int stripIndex) const noexcept;
    float gainDbFromY(int stripIndex, int y) const noexcept;
    float panFromX(int stripIndex, int x) const noexcept;
    void showStripMenu(int stripIndex);

    std::function<void(const ProjectCommand&)> dispatchCommand_;
    std::function<void(FocusedPane, CursorPos)> onSyncFocus_;

    std::array<StripSnapshot, kNumMixerNodes> strips_{};
    MixerStripViewport stripViewport_{};
    bool isFocused_ = false;
    int selectedStrip_ = 1;
    CursorPos cursor_{};
    int draggingStrip_ = -1;
    DragTarget dragTarget_ = DragTarget::None;
};

} // namespace leeos
