#include "ui/PlaylistPane.h"
#include "model/SampleLibraryIndex.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace leeos
{
namespace
{

constexpr const char* kBrowserAudioDragPrefix = "leeos_audio:";

std::vector<std::string> filterSupportedAudioFiles(const juce::StringArray& files)
{
    std::vector<std::string> out;
    for (const auto& f : files)
    {
        const std::string path = f.toStdString();
        const std::string ext = std::filesystem::path(path).extension().string();
        if (isSupportedAudioExtension(ext))
            out.push_back(path);
    }
    return out;
}

std::string extractBrowserAudioPath(const juce::var& description)
{
    const juce::String desc = description.toString();
    if (!desc.startsWith(kBrowserAudioDragPrefix))
        return {};
    const std::string path = desc.fromFirstOccurrenceOf(kBrowserAudioDragPrefix, false, false).toStdString();
    if (!isSupportedAudioExtension(std::filesystem::path(path).extension().string()))
        return {};
    return path;
}

} // namespace

PlaylistPane::PlaylistPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus)
    : dispatchCommand_(std::move(dispatchCommand))
    , onSyncFocus_(std::move(onSyncFocus))
{
    setWantsKeyboardFocus(false);
}

void PlaylistPane::updateViewState(const ProjectState& state,
                                   const ModalInputRouter& router,
                                   const EngineTelemetry& telemetry)
{
    focused_ = (router.focusedPane() == FocusedPane::Playlist);
    stretchMode_ = state.playlistStretchMode();
    transportMode_ = state.transportMode();
    activePatternIndex_ = state.activePatternIndex();
    cursor_ = router.cursor();
    visual_ = router.visualSelection();
    isPlaying_ = telemetry.isPlaying.load(std::memory_order_relaxed);
    playheadTick_ = static_cast<int64_t>(telemetry.songTick.load(std::memory_order_relaxed));
    songLengthTicks_ = state.playlist().songEndTick();
    playlistSnapTicks_ = gridSnapTicks(state.playlistSnap());
    clips_ = state.playlist().clips();
    viewport_.followCursor(cursor_.playlistTrack, cursor_.playlistTick);
    repaint();
}

juce::Rectangle<int> PlaylistPane::rulerBounds() const noexcept
{
    auto area = getLocalBounds().withTrimmedTop(kHeaderHeight).withHeight(kRulerHeight).reduced(4, 0);
    area.removeFromLeft(kTrackLabelWidth);
    return area;
}

