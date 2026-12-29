#include "ui/ChannelRackPane.h"
#include "model/SampleLibraryIndex.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace leeos
{
namespace
{

constexpr const char* kBrowserAudioDragPrefix = "leeos_audio:";

std::vector<std::string> filterRackAudioFiles(const juce::StringArray& files)
{
    std::vector<std::string> out;
    for (const auto& f : files)
    {
        const std::string path = f.toStdString();
        if (isSupportedAudioExtension(std::filesystem::path(path).extension().string()))
            out.push_back(path);
    }
    return out;
}

std::string extractRackBrowserAudioPath(const juce::var& description)
{
    const juce::String desc = description.toString();
    if (!desc.startsWith(kBrowserAudioDragPrefix))
        return {};
    const std::string path = desc.fromFirstOccurrenceOf(kBrowserAudioDragPrefix, false, false).toStdString();
    if (!isSupportedAudioExtension(std::filesystem::path(path).extension().string()))
        return {};
    return path;
}

std::string formatDb(float db)
{
    if (db <= -59.95f)
        return "-inf dB";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+.1f dB", static_cast<double>(db));
    return buf;
}

std::string formatPan(float pan)
{
    if (std::abs(pan) < 0.005f)
        return "C";
    const int pct = static_cast<int>(std::lround(std::abs(pan) * 100.0f));
    return (pan < 0.0f ? "L " : "R ") + std::to_string(pct) + "%";
}

} // namespace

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
        snap.instrumentPluginName = ch.instrumentPluginName;
        snap.stepMask = ch.stepMask;
        snap.gainDb = ch.gainDb;
        snap.pan = ch.pan;
        snap.mute = ch.mute;
        snap.solo = ch.solo;
        snap.cutSelf = ch.cutSelf;
        snap.targetInsert = ch.targetInsert;
        snap.instrumentCrashed = (ch.instrumentPlugin != nullptr &&
                                  ch.instrumentPlugin->healthState() == PluginHealthState::Crashed);
        snap.miniNotes.reserve(ch.pianoRoll.notes().size());
        for (const auto& n : ch.pianoRoll.notes())
            snap.miniNotes.push_back(MiniNote{n.startTick, n.durationTicks, n.midiNote, n.isSlide});
        channels_.push_back(std::move(snap));
    }

    patternLength_ = std::max(1, state.patternLength());
    playheadStep_ = telemetry.currentStep.load(std::memory_order_relaxed);
    playheadTick_ = static_cast<int64_t>(telemetry.playheadTick.load(std::memory_order_relaxed));
    isPlaying_ = telemetry.isPlaying.load(std::memory_order_relaxed);
    stepViewOverride_ = state.stepViewOverride();
    isFocused_ = (router.focusedPane() == FocusedPane::ChannelRack);
    cursor_ = router.cursor();
    visual_ = router.visualSelection();
    const int visRows = visibleRowCount();
    if (cursor_.channel < scrollRow_)
        scrollRow_ = cursor_.channel;
    else if (cursor_.channel >= scrollRow_ + visRows)
        scrollRow_ = cursor_.channel - visRows + 1;
    clampScrollRow();
    repaint();
}

int ChannelRackPane::visibleRowCount() const noexcept
{
    const int usableH = std::max(0, getHeight() - kHeaderHeight - 6);
    return std::max(1, usableH / (kRowHeight + kRowPadding));
}

void ChannelRackPane::clampScrollRow() noexcept
{
    const int maxScroll = std::max(0, static_cast<int>(channels_.size()) - visibleRowCount());
    scrollRow_ = std::clamp(scrollRow_, 0, maxScroll);
}

void ChannelRackPane::simulateWheelScroll(float deltaY)
{
    if (std::abs(deltaY) < 1e-4f)
        return;
    scrollRow_ += (deltaY > 0.0f) ? -1 : 1;
    clampScrollRow();
    repaint();
}

void ChannelRackPane::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    simulateWheelScroll(wheel.deltaY);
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

