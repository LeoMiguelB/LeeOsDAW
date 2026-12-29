#include "ui/PlaylistPane.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>

namespace leeos
{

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
    transportMode_ = state.transportMode();
    activePatternIndex_ = state.activePatternIndex();
    cursor_ = router.cursor();
    visual_ = router.visualSelection();
    isPlaying_ = telemetry.isPlaying.load(std::memory_order_relaxed);
    playheadTick_ = static_cast<int64_t>(telemetry.playheadTick.load(std::memory_order_relaxed));
    songLengthTicks_ = state.playlist().songEndTick();
    playlistSnapTicks_ = gridSnapTicks(state.playlistSnap());
    clips_ = state.playlist().clips();
    repaint();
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
    g.drawText("PLAYLIST  " + modeTag + "  Pat " + juce::String(activePatternIndex_ + 1)
                   + "  (" + juce::String(static_cast<int>(clips_.size())) + " clips)",
               header.reduced(8, 0),
               juce::Justification::centredLeft);

    auto gridArea = bounds.withTrimmedTop(kHeaderHeight).reduced(4);
    if (gridArea.getWidth() <= kTrackLabelWidth + 16 || gridArea.getHeight() <= 16)
        return;

    auto labelCol = gridArea.removeFromLeft(kTrackLabelWidth);
    const float rowH = static_cast<float>(gridArea.getHeight()) / static_cast<float>(kVisibleTracks);
    const int64_t visibleTicks = static_cast<int64_t>(kVisibleBars) * kTicksPerBar;
    const float pxPerTick = static_cast<float>(gridArea.getWidth()) / static_cast<float>(visibleTicks);