void PlaylistPane::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll(theme::kBgPane);

    auto header = bounds.withHeight(kHeaderHeight);
    g.setColour(theme::kBgHeader);
    g.fillRect(header);
    g.setColour(focused_ ? theme::kBorderFocused : theme::kTextMuted);
    g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
    const juce::String modeTag = (transportMode_ == TransportMode::Song) ? "[SONG]" : "[PAT]";
    const juce::String stretchTag = stretchMode_ ? "  [STRETCH]" : "";
    const PlaylistClip* sliceableClip = focused_
        ? findSliceableClipAt(clips_, cursor_.playlistTrack, cursor_.playlistTick)
        : nullptr;
    juce::String headerText = "PLAYLIST  " + modeTag + stretchTag + "  Pat " + juce::String(activePatternIndex_ + 1)
                            + "  (" + juce::String(static_cast<int>(clips_.size())) + " clips)  "
                            + "Bars " + juce::String(viewport_.firstVisibleBar + 1) + "-"
                            + juce::String(viewport_.firstVisibleBar + viewport_.visibleBars)
                            + " [" + juce::String(viewport_.visibleBars) + "b]";
    if (sliceableClip != nullptr)
        headerText += "  |  " + formatCutHeaderBadge(cursor_.playlistTick);
    for (const auto& c : clips_)
    {
        if (c.trackIndex == cursor_.playlistTrack
            && cursor_.playlistTick >= c.startTick
            && cursor_.playlistTick < c.startTick + c.durationTicks)
        {
            const auto info = formatClipHeaderInfo(c);
            if (info.isNotEmpty())
                headerText += "  |  " + info;
            break;
        }
    }
    g.drawText(headerText,
               header.reduced(8, 0),
               juce::Justification::centredLeft, true);

    const auto ruler = rulerBounds();
    auto gridArea = bounds.withTrimmedTop(kHeaderHeight + kRulerHeight).reduced(4);
    if (gridArea.getWidth() <= kTrackLabelWidth + 16 || gridArea.getHeight() <= 16)
        return;

    auto labelCol = gridArea.removeFromLeft(kTrackLabelWidth);
    const int visTracks = viewport_.visibleTracks;
    const int visBars = viewport_.visibleBars;
    const int firstTrack = viewport_.firstVisibleTrack;
    const int64_t baseTick = static_cast<int64_t>(viewport_.firstVisibleBar) * kTicksPerBar;
    const float rowH = static_cast<float>(gridArea.getHeight()) / static_cast<float>(visTracks);
    const int64_t visibleTicks = static_cast<int64_t>(visBars) * kTicksPerBar;
    const int64_t endTick = baseTick + visibleTicks;
    const float pxPerTick = static_cast<float>(gridArea.getWidth()) / static_cast<float>(visibleTicks);

    // Draw bar/beat ruler
    g.setColour(juce::Colour(0xff141722));
    g.fillRect(ruler);
    g.setColour(theme::kBorderUnfocused);
    g.drawHorizontalLine(ruler.getBottom() - 1, static_cast<float>(ruler.getX()), static_cast<float>(ruler.getRight()));
    const int labelStride = (visBars >= 32) ? 4 : ((visBars >= 16) ? 2 : 1);
    g.setFont(juce::FontOptions(10.5f));
    for (int b = 0; b < visBars; ++b)
    {
        const int barIdx = viewport_.firstVisibleBar + b;
        const int64_t barTick = static_cast<int64_t>(barIdx) * kTicksPerBar;
        const float x = static_cast<float>(ruler.getX()) + static_cast<float>(barTick - baseTick) * pxPerTick;
        g.setColour(juce::Colour(0xff343a4f));
        g.drawVerticalLine(static_cast<int>(std::round(x)), static_cast<float>(ruler.getY()), static_cast<float>(ruler.getBottom()));
        if (b % labelStride == 0)
        {
            g.setColour(theme::kTextMuted);
            g.drawText(juce::String(barIdx + 1), static_cast<int>(x) + 3, ruler.getY(), 32, ruler.getHeight(),
                       juce::Justification::centredLeft);
        }
    }

    // Draw track lanes & labels
    for (int lt = 0; lt < visTracks; ++lt)
    {
        const int t = firstTrack + lt;
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(lt) * rowH;
        g.setColour((t % 2 == 0) ? juce::Colour(0xff171a24) : juce::Colour(0xff1c202c));
        g.fillRect(static_cast<float>(gridArea.getX()), y, static_cast<float>(gridArea.getWidth()), rowH);

        g.setColour(theme::kBgControl);
        g.fillRect(static_cast<float>(labelCol.getX()), y, static_cast<float>(labelCol.getWidth() - 2), rowH - 1.0f);

        g.setColour(t == cursor_.playlistTrack && focused_ ? theme::kCursorBorder : theme::kTextMuted);
        g.setFont(juce::FontOptions(11.0f));
        g.drawText("Trk " + juce::String(t + 1),
                   labelCol.getX() + 4,
                   static_cast<int>(y),
                   labelCol.getWidth() - 6,
                   static_cast<int>(rowH),
                   juce::Justification::centredLeft);
    }

    // Draw snap grid lines (brighter on bar boundaries).
    // Adaptive sub-bar grid lines: respect 1/32 and none when zoomed in, coarsening until legible (>= 6px)
    int64_t lineStep = (playlistSnapTicks_ <= kNoneSnapMicroStepTicks) ? kTicksPerSixteenth : playlistSnapTicks_;
    while (lineStep < kTicksPerBar && static_cast<float>(lineStep) * pxPerTick < 6.0f)
        lineStep *= 2;
    if (lineStep > kTicksPerBar)
        lineStep = kTicksPerBar;
    for (int64_t tick = baseTick; tick <= endTick; tick += lineStep)
    {
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(tick - baseTick) * pxPerTick;
        g.setColour((tick % kTicksPerBar == 0) ? juce::Colour(0xff343a4f) : juce::Colour(0xff232736));
        g.drawVerticalLine(static_cast<int>(std::round(x)),
                           static_cast<float>(gridArea.getY()),
                           static_cast<float>(gridArea.getBottom()));
    }

    // Visual selection overlay
    if (focused_ && visual_.active)
    {
        const int minTr = std::clamp(std::min(visual_.anchorPlaylistTrack, visual_.endPlaylistTrack), firstTrack, firstTrack + visTracks - 1);
        const int maxTr = std::clamp(std::max(visual_.anchorPlaylistTrack, visual_.endPlaylistTrack), firstTrack, firstTrack + visTracks - 1);
        const int64_t minT = std::max(baseTick, std::min(visual_.anchorPlaylistTick, visual_.endPlaylistTick));
        const int64_t maxT = std::min(endTick, std::max(visual_.anchorPlaylistTick, visual_.endPlaylistTick) + std::max<int64_t>(1, playlistSnapTicks_));
        if (maxT > minT)
        {
            const float x0 = static_cast<float>(gridArea.getX()) + static_cast<float>(minT - baseTick) * pxPerTick;
            const float x1 = static_cast<float>(gridArea.getX()) + static_cast<float>(maxT - baseTick) * pxPerTick;
            const float y0 = static_cast<float>(gridArea.getY()) + static_cast<float>(minTr - firstTrack) * rowH;
            const float y1 = static_cast<float>(gridArea.getY()) + static_cast<float>(maxTr - firstTrack + 1) * rowH;
            g.setColour(theme::kVisualFill);
            g.fillRect(x0, y0, std::max(4.0f, x1 - x0), std::max(4.0f, y1 - y0));
        }
    }

    // Draw clips
    for (const auto& c : clips_)
    {
        if (c.trackIndex < firstTrack || c.trackIndex >= firstTrack + visTracks)
            continue;
        if (c.startTick + c.durationTicks <= baseTick || c.startTick >= endTick)
            continue;

        const int64_t drawStart = std::max(baseTick, c.startTick);
        const int64_t drawEnd = std::min(endTick, c.startTick + c.durationTicks);
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(drawStart - baseTick) * pxPerTick;
        const float w = std::max(8.0f, static_cast<float>(drawEnd - drawStart) * pxPerTick - 2.0f);
        const float fullX = static_cast<float>(gridArea.getX()) + static_cast<float>(c.startTick - baseTick) * pxPerTick;
        const float fullW = std::max(8.0f, static_cast<float>(c.durationTicks) * pxPerTick - 2.0f);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(c.trackIndex - firstTrack) * rowH + 2.0f;
        const float h = std::max(6.0f, rowH - 4.0f);

        juce::Colour col = theme::kStepActive;
        if (c.kind == PlaylistClipKind::Audio)
            col = c.stretchEnabled ? theme::kModePalette : theme::kModeInsert;
        else if (c.kind == PlaylistClipKind::Automation)
            col = theme::kModeVisual;

        g.setColour(c.muted ? col.withAlpha(0.28f) : col.withAlpha(0.75f));
        g.fillRoundedRectangle(x, y, w, h, 3.0f);

        if (c.kind == PlaylistClipKind::Audio && c.hasWaveformPeaks && w >= 12.0f && h >= 10.0f)
        {
            g.saveState();
            g.reduceClipRegion(juce::Rectangle<float>(x, y, w, h).toNearestInt());
            const int bins = static_cast<int>(c.waveformPeaks.size());
            const float midY = y + h * 0.5f;
            const float binW = std::max(1.0f, fullW / static_cast<float>(bins));
            g.setColour(theme::kTextPrimary.withAlpha(c.muted ? 0.16f : 0.36f));
            for (int b = 0; b < bins; ++b)
            {
                const float bx = fullX + static_cast<float>(b) * binW;
                if (bx + binW < x)
                    continue;
                if (bx >= x + w)
                    break;
                const float peak = std::clamp(c.waveformPeaks[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float halfH = std::max(0.75f, peak * (h * 0.42f));
                g.fillRect(bx, midY - halfH, std::max(1.0f, binW - 0.5f), halfH * 2.0f);
            }
            g.restoreState();
        }

        if (c.kind == PlaylistClipKind::Automation && !c.autoPoints.empty() && w >= 12.0f && h >= 10.0f)
        {
            g.saveState();
            g.reduceClipRegion(juce::Rectangle<float>(x, y, w, h).toNearestInt());
            const AutomationClipGeometry ageom{fullX, y, fullW, h, 4.0f, std::max<int64_t>(1, c.durationTicks)};
            juce::Path envPath;
            for (size_t pi = 0; pi < c.autoPoints.size(); ++pi)
            {
                const auto pp = ageom.pointToPixel(c.autoPoints[pi]);
                if (pi == 0)
                    envPath.startNewSubPath(pp.x, pp.y);
                else
                    envPath.lineTo(pp.x, pp.y);
            }
            g.setColour(theme::kTextPrimary.withAlpha(c.muted ? 0.35f : 0.9f));
            g.strokePath(envPath, juce::PathStrokeType(1.8f));
            for (const auto& pt : c.autoPoints)
            {
                const auto pp = ageom.pointToPixel(pt);
                if (pp.x + 4.0f < x || pp.x - 4.0f > x + w)
                    continue;
                g.setColour(theme::kBgWindow);
                g.fillEllipse(pp.x - 3.5f, pp.y - 3.5f, 7.0f, 7.0f);
                g.setColour(theme::kCursorBorder);
                g.drawEllipse(pp.x - 3.5f, pp.y - 3.5f, 7.0f, 7.0f, 1.3f);
            }
            g.restoreState();
        }

        g.setColour(theme::kTextPrimary);
        g.setFont(juce::FontOptions(10.5f));
        juce::String text;
        if (c.kind == PlaylistClipKind::Audio)
        {
            const juce::String baseName = c.label.empty() ? "Audio" : juce::String(c.label);
            text = formatAudioClipBadge(c) + " " + baseName;
        }
        else if (c.kind == PlaylistClipKind::Pattern)
        {
            text = c.label.empty() ? ("Pat " + juce::String(c.patternIndex + 1)) : juce::String(c.label);
        }
        else
        {
            text = c.label.empty() ? "Auto" : juce::String(c.label);
        }
        if (c.pendingDecode)
            text = "[Loading...] " + text;
        g.drawText(text, static_cast<int>(x) + 4, static_cast<int>(y), static_cast<int>(w) - 6, static_cast<int>(h),
                   c.kind == PlaylistClipKind::Automation ? juce::Justification::topLeft : juce::Justification::centredLeft, true);
    }

    // Drop ghost preview (external OS or internal Browser drag)
    if (dropPreviewActive_ && dropPreviewCount_ > 0)
    {
        const float gw = std::max(16.0f, static_cast<float>(std::max<int64_t>(kTicksPerBar, playlistSnapTicks_)) * pxPerTick);
        for (int i = 0; i < dropPreviewCount_; ++i)
        {
            const int tr = dropPreviewTrack_ + i;
            if (tr < firstTrack || tr >= firstTrack + visTracks)
                continue;
            const float gx = static_cast<float>(gridArea.getX()) + static_cast<float>(dropPreviewTick_ - baseTick) * pxPerTick;
            const float gy = static_cast<float>(gridArea.getY()) + static_cast<float>(tr - firstTrack) * rowH + 2.0f;
            const float gh = std::max(6.0f, rowH - 4.0f);
            g.setColour(theme::kModePalette.withAlpha(0.28f));
            g.fillRoundedRectangle(gx, gy, gw, gh, 3.0f);
            g.setColour(theme::kModePalette);
            g.drawRoundedRectangle(gx, gy, gw, gh, 3.0f, 1.5f);
        }
    }

    // Drag-to-move ghost preview for existing clip
    if (draggingClipId_ != 0 && dragMoved_ && dragPreviewTrack_ >= firstTrack && dragPreviewTrack_ < firstTrack + visTracks)
    {
        const float gx = static_cast<float>(gridArea.getX()) + static_cast<float>(dragPreviewTick_ - baseTick) * pxPerTick;
        const float gw = std::max(8.0f, static_cast<float>(dragDurationTicks_) * pxPerTick - 2.0f);
        const float gy = static_cast<float>(gridArea.getY()) + static_cast<float>(dragPreviewTrack_ - firstTrack) * rowH + 2.0f;
        const float gh = std::max(6.0f, rowH - 4.0f);
        g.setColour(theme::kCursorBorder.withAlpha(0.24f));
        g.fillRoundedRectangle(gx, gy, gw, gh, 3.0f);
        g.setColour(theme::kCursorBorder);
        g.drawRoundedRectangle(gx, gy, gw, gh, 3.0f, 1.5f);
    }

    // Vim cursor cell
    if (cursor_.playlistTrack >= firstTrack && cursor_.playlistTrack < firstTrack + visTracks
        && cursor_.playlistTick >= baseTick && cursor_.playlistTick < endTick)
    {
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(cursor_.playlistTick - baseTick) * pxPerTick;
        const float w = std::max(8.0f, static_cast<float>(std::max<int64_t>(1, playlistSnapTicks_)) * pxPerTick);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(cursor_.playlistTrack - firstTrack) * rowH;
        g.setColour(focused_ ? theme::kCursorBorder : theme::kTextMuted);
        g.drawRect(x, y, w, rowH, focused_ ? 2.0f : 1.0f);

        if (sliceableClip != nullptr)
        {
            const juce::Colour cutCol(0xffff6b6b);
            g.setColour(cutCol);
            g.drawLine(x, y, x, y + rowH, 2.5f);
            juce::Path notch;
            notch.addTriangle(x - 5.0f, y, x + 5.0f, y, x, y + 7.0f);
            g.fillPath(notch);
        }
    }

    // Playhead
    if (transportMode_ == TransportMode::Song || isPlaying_)
    {
        const int64_t displayTick = (songLengthTicks_ > 0 && isPlaying_)
            ? (playheadTick_ % songLengthTicks_)
            : playheadTick_;
        if (displayTick >= baseTick && displayTick < endTick)
        {
            const float px = static_cast<float>(gridArea.getX()) + static_cast<float>(displayTick - baseTick) * pxPerTick;
            g.setColour(theme::kStepPlayhead);
            g.drawVerticalLine(static_cast<int>(std::round(px)),
                               static_cast<float>(ruler.getY()),
                               static_cast<float>(gridArea.getBottom()));
        }
    }

    g.setColour(focused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(bounds, focused_ ? 2 : 1);
}

PlaylistGridGeometry PlaylistPane::currentGridGeometry() const noexcept
{
    auto gridArea = getLocalBounds().withTrimmedTop(kHeaderHeight + kRulerHeight).reduced(4);
    gridArea.removeFromLeft(kTrackLabelWidth);
    return PlaylistGridGeometry{
        gridArea.getX(),
        gridArea.getY(),
        gridArea.getWidth(),
        gridArea.getHeight(),
        viewport_.firstVisibleTrack,
        viewport_.visibleTracks,
        viewport_.firstVisibleBar,
        viewport_.visibleBars};
}

void PlaylistPane::clearDropPreview() noexcept
{
    dropPreviewActive_ = false;
    dropPreviewCount_ = 0;
}

void PlaylistPane::updateDropPreview(int x, int y, int fileCount)
{
    const auto slot = currentGridGeometry().pointToSlot(x, y, playlistSnapTicks_);
    if (!slot.has_value() || fileCount <= 0)
    {
        clearDropPreview();
    }
    else
    {
        dropPreviewActive_ = true;
        dropPreviewTrack_ = slot->trackIndex;
        dropPreviewTick_ = slot->startTick;
        dropPreviewCount_ = fileCount;
    }
    repaint();
}

const PlaylistClip* PlaylistPane::findSliceableClipAt(const std::vector<PlaylistClip>& clips, int track, int64_t tick) noexcept
{
    for (const auto& c : clips)
    {
        if (c.trackIndex == track && c.startTick < tick && tick < c.startTick + c.durationTicks)
            return &c;
    }
    return nullptr;
}

juce::String PlaylistPane::formatCutHeaderBadge(int64_t tick)
{
    const int64_t safeTick = std::max<int64_t>(0, tick);
    const int64_t bar = safeTick / kTicksPerBar + 1;
    const int64_t beat = (safeTick % kTicksPerBar) / kPpqn + 1;
    return "Cut @ Bar " + juce::String(bar) + "." + juce::String(beat) + " (S)";
}

juce::String PlaylistPane::formatAudioClipBadge(const PlaylistClip& clip)
{
    const juce::String routeTag = (clip.targetInsert == kMasterNodeId)
        ? "M"
        : ("I" + juce::String(clip.targetInsert));
    return "#" + juce::String(clip.id) + " [" + routeTag + "]";
}

juce::String PlaylistPane::formatClipHeaderInfo(const PlaylistClip& clip)
{
    if (clip.kind == PlaylistClipKind::Audio)
    {
        juce::String s = "#" + juce::String(clip.id) + " | "
            + ((clip.targetInsert == kMasterNodeId) ? "M" : ("I" + juce::String(clip.targetInsert)));
        if (std::abs(clip.gainDb) > 0.05f)
            s += " | " + juce::String(clip.gainDb, 1) + " dB";
        if (clip.stretchEnabled)
        {
            s += " | ST " + juce::String(clip.stretchRatio, 2) + "x";
            if (std::abs(clip.pitchSemitones) > 0.05f)
                s += " " + juce::String(clip.pitchSemitones >= 0.0f ? "+" : "") + juce::String(clip.pitchSemitones, 1) + "st";
        }
        return s;
    }
    if (clip.kind == PlaylistClipKind::Automation)
    {
        return "#" + juce::String(clip.id) + " | AUTO (" + juce::String(static_cast<int>(clip.autoPoints.size())) + " pts)";
    }
    return "#" + juce::String(clip.id) + " | Pat " + juce::String(clip.patternIndex + 1);
}

AutomationClipGeometry PlaylistPane::automationGeometryForClip(const PlaylistClip& clip) const noexcept
{
    const auto geom = currentGridGeometry();
    const int64_t baseTick = static_cast<int64_t>(viewport_.firstVisibleBar) * kTicksPerBar;
    const int64_t visibleTicks = static_cast<int64_t>(viewport_.visibleBars) * kTicksPerBar;
    const float pxPerTick = static_cast<float>(geom.width) / static_cast<float>(std::max<int64_t>(1, visibleTicks));
    const float rowH = static_cast<float>(geom.height) / static_cast<float>(std::max(1, viewport_.visibleTracks));
    const float x = static_cast<float>(geom.x) + static_cast<float>(clip.startTick - baseTick) * pxPerTick;
    const float w = std::max(8.0f, static_cast<float>(clip.durationTicks) * pxPerTick - 2.0f);
    const float y = static_cast<float>(geom.y) + static_cast<float>(clip.trackIndex - viewport_.firstVisibleTrack) * rowH + 2.0f;
    const float h = std::max(6.0f, rowH - 4.0f);
    return AutomationClipGeometry{x, y, w, h, 4.0f, std::max<int64_t>(1, clip.durationTicks)};
}

void PlaylistPane::showAudioClipMenu(const PlaylistClip& clip)
{
    juce::PopupMenu routeMenu;
    routeMenu.addItem(100, "Master", true, clip.targetInsert == kMasterNodeId);
    for (int ins = 1; ins <= kNumMixerInserts; ++ins)
        routeMenu.addItem(100 + ins, "Insert " + juce::String(ins), true, clip.targetInsert == ins);

    juce::PopupMenu gainMenu;
    gainMenu.addItem(201, "+6 dB");
    gainMenu.addItem(202, "+3 dB");
    gainMenu.addItem(203, "0 dB (Reset)");
    gainMenu.addItem(204, "-3 dB");
    gainMenu.addItem(205, "-6 dB");
    gainMenu.addItem(206, "-12 dB");

    juce::PopupMenu menu;
    menu.addSubMenu("Route to (:cliproute)", routeMenu);
    menu.addSubMenu("Gain (:clipgain)", gainMenu);
    menu.addItem(301, clip.stretchEnabled ? "Disable Stretch (T)" : "Enable Stretch (T)");
    menu.addItem(302, clip.muted ? "Unmute Clip" : "Mute Clip");
    menu.addItem(303, "Delete Clip");

    const uint32_t clipId = clip.id;
    const int trk = clip.trackIndex;
    const int64_t startTick = clip.startTick;
    const bool stretchNext = !clip.stretchEnabled;
    const float ratio = clip.stretchRatio;
    const float semi = clip.pitchSemitones;
    const double origBpm = clip.originalBpm;

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
        [dispatch = dispatchCommand_, clipId, trk, startTick, stretchNext, ratio, semi, origBpm](int result)
        {
            if (!dispatch || result == 0)
                return;
            if (result >= 100 && result <= 100 + kNumMixerInserts)
                dispatch(cmd::SetClipRoute{clipId, result - 100, false});
            else if (result == 201) dispatch(cmd::SetClipGain{clipId, 6.0f, false});
            else if (result == 202) dispatch(cmd::SetClipGain{clipId, 3.0f, false});
            else if (result == 203) dispatch(cmd::SetClipGain{clipId, 0.0f, false});
            else if (result == 204) dispatch(cmd::SetClipGain{clipId, -3.0f, false});
            else if (result == 205) dispatch(cmd::SetClipGain{clipId, -6.0f, false});
            else if (result == 206) dispatch(cmd::SetClipGain{clipId, -12.0f, false});
            else if (result == 301) dispatch(cmd::SetClipStretch{clipId, stretchNext, ratio, semi, origBpm, false});
            else if (result == 302) dispatch(cmd::MutePlaylistClip{trk, startTick});
            else if (result == 303) dispatch(cmd::DeleteClipAtCursor{trk, startTick});
        });
}

void PlaylistPane::simulateAutomationInsertPoint(uint32_t clipId, int64_t tickOffset, float value)
{
    for (const auto& c : clips_)
    {
        if (c.id == clipId && c.kind == PlaylistClipKind::Automation)
        {
            auto next = AutomationClipGeometry::insertAutomationPoint(
                c.autoPoints, AutomationPoint{tickOffset, value}, c.durationTicks);
            if (dispatchCommand_)
                dispatchCommand_(cmd::SetAutomationPoints{clipId, std::move(next)});
            return;
        }
    }
}

void PlaylistPane::simulateAutomationDragSequence(uint32_t clipId, int pointIndex, const std::vector<AutomationPoint>& steps)
{
    if (steps.empty() || !dispatchCommand_)
        return;
    for (const auto& c : clips_)
    {
        if (c.id == clipId && c.kind == PlaylistClipKind::Automation)
        {
            auto pts = c.autoPoints;
            dispatchCommand_(cmd::BeginUndoTransaction{});
            for (const auto& st : steps)
            {
                pts = AutomationClipGeometry::moveAutomationPoint(pts, pointIndex, st.tickOffset, st.value, c.durationTicks);
                dispatchCommand_(cmd::SetAutomationPoints{clipId, pts});
            }
            dispatchCommand_(cmd::CommitUndoTransaction{});
            return;
        }
    }
}

void PlaylistPane::applyViewportZoom(ViewportZoomAction action, int count, int64_t songEndTick, int cursorTrack, int64_t cursorTick)
{
    const int steps = std::max(1, count);
    switch (action)
    {
    case ViewportZoomAction::ZoomIn:
        for (int i = 0; i < steps; ++i)
            viewport_.zoomBars(-1);
        break;
    case ViewportZoomAction::ZoomOut:
        for (int i = 0; i < steps; ++i)
            viewport_.zoomBars(1);
        break;
    case ViewportZoomAction::Reset:
        viewport_.resetZoom();
        break;
    case ViewportZoomAction::Fit:
        viewport_.fitRange(songEndTick);
        break;
    case ViewportZoomAction::CenterOnCursor:
        viewport_.centerOnCursor(cursorTrack, cursorTick);
        break;
    }
    repaint();
}

void PlaylistPane::simulateClipRightEdgeDrag(uint32_t clipId, const std::vector<int64_t>& targetDurationsTicks)
{
    if (!dispatchCommand_ || targetDurationsTicks.empty())
        return;
    dispatchCommand_(cmd::BeginUndoTransaction{});
    for (int64_t dur : targetDurationsTicks)
    {
        dispatchCommand_(cmd::ResizeOrStretchPlaylistClipById{
            clipId,
            std::max<int64_t>(kNoneSnapMicroStepTicks, dur),
            stretchMode_});
    }
    dispatchCommand_(cmd::CommitUndoTransaction{});
}

void PlaylistPane::simulateAutomationDeletePoint(uint32_t clipId, int pointIndex)
{
    for (const auto& c : clips_)
    {
        if (c.id == clipId && c.kind == PlaylistClipKind::Automation)
        {
            auto next = AutomationClipGeometry::deleteAutomationPoint(c.autoPoints, pointIndex, c.durationTicks);
            if (dispatchCommand_)
                dispatchCommand_(cmd::SetAutomationPoints{clipId, std::move(next)});
            return;
        }
    }
}

void PlaylistPane::mouseDown(const juce::MouseEvent& e)
{
    draggingClipId_ = 0;
    draggingAutoClipId_ = 0;
    draggingAutoPointIdx_ = -1;
    dragMoved_ = false;

    if (rulerBounds().contains(e.getPosition()))
    {
        const auto tick = currentGridGeometry().pointToRulerTick(e.x, playlistSnapTicks_);
        if (tick.has_value())
            simulateRulerClick(*tick);
        return;
    }

    const auto slot = currentGridGeometry().pointToSlot(e.x, e.y, playlistSnapTicks_);
    if (!slot.has_value())
        return;

    const PlaylistClip* hit = nullptr;
    for (const auto& c : clips_)
    {
        if (c.trackIndex == slot->trackIndex
            && slot->rawTick >= c.startTick
            && slot->rawTick < c.startTick + c.durationTicks)
        {
            hit = &c;
        }
    }

    if (hit != nullptr)
    {
        if (e.mods.isRightButtonDown())
        {
            if (hit->kind == PlaylistClipKind::Audio)
            {
                showAudioClipMenu(*hit);
                return;
            }
            if (hit->kind == PlaylistClipKind::Automation)
            {
                const auto ageom = automationGeometryForClip(*hit);
                const int ptIdx = ageom.hitTestPoint(hit->autoPoints, static_cast<float>(e.x), static_cast<float>(e.y), 8.0f);
                if (ptIdx > 0 && ptIdx < static_cast<int>(hit->autoPoints.size()) - 1)
                {
                    simulateAutomationDeletePoint(hit->id, ptIdx);
                }
                else if (ptIdx == -1)
                {
                    const auto np = ageom.pixelToPoint(static_cast<float>(e.x), static_cast<float>(e.y));
                    simulateAutomationInsertPoint(hit->id, np.tickOffset, np.value);
                }
                return;
            }
        }

        if (hit->kind == PlaylistClipKind::Automation && !e.mods.isRightButtonDown())
        {
            const auto ageom = automationGeometryForClip(*hit);
            const int ptIdx = ageom.hitTestPoint(hit->autoPoints, static_cast<float>(e.x), static_cast<float>(e.y), 8.0f);
            if (ptIdx >= 0)
            {
                draggingAutoClipId_ = hit->id;
                draggingAutoPointIdx_ = ptIdx;
                if (dispatchCommand_)
                    dispatchCommand_(cmd::BeginUndoTransaction{});
                return;
            }
        }

        if (!e.mods.isRightButtonDown())
        {
            const auto geom = currentGridGeometry();
            const int64_t baseTick = static_cast<int64_t>(viewport_.firstVisibleBar) * kTicksPerBar;
            const int64_t visibleTicks = std::max<int64_t>(1, static_cast<int64_t>(viewport_.visibleBars) * kTicksPerBar);
            const float pxPerTick = static_cast<float>(geom.width) / static_cast<float>(visibleTicks);
            const int clipRightX = static_cast<int>(std::round(
                static_cast<float>(geom.x) + static_cast<float>(hit->startTick + hit->durationTicks - baseTick) * pxPerTick));
            if (PlaylistGridGeometry::hitTestClipRightEdge(e.x, clipRightX, 6))
            {
                resizingClipId_ = hit->id;
                resizeClipStartTick_ = hit->startTick;
                resizeLastDurationTicks_ = hit->durationTicks;
                if (dispatchCommand_)
                    dispatchCommand_(cmd::BeginUndoTransaction{});
                return;
            }
        }

        draggingClipId_ = hit->id;
        dragOrigTrack_ = hit->trackIndex;
        dragOrigTick_ = hit->startTick;
        dragDurationTicks_ = hit->durationTicks;
        dragGrabOffsetTicks_ = std::max<int64_t>(0, slot->rawTick - hit->startTick);
        dragPressPos_ = e.getPosition();
        dragPreviewTrack_ = hit->trackIndex;
        dragPreviewTick_ = hit->startTick;

        CursorPos next = cursor_;
        next.playlistTrack = std::clamp(hit->trackIndex, 0, kMaxPlaylistTracks - 1);
        next.playlistTick = std::max<int64_t>(0, hit->startTick);
        if (onSyncFocus_)
            onSyncFocus_(FocusedPane::Playlist, next);
        return;
    }

    simulateClipClick(slot->trackIndex, slot->startTick);
}

void PlaylistPane::mouseDrag(const juce::MouseEvent& e)
{
    if (draggingAutoClipId_ != 0 && draggingAutoPointIdx_ >= 0)
    {
        for (const auto& c : clips_)
        {
            if (c.id == draggingAutoClipId_ && c.kind == PlaylistClipKind::Automation)
            {
                const auto ageom = automationGeometryForClip(c);
                const auto np = ageom.pixelToPoint(static_cast<float>(e.x), static_cast<float>(e.y));
                auto next = AutomationClipGeometry::moveAutomationPoint(
                    c.autoPoints, draggingAutoPointIdx_, np.tickOffset, np.value, c.durationTicks);
                if (dispatchCommand_)
                    dispatchCommand_(cmd::SetAutomationPoints{draggingAutoClipId_, std::move(next)});
                break;
            }
        }
        return;
    }

    if (resizingClipId_ != 0)
    {
        const auto geom = currentGridGeometry();
        const auto rawOpt = geom.pointToRulerTick(
            std::clamp(e.x, geom.x, std::max(geom.x, geom.x + geom.width - 1)),
            playlistSnapTicks_);
        if (rawOpt.has_value())
        {
            const int64_t snap = std::max<int64_t>(kNoneSnapMicroStepTicks, playlistSnapTicks_);
            const int64_t rawEnd = std::max<int64_t>(resizeClipStartTick_ + kNoneSnapMicroStepTicks, *rawOpt);
            const int64_t snappedDur = std::max<int64_t>(kNoneSnapMicroStepTicks, ((rawEnd - resizeClipStartTick_ + snap / 2) / snap) * snap);
            if (snappedDur != resizeLastDurationTicks_)
            {
                resizeLastDurationTicks_ = snappedDur;
                if (dispatchCommand_)
                    dispatchCommand_(cmd::ResizeOrStretchPlaylistClipById{resizingClipId_, snappedDur, stretchMode_});
            }
        }
        return;
    }

    if (draggingClipId_ == 0)
        return;

    if (!dragMoved_ && e.getPosition().getDistanceFrom(dragPressPos_) < 4)
        return;

    dragMoved_ = true;
    const auto geom = currentGridGeometry();
    const auto slot = geom.pointToSlot(
        std::clamp(e.x, geom.x, std::max(geom.x, geom.x + geom.width - 1)),
        std::clamp(e.y, geom.y, std::max(geom.y, geom.y + geom.height - 1)),
        playlistSnapTicks_);
    if (slot.has_value())
    {
        dragPreviewTrack_ = slot->trackIndex;
        dragPreviewTick_ = PlaylistGridGeometry::snapDraggedClipTick(
            slot->rawTick, dragGrabOffsetTicks_, playlistSnapTicks_);
        repaint();
    }
}

void PlaylistPane::mouseUp(const juce::MouseEvent&)
{
    if (resizingClipId_ != 0)
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::CommitUndoTransaction{});
        resizingClipId_ = 0;
        repaint();
        return;
    }
    if (draggingAutoClipId_ != 0)
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::CommitUndoTransaction{});
        draggingAutoClipId_ = 0;
        draggingAutoPointIdx_ = -1;
        repaint();
        return;
    }
    if (draggingClipId_ != 0 && dragMoved_
        && (dragPreviewTrack_ != dragOrigTrack_ || dragPreviewTick_ != dragOrigTick_))
    {
        simulateClipDrag(draggingClipId_, dragPreviewTrack_, dragPreviewTick_);
    }
    draggingClipId_ = 0;
    dragMoved_ = false;
    repaint();
}

