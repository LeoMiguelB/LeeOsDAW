#include "ui/PianoRollPane.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>

namespace leeos
{

namespace
{

std::string midiNoteLabel(int midiNote)
{
    static constexpr const char* kNames[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int clamped = std::clamp(midiNote, 0, 127);
    const int octave = (clamped / 12) - 1;
    return std::string(kNames[clamped % 12]) + std::to_string(octave);
}

bool isBlackKey(int midiNote) noexcept
{
    const int pc = ((midiNote % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

} // namespace

PianoRollPane::PianoRollPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus)
    : dispatchCommand_(std::move(dispatchCommand))
    , onSyncFocus_(std::move(onSyncFocus))
{
    setWantsKeyboardFocus(false);
}

void PianoRollPane::updateViewState(const ProjectState& state,
                                    const ModalInputRouter& router,
                                    const EngineTelemetry& telemetry)
{
    focused_ = (router.focusedPane() == FocusedPane::PianoRoll);
    cursor_ = router.cursor();
    visual_ = router.visualSelection();
    patternLength_ = std::max(1, state.patternLength());
    gridSnapTicks_ = gridSnapTicks(state.pianoRollSnap());
    isPlaying_ = telemetry.isPlaying.load(std::memory_order_relaxed);
    playheadTick_ = static_cast<int64_t>(telemetry.playheadTick.load(std::memory_order_relaxed));

    const int numCh = state.channelCount();
    channelIndex_ = (numCh > 0) ? std::clamp(cursor_.channel, 0, numCh - 1) : 0;
    ghostNotesEnabled_ = state.ghostNotesEnabled();
    ghostNotes_.clear();
    if (numCh > 0)
    {
        const auto& ch = state.channels()[static_cast<std::size_t>(channelIndex_)];
        channelName_ = ch.name;
        notes_ = ch.pianoRoll.notes();
        stepMask_ = ch.stepMask;
        for (int other = 0; other < numCh; ++other)
        {
            if (other == channelIndex_)
                continue;
            const auto& otherNotes = state.channels()[static_cast<std::size_t>(other)].pianoRoll.notes();
            ghostNotes_.insert(ghostNotes_.end(), otherNotes.begin(), otherNotes.end());
        }
    }
    else
    {
        channelName_.clear();
        notes_.clear();
        stepMask_ = 0;
    }

    const int64_t totalTicks = static_cast<int64_t>(patternLength_) * kTicksPerSixteenth;
    if (!viewportInitialized_)
    {
        viewport_.visibleTicks = std::max<int64_t>(4 * static_cast<int64_t>(kTicksPerSixteenth), totalTicks);
        viewport_.firstVisibleTick = 0;
        viewportInitialized_ = true;
    }
    viewport_.followCursor(cursor_.midiNote, cursor_.noteTick, totalTicks);

    repaint();
}

juce::Rectangle<int> PianoRollPane::rulerBounds() const noexcept
{
    auto area = getLocalBounds().withTrimmedTop(kHeaderHeight).withHeight(kRulerHeight).reduced(4, 0);
    area.removeFromLeft(kKeyStripWidth);
    return area;
}

juce::Rectangle<int> PianoRollPane::keyStripBounds() const noexcept
{
    auto area = getLocalBounds().withTrimmedTop(kHeaderHeight + kRulerHeight).reduced(4);
    if (shouldShowVelocityLane())
        area.removeFromBottom(VelocityLaneGeometry::kDefaultLaneHeight);
    return area.removeFromLeft(kKeyStripWidth);
}

juce::Rectangle<int> PianoRollPane::velocityLaneBounds() const noexcept
{
    if (!shouldShowVelocityLane())
        return {};
    auto area = getLocalBounds().reduced(4);
    auto lane = area.removeFromBottom(VelocityLaneGeometry::kDefaultLaneHeight);
    lane.removeFromLeft(kKeyStripWidth);
    return lane;
}

VelocityLaneGeometry PianoRollPane::currentVelocityLaneGeometry() const noexcept
{
    const auto lane = velocityLaneBounds();
    return VelocityLaneGeometry{
        lane.getX(),
        lane.getY(),
        lane.getWidth(),
        lane.getHeight(),
        viewport_.firstVisibleTick,
        viewport_.visibleTicks};
}

void PianoRollPane::applyViewportZoom(ViewportZoomAction action, int count, int cursorMidiNote, int64_t cursorTick)
{
    const int64_t totalTicks = std::max<int64_t>(kTicksPerBar, static_cast<int64_t>(patternLength_) * kTicksPerSixteenth);
    const int steps = std::max(1, count);
    switch (action)
    {
    case ViewportZoomAction::ZoomIn:
        for (int i = 0; i < steps; ++i)
            viewport_.zoomTicks(-1, totalTicks);
        break;
    case ViewportZoomAction::ZoomOut:
        for (int i = 0; i < steps; ++i)
            viewport_.zoomTicks(1, totalTicks);
        break;
    case ViewportZoomAction::Reset:
        viewport_.resetZoom(totalTicks);
        break;
    case ViewportZoomAction::Fit:
        viewport_.fitRange(totalTicks);
        break;
    case ViewportZoomAction::CenterOnCursor:
        viewport_.centerOnCursor(cursorMidiNote, cursorTick, totalTicks);
        break;
    }
    repaint();
}

PianoRollGridGeometry PianoRollPane::currentGridGeometry() const noexcept
{
    auto gridArea = getLocalBounds().withTrimmedTop(kHeaderHeight + kRulerHeight).reduced(4);
    if (shouldShowVelocityLane())
        gridArea.removeFromBottom(VelocityLaneGeometry::kDefaultLaneHeight);
    gridArea.removeFromLeft(kKeyStripWidth);
    return PianoRollGridGeometry{
        gridArea.getX(),
        gridArea.getY(),
        gridArea.getWidth(),
        gridArea.getHeight(),
        viewport_.baseMidiNote,
        viewport_.visibleNotes,
        viewport_.firstVisibleTick,
        viewport_.visibleTicks};
}

void PianoRollPane::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll(theme::kBgPane);

    // Header
    auto header = bounds.withHeight(kHeaderHeight);
    g.setColour(theme::kBgHeader);
    g.fillRect(header);
    g.setColour(focused_ ? theme::kBorderFocused : theme::kTextMuted);
    g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
    juce::String headerText = "PIANO ROLL  Ch " + juce::String(channelIndex_ + 1) + ": " + juce::String(channelName_)
                            + "  [" + juce::String(midiNoteLabel(cursor_.midiNote)) + "]";
    bool cursorOnAuthoredNote = false;
    for (const auto& n : notes_)
    {
        if (n.midiNote == cursor_.midiNote
            && cursor_.noteTick >= n.startTick
            && cursor_.noteTick < n.startTick + n.durationTicks)
        {
            const int velPct = static_cast<int>(std::lround(std::clamp(n.velocity, 0.0f, 1.0f) * 100.0f));
            headerText += " | Vel: " + juce::String(velPct) + "% | Len: " + juce::String(n.durationTicks) + "t";
            if (n.isSlide)
                headerText += " [SLIDE]";
            cursorOnAuthoredNote = true;
            break;
        }
    }
    if (!cursorOnAuthoredNote && cursor_.midiNote == 60
        && cursor_.noteTick >= 0
        && cursor_.noteTick % static_cast<int64_t>(kTicksPerSixteenth) == 0)
    {
        const int stepIdx = static_cast<int>(cursor_.noteTick / static_cast<int64_t>(kTicksPerSixteenth));
        if (stepIdx >= 0 && stepIdx < patternLength_
            && (stepMask_ & (uint64_t{1} << stepIdx)) != 0)
            headerText += " | Step";
    }
    g.drawText(headerText, header.reduced(8, 0), juce::Justification::centredLeft);

    const auto ruler = rulerBounds();
    auto gridArea = bounds.withTrimmedTop(kHeaderHeight + kRulerHeight).reduced(4);
    if (shouldShowVelocityLane())
        gridArea.removeFromBottom(VelocityLaneGeometry::kDefaultLaneHeight);
    if (gridArea.getWidth() <= kKeyStripWidth + 8 || gridArea.getHeight() <= 16)
        return;

    auto keyStrip = gridArea.removeFromLeft(kKeyStripWidth);
    const int visNotes = viewport_.visibleNotes;
    const int baseNote = viewport_.baseMidiNote;
    const int64_t firstTick = viewport_.firstVisibleTick;
    const int64_t visTicks = std::max<int64_t>(1, viewport_.visibleTicks);
    const int64_t endTick = firstTick + visTicks;
    const float rowH = static_cast<float>(gridArea.getHeight()) / static_cast<float>(visNotes);
    const int64_t totalTicks = static_cast<int64_t>(patternLength_) * kTicksPerSixteenth;
    const float pxPerTick = static_cast<float>(gridArea.getWidth()) / static_cast<float>(visTicks);

    // Draw bar/beat ruler
    g.setColour(juce::Colour(0xff141722));
    g.fillRect(ruler);
    g.setColour(theme::kBorderUnfocused);
    g.drawHorizontalLine(ruler.getBottom() - 1, static_cast<float>(ruler.getX()), static_cast<float>(ruler.getRight()));
    g.setFont(juce::FontOptions(10.0f));
    const int64_t firstBeat = (firstTick / kPpqn) * kPpqn;
    for (int64_t bt = firstBeat; bt <= endTick; bt += kPpqn)
    {
        if (bt < firstTick)
            continue;
        const float x = static_cast<float>(ruler.getX()) + static_cast<float>(bt - firstTick) * pxPerTick;
        const int barNum = static_cast<int>(bt / kTicksPerBar) + 1;
        const int beatNum = static_cast<int>((bt % kTicksPerBar) / kPpqn) + 1;
        g.setColour((beatNum == 1) ? juce::Colour(0xff4a5168) : juce::Colour(0xff2c3142));
        g.drawVerticalLine(static_cast<int>(std::round(x)), static_cast<float>(ruler.getY()), static_cast<float>(ruler.getBottom()));
        g.setColour(theme::kTextMuted);
        g.drawText(juce::String(barNum) + ":" + juce::String(beatNum),
                   static_cast<int>(x) + 3, ruler.getY(), 36, ruler.getHeight(),
                   juce::Justification::centredLeft);
    }

    // Draw horizontal pitch rows & piano key labels (top = highest note)
    for (int row = 0; row < visNotes; ++row)
    {
        const int midi = baseNote + (visNotes - 1 - row);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH;
        const bool black = isBlackKey(midi);

        g.setColour(black ? juce::Colour(0xff14161d) : juce::Colour(0xff1b1e28));
        g.fillRect(static_cast<float>(gridArea.getX()), y, static_cast<float>(gridArea.getWidth()), rowH);

        g.setColour(black ? juce::Colour(0xff202330) : juce::Colour(0xff2c3142));
        g.fillRect(static_cast<float>(keyStrip.getX()), y, static_cast<float>(keyStrip.getWidth() - 2), rowH - 1.0f);

        if (midi % 12 == 0 || midi == cursor_.midiNote)
        {
            g.setColour(midi == cursor_.midiNote ? theme::kCursorBorder : theme::kTextMuted);
            g.setFont(juce::FontOptions(10.0f));
            g.drawText(midiNoteLabel(midi),
                       keyStrip.getX() + 2,
                       static_cast<int>(y),
                       keyStrip.getWidth() - 4,
                       static_cast<int>(std::max(10.0f, rowH)),
                       juce::Justification::centredLeft);
        }
    }

    // Draw vertical grid lines spaced by active snap resolution (brighter on beats).
    const int64_t lineStep = (gridSnapTicks_ >= 120) ? gridSnapTicks_ : static_cast<int64_t>(kTicksPerSixteenth);
    const int64_t firstLine = (firstTick / lineStep) * lineStep;
    for (int64_t tick = firstLine; tick <= endTick; tick += lineStep)
    {
        if (tick < firstTick)
            continue;
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(tick - firstTick) * pxPerTick;
        g.setColour((tick % static_cast<int64_t>(kPpqn) == 0) ? juce::Colour(0xff383e54) : juce::Colour(0xff252938));
        g.drawVerticalLine(static_cast<int>(std::round(x)),
                           static_cast<float>(gridArea.getY()),
                           static_cast<float>(gridArea.getBottom()));
    }

    // Draw Visual selection overlay if active in Piano Roll
    if (focused_ && visual_.active)
    {
        const int64_t minT = std::max(firstTick, std::min(visual_.anchorTick, visual_.endTick));
        const int64_t maxT = std::min(endTick, std::max(visual_.anchorTick, visual_.endTick) + gridSnapTicks_);
        const int minN = std::min(visual_.anchorMidiNote, visual_.endMidiNote);
        const int maxN = std::max(visual_.anchorMidiNote, visual_.endMidiNote);

        if (maxT > minT)
        {
            const int topRow = std::clamp(baseNote + visNotes - 1 - maxN, 0, visNotes - 1);
            const int botRow = std::clamp(baseNote + visNotes - 1 - minN, 0, visNotes - 1);
            const float x0 = static_cast<float>(gridArea.getX()) + static_cast<float>(minT - firstTick) * pxPerTick;
            const float x1 = static_cast<float>(gridArea.getX()) + static_cast<float>(maxT - firstTick) * pxPerTick;
            const float y0 = static_cast<float>(gridArea.getY()) + static_cast<float>(topRow) * rowH;
            const float y1 = static_cast<float>(gridArea.getY()) + static_cast<float>(botRow + 1) * rowH;

            g.setColour(theme::kVisualFill);
            g.fillRect(x0, y0, std::max(4.0f, x1 - x0), std::max(4.0f, y1 - y0));
        }
    }

    // Draw non-editable ghost notes from other channels behind active notes
    if (ghostNotesEnabled_)
    {
        for (const auto& gn : ghostNotes_)
        {
            if (gn.midiNote < baseNote || gn.midiNote >= baseNote + visNotes)
                continue;
            if (gn.startTick + gn.durationTicks <= firstTick || gn.startTick >= endTick)
                continue;
            const int row = baseNote + visNotes - 1 - gn.midiNote;
            const int64_t drawStart = std::max(firstTick, gn.startTick);
            const int64_t drawEnd = std::min(endTick, gn.startTick + gn.durationTicks);
            const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(drawStart - firstTick) * pxPerTick;
            const float w = std::max(4.0f, static_cast<float>(drawEnd - drawStart) * pxPerTick - 1.0f);
            const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH + 1.0f;
            const float h = std::max(3.0f, rowH - 2.0f);

            g.setColour(theme::kTextMuted.withAlpha(0.18f));
            g.fillRoundedRectangle(x, y, w, h, 2.0f);
            g.setColour(theme::kTextMuted.withAlpha(0.32f));
            g.drawRoundedRectangle(x, y, w, h, 2.0f, 1.0f);
        }
    }

    // Draw notes
    for (const auto& n : notes_)
    {
        if (n.midiNote < baseNote || n.midiNote >= baseNote + visNotes)
            continue;
        if (n.startTick + n.durationTicks <= firstTick || n.startTick >= endTick)
            continue;
        const int row = baseNote + visNotes - 1 - n.midiNote;
        const int64_t drawStart = std::max(firstTick, n.startTick);
        const int64_t drawEnd = std::min(endTick, n.startTick + n.durationTicks);
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(drawStart - firstTick) * pxPerTick;
        const float w = std::max(4.0f, static_cast<float>(drawEnd - drawStart) * pxPerTick - 1.0f);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH + 1.0f;
        const float h = std::max(3.0f, rowH - 2.0f);

        const float velAlpha = 0.45f + 0.55f * std::clamp(n.velocity, 0.0f, 1.0f);
        const juce::Colour baseCol = n.isSlide ? theme::kModePalette : theme::kStepActive;
        g.setColour(baseCol.withAlpha(velAlpha));
        g.fillRoundedRectangle(x, y, w, h, 2.0f);

        if (n.isSlide)
        {
            g.setColour(theme::kCursorBorder);
            juce::Path tri;
            tri.addTriangle(x + w - 7.0f, y + h - 2.0f, x + w - 2.0f, y + h - 2.0f, x + w - 2.0f, y + 2.0f);
            g.fillPath(tri);
        }
    }

    // Drag ghost preview
    if (dragMode_ != DragMode::None && dragMoved_
        && dragPreviewMidiNote_ >= baseNote && dragPreviewMidiNote_ < baseNote + visNotes)
    {
        const int row = baseNote + visNotes - 1 - dragPreviewMidiNote_;
        const int64_t drawStart = std::max(firstTick, dragPreviewStartTick_);
        const int64_t drawEnd = std::min(endTick, dragPreviewStartTick_ + dragPreviewDurationTicks_);
        if (drawEnd > drawStart)
        {
            const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(drawStart - firstTick) * pxPerTick;
            const float w = std::max(4.0f, static_cast<float>(drawEnd - drawStart) * pxPerTick - 1.0f);
            const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH + 1.0f;
            const float h = std::max(3.0f, rowH - 2.0f);
            g.setColour(theme::kCursorBorder.withAlpha(0.28f));
            g.fillRoundedRectangle(x, y, w, h, 2.0f);
            g.setColour(theme::kCursorBorder);
            g.drawRoundedRectangle(x, y, w, h, 2.0f, 1.5f);
        }
    }

    // Draw step-notes (derived from stepMask): minimum-length muted notes at pitch 60
    {
        constexpr int kStepNoteMidi = 60;
        if (kStepNoteMidi >= baseNote && kStepNoteMidi < baseNote + visNotes)
        {
            const int row = baseNote + visNotes - 1 - kStepNoteMidi;
            const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH + 1.0f;
            const float h = std::max(3.0f, rowH - 2.0f);
            const float w = std::max(4.0f, 120.0f * pxPerTick);
            for (int s = 0; s < patternLength_; ++s)
            {
                if ((stepMask_ & (uint64_t{1} << s)) == 0)
                    continue;
                const int64_t stTick = static_cast<int64_t>(s) * static_cast<int64_t>(kTicksPerSixteenth);
                if (stTick < firstTick || stTick >= endTick)
                    continue;
                const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(stTick - firstTick) * pxPerTick;
                g.setColour(theme::kStepActive.withAlpha(0.35f));
                g.fillRoundedRectangle(x, y, w, h, 2.0f);
                g.setColour(theme::kTextMuted.withAlpha(0.9f));
                g.drawRoundedRectangle(x, y, w, h, 2.0f, 1.0f);
            }
        }
    }

    // Draw Vim cursor cell
    if (cursor_.midiNote >= baseNote && cursor_.midiNote < baseNote + visNotes
        && cursor_.noteTick >= firstTick && cursor_.noteTick < endTick)
    {
        const int row = baseNote + visNotes - 1 - cursor_.midiNote;
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(cursor_.noteTick - firstTick) * pxPerTick;
        const float w = std::max(6.0f, static_cast<float>(gridSnapTicks_) * pxPerTick);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH;
        g.setColour(focused_ ? theme::kCursorBorder : theme::kTextMuted);
        g.drawRect(x, y, w, rowH, focused_ ? 2.0f : 1.0f);
    }

    // Draw playhead
    if (totalTicks > 0)
    {
        const int64_t wrappedTick = isPlaying_ ? (playheadTick_ % totalTicks) : playheadTick_;
        if (wrappedTick >= firstTick && wrappedTick < endTick)
        {
            const float px = static_cast<float>(gridArea.getX()) + static_cast<float>(wrappedTick - firstTick) * pxPerTick;
            g.setColour(theme::kStepPlayhead);
            g.drawVerticalLine(static_cast<int>(std::round(px)),
                               static_cast<float>(ruler.getY()),
                               static_cast<float>(gridArea.getBottom()));
        }
    }

    // Draw velocity stalk lane
    if (shouldShowVelocityLane())
    {
        const auto vLane = velocityLaneBounds();
        const auto vGeom = currentVelocityLaneGeometry();
        g.setColour(juce::Colour(0xff141722));
        g.fillRect(vLane);
        g.setColour(theme::kBorderUnfocused);
        g.drawHorizontalLine(vLane.getY(), static_cast<float>(vLane.getX() - kKeyStripWidth), static_cast<float>(vLane.getRight()));
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText("VEL", vLane.getX() - kKeyStripWidth, vLane.getY(), kKeyStripWidth - 4, vLane.getHeight(),
                   juce::Justification::centredRight);

        for (const auto& n : notes_)
        {
            if (n.startTick < firstTick || n.startTick >= endTick)
                continue;
            const int sx = vGeom.tickToX(n.startTick);
            const int topY = vGeom.velocityToY(n.velocity);
            const int botY = vLane.getBottom() - 3;
            g.setColour(n.isSlide ? theme::kModePalette : theme::kStepActive);
            g.fillRect(sx - 1, topY, 3, std::max(2, botY - topY));
            g.fillEllipse(static_cast<float>(sx - 3), static_cast<float>(topY - 3), 6.0f, 6.0f);
        }
    }

    // Pane border
    g.setColour(focused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(bounds, focused_ ? 2 : 1);
}

void PianoRollPane::mouseDown(const juce::MouseEvent& e)
{
    dragMode_ = DragMode::None;
    draggingNoteId_ = 0;
    dragMoved_ = false;

    const auto geom = currentGridGeometry();

    if (rulerBounds().contains(e.getPosition()))
    {
        const auto tick = geom.pointToRulerTick(e.x, gridSnapTicks_);
        if (tick.has_value())
            simulateRulerClick(*tick);
        return;
    }

    if (keyStripBounds().contains(e.getPosition()))
    {
        const float rowH = geom.rowHeight();
        if (rowH > 0.0f)
        {
            const int row = std::clamp(
                static_cast<int>(static_cast<float>(e.y - geom.y) / rowH),
                0,
                geom.visibleNotes - 1);
            const int midiNote = std::clamp(geom.baseMidiNote + (geom.visibleNotes - 1 - row), 0, 127);
            simulateKeyStripClick(midiNote);
        }
        return;
    }

    if (shouldShowVelocityLane() && velocityLaneBounds().contains(e.getPosition()))
    {
        const auto vGeom = currentVelocityLaneGeometry();
        const uint32_t hitId = vGeom.hitTestStalk(notes_, e.x, 6);
        if (hitId != 0)
        {
            dragMode_ = DragMode::Velocity;
            draggingNoteId_ = hitId;
            if (dispatchCommand_)
            {
                dispatchCommand_(cmd::BeginUndoTransaction{});
                dispatchCommand_(cmd::SetNoteVelocity{channelIndex_, hitId, vGeom.yToVelocity(e.y)});
            }
        }
        return;
    }

    const auto cell = geom.pointToCell(e.x, e.y, gridSnapTicks_);
    if (!cell.has_value())
        return;

    // Check if click hits an existing authored note
    const PianoRollNote* hit = nullptr;
    for (const auto& n : notes_)
    {
        if (n.midiNote == cell->midiNote
            && cell->rawTick >= n.startTick
            && cell->rawTick < n.startTick + n.durationTicks)
        {
            hit = &n;
        }
    }

    if (e.mods.isRightButtonDown())
    {
        if (hit != nullptr)
            simulateRightClickDelete(hit->startTick, hit->midiNote);
        return;
    }

    if (hit != nullptr)
    {
        const int noteRightX = static_cast<int>(geom.tickToX(hit->startTick + hit->durationTicks));
        dragMode_ = geom.hitTestNoteEdge(e.x, noteRightX) ? DragMode::Resize : DragMode::Move;
        draggingNoteId_ = hit->id;
        dragOrigStartTick_ = hit->startTick;
        dragOrigDurationTicks_ = hit->durationTicks;
        dragOrigMidiNote_ = hit->midiNote;
        dragGrabOffsetTicks_ = std::max<int64_t>(0, cell->rawTick - hit->startTick);
        dragPressPos_ = e.getPosition();
        dragPreviewStartTick_ = hit->startTick;
        dragPreviewDurationTicks_ = hit->durationTicks;
        dragPreviewMidiNote_ = hit->midiNote;

        CursorPos next = cursor_;
        next.noteTick = hit->startTick;
        next.midiNote = hit->midiNote;
        if (onSyncFocus_)
            onSyncFocus_(FocusedPane::PianoRoll, next);
        return;
    }

    simulateNoteClick(cell->startTick, cell->midiNote);
}

void PianoRollPane::mouseDrag(const juce::MouseEvent& e)
{
    if (dragMode_ == DragMode::Velocity && draggingNoteId_ != 0)
    {
        const auto vGeom = currentVelocityLaneGeometry();
        if (dispatchCommand_)
            dispatchCommand_(cmd::SetNoteVelocity{channelIndex_, draggingNoteId_, vGeom.yToVelocity(e.y)});
        return;
    }
    if (dragMode_ == DragMode::None || draggingNoteId_ == 0)
        return;
    if (!dragMoved_ && e.getPosition().getDistanceFrom(dragPressPos_) < 4)
        return;

    dragMoved_ = true;
    const auto geom = currentGridGeometry();
    const auto cell = geom.pointToCell(
        std::clamp(e.x, geom.x, std::max(geom.x, geom.x + geom.width - 1)),
        std::clamp(e.y, geom.y, std::max(geom.y, geom.y + geom.height - 1)),
        gridSnapTicks_);
    if (!cell.has_value())
        return;

    const int64_t snap = std::max<int64_t>(1, gridSnapTicks_);
    if (dragMode_ == DragMode::Move)
    {
        const int64_t proposed = std::max<int64_t>(0, cell->rawTick - dragGrabOffsetTicks_);
        dragPreviewStartTick_ = std::max<int64_t>(0, ((proposed + snap / 2) / snap) * snap);
        dragPreviewMidiNote_ = cell->midiNote;
    }
    else if (dragMode_ == DragMode::Resize)
    {
        const int64_t endProposed = std::max<int64_t>(dragOrigStartTick_ + snap, ((cell->rawTick + snap / 2) / snap) * snap);
        dragPreviewDurationTicks_ = std::max<int64_t>(snap, endProposed - dragOrigStartTick_);
    }
    repaint();
}

void PianoRollPane::mouseUp(const juce::MouseEvent&)
{
    if (dragMode_ == DragMode::Velocity)
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::CommitUndoTransaction{});
        dragMode_ = DragMode::None;
        draggingNoteId_ = 0;
        repaint();
        return;
    }
    if (dragMode_ == DragMode::Move && dragMoved_)
    {
        if (dragPreviewStartTick_ != dragOrigStartTick_ || dragPreviewMidiNote_ != dragOrigMidiNote_)
            simulateNoteDragMove(draggingNoteId_, dragPreviewStartTick_, dragPreviewMidiNote_);
    }
    else if (dragMode_ == DragMode::Resize && dragMoved_)
    {
        const int64_t delta = dragPreviewDurationTicks_ - dragOrigDurationTicks_;
        if (delta != 0)
            simulateNoteResizeDrag(dragOrigStartTick_, dragOrigMidiNote_, delta);
    }
    dragMode_ = DragMode::None;
    draggingNoteId_ = 0;
    dragMoved_ = false;
    repaint();
}

void PianoRollPane::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (std::abs(wheel.deltaY) < 1e-4f)
        return;
    simulateWheelScroll(wheel.deltaY, e.mods.isShiftDown(), e.mods.isCtrlDown() || e.mods.isCommandDown());
}

void PianoRollPane::simulateWheelScroll(float deltaY, bool shift, bool ctrl)
{
    const int64_t totalTicks = static_cast<int64_t>(patternLength_) * kTicksPerSixteenth;
    if (ctrl)
    {
        viewport_.zoomTicks(deltaY > 0.0f ? -1 : 1, totalTicks);
    }
    else if (shift)
    {
        const int64_t step = std::max<int64_t>(kPpqn, viewport_.visibleTicks / 4);
        viewport_.scrollTicks(deltaY > 0.0f ? -step : step, totalTicks);
    }
    else
    {
        viewport_.scrollPitch(deltaY > 0.0f ? 2 : -2);
    }
    repaint();
}

void PianoRollPane::simulateVelocityStalkDrag(uint32_t noteId, const std::vector<float>& velocities)
{
    if (velocities.empty() || !dispatchCommand_)
        return;
    dispatchCommand_(cmd::BeginUndoTransaction{});
    for (float v : velocities)
        dispatchCommand_(cmd::SetNoteVelocity{channelIndex_, noteId, std::clamp(v, 0.01f, 1.0f)});
    dispatchCommand_(cmd::CommitUndoTransaction{});
}

void PianoRollPane::simulateRulerClick(int64_t tick)
{
    if (dispatchCommand_)
        dispatchCommand_(cmd::SetPlayheadTick{std::max<int64_t>(0, tick), false});
}

void PianoRollPane::simulateKeyStripClick(int midiNote)
{
    const int clamped = std::clamp(midiNote, 0, 127);
    CursorPos next = cursor_;
    next.midiNote = clamped;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::PianoRoll, next);
    if (onAudition_)
        onAudition_(channelIndex_, clamped, 0.85f);
}

