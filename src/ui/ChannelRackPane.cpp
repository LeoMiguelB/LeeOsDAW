#include "ui/ChannelRackPane.h"
#include "model/SampleLibraryIndex.h"
#include "ui/Theme.h"
#include "ui/Utf8Text.h"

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
        snap.kind = ch.kind;
        snap.name = ch.name;
        if (!ch.samplePath.empty())
            snap.sampleFileStem = std::filesystem::path(ch.samplePath).stem().string();
        snap.instrumentPluginName = ch.instrumentPluginName;
        snap.stepMask = ch.stepMask;
        snap.gainDb = ch.gainDb;
        snap.pan = ch.pan;
        snap.pitchSemitones = ch.pitchSemitones;
        snap.mute = ch.mute;
        snap.solo = ch.solo;
        snap.cutSelf = ch.cutSelf;
        snap.targetInsert = ch.targetInsert;
        snap.instrumentCrashed = (ch.instrumentPlugin != nullptr &&
                                  ch.instrumentPlugin->healthState() == PluginHealthState::Crashed);
        snap.miniNotes.reserve(ch.pianoRoll.notes().size());
        for (const auto& n : ch.pianoRoll.notes())
            snap.miniNotes.push_back(MiniNote{n.startTick, n.durationTicks, n.midiNote, n.isSlide});
        snap.showMiniPreview = ch.pianoRoll.requiresPianoRollPreview(state.patternLength());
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

void ChannelRackPane::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto pos = event.getPosition();
    for (int ch = scrollRow_; ch < static_cast<int>(channels_.size()); ++ch)
    {
        if (insertBadgeBounds(ch).contains(pos))
        {
            simulateInsertBadgeWheel(ch, wheel.deltaY);
            return;
        }
    }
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

    if (channel >= 0 && channel < static_cast<int>(channels_.size())
        && channels_[static_cast<std::size_t>(channel)].kind == ChannelKind::AudioClip)
    {
        if (onSyncFocus_)
            onSyncFocus_(FocusedPane::Playlist, cursor_);
        return;
    }

    if (dispatchCommand_)
        dispatchCommand_(cmd::ToggleStep{channel, step});
}

void ChannelRackPane::simulateStepDragPaint(int channel, int startStep, int endStep, bool isRightClick)
{
    if (channel < 0 || channel >= static_cast<int>(channels_.size()) || !dispatchCommand_)
        return;

    const int s0 = std::clamp(startStep, 0, patternLength_ - 1);
    const int s1 = std::clamp(endStep, 0, patternLength_ - 1);
    const uint64_t mask = channels_[static_cast<std::size_t>(channel)].stepMask;
    const bool startActive = ((mask >> s0) & 1ULL) != 0ULL;
    const bool paintValue = isRightClick ? false : !startActive;

    dispatchCommand_(cmd::BeginUndoTransaction{});
    const int dir = (s1 >= s0) ? 1 : -1;
    for (int st = s0; st != s1 + dir; st += dir)
        dispatchCommand_(cmd::SetStep{channel, st, paintValue});
    dispatchCommand_(cmd::CommitUndoTransaction{});

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, CursorPos{channel, s1, cursor_.mixerStrip});
}

void ChannelRackPane::simulateLabelClick(int channel)
{
    if (channel < 0 || channel >= static_cast<int>(channels_.size()))
        return;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, CursorPos{channel, cursor_.step, cursor_.mixerStrip});
    if (onAuditionChannel_)
        onAuditionChannel_(channel);
}

void ChannelRackPane::simulateInsertBadgeClick(int channel, int delta)
{
    if (channel < 0 || channel >= static_cast<int>(channels_.size()) || delta == 0)
        return;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, CursorPos{channel, cursor_.step, cursor_.mixerStrip});
    if (dispatchCommand_)
        dispatchCommand_(cmd::CycleChannelInsert{channel, delta});
}