void PlaylistPane::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const float dy = wheel.deltaY;
    if (std::abs(dy) < 1e-4f)
        return;
    simulateWheelScroll(dy, e.mods.isShiftDown(), e.mods.isCtrlDown() || e.mods.isCommandDown());
}

void PlaylistPane::simulateWheelScroll(float deltaY, bool shift, bool ctrl)
{
    const int dir = (deltaY > 0.0f) ? -1 : 1;
    if (ctrl)
        viewport_.zoomBars(dir);
    else if (shift)
        viewport_.scrollBars(dir);
    else
        viewport_.scrollTracks(dir);
    repaint();
}

void PlaylistPane::simulateRulerClick(int64_t tick)
{
    const int64_t clamped = std::max<int64_t>(0, tick);
    if (dispatchCommand_)
        dispatchCommand_(cmd::SetPlayheadTick{clamped, false});
}

bool PlaylistPane::isInterestedInFileDrag(const juce::StringArray& files)
{
    return !filterSupportedAudioFiles(files).empty();
}

void PlaylistPane::fileDragMove(const juce::StringArray& files, int x, int y)
{
    updateDropPreview(x, y, static_cast<int>(filterSupportedAudioFiles(files).size()));
}

void PlaylistPane::fileDragExit(const juce::StringArray&)
{
    clearDropPreview();
    repaint();
}

