#include "ui/ChannelRackPane.h"
#include "ui/Theme.h"

#include <algorithm>

namespace leeos
{

ChannelRackPane::ChannelRackPane(std::function<void(const ProjectCommand&)> dispatchCommand,
                                 std::function<void(FocusedPane, CursorPos)> onSyncFocus)
    : dispatchCommand_(std::move(dispatchCommand))
    , onSyncFocus_(std::move(onSyncFocus))
{
    setWantsKeyboardFocus(false);
}

void ChannelRackPane::updateViewState(const ProjectState& state,
                                      const ModalInputRouter& router,
                                      const EngineTelemetry& telemetry)
{
    channels_.clear();
    channels_.reserve(state.channels().size());
    for (const auto& ch : state.channels())
    {
        ChannelSnapshot snap;
        snap.name = ch.name;
        snap.stepMask = ch.stepMask;
        snap.mute = ch.mute;
        snap.solo = ch.solo;
        snap.cutSelf = ch.cutSelf;
        snap.targetInsert = ch.targetInsert;
        channels_.push_back(std::move(snap));
    }

    patternLength_ = std::max(1, state.patternLength());
    playheadStep_ = telemetry.currentStep.load(std::memory_order_relaxed);
    isPlaying_ = telemetry.isPlaying.load(std::memory_order_relaxed);
    isFocused_ = (router.focusedPane() == FocusedPane::ChannelRack);
    cursor_ = router.cursor();
    visual_ = router.visualSelection();
    repaint();
}

void ChannelRackPane::simulateStepClick(int channel, int step)
{
    if (channel < 0 || channel >= static_cast<int>(channels_.size())
        || step < 0 || step >= patternLength_)
    {
        return;
    }

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, CursorPos{channel, step, cursor_.mixerStrip});

    if (dispatchCommand_)
        dispatchCommand_(cmd::ToggleStep{channel, step});
}

juce::Rectangle<int> ChannelRackPane::rowBounds(int ch) const noexcept
{
    return {8, kHeaderHeight + 6 + ch * (kRowHeight + kRowPadding), getWidth() - 16, kRowHeight};
}

juce::Rectangle<int> ChannelRackPane::muteButtonBounds(int ch) const noexcept
{
    const auto row = rowBounds(ch);
    return {row.getX() + 144, row.getY() + 6, 20, row.getHeight() - 12};
}

juce::Rectangle<int> ChannelRackPane::soloButtonBounds(int ch) const noexcept
{
    const auto row = rowBounds(ch);
    return {row.getX() + 167, row.getY() + 6, 20, row.getHeight() - 12};
}

juce::Rectangle<int> ChannelRackPane::cutButtonBounds(int ch) const noexcept
{
    const auto row = rowBounds(ch);
    return {row.getX() + 190, row.getY() + 6, 20, row.getHeight() - 12};
}

juce::Rectangle<int> ChannelRackPane::stepCellBounds(int ch, int step) const noexcept
{
    const auto row = rowBounds(ch);
    const int gridX = row.getX() + kLeftInfoWidth;
    const int gridW = std::max(1, row.getWidth() - kLeftInfoWidth - 4);
    const int cols = std::max(1, patternLength_);
    const float cellW = static_cast<float>(gridW) / static_cast<float>(cols);
    const int x = gridX + static_cast<int>(static_cast<float>(step) * cellW);
    const int w = std::max(4, static_cast<int>(cellW) - 2);
    return {x, row.getY() + 4, w, row.getHeight() - 8};
}