void PianoRollPane::simulateRightClickDelete(int64_t tick, int midiNote)
{
    if (dispatchCommand_)
        dispatchCommand_(cmd::DeleteNoteAtCursor{channelIndex_, std::max<int64_t>(0, tick), std::clamp(midiNote, 0, 127)});
}

void PianoRollPane::simulateNoteDragMove(uint32_t noteId, int64_t newStartTick, int newMidiNote)
{
    const int64_t clampedTick = std::max<int64_t>(0, newStartTick);
    const int clampedNote = std::clamp(newMidiNote, 0, 127);
    if (dispatchCommand_)
        dispatchCommand_(cmd::MovePianoRollNote{channelIndex_, noteId, clampedTick, clampedNote});
    CursorPos next = cursor_;
    next.noteTick = clampedTick;
    next.midiNote = clampedNote;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::PianoRoll, next);
    if (onAudition_)
        onAudition_(channelIndex_, clampedNote, 0.85f);
}

void PianoRollPane::simulateNoteResizeDrag(int64_t startTick, int midiNote, int64_t deltaTicks)
{
    if (dispatchCommand_)
        dispatchCommand_(cmd::ResizeNote{channelIndex_, std::max<int64_t>(0, startTick), std::clamp(midiNote, 0, 127), deltaTicks});
}