void PlaylistPane::filesDropped(const juce::StringArray& files, int x, int y)
{
    const auto audioPaths = filterSupportedAudioFiles(files);
    const auto slot = currentGridGeometry().pointToSlot(x, y, playlistSnapTicks_);
    clearDropPreview();
    if (!audioPaths.empty() && slot.has_value())
        simulateFileDrop(audioPaths, slot->trackIndex, slot->startTick);
    repaint();
}

bool PlaylistPane::isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    return !extractBrowserAudioPath(dragSourceDetails.description).empty();
}

void PlaylistPane::itemDragMove(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    updateDropPreview(dragSourceDetails.localPosition.x, dragSourceDetails.localPosition.y, 1);
}

void PlaylistPane::itemDragExit(const juce::DragAndDropTarget::SourceDetails&)
{
    clearDropPreview();
    repaint();
}

void PlaylistPane::itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    const std::string path = extractBrowserAudioPath(dragSourceDetails.description);
    const auto slot = currentGridGeometry().pointToSlot(
        dragSourceDetails.localPosition.x, dragSourceDetails.localPosition.y, playlistSnapTicks_);
    clearDropPreview();
    if (!path.empty() && slot.has_value())
        simulateFileDrop({path}, slot->trackIndex, slot->startTick);
    repaint();
}

