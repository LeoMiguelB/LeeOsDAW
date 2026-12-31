#include "ui/StatuslineBar.h"
#include "ui/Theme.h"

#include <sstream>

namespace leeos
{

StatuslineBar::StatuslineBar()
{
    setWantsKeyboardFocus(false);
}

void StatuslineBar::updateViewState(const ModalInputRouter& router,
                                    const ProjectState& state,
                                    const DeviceStatus& deviceStatus)
{
    mode_ = router.mode();
    focusedPane_ = router.focusedPane();
    cursor_ = router.cursor();
    pendingCount_ = router.pendingCountString();
    pendingOp_ = router.pendingOperatorString();
    grabStatus_ = router.grabStatusText();
    midiRecording_ = state.isMidiRecording();
    playQwertyStatus_ = (mode_ == InputMode::PlayQwerty)
        ? router.qwertyConfig().formatStatusBadge(midiRecording_)
        : std::string{};
    commandBuffer_ = router.commandBuffer();
    fuzzyQuery_ = router.fuzzyQuery();
    speedMultiplier_ = router.speedMultiplier();
    countInBarsRemaining_ = state.countInBarsRemaining();
    deviceStatus_ = deviceStatus;

    if (!state.lastError().empty())
    {
        message_ = state.lastError();
        isError_ = true;
    }
    else if (!state.lastStatusMessage().empty())
    {
        message_ = state.lastStatusMessage();
        isError_ = false;
    }
    else
    {
        message_ = router.lastStatusMessage();
        isError_ = false;
    }

    repaint();
}

void StatuslineBar::paint(juce::Graphics& g)
{
    g.fillAll(theme::kBgHeader);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(0.0f, 0.0f, static_cast<float>(getWidth()), 0.0f, 1.0f);

    const auto badgeColour = theme::modeColour(mode_);
    const juce::Rectangle<int> modeRect(6, 4, 82, getHeight() - 8);
    g.setColour(badgeColour);
    g.fillRoundedRectangle(modeRect.toFloat(), 3.0f);
    g.setColour(theme::kBgWindow);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(inputModeName(mode_), modeRect, juce::Justification::centred);

    int x = modeRect.getRight() + 10;

    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(12.0f));
    const std::string paneText = focusedPaneName(focusedPane_);
    g.drawText(paneText, x, 0, 108, getHeight(), juce::Justification::centredLeft);
    x += 112;

    std::ostringstream coordOss;
    if (focusedPane_ == FocusedPane::ChannelRack)
        coordOss << "CH " << (cursor_.channel + 1) << " : ST " << (cursor_.step + 1);
    else if (focusedPane_ == FocusedPane::PianoRoll)
        coordOss << "PR T" << cursor_.noteTick << " N" << cursor_.midiNote;
    else if (focusedPane_ == FocusedPane::Playlist)
        coordOss << "PL T" << (cursor_.playlistTrack + 1) << " B" << (cursor_.playlistTick / kTicksPerBar + 1);
    else if (focusedPane_ == FocusedPane::Browser)
        coordOss << "BR #" << (cursor_.browserIndex + 1);
    else if (cursor_.mixerStrip == 0)
        coordOss << "MASTER";
    else
        coordOss << "INS " << cursor_.mixerStrip;

    g.setColour(theme::kAccent);
    g.drawText(coordOss.str(), x, 0, 108, getHeight(), juce::Justification::centredLeft);
    x += 112;

    if (speedMultiplier_ > 1)
    {
        const juce::Rectangle<int> spdRect(x, 4, 66, getHeight() - 8);
        g.setColour(theme::kModeVisual.withAlpha(0.28f));
        g.fillRoundedRectangle(spdRect.toFloat(), 3.0f);
        g.setColour(theme::kModeVisual);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("SPD " + std::to_string(speedMultiplier_) + "x", spdRect, juce::Justification::centred);
        g.setFont(juce::FontOptions(12.0f));
        x = spdRect.getRight() + 8;
    }

    if (countInBarsRemaining_ > 0)
    {
        const juce::Rectangle<int> ciRect(x, 4, 104, getHeight() - 8);
        g.setColour(theme::kModeVisual.withAlpha(0.28f));
        g.fillRoundedRectangle(ciRect.toFloat(), 3.0f);
        g.setColour(theme::kModeVisual);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("COUNT-IN " + std::to_string(countInBarsRemaining_), ciRect, juce::Justification::centred);
        g.setFont(juce::FontOptions(12.0f));
        x = ciRect.getRight() + 8;
    }

    if (mode_ == InputMode::CommandBar)
    {
        g.setColour(theme::kModeCommand);
        g.drawText(":" + commandBuffer_, x, 0, 320, getHeight(), juce::Justification::centredLeft);
    }
    else if (mode_ == InputMode::FuzzyPalette)
    {
        g.setColour(theme::kModePalette);
        g.drawText("/ " + fuzzyQuery_, x, 0, 320, getHeight(), juce::Justification::centredLeft);
    }
    else if (mode_ == InputMode::SamplePicker)
    {
        g.setColour(theme::kModePalette);
        g.drawText("PICKER active", x, 0, 140, getHeight(), juce::Justification::centredLeft);
        x += 144;
    }
    else if (mode_ == InputMode::PathsManager)
    {
        g.setColour(theme::kAccent);
        g.drawText("PATHS manager", x, 0, 140, getHeight(), juce::Justification::centredLeft);
        x += 144;
    }
    else if (mode_ == InputMode::PlayQwerty && !playQwertyStatus_.empty())
    {
        g.setColour(midiRecording_ ? theme::kError : theme::kModePlay);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        const int maxW = std::max(140, getWidth() - x - 240);
        g.drawText(playQwertyStatus_, x, 0, maxW, getHeight(), juce::Justification::centredLeft, true);
        g.setFont(juce::FontOptions(12.0f));
        x += std::min(maxW, 380);
    }
    else if (mode_ == InputMode::PlaylistGrab && !grabStatus_.empty())
    {
        g.setColour(theme::kModeGrab);
        g.drawText(grabStatus_, x, 0, 260, getHeight(), juce::Justification::centredLeft);
        x += 264;
    }
    else if (!pendingCount_.empty() || !pendingOp_.empty())
    {
        g.setColour(theme::kCursorBorder);
        const std::string seq = pendingCount_ + (pendingCount_.empty() || pendingOp_.empty() ? "" : " ") + pendingOp_;
        g.drawText(seq, x, 0, 100, getHeight(), juce::Justification::centredLeft);
        x += 104;
    }

    if (mode_ != InputMode::CommandBar && mode_ != InputMode::PlayQwerty && !message_.empty())
    {
        g.setColour(isError_ ? theme::kError : theme::kTextPrimary);
        g.drawText(message_, x, 0, std::max(80, getWidth() - x - 240), getHeight(),
                   juce::Justification::centredLeft, true);
    }

    std::string devText = deviceStatus_.connected
        ? ("Audio: " + (deviceStatus_.deviceName.empty() ? std::string("Ready") : deviceStatus_.deviceName))
        : ("Audio: Offline");
    if (!deviceStatus_.activeMidiInputs.empty())
        devText += " | MIDI: " + std::to_string(deviceStatus_.activeMidiInputs.size());

    g.setColour(deviceStatus_.connected ? theme::kMeterLow : theme::kTextMuted);
    g.drawText(devText, getWidth() - 236, 0, 226, getHeight(), juce::Justification::centredRight, true);
}

} // namespace leeos
