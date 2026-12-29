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
    if (numCh > 0)
    {
        const auto& ch = state.channels()[static_cast<std::size_t>(channelIndex_)];
        channelName_ = ch.name;
        notes_ = ch.pianoRoll.notes();
        stepMask_ = ch.stepMask;
    }
    else
    {
        channelName_.clear();
        notes_.clear();
        stepMask_ = 0;
    }

    // Keep cursor pitch visible inside window
    if (cursor_.midiNote < baseMidiNote_)
        baseMidiNote_ = std::max(0, cursor_.midiNote);
    else if (cursor_.midiNote >= baseMidiNote_ + kVisibleOctaveNotes)
        baseMidiNote_ = std::min(127 - kVisibleOctaveNotes + 1, cursor_.midiNote - kVisibleOctaveNotes + 1);

    repaint();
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

    auto gridArea = bounds.withTrimmedTop(kHeaderHeight).reduced(4);
    if (gridArea.getWidth() <= kKeyStripWidth + 8 || gridArea.getHeight() <= 16)
        return;

    auto keyStrip = gridArea.removeFromLeft(kKeyStripWidth);
    const float rowH = static_cast<float>(gridArea.getHeight()) / static_cast<float>(kVisibleOctaveNotes);
    const int64_t totalTicks = static_cast<int64_t>(patternLength_) * kTicksPerSixteenth;
    const float pxPerTick = static_cast<float>(gridArea.getWidth()) / static_cast<float>(std::max<int64_t>(1, totalTicks));

    // Draw horizontal pitch rows & piano key labels (top = highest note)
    for (int row = 0; row < kVisibleOctaveNotes; ++row)
    {
        const int midi = baseMidiNote_ + (kVisibleOctaveNotes - 1 - row);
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
    for (int64_t tick = 0; tick <= totalTicks; tick += lineStep)
    {
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(tick) * pxPerTick;
        g.setColour((tick % static_cast<int64_t>(kPpqn) == 0) ? juce::Colour(0xff383e54) : juce::Colour(0xff252938));
        g.drawVerticalLine(static_cast<int>(std::round(x)),
                           static_cast<float>(gridArea.getY()),
                           static_cast<float>(gridArea.getBottom()));
    }

    // Draw Visual selection overlay if active in Piano Roll
    if (focused_ && visual_.active)
    {
        const int64_t minT = std::min(visual_.anchorTick, visual_.endTick);
        const int64_t maxT = std::max(visual_.anchorTick, visual_.endTick) + gridSnapTicks_;
        const int minN = std::min(visual_.anchorMidiNote, visual_.endMidiNote);
        const int maxN = std::max(visual_.anchorMidiNote, visual_.endMidiNote);

        const int topRow = std::clamp(baseMidiNote_ + kVisibleOctaveNotes - 1 - maxN, 0, kVisibleOctaveNotes - 1);
        const int botRow = std::clamp(baseMidiNote_ + kVisibleOctaveNotes - 1 - minN, 0, kVisibleOctaveNotes - 1);
        const float x0 = static_cast<float>(gridArea.getX()) + static_cast<float>(minT) * pxPerTick;
        const float x1 = static_cast<float>(gridArea.getX()) + static_cast<float>(maxT) * pxPerTick;
        const float y0 = static_cast<float>(gridArea.getY()) + static_cast<float>(topRow) * rowH;
        const float y1 = static_cast<float>(gridArea.getY()) + static_cast<float>(botRow + 1) * rowH;

        g.setColour(theme::kVisualFill);
        g.fillRect(x0, y0, std::max(4.0f, x1 - x0), std::max(4.0f, y1 - y0));
    }

    // Draw notes
    for (const auto& n : notes_)
    {
        if (n.midiNote < baseMidiNote_ || n.midiNote >= baseMidiNote_ + kVisibleOctaveNotes)
            continue;
        const int row = baseMidiNote_ + kVisibleOctaveNotes - 1 - n.midiNote;
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(n.startTick) * pxPerTick;
        const float w = std::max(4.0f, static_cast<float>(n.durationTicks) * pxPerTick - 1.0f);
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

    // Draw step-notes (derived from stepMask): minimum-length muted notes at pitch 60
    {
        constexpr int kStepNoteMidi = 60;
        if (kStepNoteMidi >= baseMidiNote_ && kStepNoteMidi < baseMidiNote_ + kVisibleOctaveNotes)
        {
            const int row = baseMidiNote_ + kVisibleOctaveNotes - 1 - kStepNoteMidi;
            const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH + 1.0f;
            const float h = std::max(3.0f, rowH - 2.0f);
            const float w = std::max(4.0f, 120.0f * pxPerTick);
            for (int s = 0; s < patternLength_; ++s)
            {
                if ((stepMask_ & (uint64_t{1} << s)) == 0)
                    continue;
                const float x = static_cast<float>(gridArea.getX())
                    + static_cast<float>(static_cast<int64_t>(s) * static_cast<int64_t>(kTicksPerSixteenth)) * pxPerTick;
                g.setColour(theme::kStepActive.withAlpha(0.35f));
                g.fillRoundedRectangle(x, y, w, h, 2.0f);
                g.setColour(theme::kTextMuted.withAlpha(0.9f));
                g.drawRoundedRectangle(x, y, w, h, 2.0f, 1.0f);
            }
        }
    }

    // Draw Vim cursor cell
    if (cursor_.midiNote >= baseMidiNote_ && cursor_.midiNote < baseMidiNote_ + kVisibleOctaveNotes)
    {
        const int row = baseMidiNote_ + kVisibleOctaveNotes - 1 - cursor_.midiNote;
        const float x = static_cast<float>(gridArea.getX()) + static_cast<float>(cursor_.noteTick) * pxPerTick;
        const float w = std::max(6.0f, static_cast<float>(gridSnapTicks_) * pxPerTick);
        const float y = static_cast<float>(gridArea.getY()) + static_cast<float>(row) * rowH;
        g.setColour(focused_ ? theme::kCursorBorder : theme::kTextMuted);
        g.drawRect(x, y, w, rowH, focused_ ? 2.0f : 1.0f);
    }

    // Draw playhead
    if (isPlaying_ && totalTicks > 0)
    {
        const int64_t wrappedTick = playheadTick_ % totalTicks;
        const float px = static_cast<float>(gridArea.getX()) + static_cast<float>(wrappedTick) * pxPerTick;
        g.setColour(theme::kStepPlayhead);
        g.drawVerticalLine(static_cast<int>(std::round(px)),
                           static_cast<float>(gridArea.getY()),
                           static_cast<float>(gridArea.getBottom()));
    }

    // Pane border
    g.setColour(focused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(bounds, focused_ ? 2 : 1);
}

void PianoRollPane::mouseDown(const juce::MouseEvent& e)
{
    auto gridArea = getLocalBounds().withTrimmedTop(kHeaderHeight).reduced(4);
    gridArea.removeFromLeft(kKeyStripWidth);
    if (!gridArea.contains(e.getPosition()))
        return;

    const float rowH = static_cast<float>(gridArea.getHeight()) / static_cast<float>(kVisibleOctaveNotes);
    const int row = std::clamp(
        static_cast<int>((static_cast<float>(e.y - gridArea.getY())) / std::max(1.0f, rowH)),
        0,
        kVisibleOctaveNotes - 1);
    const int midiNote = baseMidiNote_ + (kVisibleOctaveNotes - 1 - row);

    const int64_t totalTicks = static_cast<int64_t>(patternLength_) * kTicksPerSixteenth;
    const float relX = static_cast<float>(e.x - gridArea.getX()) / static_cast<float>(std::max(1, gridArea.getWidth()));
    const int64_t rawTick = static_cast<int64_t>(std::floor(relX * static_cast<float>(totalTicks)));
    const int64_t snappedTick = std::clamp((rawTick / gridSnapTicks_) * gridSnapTicks_, int64_t{0}, std::max<int64_t>(0, totalTicks - gridSnapTicks_));

    simulateNoteClick(snappedTick, midiNote);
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
            dispatchCommand_(cmd::TogglePianoRollNote{
                channelIndex_,
                nextCursor.noteTick,
                nextCursor.midiNote,
                gridSnapTicks_,
                0.85f});
    }
}

} // namespace leeos