void PlaylistPane::simulateClipClick(int trackIndex, int64_t startTick)
{
    CursorPos next = cursor_;
    next.playlistTrack = std::clamp(trackIndex, 0, kMaxPlaylistTracks - 1);
    next.playlistTick = std::max<int64_t>(0, startTick);

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Playlist, next);

    if (dispatchCommand_)
        dispatchCommand_(cmd::TogglePlaylistClip{next.playlistTrack, next.playlistTick, 0, -1});
}

void PlaylistPane::simulateFileDrop(const std::vector<std::string>& paths, int trackIndex, int64_t startTick)
{
    const int baseTrack = std::clamp(trackIndex, 0, kMaxPlaylistTracks - 1);
    const int64_t clampedTick = std::max<int64_t>(0, startTick);

    int offset = 0;
    for (const auto& p : paths)
    {
        if (!isSupportedAudioExtension(std::filesystem::path(p).extension().string()))
            continue;
        const int targetTrack = std::min(kMaxPlaylistTracks - 1, baseTrack + offset);
        if (dispatchCommand_)
            dispatchCommand_(cmd::AddAudioClip{targetTrack, clampedTick, p, kMasterNodeId});
        ++offset;
    }

    if (offset > 0 && onSyncFocus_)
    {
        CursorPos next = cursor_;
        next.playlistTrack = baseTrack;
        next.playlistTick = clampedTick;
        onSyncFocus_(FocusedPane::Playlist, next);
    }
}

void PlaylistPane::simulateClipDrag(uint32_t clipId, int newTrack, int64_t newStartTick)
{
    const int clampedTrack = std::clamp(newTrack, 0, kMaxPlaylistTracks - 1);
    const int64_t clampedTick = std::max<int64_t>(0, newStartTick);

    if (dispatchCommand_)
        dispatchCommand_(cmd::MovePlaylistClip{clipId, clampedTrack, clampedTick});

    if (onSyncFocus_)
    {
        CursorPos next = cursor_;
        next.playlistTrack = clampedTrack;
        next.playlistTick = clampedTick;
        onSyncFocus_(FocusedPane::Playlist, next);
    }
}

} // namespace leeos
