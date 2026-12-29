#include "model/PaneLayout.h"
#include "model/ProjectCommand.h"

#include <algorithm>
#include <cmath>

namespace leeos
{

void PaneLayout::equalize() noexcept
{
    browserWidthPx_ = kDefaultBrowserWidthPx;
    leftRatio_ = kDefaultLeftRatio;
    rackWeight_ = 1.0f;
    pianoRollWeight_ = 1.0f;
    playlistWeight_ = 1.0f;
}

WorkspacePaneRects PaneLayout::computeRects(int areaX,
                                            int areaY,
                                            int areaW,
                                            int areaH,
                                            bool browserVisible,
                                            bool pianoRollVisible,
                                            bool playlistVisible) const noexcept
{
    WorkspacePaneRects r{};
    if (areaW <= 0 || areaH <= 0)
        return r;

    int curX = areaX;
    int remW = areaW;

    if (browserVisible)
    {
        const int maxAllow = std::max(0, remW - 240);
        const int minAllow = std::min(static_cast<int>(kMinBrowserWidthPx), maxAllow);
        const int bW = std::clamp(static_cast<int>(std::lround(browserWidthPx_)),
                                  minAllow,
                                  std::max(minAllow, std::min(static_cast<int>(kMaxBrowserWidthPx), maxAllow)));
        r.browser = {curX, areaY, bW, areaH};
        r.browserSplitter = {curX + bW - kSplitterThicknessPx / 2, areaY, kSplitterThicknessPx, areaH};
        curX += bW;
        remW = std::max(0, remW - bW);
    }

    const int minPaneW = std::min(120, remW / 2);
    const int rawLeftW = static_cast<int>(std::lround(static_cast<float>(remW) * leftRatio_));
    const int leftW = std::clamp(rawLeftW, minPaneW, std::max(minPaneW, remW - minPaneW));
    const int mixerX = curX + leftW;
    const int mixerW = std::max(0, remW - leftW);

    r.mixer = {mixerX, areaY, mixerW, areaH};
    r.centerMixerSplitter = {mixerX - kSplitterThicknessPx / 2, areaY, kSplitterThicknessPx, areaH};

    if (!pianoRollVisible && !playlistVisible)
    {
        r.channelRack = {curX, areaY, leftW, areaH};
        return r;
    }

    const int minRowH = std::min(60, areaH / (pianoRollVisible && playlistVisible ? 3 : 2));
    if (pianoRollVisible && playlistVisible)
    {
        const float sumW = std::max(0.01f, rackWeight_ + pianoRollWeight_ + playlistWeight_);
        int hRack = static_cast<int>(std::lround(static_cast<float>(areaH) * (rackWeight_ / sumW)));
        int hPr = static_cast<int>(std::lround(static_cast<float>(areaH) * (pianoRollWeight_ / sumW)));
        hRack = std::clamp(hRack, minRowH, std::max(minRowH, areaH - 2 * minRowH));
        hPr = std::clamp(hPr, minRowH, std::max(minRowH, areaH - hRack - minRowH));
        const int hPl = std::max(0, areaH - hRack - hPr);

        r.channelRack = {curX, areaY, leftW, hRack};
        r.pianoRoll = {curX, areaY + hRack, leftW, hPr};
        r.playlist = {curX, areaY + hRack + hPr, leftW, hPl};
        r.rackBelowSplitter = {curX, areaY + hRack - kSplitterThicknessPx / 2, leftW, kSplitterThicknessPx};
        r.pianoRollBelowSplitter = {curX, areaY + hRack + hPr - kSplitterThicknessPx / 2, leftW, kSplitterThicknessPx};
    }
    else if (pianoRollVisible)
    {
        const float sumW = std::max(0.01f, rackWeight_ + pianoRollWeight_);
        int hRack = static_cast<int>(std::lround(static_cast<float>(areaH) * (rackWeight_ / sumW)));
        hRack = std::clamp(hRack, minRowH, std::max(minRowH, areaH - minRowH));
        const int hPr = std::max(0, areaH - hRack);

        r.channelRack = {curX, areaY, leftW, hRack};
        r.pianoRoll = {curX, areaY + hRack, leftW, hPr};
        r.rackBelowSplitter = {curX, areaY + hRack - kSplitterThicknessPx / 2, leftW, kSplitterThicknessPx};
    }
    else
    {
        const float sumW = std::max(0.01f, rackWeight_ + playlistWeight_);
        int hRack = static_cast<int>(std::lround(static_cast<float>(areaH) * (rackWeight_ / sumW)));
        hRack = std::clamp(hRack, minRowH, std::max(minRowH, areaH - minRowH));
        const int hPl = std::max(0, areaH - hRack);

        r.channelRack = {curX, areaY, leftW, hRack};
        r.playlist = {curX, areaY + hRack, leftW, hPl};
        r.rackBelowSplitter = {curX, areaY + hRack - kSplitterThicknessPx / 2, leftW, kSplitterThicknessPx};
    }

    return r;
}

PaneSplitterId PaneLayout::hitTestSplitter(int px, int py, const WorkspacePaneRects& rects) const noexcept
{
    if (rects.browserSplitter.contains(px, py)) return PaneSplitterId::BrowserRight;
    if (rects.centerMixerSplitter.contains(px, py)) return PaneSplitterId::CenterMixer;
    if (rects.rackBelowSplitter.contains(px, py)) return PaneSplitterId::RackBelow;
    if (rects.pianoRollBelowSplitter.contains(px, py)) return PaneSplitterId::PianoRollBelow;
    return PaneSplitterId::None;
}

void PaneLayout::dragSplitter(PaneSplitterId splitter,
                              int px,
                              int py,
                              int areaX,
                              int areaY,
                              int areaW,
                              int areaH,
                              bool browserVisible,
                              bool pianoRollVisible,
                              bool playlistVisible) noexcept
{
    if (areaW <= 0 || areaH <= 0 || splitter == PaneSplitterId::None)
        return;

    const int curX = browserVisible
        ? (areaX + static_cast<int>(std::lround(browserWidthPx_)))
        : areaX;
    const int remW = std::max(1, areaW - (curX - areaX));

    switch (splitter)
    {
        case PaneSplitterId::BrowserRight:
            if (browserVisible)
            {
                const float raw = static_cast<float>(px - areaX);
                const float maxAllow = std::min(kMaxBrowserWidthPx, static_cast<float>(std::max(120, areaW - 240)));
                browserWidthPx_ = std::clamp(raw, kMinBrowserWidthPx, std::max(kMinBrowserWidthPx, maxAllow));
            }
            break;

        case PaneSplitterId::CenterMixer:
        {
            const float ratio = static_cast<float>(px - curX) / static_cast<float>(remW);
            leftRatio_ = std::clamp(ratio, kMinLeftRatio, kMaxLeftRatio);
            break;
        }

        case PaneSplitterId::RackBelow:
        {
            if (!pianoRollVisible && !playlistVisible)
                break;
            const float frac = std::clamp(static_cast<float>(py - areaY) / static_cast<float>(areaH), 0.12f, 0.85f);
            if (pianoRollVisible && playlistVisible)
            {
                const float restW = std::max(0.1f, pianoRollWeight_ + playlistWeight_);
                rackWeight_ = std::clamp((frac / (1.0f - frac)) * restW, kMinWeight, kMaxWeight);
            }
            else if (pianoRollVisible)
            {
                rackWeight_ = std::clamp((frac / (1.0f - frac)) * pianoRollWeight_, kMinWeight, kMaxWeight);
            }
            else
            {
                rackWeight_ = std::clamp((frac / (1.0f - frac)) * playlistWeight_, kMinWeight, kMaxWeight);
            }
            break;
        }

        case PaneSplitterId::PianoRollBelow:
        {
            if (!pianoRollVisible || !playlistVisible)
                break;
            const float sumW = std::max(0.01f, rackWeight_ + pianoRollWeight_ + playlistWeight_);
            const int rackH = static_cast<int>(std::lround(static_cast<float>(areaH) * (rackWeight_ / sumW)));
            const int belowH = std::max(1, areaH - rackH);
            const float subFrac = std::clamp(static_cast<float>(py - (areaY + rackH)) / static_cast<float>(belowH), 0.15f, 0.85f);
            const float pairSum = std::max(0.2f, pianoRollWeight_ + playlistWeight_);
            pianoRollWeight_ = std::clamp(subFrac * pairSum, kMinWeight, kMaxWeight);
            playlistWeight_ = std::clamp((1.0f - subFrac) * pairSum, kMinWeight, kMaxWeight);
            break;
        }

        case PaneSplitterId::None:
            break;
    }
}

void PaneLayout::applyResize(PaneResizeAction action, FocusedPane focusedPane, int count) noexcept
{
    const int n = std::max(1, count);
    switch (action)
    {
        case PaneResizeAction::Equalize:
            equalize();
            break;

        case PaneResizeAction::Widen:
            if (focusedPane == FocusedPane::Browser)
                browserWidthPx_ = std::clamp(browserWidthPx_ + 20.0f * static_cast<float>(n), kMinBrowserWidthPx, kMaxBrowserWidthPx);
            else if (focusedPane == FocusedPane::Mixer)
                leftRatio_ = std::clamp(leftRatio_ - 0.05f * static_cast<float>(n), kMinLeftRatio, kMaxLeftRatio);
            else
                leftRatio_ = std::clamp(leftRatio_ + 0.05f * static_cast<float>(n), kMinLeftRatio, kMaxLeftRatio);
            break;

        case PaneResizeAction::Narrow:
            if (focusedPane == FocusedPane::Browser)
                browserWidthPx_ = std::clamp(browserWidthPx_ - 20.0f * static_cast<float>(n), kMinBrowserWidthPx, kMaxBrowserWidthPx);
            else if (focusedPane == FocusedPane::Mixer)
                leftRatio_ = std::clamp(leftRatio_ + 0.05f * static_cast<float>(n), kMinLeftRatio, kMaxLeftRatio);
            else
                leftRatio_ = std::clamp(leftRatio_ - 0.05f * static_cast<float>(n), kMinLeftRatio, kMaxLeftRatio);
            break;

        case PaneResizeAction::GrowHeight:
        {
            const float delta = 0.25f * static_cast<float>(n);
            if (focusedPane == FocusedPane::ChannelRack)
                rackWeight_ = std::clamp(rackWeight_ + delta, kMinWeight, kMaxWeight);
            else if (focusedPane == FocusedPane::PianoRoll)
                pianoRollWeight_ = std::clamp(pianoRollWeight_ + delta, kMinWeight, kMaxWeight);
            else if (focusedPane == FocusedPane::Playlist)
                playlistWeight_ = std::clamp(playlistWeight_ + delta, kMinWeight, kMaxWeight);
            break;
        }

        case PaneResizeAction::ShrinkHeight:
        {
            const float delta = 0.25f * static_cast<float>(n);
            if (focusedPane == FocusedPane::ChannelRack)
                rackWeight_ = std::clamp(rackWeight_ - delta, kMinWeight, kMaxWeight);
            else if (focusedPane == FocusedPane::PianoRoll)
                pianoRollWeight_ = std::clamp(pianoRollWeight_ - delta, kMinWeight, kMaxWeight);
            else if (focusedPane == FocusedPane::Playlist)
                playlistWeight_ = std::clamp(playlistWeight_ - delta, kMinWeight, kMaxWeight);
            break;
        }
    }
}

} // namespace leeos