void ChannelRackPane::simulateFillSteps(int channel, int every, StepFillMode mode)
{
    if (channel < 0 || channel >= static_cast<int>(channels_.size()))
        return;

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, CursorPos{channel, cursor_.step, cursor_.mixerStrip});

    if (dispatchCommand_)
    {
        dispatchCommand_(cmd::FillChannelSteps{channel, channel, false, every, 0, mode, 0, -1});
    }
}

void ChannelRackPane::simulateMiniPreviewClick(int channel)
{
    if (channel < 0 || channel >= static_cast<int>(channels_.size()))
        return;

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::PianoRoll, CursorPos{channel, cursor_.step, cursor_.mixerStrip, cursor_.noteTick, cursor_.midiNote, cursor_.browserIndex, cursor_.fxSlot, cursor_.playlistTrack, cursor_.playlistTick});

    if (dispatchCommand_)
        dispatchCommand_(cmd::OpenChannelPianoRoll{channel});
}

juce::Rectangle<int> ChannelRackPane::previewBounds(int ch) const noexcept
{
    const auto row = rowBounds(ch);
    const int gridX = row.getX() + kLeftInfoWidth;
    const int gridW = std::max(1, row.getWidth() - kLeftInfoWidth - 4);
    return {gridX, row.getY() + 4, gridW, row.getHeight() - 8};
}