    // Draw track lanes & labels
    for (int t = 0; t < kVisibleTracks; ++t)
    {
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(t) * rowH;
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
    const int64_t lineStep = (playlistSnapTicks_ >= 240) ? playlistSnapTicks_ : kTicksPerBar;
    for (int64_t tick = 0; tick <= visibleTicks; tick += lineStep)
    {
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(tick) * pxPerTick;
        g.setColour((tick % kTicksPerBar == 0) ? juce::Colour(0xff343a4f) : juce::Colour(0xff232736));
        g.drawVerticalLine(static_cast<int>(std::round(x)),
                           static_cast<float>(gridArea.getY()),
                           static_cast<float>(gridArea.getBottom()));
    }

    // Visual selection overlay
    if (focused_ && visual_.active)
    {
        const int minTr = std::clamp(std::min(visual_.anchorPlaylistTrack, visual_.endPlaylistTrack), 0, kVisibleTracks - 1);
        const int maxTr = std::clamp(std::max(visual_.anchorPlaylistTrack, visual_.endPlaylistTrack), 0, kVisibleTracks - 1);
        const int64_t minT = std::min(visual_.anchorPlaylistTick, visual_.endPlaylistTick);
        const int64_t maxT = std::max(visual_.anchorPlaylistTick, visual_.endPlaylistTick) + std::max<int64_t>(1, playlistSnapTicks_);

        const float x0 = static_cast<float>(gridArea.getX()) + static_cast<float>(minT) * pxPerTick;
        const float x1 = static_cast<float>(gridArea.getX()) + static_cast<float>(maxT) * pxPerTick;
        const float y0 = static_cast<float>(gridArea.getY()) + static_cast<float>(minTr) * rowH;
        const float y1 = static_cast<float>(gridArea.getY()) + static_cast<float>(maxTr + 1) * rowH;
        g.setColour(theme::kVisualFill);
        g.fillRect(x0, y0, std::max(4.0f, x1 - x0), std::max(4.0f, y1 - y0));
    }

    // Draw clips
    for (const auto& c : clips_)
    {
        if (c.trackIndex < 0 || c.trackIndex >= kVisibleTracks)
            continue;
        if (c.startTick >= visibleTicks)
            continue;

        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(c.startTick) * pxPerTick;
        const float w = std::max(8.0f, static_cast<float>(c.durationTicks) * pxPerTick - 2.0f);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(c.trackIndex) * rowH + 2.0f;
        const float h = std::max(6.0f, rowH - 4.0f);

        juce::Colour col = theme::kStepActive;
        if (c.kind == PlaylistClipKind::Audio)
            col = c.stretchEnabled ? theme::kModePalette : theme::kModeInsert;
        else if (c.kind == PlaylistClipKind::Automation)
            col = theme::kModeVisual;

        g.setColour(c.muted ? col.withAlpha(0.28f) : col.withAlpha(0.75f));
        g.fillRoundedRectangle(x, y, w, h, 3.0f);

        g.setColour(theme::kTextPrimary);
        g.setFont(juce::FontOptions(10.5f));
        const juce::String text = c.label.empty()
            ? (c.kind == PlaylistClipKind::Pattern ? ("Pat " + juce::String(c.patternIndex + 1)) : "Clip")
            : juce::String(c.label);
        g.drawText(text, static_cast<int>(x) + 4, static_cast<int>(y), static_cast<int>(w) - 6, static_cast<int>(h),
                   juce::Justification::centredLeft, true);
    }

    // Vim cursor cell
    if (cursor_.playlistTrack >= 0 && cursor_.playlistTrack < kVisibleTracks)
    {
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(cursor_.playlistTick) * pxPerTick;
        const float w = std::max(8.0f, static_cast<float>(std::max<int64_t>(1, playlistSnapTicks_)) * pxPerTick);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(cursor_.playlistTrack) * rowH;
        g.setColour(focused_ ? theme::kCursorBorder : theme::kTextMuted);
        g.drawRect(x, y, w, rowH, focused_ ? 2.0f : 1.0f);
    }

    // Playhead
    if (isPlaying_ && transportMode_ == TransportMode::Song && songLengthTicks_ > 0)
    {
        const int64_t wrapped = playheadTick_ % songLengthTicks_;
        if (wrapped < visibleTicks)
        {
            const float px = static_cast<float>(gridArea.getX()) + static_cast<float>(wrapped) * pxPerTick;
            g.setColour(theme::kStepPlayhead);
            g.drawVerticalLine(static_cast<int>(std::round(px)),
                               static_cast<float>(gridArea.getY()),
                               static_cast<float>(gridArea.getBottom()));
        }
    }

    g.setColour(focused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(bounds, focused_ ? 2 : 1);
}

void PlaylistPane::mouseDown(const juce::MouseEvent& e)
{
    auto gridArea = getLocalBounds().withTrimmedTop(kHeaderHeight).reduced(4);
    gridArea.removeFromLeft(kTrackLabelWidth);
    if (!gridArea.contains(e.getPosition()))
        return;

    const float rowH = static_cast<float>(gridArea.getHeight()) / static_cast<float>(kVisibleTracks);
    const int track = std::clamp(static_cast<int>(static_cast<float>(e.y - gridArea.getY()) / std::max(1.0f, rowH)),
                                 0, kVisibleTracks - 1);

    const int64_t visibleTicks = static_cast<int64_t>(kVisibleBars) * kTicksPerBar;
    const float relX = static_cast<float>(e.x - gridArea.getX()) / static_cast<float>(std::max(1, gridArea.getWidth()));
    const int64_t rawTick = static_cast<int64_t>(std::floor(relX * static_cast<float>(visibleTicks)));
    const int64_t snap = std::max<int64_t>(1, playlistSnapTicks_);
    const int64_t startTick = std::clamp((rawTick / snap) * snap, int64_t{0}, std::max<int64_t>(0, visibleTicks - snap));

    simulateClipClick(track, startTick);
}

void PlaylistPane::simulateClipClick(int trackIndex, int64_t startTick)
{
    CursorPos next = cursor_;
    next.playlistTrack = std::clamp(trackIndex, 0, kMaxPlaylistTracks - 1);
    next.playlistTick = std::max<int64_t>(0, startTick);

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Playlist, next);

    if (dispatchCommand_)
        dispatchCommand_(cmd::TogglePlaylistClip{next.playlistTrack, next.playlistTick, std::max<int64_t>(240, playlistSnapTicks_), -1});
}

} // namespace leeos