void ChannelRackPane::simulateInsertBadgeWheel(int channel, float deltaY)
{
    if (std::abs(deltaY) < 1e-4f)
        return;
    simulateInsertBadgeClick(channel, (deltaY > 0.0f) ? 1 : -1);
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

juce::Rectangle<int> ChannelRackPane::labelBounds(int ch) const noexcept
{
    const auto row = rowBounds(ch);
    return {row.getX(), row.getY(), 108, row.getHeight()};
}

juce::Rectangle<int> ChannelRackPane::insertBadgeBounds(int ch) const noexcept
{
    const auto row = rowBounds(ch);
    return {row.getX() + 110, row.getY() + 4, 30, row.getHeight() - 8};
}

int ChannelRackPane::stepIndexForX(int ch, int x) const noexcept
{
    const auto row = rowBounds(ch);
    const int gridX = row.getX() + kLeftInfoWidth;
    const int gridW = std::max(1, row.getWidth() - kLeftInfoWidth - 4);
    if (x < gridX || x >= gridX + gridW)
        return -1;
    const int cols = std::max(1, patternLength_);
    const float cellW = static_cast<float>(gridW) / static_cast<float>(cols);
    return std::clamp(static_cast<int>(static_cast<float>(x - gridX) / cellW), 0, cols - 1);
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

    if (channels_.empty())
    {
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(ui_text::fromUtf8("Empty Channel Rack — :add, gf, or drop audio files here"),
                   0, kHeaderHeight, getWidth(), std::max(1, getHeight() - kHeaderHeight),
                   juce::Justification::centred);
        return;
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
        const bool showSubInfo = (!hasPlugin && !channel.sampleFileStem.empty()) || channel.pitchSemitones != 0;
        const int nameY = showSubInfo ? (row.getY() + 2) : row.getY();
        const int nameH = showSubInfo ? 19 : row.getHeight();
        g.setColour(channel.instrumentCrashed ? theme::kError
                                              : (hasPlugin ? theme::kAccent : theme::kTextPrimary));
        g.drawText(displayName, row.getX() + 26, nameY, 82, nameH,
                   juce::Justification::centredLeft, true);

        if (showSubInfo)
        {
            std::string sub;
            if (!hasPlugin && !channel.sampleFileStem.empty())
                sub = channel.sampleFileStem;
            if (channel.pitchSemitones != 0)
            {
                const std::string pitchStr = (channel.pitchSemitones > 0 ? "+" : "")
                    + std::to_string(channel.pitchSemitones) + "st";
                sub = sub.empty() ? pitchStr : (sub + " " + pitchStr);
            }
            g.setColour(channel.pitchSemitones != 0 ? theme::kModePalette : theme::kTextMuted);
            g.setFont(juce::FontOptions(9.5f));
            g.drawText(sub, row.getX() + 26, row.getY() + 20, 82, 13,
                       juce::Justification::centredLeft, true);
        }

        const auto insRect = insertBadgeBounds(ch);
        const std::string insText = (channel.targetInsert == 0)
            ? "M"
            : ("I" + std::to_string(channel.targetInsert));
        g.setColour(theme::kBgControl);
        g.fillRoundedRectangle(insRect.toFloat(), 3.0f);
        g.setColour(theme::kAccent);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(insText, insRect, juce::Justification::centred);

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
        if (channel.kind != ChannelKind::AudioClip)
            drawToggle(cutButtonBounds(ch), "C", channel.cutSelf, theme::kModePlay);

        if (channel.kind == ChannelKind::AudioClip)
        {
            const auto badge = previewBounds(ch);
            g.setColour(theme::kBgWindow);
            g.fillRoundedRectangle(badge.toFloat(), 4.0f);
            g.setColour(isFocused_ && cursor_.channel == ch ? theme::kCursorBorder : theme::kAccent);
            g.drawRoundedRectangle(badge.toFloat(), 4.0f,
                                 (isFocused_ && cursor_.channel == ch) ? 2.0f : 1.0f);
            g.setColour(theme::kAccent);
            g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            const std::string badgeText = "[AUDIO CLIP · " + insText + "]";
            g.drawText(badgeText, badge, juce::Justification::centred);
            continue;
        }

        if (!stepViewOverride_ && channel.showMiniPreview)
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

void ChannelRackPane::showChannelContextMenu(int ch)
{
    if (ch < 0 || ch >= static_cast<int>(channels_.size()))
        return;

    constexpr int kOpenPianoRollId = 1;
    constexpr int kLoadSampleId = 2;
    constexpr int kFill2Id = 12;
    constexpr int kFill4Id = 14;
    constexpr int kFill8Id = 18;
    constexpr int kClearStepsId = 20;
    constexpr int kClearPianoRollId = 21;
    constexpr int kRenameId = 30;
    constexpr int kCloneId = 40;
    constexpr int kMoveUpId = 41;
    constexpr int kMoveDownId = 42;
    constexpr int kDeleteId = 43;

    const int count = static_cast<int>(channels_.size());
    juce::PopupMenu menu;
    menu.addItem(kOpenPianoRollId, "Open Piano Roll (gp)");
    menu.addItem(kLoadSampleId, "Load Sample (gf)");
    menu.addItem(99, "Load Instrument Plugin... (a)");
    menu.addSeparator();
    menu.addItem(kFill2Id, "Fill each 2 steps (F)");
    menu.addItem(kFill4Id, "Fill each 4 steps (4F)");
    menu.addItem(kFill8Id, "Fill each 8 steps (:fill 8)");
    menu.addItem(kClearStepsId, "Clear Steps");
    menu.addItem(kClearPianoRollId, "Clear Channel / Piano Roll  (:clearpr)");
    menu.addSeparator();
    menu.addItem(kRenameId, "Rename... (R)");
    menu.addItem(kCloneId, "Clone Channel (:clonech)", count < kMaxChannels);
    menu.addItem(kMoveUpId, "Move Up", ch > 0);
    menu.addItem(kMoveDownId, "Move Down", ch < count - 1);
    menu.addItem(kDeleteId, "Delete Channel (:delch)", count > 1);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
        [dispatch = dispatchCommand_, onRename = onRequestRename_, ch](int result)
        {
            if (result == kRenameId)
            {
                if (onRename)
                    onRename(ch);
                return;
            }
            if (!dispatch)
                return;
            switch (result)
            {
            case kOpenPianoRollId: dispatch(cmd::OpenChannelPianoRoll{ch}); break;
            case kLoadSampleId:    dispatch(cmd::OpenSamplePicker{ch, false, false}); break;
            case 99:               dispatch(cmd::OpenFuzzyPalette{FuzzyPaletteFilter::InstrumentsOnly}); break;
            case kFill2Id:         dispatch(cmd::FillChannelSteps{ch, ch, false, 2, 0, StepFillMode::Replace, 0, -1}); break;
            case kFill4Id:         dispatch(cmd::FillChannelSteps{ch, ch, false, 4, 0, StepFillMode::Replace, 0, -1}); break;
            case kFill8Id:         dispatch(cmd::FillChannelSteps{ch, ch, false, 8, 0, StepFillMode::Replace, 0, -1}); break;
            case kClearStepsId:    dispatch(cmd::FillChannelSteps{ch, ch, false, 0, 0, StepFillMode::Replace, 0, -1}); break;
            case kClearPianoRollId: dispatch(cmd::ClearPianoRollChannel{ch, false}); break;
            case kCloneId:         dispatch(cmd::CloneChannel{ch, false}); break;
            case kMoveUpId:        dispatch(cmd::MoveChannel{ch, ch - 1}); break;
            case kMoveDownId:      dispatch(cmd::MoveChannel{ch, ch + 1}); break;
            case kDeleteId:        dispatch(cmd::DeleteChannel{ch, false}); break;
            default: break;
            }
        });
}

void ChannelRackPane::mouseDown(const juce::MouseEvent& event)
{
    dragMode_ = StepDragMode::None;
    dragChannel_ = -1;
    lastDraggedStep_ = -1;

    const auto pos = event.getPosition();
    const bool isRight = event.mods.isRightButtonDown();

    for (int ch = scrollRow_; ch < static_cast<int>(channels_.size()); ++ch)
    {
        if (!rowBounds(ch).contains(pos))
            continue;

        if (labelBounds(ch).contains(pos))
        {
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::ChannelRack, CursorPos{ch, cursor_.step, cursor_.mixerStrip});
            if (isRight)
                showChannelContextMenu(ch);
            else if (onAuditionChannel_)
                onAuditionChannel_(ch);
            return;
        }

        if (insertBadgeBounds(ch).contains(pos))
        {
            simulateInsertBadgeClick(ch, isRight ? -1 : 1);
            return;
        }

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

        if (!stepViewOverride_ && channels_[static_cast<size_t>(ch)].showMiniPreview && previewBounds(ch).contains(pos))
        {
            simulateMiniPreviewClick(ch);
            return;
        }

        const int st = stepIndexForX(ch, pos.x);
        if (st >= 0)
        {
            const uint64_t mask = channels_[static_cast<std::size_t>(ch)].stepMask;
            const bool active = ((mask >> st) & 1ULL) != 0ULL;
            dragMode_ = isRight ? StepDragMode::Erase : StepDragMode::Paint;
            dragChannel_ = ch;
            lastDraggedStep_ = st;
            dragPaintValue_ = isRight ? false : !active;

            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::ChannelRack, CursorPos{ch, st, cursor_.mixerStrip});
            if (dispatchCommand_)
            {
                dispatchCommand_(cmd::BeginUndoTransaction{});
                dispatchCommand_(cmd::SetStep{ch, st, dragPaintValue_});
            }
            return;
        }
    }

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, cursor_);
}

void ChannelRackPane::mouseDrag(const juce::MouseEvent& event)
{
    if (dragMode_ == StepDragMode::None || dragChannel_ < 0 || dragChannel_ >= static_cast<int>(channels_.size()))
        return;

    const int st = stepIndexForX(dragChannel_, event.getPosition().x);
    if (st < 0 || st == lastDraggedStep_)
        return;

    if (dispatchCommand_)
    {
        const int dir = (st > lastDraggedStep_) ? 1 : -1;
        for (int s = lastDraggedStep_ + dir; s != st + dir; s += dir)
            dispatchCommand_(cmd::SetStep{dragChannel_, s, dragPaintValue_});
    }
    lastDraggedStep_ = st;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::ChannelRack, CursorPos{dragChannel_, st, cursor_.mixerStrip});
}

void ChannelRackPane::mouseUp(const juce::MouseEvent&)
{
    if (dragMode_ != StepDragMode::None && dispatchCommand_)
        dispatchCommand_(cmd::CommitUndoTransaction{});
    dragMode_ = StepDragMode::None;
    dragChannel_ = -1;
    lastDraggedStep_ = -1;
}

} // namespace leeos