juce::Rectangle<int> ChannelRackPane::rowBounds(int ch) const noexcept
{
    return {8, kHeaderHeight + 6 + (ch - scrollRow_) * (kRowHeight + kRowPadding), getWidth() - 16, kRowHeight};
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
    g.drawText("CHANNEL RACK", 10, 0, 120, kHeaderHeight, juce::Justification::centredLeft);

    if (!channels_.empty())
    {
        const int selCh = std::clamp(cursor_.channel, 0, static_cast<int>(channels_.size()) - 1);
        const auto& sc = channels_[static_cast<size_t>(selCh)];
        std::string info = "Ch " + std::to_string(selCh + 1) + " " + sc.name;
        if (!sc.instrumentPluginName.empty())
            info += sc.instrumentCrashed
                ? (" [" + sc.instrumentPluginName + " CRASHED - press gr to reload]")
                : (" [" + sc.instrumentPluginName + "]");
        info += " | Vol: " + formatDb(sc.gainDb)
              + " | Pan: " + formatPan(sc.pan)
              + " | -> " + (sc.targetInsert == 0 ? "M" : ("I" + std::to_string(sc.targetInsert)));
        g.setColour(sc.instrumentCrashed ? theme::kError : (isFocused_ ? theme::kAccent : theme::kTextMuted));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(info, 134, 0, std::max(40, getWidth() - 144), kHeaderHeight,
                   juce::Justification::centredRight, true);
    }

    const int minVisCh = std::min(visual_.anchorChannel, visual_.endChannel);
    const int maxVisCh = std::max(visual_.anchorChannel, visual_.endChannel);
    const int minVisSt = std::min(visual_.anchorStep, visual_.endStep);
    const int maxVisSt = std::max(visual_.anchorStep, visual_.endStep);

    for (int ch = scrollRow_; ch < static_cast<int>(channels_.size()); ++ch)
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

        const bool hasPlugin = !channel.instrumentPluginName.empty();
        const std::string displayName = hasPlugin
            ? (channel.instrumentCrashed
                   ? (channel.name + " [CRASHED]")
                   : (channel.name + " [" + channel.instrumentPluginName + "]"))
            : channel.name;
        g.setColour(channel.instrumentCrashed ? theme::kError
                                              : (hasPlugin ? theme::kAccent : theme::kTextPrimary));
        g.drawText(displayName, row.getX() + 26, row.getY(), 82, row.getHeight(),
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

        if (!stepViewOverride_ && !channel.miniNotes.empty())
        {
            const auto preview = previewBounds(ch);
            g.setColour(theme::kBgWindow);
            g.fillRoundedRectangle(preview.toFloat(), 3.0f);

            const int64_t totalTicks = static_cast<int64_t>(patternLength_) * kTicksPerSixteenth;
            const float pxPerTick = static_cast<float>(preview.getWidth()) / static_cast<float>(std::max<int64_t>(1, totalTicks));
            for (int64_t t = static_cast<int64_t>(kPpqn); t < totalTicks; t += static_cast<int64_t>(kPpqn))
            {
                const int bx = preview.getX() + static_cast<int>(static_cast<float>(t) * pxPerTick);
                g.setColour(theme::kBorderUnfocused);
                g.drawVerticalLine(bx, static_cast<float>(preview.getY()), static_cast<float>(preview.getBottom()));
            }

            int minMidi = 127;
            int maxMidi = 0;
            for (const auto& mn : channel.miniNotes)
            {
                minMidi = std::min(minMidi, mn.midiNote);
                maxMidi = std::max(maxMidi, mn.midiNote);
            }
            minMidi = std::max(0, minMidi - 2);
            maxMidi = std::min(127, maxMidi + 2);
            if (maxMidi - minMidi < 12)
            {
                const int mid = (minMidi + maxMidi) / 2;
                minMidi = std::max(0, mid - 6);
                maxMidi = std::min(127, minMidi + 12);
            }
            const float pitchSpan = static_cast<float>(std::max(1, maxMidi - minMidi));

            for (const auto& mn : channel.miniNotes)
            {
                const float x = static_cast<float>(preview.getX()) + static_cast<float>(mn.startTick) * pxPerTick;
                const float w = std::max(3.0f, static_cast<float>(mn.durationTicks) * pxPerTick);
                const float normPitch = static_cast<float>(mn.midiNote - minMidi) / pitchSpan;
                const float barH = std::max(3.0f, static_cast<float>(preview.getHeight()) / 6.0f);
                const float y = static_cast<float>(preview.getBottom()) - barH - normPitch * std::max(1.0f, static_cast<float>(preview.getHeight()) - barH);
                g.setColour(mn.isSlide ? theme::kModePalette : theme::kStepActive);
                g.fillRoundedRectangle(x, y, std::min(w, static_cast<float>(preview.getRight()) - x), barH, 1.5f);
            }

            if (isPlaying_ && totalTicks > 0)
            {
                const int px = preview.getX() + static_cast<int>(static_cast<float>(playheadTick_ % totalTicks) * pxPerTick);
                g.setColour(theme::kStepPlayhead);
                g.drawVerticalLine(px, static_cast<float>(preview.getY()), static_cast<float>(preview.getBottom()));
            }

            if (isFocused_ && ch == cursor_.channel)
            {
                g.setColour(theme::kCursorBorder);
                g.drawRoundedRectangle(preview.toFloat(), 3.0f, 1.5f);
            }
            continue;
        }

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

    if (dropHoverRow_ >= 0)
    {
        if (dropHoverRow_ < static_cast<int>(channels_.size()))
        {
            const auto hr = rowBounds(dropHoverRow_);
            g.setColour(theme::kModePalette.withAlpha(0.18f));
            g.fillRoundedRectangle(hr.toFloat(), 4.0f);
            g.setColour(theme::kModePalette);
            g.drawRoundedRectangle(hr.toFloat(), 4.0f, 2.0f);
        }
        else if (static_cast<int>(channels_.size()) < kMaxChannels)
        {
            const auto hr = rowBounds(static_cast<int>(channels_.size()));
            g.setColour(theme::kModePalette.withAlpha(0.18f));
            g.fillRoundedRectangle(hr.toFloat(), 4.0f);
            g.setColour(theme::kModePalette);
            g.drawRoundedRectangle(hr.toFloat(), 4.0f, 1.5f);
            g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
            g.drawText("+ Drop to create new channel", hr.reduced(10, 0), juce::Justification::centredLeft);
        }
    }

    g.setColour(isFocused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(getLocalBounds(), isFocused_ ? 2 : 1);
}

int ChannelRackPane::targetRowForY(int y) const noexcept
{
    if (y < kHeaderHeight)
        return scrollRow_;
    const int row = scrollRow_ + (y - kHeaderHeight - kRowPadding) / (kRowHeight + kRowPadding);
    return std::clamp(row, 0, static_cast<int>(channels_.size()));
}

void ChannelRackPane::simulateFileDrop(const std::vector<std::string>& paths, int targetRow)
{
    const int baseRow = std::max(0, targetRow);
    int offset = 0;
    for (const auto& p : paths)
    {
        if (!isSupportedAudioExtension(std::filesystem::path(p).extension().string()))
            continue;
        const int row = baseRow + offset;
        if (dispatchCommand_)
        {
            if (row < static_cast<int>(channels_.size()))
                dispatchCommand_(cmd::LoadSample{row, p});
            else
                dispatchCommand_(cmd::LoadSampleNewChannel{p});
        }
        ++offset;
    }

    if (offset > 0 && onSyncFocus_)
    {
        const int clampedCh = std::clamp(baseRow, 0, std::max(0, static_cast<int>(channels_.size()) - 1));
        onSyncFocus_(FocusedPane::ChannelRack, CursorPos{clampedCh, cursor_.step, cursor_.mixerStrip});
    }
}

bool ChannelRackPane::isInterestedInFileDrag(const juce::StringArray& files)
{
    return !filterRackAudioFiles(files).empty();
}

void ChannelRackPane::fileDragMove(const juce::StringArray& files, int, int y)
{
    dropHoverRow_ = filterRackAudioFiles(files).empty() ? -1 : targetRowForY(y);
    repaint();
}

void ChannelRackPane::fileDragExit(const juce::StringArray&)
{
    dropHoverRow_ = -1;
    repaint();
}

void ChannelRackPane::filesDropped(const juce::StringArray& files, int, int y)
{
    const auto audioPaths = filterRackAudioFiles(files);
    const int row = targetRowForY(y);
    dropHoverRow_ = -1;
    if (!audioPaths.empty())
        simulateFileDrop(audioPaths, row);
    repaint();
}

bool ChannelRackPane::isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    return !extractRackBrowserAudioPath(dragSourceDetails.description).empty();
}

void ChannelRackPane::itemDragMove(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    dropHoverRow_ = targetRowForY(dragSourceDetails.localPosition.y);
    repaint();
}

void ChannelRackPane::itemDragExit(const juce::DragAndDropTarget::SourceDetails&)
{
    dropHoverRow_ = -1;
    repaint();
}

void ChannelRackPane::itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    const std::string path = extractRackBrowserAudioPath(dragSourceDetails.description);
    const int row = targetRowForY(dragSourceDetails.localPosition.y);
    dropHoverRow_ = -1;
    if (!path.empty())
        simulateFileDrop({path}, row);
    repaint();
}

