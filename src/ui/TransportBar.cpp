#include "ui/TransportBar.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace leeos
{

TransportBar::TransportBar(std::function<void(const ProjectCommand&)> dispatchCommand)
    : dispatchCommand_(std::move(dispatchCommand))
{
    setWantsKeyboardFocus(false);
}

void TransportBar::updateFromState(const ProjectState& state, const EngineTelemetry& telemetry)
{
    isPlaying_ = state.isPlaying();
    isRecording_ = state.isRecording();
    armedInsert_ = state.armedInsert();
    transportMode_ = state.transportMode();
    activePatternIndex_ = state.activePatternIndex();
    livePatterns_.clear();
    for (int i = 0; i < static_cast<int>(state.patterns().size()); ++i)
    {
        const auto& p = state.patterns()[static_cast<std::size_t>(i)];
        if (!p.tombstone)
            livePatterns_.push_back(PatternMenuEntry{i, p.name});
    }
    livePatternCount_ = static_cast<int>(livePatterns_.size());
    bpm_ = state.bpm();
    currentBar_ = telemetry.currentBar.load(std::memory_order_relaxed);
    currentBeat_ = telemetry.currentBeat.load(std::memory_order_relaxed);
    currentStep_ = telemetry.currentStep.load(std::memory_order_relaxed);
    cpuLoad_ = telemetry.cpuLoad.load(std::memory_order_relaxed);
    snapIsPlaylist_ = (state.focusedPane() == FocusedPane::Playlist);
    activeSnap_ = snapIsPlaylist_ ? state.playlistSnap() : state.pianoRollSnap();
    repaint();
}

juce::Rectangle<int> TransportBar::playButtonBounds() const noexcept
{
    return {10, 6, 66, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::pauseButtonBounds() const noexcept
{
    return {82, 6, 56, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::bpmMinusBounds() const noexcept
{
    return {148, 6, 24, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::bpmValueBounds() const noexcept
{
    return {174, 6, 86, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::bpmPlusBounds() const noexcept
{
    return {262, 6, 24, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::modeButtonBounds() const noexcept
{
    return {398, 6, 60, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::patternBadgeBounds() const noexcept
{
    return {466, 6, 62, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::snapButtonBounds() const noexcept
{
    return {536, 6, 92, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::recButtonBounds() const noexcept
{
    return {636, 6, 52, getHeight() - 12};
}

juce::Rectangle<int> TransportBar::armBadgeBounds() const noexcept
{
    return {694, 6, 62, getHeight() - 12};
}

void TransportBar::paint(juce::Graphics& g)
{
    g.fillAll(theme::kBgHeader);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(0.0f, static_cast<float>(getHeight() - 1),
               static_cast<float>(getWidth()), static_cast<float>(getHeight() - 1), 1.0f);

    const auto playRect = playButtonBounds().toFloat();
    g.setColour(isPlaying_ ? theme::kModeInsert : theme::kBgControl);
    g.fillRoundedRectangle(playRect, 4.0f);
    g.setColour(isPlaying_ ? theme::kBgWindow : theme::kTextPrimary);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText(isPlaying_ ? "STOP" : "PLAY", playRect, juce::Justification::centred);

    const auto pauseRect = pauseButtonBounds().toFloat();
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(pauseRect, 4.0f);
    g.setColour(theme::kCursorBorder);
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
    g.drawText("PAUSE", pauseRect, juce::Justification::centred);

    const auto drawSmallBtn = [&](juce::Rectangle<int> r, const char* label)
    {
        g.setColour(theme::kBgControl);
        g.fillRoundedRectangle(r.toFloat(), 3.0f);
        g.setColour(theme::kTextPrimary);
        g.drawText(label, r, juce::Justification::centred);
    };

    drawSmallBtn(bpmMinusBounds(), "-");
    drawSmallBtn(bpmPlusBounds(), "+");

    {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1) << bpm_ << " BPM";
        g.setColour(theme::kBgPane);
        g.fillRoundedRectangle(bpmValueBounds().toFloat(), 3.0f);
        g.setColour(theme::kTextPrimary);
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(oss.str(), bpmValueBounds(), juce::Justification::centred);
    }

    {
        const int stepInBeat = (currentStep_ % 4) + 1;
        std::ostringstream oss;
        oss << currentBar_ << ":" << currentBeat_ << ":" << stepInBeat;
        const juce::Rectangle<int> posRect(294, 6, 94, getHeight() - 12);
        g.setColour(theme::kBgPane);
        g.fillRoundedRectangle(posRect.toFloat(), 3.0f);
        g.setColour(theme::kStepPlayhead);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(oss.str(), posRect, juce::Justification::centred);
    }

    {
        const auto mRect = modeButtonBounds().toFloat();
        const bool isSong = (transportMode_ == TransportMode::Song);
        g.setColour(isSong ? theme::kModePalette : theme::kModeNormal);
        g.fillRoundedRectangle(mRect, 4.0f);
        g.setColour(theme::kBgWindow);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText(isSong ? "SONG" : "PAT", mRect, juce::Justification::centred);

        const juce::Rectangle<int> patRect = patternBadgeBounds();
        g.setColour(theme::kBgPane);
        g.fillRoundedRectangle(patRect.toFloat(), 3.0f);
        g.setColour(theme::kBorderUnfocused);
        g.drawRoundedRectangle(patRect.toFloat(), 3.0f, 1.0f);
        g.setColour(theme::kTextPrimary);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText("Pat " + juce::String(activePatternIndex_ + 1), patRect, juce::Justification::centred);

        const auto snapRect = snapButtonBounds().toFloat();
        g.setColour(theme::kBgPane);
        g.fillRoundedRectangle(snapRect, 3.0f);
        g.setColour(theme::kAccent);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        const juce::String snapPrefix = snapIsPlaylist_ ? "PL: " : "PR: ";
        g.drawText(snapPrefix + juce::String(gridSnapLabel(activeSnap_)), snapRect, juce::Justification::centred);

        const auto recRect = recButtonBounds().toFloat();
        g.setColour(isRecording_ ? theme::kError : theme::kBgControl);
        g.fillRoundedRectangle(recRect, 3.0f);
        if (!isRecording_)
        {
            g.setColour(theme::kError.withAlpha(0.75f));
            g.drawRoundedRectangle(recRect, 3.0f, 1.0f);
        }
        g.setColour(isRecording_ ? theme::kBgWindow : theme::kError);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText("REC", recRect, juce::Justification::centred);

        const auto armRect = armBadgeBounds().toFloat();
        g.setColour(theme::kBgPane);
        g.fillRoundedRectangle(armRect, 3.0f);
        g.setColour(armedInsert_ > 0 ? theme::kError.withAlpha(0.8f) : theme::kBorderUnfocused);
        g.drawRoundedRectangle(armRect, 3.0f, 1.0f);
        g.setColour(armedInsert_ > 0 ? theme::kTextPrimary : theme::kTextMuted);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        const juce::String armText = armedInsert_ > 0
            ? ("ARM:I" + juce::String(armedInsert_))
            : "ARM:--";
        g.drawText(armText, armRect, juce::Justification::centred);
    }

    {
        std::ostringstream oss;
        oss << "CPU " << std::fixed << std::setprecision(1) << (cpuLoad_ * 100.0f) << "%";
        const juce::Rectangle<int> cpuRect(getWidth() - 110, 6, 98, getHeight() - 12);
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(oss.str(), cpuRect, juce::Justification::centredRight);
    }
}

void TransportBar::mouseDown(const juce::MouseEvent& event)
{
    draggingBpm_ = false;
    const auto pos = event.getPosition();

    if (playButtonBounds().contains(pos))
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::TogglePlay{});
        return;
    }

    if (pauseButtonBounds().contains(pos))
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::TogglePause{});
        return;
    }

    if (snapButtonBounds().contains(pos))
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::SetGridSnap{GridSnap::Sixteenth, true, 0});
        return;
    }

    if (recButtonBounds().contains(pos))
    {
        simulateRecClick();
        return;
    }

    if (modeButtonBounds().contains(pos))
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::SetTransportMode{TransportMode::Pattern, true});
        return;
    }

    if (patternBadgeBounds().contains(pos))
    {
        simulatePatternClick(event.mods.isRightButtonDown() || event.mods.isShiftDown());
        return;
    }

    if (bpmMinusBounds().contains(pos))
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::SetBpm{std::clamp(bpm_ - 1.0, 20.0, 999.0)});
        return;
    }

    if (bpmPlusBounds().contains(pos))
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::SetBpm{std::clamp(bpm_ + 1.0, 20.0, 999.0)});
        return;
    }

    if (bpmValueBounds().contains(pos))
    {
        draggingBpm_ = true;
        dragStartBpm_ = bpm_;
        dragStartY_ = pos.y;
        if (dispatchCommand_)
            dispatchCommand_(cmd::BeginUndoTransaction{});
    }
}

void TransportBar::mouseDrag(const juce::MouseEvent& event)
{
    if (!draggingBpm_ || !dispatchCommand_)
        return;

    const int dy = dragStartY_ - event.getPosition().y;
    const double nextBpm = std::clamp(std::round(dragStartBpm_ + static_cast<double>(dy) * 0.5), 20.0, 999.0);
    dispatchCommand_(cmd::SetBpm{nextBpm});
}

void TransportBar::mouseUp(const juce::MouseEvent&)
{
    if (draggingBpm_ && dispatchCommand_)
        dispatchCommand_(cmd::CommitUndoTransaction{});
    draggingBpm_ = false;
}

void TransportBar::simulateBpmDragSequence(const std::vector<double>& bpms)
{
    if (bpms.empty() || !dispatchCommand_)
        return;
    dispatchCommand_(cmd::BeginUndoTransaction{});
    for (double b : bpms)
        dispatchCommand_(cmd::SetBpm{std::clamp(b, 20.0, 999.0)});
    dispatchCommand_(cmd::CommitUndoTransaction{});
}

void TransportBar::showPatternMenu()
{
    juce::PopupMenu menu;
    constexpr int kNewPatternId = 1;
    constexpr int kClonePatternId = 2;
    constexpr int kRenamePatternId = 3;
    constexpr int kDeletePatternId = 4;
    constexpr int kJumpBaseId = 100;

    menu.addItem(kNewPatternId, "New Pattern (gn)");
    menu.addItem(kClonePatternId, "Clone Pattern (:patclone)");
    menu.addItem(kRenamePatternId, "Rename Pattern... (:patrename)");
    menu.addItem(kDeletePatternId, "Delete Pattern (:patdel)", livePatternCount_ > 1);
    menu.addSeparator();

    for (const auto& entry : livePatterns_)
    {
        const bool isCurrent = (entry.index == activePatternIndex_);
        const juce::String label = "Pat " + juce::String(entry.index + 1) + ": " + juce::String(entry.name);
        menu.addItem(kJumpBaseId + entry.index, label, true, isCurrent);
    }

    const int activePat = activePatternIndex_;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
        [dispatch = dispatchCommand_, onRename = onRequestPatternRename_, activePat](int result)
        {
            if (result == kRenamePatternId)
            {
                if (onRename)
                    onRename();
                return;
            }
            if (!dispatch)
                return;
            if (result == kNewPatternId)
                dispatch(cmd::CreateNewPattern{});
            else if (result == kClonePatternId)
                dispatch(cmd::ClonePattern{0, true, {}});
            else if (result == kDeletePatternId)
                dispatch(cmd::DeletePattern{activePat});
            else if (result >= kJumpBaseId)
                dispatch(cmd::SelectPattern{result - kJumpBaseId, {}});
        });
}

void TransportBar::simulatePatternClick(bool rightOrShift)
{
    if (rightOrShift)
    {
        showPatternMenu();
        return;
    }
    if (dispatchCommand_)
        dispatchCommand_(cmd::CyclePattern{1});
}

void TransportBar::simulatePatternWheel(float deltaY)
{
    if (std::abs(deltaY) < 1e-4f || !dispatchCommand_)
        return;
    dispatchCommand_(cmd::CyclePattern{(deltaY > 0.0f) ? 1 : -1});
}

void TransportBar::simulateRecClick()
{
    if (dispatchCommand_)
        dispatchCommand_(cmd::ToggleRecording{});
}

void TransportBar::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (patternBadgeBounds().contains(event.getPosition()))
        simulatePatternWheel(wheel.deltaY);
}

} // namespace leeos