void ChannelRackPane::paint(juce::Graphics& g)
{
    g.fillAll(theme::kBgPane);

    g.setColour(theme::kBgHeader);
    g.fillRect(0, 0, getWidth(), kHeaderHeight);
    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText("CHANNEL RACK", 10, 0, 180, kHeaderHeight, juce::Justification::centredLeft);

    const int minVisCh = std::min(visual_.anchorChannel, visual_.endChannel);
    const int maxVisCh = std::max(visual_.anchorChannel, visual_.endChannel);
    const int minVisSt = std::min(visual_.anchorStep, visual_.endStep);
    const int maxVisSt = std::max(visual_.anchorStep, visual_.endStep);

    for (int ch = 0; ch < static_cast<int>(channels_.size()); ++ch)
    {
        const auto& channel = channels_[static_cast<size_t>(ch)];
        const auto row = rowBounds(ch);
        if (row.getBottom() > getHeight())
            break;

        g.setColour(theme::kBgHeader);
        g.fillRoundedRectangle(row.toFloat(), 4.0f);

        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(std::to_string(ch + 1), row.getX() + 6, row.getY(), 20, row.getHeight(),
                   juce::Justification::centredLeft);

        g.setColour(theme::kTextPrimary);
        g.drawText(channel.name, row.getX() + 26, row.getY(), 82, row.getHeight(),
                   juce::Justification::centredLeft, true);

        const std::string insText = (channel.targetInsert == 0)
            ? "M"
            : ("I" + std::to_string(channel.targetInsert));
        g.setColour(theme::kAccent);
        g.drawText(insText, row.getX() + 110, row.getY(), 30, row.getHeight(),
                   juce::Justification::centred);

        const auto drawToggle = [&](juce::Rectangle<int> r, const char* txt, bool on, juce::Colour onCol)
        {
            g.setColour(on ? onCol : theme::kBgControl);
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
            g.setColour(on ? theme::kBgWindow : theme::kTextMuted);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText(txt, r, juce::Justification::centred);
        };

        drawToggle(muteButtonBounds(ch), "M", channel.mute, theme::kError);
        drawToggle(soloButtonBounds(ch), "S", channel.solo, theme::kCursorBorder);
        drawToggle(cutButtonBounds(ch), "C", channel.cutSelf, theme::kModePlay);

        for (int st = 0; st < patternLength_; ++st)
        {
            const auto cell = stepCellBounds(ch, st);
            const bool active = ((channel.stepMask >> st) & 1ULL) != 0ULL;
            const bool isBeatGroup = ((st / 4) % 2) == 1;
            juce::Colour fill = active ? theme::kStepActive
                                       : (isBeatGroup ? theme::kBgControl.brighter(0.08f) : theme::kStepInactive);

            g.setColour(fill);
            g.fillRoundedRectangle(cell.toFloat(), 3.0f);

            if (isPlaying_ && st == (playheadStep_ % patternLength_))
            {
                g.setColour(theme::kStepPlayhead.withAlpha(0.35f));
                g.fillRoundedRectangle(cell.toFloat(), 3.0f);
            }

            if (visual_.active && ch >= minVisCh && ch <= maxVisCh && st >= minVisSt && st <= maxVisSt)
            {
                g.setColour(theme::kVisualFill);
                g.fillRoundedRectangle(cell.toFloat(), 3.0f);
            }

            if (isFocused_ && ch == cursor_.channel && st == cursor_.step)
            {
                g.setColour(theme::kCursorBorder);
                g.drawRoundedRectangle(cell.toFloat(), 3.0f, 2.0f);
            }
        }
    }

    g.setColour(isFocused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(getLocalBounds(), isFocused_ ? 2 : 1);
}

void ChannelRackPane::mouseDown(const juce::MouseEvent& event)
{
    const auto pos = event.getPosition();

    for (int ch = 0; ch < static_cast<int>(channels_.size()); ++ch)
    {
        if (muteButtonBounds(ch).contains(pos))
        {
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::ChannelRack, CursorPos{ch, cursor_.step, cursor_.mixerStrip});
            if (dispatchCommand_)
                dispatchCommand_(cmd::ToggleMute{CommandTarget{TargetKind::Channel, ch}});
            return;
        }

        if (soloButtonBounds(ch).contains(pos))
        {
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::ChannelRack, CursorPos{ch, cursor_.step, cursor_.mixerStrip});
            if (dispatchCommand_)
                dispatchCommand_(cmd::ToggleSolo{CommandTarget{TargetKind::Channel, ch}});
            return;
        }

        if (cutButtonBounds(ch).contains(pos))
        {
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::ChannelRack, CursorPos{ch, cursor_.step, cursor_.mixerStrip});
            if (dispatchCommand_)
                dispatchCommand_(cmd::SetCutSelf{ch, CutSelfAction::Toggle});
            return;
        }

        for (int st = 0; st < patternLength_; ++st)
        {
            if (stepCellBounds(ch, st).contains(pos))
            {
                simulateStepClick(ch, st);
                return;
            }
        }
    }

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, cursor_);
}

} // namespace leeos