void ChannelRackPane::mouseDown(const juce::MouseEvent& event)
{
    const auto pos = event.getPosition();

    // FL Studio parity: right-clicking a channel row offers step fill presets.
    if (event.mods.isRightButtonDown())
    {
        for (int ch = scrollRow_; ch < static_cast<int>(channels_.size()); ++ch)
        {
            if (!rowBounds(ch).contains(pos))
                continue;

            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::ChannelRack, CursorPos{ch, cursor_.step, cursor_.mixerStrip});

            juce::PopupMenu menu;
            menu.addItem(2, "Fill each 2 steps");
            menu.addItem(4, "Fill each 4 steps");
            menu.addItem(8, "Fill each 8 steps");
            menu.showMenuAsync(juce::PopupMenu::Options(), [dispatch = dispatchCommand_, ch](int result)
            {
                if (dispatch == nullptr)
                    return;
                if (result == 2 || result == 4 || result == 8)
                    dispatch(cmd::FillChannelSteps{ch, ch, false, result, 0, StepFillMode::Replace, 0, -1});
            });
            return;
        }
    }

    for (int ch = scrollRow_; ch < static_cast<int>(channels_.size()); ++ch)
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

        if (!stepViewOverride_ && !channels_[static_cast<size_t>(ch)].miniNotes.empty() && previewBounds(ch).contains(pos))
        {
            simulateMiniPreviewClick(ch);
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