void PianoRollPane::simulateNoteClick(int64_t tick, int midiNote)
{
    CursorPos nextCursor = cursor_;
    nextCursor.noteTick = std::max<int64_t>(0, tick);
    nextCursor.midiNote = std::clamp(midiNote, 0, 127);

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::PianoRoll, nextCursor);

    if (dispatchCommand_)
    {
        // Precedence mirrors the router: authored note at cursor wins;
        // otherwise a step-note at pitch 60 toggles its step off.
        bool hasAuthoredNote = false;
        for (const auto& n : notes_)
        {
            if (n.midiNote == nextCursor.midiNote
                && nextCursor.noteTick >= n.startTick
                && nextCursor.noteTick < n.startTick + n.durationTicks)
            {
                hasAuthoredNote = true;
                break;
            }
        }
        const int stepIdx = (nextCursor.midiNote == 60
                             && nextCursor.noteTick >= 0
                             && nextCursor.noteTick % static_cast<int64_t>(kTicksPerSixteenth) == 0)
            ? static_cast<int>(nextCursor.noteTick / static_cast<int64_t>(kTicksPerSixteenth))
            : -1;
        const bool stepActive = stepIdx >= 0 && stepIdx < patternLength_
            && (stepMask_ & (uint64_t{1} << stepIdx)) != 0;
        if (!hasAuthoredNote && stepActive)
            dispatchCommand_(cmd::SetStep{channelIndex_, stepIdx, false});
        else
        {
            dispatchCommand_(cmd::TogglePianoRollNote{
                channelIndex_,
                nextCursor.noteTick,
                nextCursor.midiNote,
                gridSnapTicks_,
                0.85f});
            if (!hasAuthoredNote && onAudition_)
                onAudition_(channelIndex_, nextCursor.midiNote, 0.85f);
        }
    }
}

} // namespace leeos
