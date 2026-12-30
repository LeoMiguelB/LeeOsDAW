#include "ui/MixerPane.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace leeos
{
namespace
{

std::string formatDb(float db, bool withUnit = true)
{
    if (db <= -59.95f)
        return withUnit ? "-inf dB" : "-inf";
    char buf[32];
    std::snprintf(buf, sizeof(buf), withUnit ? "%+.1f dB" : "%+.1f", static_cast<double>(db));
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

MixerPane::MixerPane(std::function<void(const ProjectCommand&)> dispatchCommand,
                     std::function<void(FocusedPane, CursorPos)> onSyncFocus)
    : dispatchCommand_(std::move(dispatchCommand))
    , onSyncFocus_(std::move(onSyncFocus))
{
    setWantsKeyboardFocus(false);
}

void MixerPane::updateViewState(const ProjectState& state,
                                const ModalInputRouter& router,
                                const EngineTelemetry& telemetry)
{
    const auto& nodes = state.mixerNodes();
    const auto& fxSlots = state.mixerFxSlots();
    const auto& edges = state.mixerEdges();
    const int armedIns = state.armedInsert();
    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        auto& s = strips_[static_cast<size_t>(i)];
        const float lin = nodes[static_cast<size_t>(i)].gainLinear;
        s.gainDb = (lin <= 0.001f) ? -60.0f : std::clamp(20.0f * std::log10(lin), -60.0f, 6.0f);
        s.pan = nodes[static_cast<size_t>(i)].pan;
        s.mute = nodes[static_cast<size_t>(i)].mute;
        s.solo = nodes[static_cast<size_t>(i)].solo;
        s.armed = (i > 0 && i == armedIns);
        s.peakL = telemetry.peakLeft[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        s.peakR = telemetry.peakRight[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        s.primaryRouteTarget = kMasterNodeId;
        s.sendCount = 0;
        s.hasSidechainOut = false;
        s.hasSidechainIn = false;
        s.outgoingSendTargets.clear();
        for (const auto& e : edges)
        {
            if (e.fromNode == i)
            {
                if (e.tapPoint == SendTapPoint::Sidechain)
                    s.hasSidechainOut = true;
                else
                {
                    if (e.toNode != kMasterNodeId)
                    {
                        if (s.sendCount == 0)
                            s.primaryRouteTarget = e.toNode;
                        ++s.sendCount;
                    }
                }
                if (std::find(s.outgoingSendTargets.begin(), s.outgoingSendTargets.end(), e.toNode) == s.outgoingSendTargets.end())
                    s.outgoingSendTargets.push_back(e.toNode);
            }
            if (e.toNode == i && e.tapPoint == SendTapPoint::Sidechain)
                s.hasSidechainIn = true;
        }
        s.fxCount = static_cast<int>(fxSlots[static_cast<size_t>(i)].size());
        s.hasCrashedFx = false;
        s.fx.fill(FxSlotSnapshot{});
        for (size_t slot = 0; slot < fxSlots[static_cast<size_t>(i)].size() && slot < kMaxFxSlotsPerInsert; ++slot)
        {
            const auto& fx = fxSlots[static_cast<size_t>(i)][slot];
            auto& dst = s.fx[slot];
            dst.occupied = true;
            dst.name = fx.pluginName;
            dst.bypassed = fx.bypassed;
            dst.crashed = (fx.plugin != nullptr && fx.plugin->healthState() == PluginHealthState::Crashed);
            if (dst.crashed)
                s.hasCrashedFx = true;
        }
    }

    isFocused_ = (router.focusedPane() == FocusedPane::Mixer);
    cursor_ = router.cursor();
    const int prevSelected = selectedStrip_;
    selectedStrip_ = std::clamp(cursor_.mixerStrip, 0, kNumMixerNodes - 1);
    if (selectedStrip_ != prevSelected)
        stripViewport_.followSelectedStrip(selectedStrip_, stripsAreaWidth());
    else
        stripViewport_.clamp(stripsAreaWidth());
    repaint();
}

MixerFxInspectorLayout MixerPane::fxInspectorLayout() const noexcept
{
    if (getWidth() < 640)
        return {};
    const int w = MixerFxInspectorLayout::kDefaultWidth;
    return MixerFxInspectorLayout{
        getWidth() - w - 6,
        kHeaderHeight + 6,
        w,
        std::max(0, getHeight() - kHeaderHeight - 12)};
}

int MixerPane::stripsAreaWidth() const noexcept
{
    const auto fx = fxInspectorLayout();
    return fx.isVisible() ? std::max(kNumMixerNodes * 24, fx.x - 6) : getWidth();
}

CommandTarget MixerPane::targetForStrip(int stripIndex) noexcept
{
    return (stripIndex == 0)
        ? CommandTarget{TargetKind::Master, 0}
        : CommandTarget{TargetKind::MixerInsert, stripIndex};
}

void MixerPane::simulateFaderDrag(int stripIndex, float gainDb)
{
    const int clampedStrip = std::clamp(stripIndex, 0, kNumMixerNodes - 1);
    const float clampedDb = std::clamp(gainDb, -60.0f, 6.0f);

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Mixer, CursorPos{cursor_.channel, cursor_.step, clampedStrip});

    if (dispatchCommand_)
        dispatchCommand_(cmd::SetFaderDb{targetForStrip(clampedStrip), clampedDb});
}

void MixerPane::simulateFaderDragSequence(int stripIndex, const std::vector<float>& gainDbs)
{
    if (gainDbs.empty() || !dispatchCommand_)
        return;
    dispatchCommand_(cmd::BeginUndoTransaction{});
    for (float db : gainDbs)
        simulateFaderDrag(stripIndex, db);
    dispatchCommand_(cmd::CommitUndoTransaction{});
}

void MixerPane::simulatePanDragSequence(int stripIndex, const std::vector<float>& pans)
{
    if (pans.empty() || !dispatchCommand_)
        return;
    const int clampedStrip = std::clamp(stripIndex, 0, kNumMixerNodes - 1);
    dispatchCommand_(cmd::BeginUndoTransaction{});
    for (float p : pans)
        dispatchCommand_(cmd::SetPan{targetForStrip(clampedStrip), std::clamp(p, -1.0f, 1.0f)});
    dispatchCommand_(cmd::CommitUndoTransaction{});
}

void MixerPane::simulateFaderReset(int stripIndex)
{
    const int clampedStrip = std::clamp(stripIndex, 0, kNumMixerNodes - 1);
    if (dispatchCommand_)
        dispatchCommand_(cmd::SetFaderDb{targetForStrip(clampedStrip), 0.0f});
}

void MixerPane::simulatePanReset(int stripIndex)
{
    const int clampedStrip = std::clamp(stripIndex, 0, kNumMixerNodes - 1);
    if (dispatchCommand_)
        dispatchCommand_(cmd::SetPan{targetForStrip(clampedStrip), 0.0f});
}

void MixerPane::simulateStripWheelScroll(float deltaY)
{
    if (std::abs(deltaY) < 1e-4f)
        return;
    stripViewport_.scroll(deltaY > 0.0f ? -1 : 1, stripsAreaWidth());
    repaint();
}

void MixerPane::simulateFxSlotClick(int slot)
{
    const int clampedSlot = std::clamp(slot, 0, kMaxFxSlotsPerInsert - 1);
    CursorPos next = cursor_;
    next.mixerStrip = selectedStrip_;
    next.fxSlot = clampedSlot;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Mixer, next);
    if (dispatchCommand_)
    {
        const bool occupied = selectedStrip_ >= 0
            && selectedStrip_ < static_cast<int>(strips_.size())
            && strips_[static_cast<std::size_t>(selectedStrip_)].fx[static_cast<std::size_t>(clampedSlot)].occupied;
        if (occupied)
            dispatchCommand_(cmd::OpenPluginEditor{targetForStrip(selectedStrip_), clampedSlot});
        else
            dispatchCommand_(cmd::OpenFuzzyPalette{FuzzyPaletteFilter::EffectsOnly});
    }
}

void MixerPane::simulateFxBypassClick(int slot)
{
    const int clampedSlot = std::clamp(slot, 0, kMaxFxSlotsPerInsert - 1);
    CursorPos next = cursor_;
    next.mixerStrip = selectedStrip_;
    next.fxSlot = clampedSlot;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Mixer, next);
    if (dispatchCommand_)
        dispatchCommand_(cmd::ToggleFxBypass{targetForStrip(selectedStrip_), clampedSlot});
}

juce::Rectangle<int> MixerPane::stripBounds(int stripIndex) const noexcept
{
    const int margin = 6;
    const int availW = std::max(MixerStripViewport::kMinStripWidth, stripsAreaWidth() - margin * 2);
    const int visCount = stripViewport_.visibleStripCount(stripsAreaWidth());
    const int localIdx = stripIndex - stripViewport_.firstVisibleStrip;
    if (localIdx < 0 || localIdx >= visCount)
        return {-1000, -1000, 0, 0};
    const float w = static_cast<float>(availW) / static_cast<float>(visCount);
    const int x = margin + static_cast<int>(static_cast<float>(localIdx) * w);
    return {x, kHeaderHeight + 6, std::max(18, static_cast<int>(w) - 3), getHeight() - kHeaderHeight - 12};
}

juce::Rectangle<int> MixerPane::faderTrackBounds(int stripIndex) const noexcept
{
    const auto r = stripBounds(stripIndex);
    return {r.getX() + 4, r.getY() + 26, r.getWidth() - 8, std::max(24, r.getHeight() - 92)};
}

juce::Rectangle<int> MixerPane::muteButtonBounds(int stripIndex) const noexcept
{
    const auto r = stripBounds(stripIndex);
    return {r.getX() + 2, r.getBottom() - 44, std::max(10, (r.getWidth() - 6) / 2), 18};
}

juce::Rectangle<int> MixerPane::soloButtonBounds(int stripIndex) const noexcept
{
    const auto r = stripBounds(stripIndex);
    const int halfW = std::max(10, (r.getWidth() - 6) / 2);
    return {r.getX() + 4 + halfW, r.getBottom() - 44, halfW, 18};
}

juce::Rectangle<int> MixerPane::panBarBounds(int stripIndex) const noexcept
{
    const auto r = stripBounds(stripIndex);
    return {r.getX() + 4, r.getBottom() - 20, std::max(8, r.getWidth() - 8), 12};
}

float MixerPane::panFromX(int stripIndex, int x) const noexcept
{
    const auto bar = panBarBounds(stripIndex);
    const float norm = std::clamp(
        static_cast<float>(x - bar.getX()) / static_cast<float>(std::max(1, bar.getWidth())),
        0.0f, 1.0f);
    return norm * 2.0f - 1.0f;
}

float MixerPane::gainDbFromY(int stripIndex, int y) const noexcept
{
    const auto track = faderTrackBounds(stripIndex);
    const float norm = 1.0f - std::clamp(
        static_cast<float>(y - track.getY()) / static_cast<float>(std::max(1, track.getHeight())),
        0.0f, 1.0f);
    return -60.0f + norm * 66.0f;
}

void MixerPane::paint(juce::Graphics& g)
{
    g.fillAll(theme::kBgPane);

    g.setColour(theme::kBgHeader);
    g.fillRect(0, 0, getWidth(), kHeaderHeight);
    g.setColour(theme::kTextPrimary);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText("MIXER", 10, 0, 70, kHeaderHeight, juce::Justification::centredLeft);

    const int activeStrip = (draggingStrip_ >= 0) ? draggingStrip_ : selectedStrip_;
    {
        const auto& as = strips_[static_cast<size_t>(std::clamp(activeStrip, 0, kNumMixerNodes - 1))];
        std::string info = (activeStrip == 0 ? "MASTER" : ("INS " + std::to_string(activeStrip)))
                         + " | Vol: " + formatDb(as.gainDb)
                         + " | Pan: " + formatPan(as.pan)
                         + " | FX: " + std::to_string(as.fxCount)
                         + (as.hasCrashedFx ? " [CRASHED - press gr to reload]" : "");
        g.setColour(as.hasCrashedFx ? theme::kError : ((draggingStrip_ >= 0 || isFocused_) ? theme::kAccent : theme::kTextMuted));
        g.setFont(juce::FontOptions(11.5f));
        g.drawText(info, 80, 0, std::max(40, getWidth() - 90), kHeaderHeight,
                   juce::Justification::centredRight, true);
    }

    const int visCount = stripViewport_.visibleStripCount(stripsAreaWidth());
    const int endStrip = std::min(kNumMixerNodes, stripViewport_.firstVisibleStrip + visCount);
    for (int i = stripViewport_.firstVisibleStrip; i < endStrip; ++i)
    {
        const auto& s = strips_[static_cast<size_t>(i)];
        const auto r = stripBounds(i);

        g.setColour(theme::kBgHeader);
        g.fillRoundedRectangle(r.toFloat(), 4.0f);

        const std::string label = s.hasCrashedFx
            ? ((i == 0 ? "M" : std::to_string(i)) + "!")
            : (i == 0 ? "M" : std::to_string(i));
        g.setColour(s.hasCrashedFx ? theme::kError : (i == 0 ? theme::kAccent : theme::kTextPrimary));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(label, r.getX(), r.getY() + 4, r.getWidth(), 18, juce::Justification::centred);

        if (s.armed)
        {
            g.setColour(theme::kError);
            g.fillEllipse(static_cast<float>(r.getRight() - 10), static_cast<float>(r.getY() + 5), 6.0f, 6.0f);
        }

        const auto track = faderTrackBounds(i);
        g.setColour(theme::kBgWindow);
        g.fillRoundedRectangle(track.toFloat(), 3.0f);

        const int meterW = std::max(2, (track.getWidth() - 6) / 2);
        const auto drawMeter = [&](int mx, float peak)
        {
            const float clamped = std::clamp(peak, 0.0f, 1.0f);
            const int h = static_cast<int>(clamped * static_cast<float>(track.getHeight()));
            if (h > 0)
            {
                const juce::Colour col = (clamped > 0.85f) ? theme::kMeterHigh
                                         : (clamped > 0.6f ? theme::kMeterMid : theme::kMeterLow);
                g.setColour(col);
                g.fillRect(mx, track.getBottom() - h, meterW, h);
            }
        };
        drawMeter(track.getX() + 2, s.peakL);
        drawMeter(track.getX() + 4 + meterW, s.peakR);

        const float norm = std::clamp((s.gainDb + 60.0f) / 66.0f, 0.0f, 1.0f);
        const int thumbY = track.getBottom() - static_cast<int>(norm * static_cast<float>(track.getHeight()));
        g.setColour(theme::kTextPrimary);
        g.fillRoundedRectangle(static_cast<float>(track.getX()), static_cast<float>(thumbY - 3),
                               static_cast<float>(track.getWidth()), 6.0f, 2.0f);

        juce::String badge;
        if (s.sendCount > 0)
            badge = "S:" + juce::String(s.sendCount);
        else if (s.primaryRouteTarget > 0)
            badge = "->I" + juce::String(s.primaryRouteTarget);
        if (s.hasSidechainOut || s.hasSidechainIn)
            badge = badge.isEmpty() ? "SC" : (badge + " SC");
        if (badge.isNotEmpty())
        {
            g.setColour(theme::kAccent);
            g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
            g.drawText(badge, r.getX() + 1, r.getBottom() - 60, r.getWidth() - 2, 13, juce::Justification::centred, true);
        }

        const auto mRect = muteButtonBounds(i);
        g.setColour(s.mute ? theme::kError : theme::kBgControl);
        g.fillRoundedRectangle(mRect.toFloat(), 2.0f);
        g.setColour(s.mute ? theme::kBgWindow : theme::kTextMuted);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("M", mRect, juce::Justification::centred);

        const auto sRect = soloButtonBounds(i);
        g.setColour(s.solo ? theme::kCursorBorder : theme::kBgControl);
        g.fillRoundedRectangle(sRect.toFloat(), 2.0f);
        g.setColour(s.solo ? theme::kBgWindow : theme::kTextMuted);
        g.drawText("S", sRect, juce::Justification::centred);

        const int panY = r.getBottom() - 16;
        g.setColour(theme::kBgControl);
        g.fillRect(r.getX() + 4, panY, r.getWidth() - 8, 4);
        const int panX = r.getX() + 4 + static_cast<int>(((s.pan + 1.0f) * 0.5f) * static_cast<float>(r.getWidth() - 12));
        g.setColour(theme::kAccent);
        g.fillRect(panX, panY - 2, 4, 8);

        if (s.hasCrashedFx)
        {
            g.setColour(theme::kError);
            g.drawRoundedRectangle(r.toFloat(), 4.0f, 2.0f);
        }
        else if (isFocused_ && i == selectedStrip_)
        {
            g.setColour(theme::kCursorBorder);
            g.drawRoundedRectangle(r.toFloat(), 4.0f, 2.0f);
        }
    }

    if (draggingStrip_ >= 0 || isFocused_)
    {
        const int pillStrip = std::clamp(activeStrip, 0, kNumMixerNodes - 1);
        const auto& ps = strips_[static_cast<size_t>(pillStrip)];
        const auto track = faderTrackBounds(pillStrip);
        const float norm = std::clamp((ps.gainDb + 60.0f) / 66.0f, 0.0f, 1.0f);
        const int thumbY = track.getBottom() - static_cast<int>(norm * static_cast<float>(track.getHeight()));

        constexpr int pillW = 54;
        constexpr int pillH = 18;
        const int pillX = std::clamp(track.getCentreX() - pillW / 2, 4, std::max(4, getWidth() - pillW - 4));
        const int pillY = std::clamp(thumbY - pillH - 6, kHeaderHeight + 4, std::max(kHeaderHeight + 4, getHeight() - pillH - 4));
        const juce::Rectangle<int> pillRect(pillX, pillY, pillW, pillH);

        g.setColour(theme::kBgWindow.withAlpha(0.95f));
        g.fillRoundedRectangle(pillRect.toFloat(), 3.0f);
        g.setColour(theme::kCursorBorder);
        g.drawRoundedRectangle(pillRect.toFloat(), 3.0f, 1.0f);
        g.setColour(theme::kTextPrimary);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(formatDb(ps.gainDb, false), pillRect, juce::Justification::centred);
    }

    // 8-slot FX inspector column on right side for focused strip
    const auto fx = fxInspectorLayout();
    if (fx.isVisible())
    {
        const juce::Rectangle<int> panelRect(fx.x, fx.y, fx.width, fx.height);
        g.setColour(theme::kBgHeader);
        g.fillRoundedRectangle(panelRect.toFloat(), 4.0f);
        g.setColour(theme::kBorderUnfocused);
        g.drawRoundedRectangle(panelRect.toFloat(), 4.0f, 1.0f);

        const auto& sel = strips_[static_cast<size_t>(std::clamp(selectedStrip_, 0, kNumMixerNodes - 1))];
        g.setColour(theme::kAccent);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        const juce::String stripTitle = (selectedStrip_ == 0) ? "MASTER FX" : ("INS " + juce::String(selectedStrip_) + " FX");
        g.drawText(stripTitle, fx.x + 6, fx.y + 2, fx.width - 12, 18, juce::Justification::centredLeft);

        for (int slot = 0; slot < kMaxFxSlotsPerInsert; ++slot)
        {
            const auto slotRect = fx.slotBounds(slot);
            if (slotRect.getBottom() > fx.y + fx.height - 2)
                break;
            const auto& fxs = sel.fx[static_cast<size_t>(slot)];
            const bool isSelected = isFocused_ && (cursor_.fxSlot == slot);

            g.setColour(fxs.occupied ? theme::kBgControl : theme::kBgWindow);
            g.fillRoundedRectangle(slotRect.toFloat(), 3.0f);
            g.setColour(fxs.crashed ? theme::kError : (isSelected ? theme::kCursorBorder : theme::kBorderUnfocused));
            g.drawRoundedRectangle(slotRect.toFloat(), 3.0f, isSelected ? 1.5f : 1.0f);

            const juce::String label = fxs.occupied
                ? (juce::String(slot + 1) + ". " + juce::String(fxs.name) + (fxs.crashed ? " [!]" : ""))
                : (juce::String(slot + 1) + ". (empty)");
            g.setColour(fxs.crashed ? theme::kError : (fxs.occupied ? (fxs.bypassed ? theme::kTextMuted : theme::kTextPrimary) : theme::kTextMuted));
            g.setFont(juce::FontOptions(10.5f));
            g.drawText(label, slotRect.getX() + 5, slotRect.getY(),
                       std::max(10, slotRect.getWidth() - MixerFxInspectorLayout::kLedSize - 14),
                       slotRect.getHeight(), juce::Justification::centredLeft, true);

            const auto ledRect = fx.bypassLedBounds(slot);
            g.setColour(fxs.occupied ? (fxs.bypassed ? theme::kTextMuted : theme::kMeterLow) : theme::kBgPane);
            g.fillEllipse(ledRect.toFloat());
            g.setColour(theme::kBorderUnfocused);
            g.drawEllipse(ledRect.toFloat(), 1.0f);
        }
    }

    g.setColour(isFocused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(getLocalBounds(), isFocused_ ? 2 : 1);
}

void MixerPane::showStripMenu(int stripIndex)
{
    const auto& s = strips_[static_cast<size_t>(stripIndex)];
    juce::PopupMenu menu;
    if (stripIndex > 0)
        menu.addItem(1, s.armed ? "Disarm Recording" : "Arm for Recording");
    menu.addItem(2, "Create Automation Clip (Gain)");
    menu.addItem(3, "Create Automation Clip (Pan)");

    if (!s.outgoingSendTargets.empty())
    {
        juce::PopupMenu rmMenu;
        for (int dst : s.outgoingSendTargets)
        {
            const juce::String label = (dst == kMasterNodeId) ? "Master" : ("Insert " + juce::String(dst));
            rmMenu.addItem(100 + dst, label);
        }
        menu.addSubMenu("Remove Send", rmMenu);
    }

    const bool nextArmed = !s.armed;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
        [dispatch = dispatchCommand_, stripIndex, nextArmed](int result)
        {
            if (!dispatch || result == 0)
                return;
            if (result == 1 && stripIndex > 0)
                dispatch(cmd::ArmMixerInsert{nextArmed ? stripIndex : 0});
            else if (result == 2)
                dispatch(cmd::CreateAutomationClipForStrip{stripIndex, AutomationTargetKind::MixerGainDb, -1});
            else if (result == 3)
                dispatch(cmd::CreateAutomationClipForStrip{stripIndex, AutomationTargetKind::MixerPan, -1});
            else if (result >= 100 && result <= 100 + kNumMixerInserts)
                dispatch(cmd::RemoveMixerSend{stripIndex, result - 100});
        });
}

void MixerPane::mouseDown(const juce::MouseEvent& event)
{
    const auto pos = event.getPosition();
    draggingStrip_ = -1;
    dragTarget_ = DragTarget::None;

    // Check 8-slot FX inspector first
    const auto fx = fxInspectorLayout();
    if (fx.isVisible() && pos.x >= fx.x && pos.x <= fx.x + fx.width)
    {
        for (int slot = 0; slot < kMaxFxSlotsPerInsert; ++slot)
        {
            const auto slotRect = fx.slotBounds(slot);
            if (!slotRect.contains(pos))
                continue;

            if (event.mods.isRightButtonDown())
            {
                const int strip = selectedStrip_;
                const auto target = targetForStrip(strip);
                juce::PopupMenu menu;
                menu.addItem(6, "Add FX Plugin... (a)");
                menu.addSeparator();
                menu.addItem(1, "Open GUI (go)");
                menu.addItem(2, "Toggle Bypass (b)");
                menu.addItem(3, "Move Up (K)");
                menu.addItem(4, "Move Down (J)");
                menu.addItem(5, "Remove (x)");
                menu.showMenuAsync(juce::PopupMenu::Options(), [dispatch = dispatchCommand_, target, slot](int result)
                {
                    if (!dispatch)
                        return;
                    if (result == 6) dispatch(cmd::OpenFuzzyPalette{FuzzyPaletteFilter::EffectsOnly});
                    else if (result == 1) dispatch(cmd::OpenPluginEditor{target, slot});
                    else if (result == 2) dispatch(cmd::ToggleFxBypass{target, slot});
                    else if (result == 3 && slot > 0) dispatch(cmd::ReorderMixerFx{target, slot, slot - 1});
                    else if (result == 4 && slot < kMaxFxSlotsPerInsert - 1) dispatch(cmd::ReorderMixerFx{target, slot, slot + 1});
                    else if (result == 5) dispatch(cmd::RemoveFxPlugin{target, slot});
                });
                return;
            }

            if (fx.bypassLedBounds(slot).contains(pos))
                simulateFxBypassClick(slot);
            else
                simulateFxSlotClick(slot);
            return;
        }
    }

    const int visCount = stripViewport_.visibleStripCount(stripsAreaWidth());
    const int endStrip = std::min(kNumMixerNodes, stripViewport_.firstVisibleStrip + visCount);
    for (int i = stripViewport_.firstVisibleStrip; i < endStrip; ++i)
    {
        if (!stripBounds(i).contains(pos))
            continue;

        if (event.mods.isRightButtonDown())
        {
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::Mixer, CursorPos{cursor_.channel, cursor_.step, i});
            showStripMenu(i);
            return;
        }

        if (muteButtonBounds(i).contains(pos))
        {
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::Mixer, CursorPos{cursor_.channel, cursor_.step, i});
            if (dispatchCommand_)
                dispatchCommand_(cmd::ToggleMute{targetForStrip(i)});
            return;
        }

        if (soloButtonBounds(i).contains(pos))
        {
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::Mixer, CursorPos{cursor_.channel, cursor_.step, i});
            if (dispatchCommand_)
                dispatchCommand_(cmd::ToggleSolo{targetForStrip(i)});
            return;
        }

        if (panBarBounds(i).contains(pos))
        {
            if (event.mods.isAltDown() || event.getNumberOfClicks() >= 2)
            {
                simulatePanReset(i);
                return;
            }
            draggingStrip_ = i;
            dragTarget_ = DragTarget::Pan;
            if (dispatchCommand_)
                dispatchCommand_(cmd::BeginUndoTransaction{});
            if (onSyncFocus_)
                onSyncFocus_(FocusedPane::Mixer, CursorPos{cursor_.channel, cursor_.step, i});
            if (dispatchCommand_)
                dispatchCommand_(cmd::SetPan{targetForStrip(i), panFromX(i, pos.x)});
            return;
        }

        if (faderTrackBounds(i).contains(pos))
        {
            if (event.mods.isAltDown() || event.getNumberOfClicks() >= 2)
            {
                simulateFaderReset(i);
                return;
            }
            draggingStrip_ = i;
            dragTarget_ = DragTarget::Fader;
            if (dispatchCommand_)
                dispatchCommand_(cmd::BeginUndoTransaction{});
            simulateFaderDrag(i, gainDbFromY(i, pos.y));
            return;
        }

        if (onSyncFocus_)
            onSyncFocus_(FocusedPane::Mixer, CursorPos{cursor_.channel, cursor_.step, i});
        return;
    }

    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Mixer, cursor_);
}

void MixerPane::mouseDrag(const juce::MouseEvent& event)
{
    if (draggingStrip_ < 0)
        return;

    if (dragTarget_ == DragTarget::Pan)
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::SetPan{targetForStrip(draggingStrip_), panFromX(draggingStrip_, event.getPosition().x)});
        return;
    }

    simulateFaderDrag(draggingStrip_, gainDbFromY(draggingStrip_, event.getPosition().y));
}

void MixerPane::mouseUp(const juce::MouseEvent&)
{
    if (draggingStrip_ >= 0 && dispatchCommand_)
        dispatchCommand_(cmd::CommitUndoTransaction{});
    draggingStrip_ = -1;
    dragTarget_ = DragTarget::None;
}

void MixerPane::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    simulateStripWheelScroll(wheel.deltaY);
}

} // namespace leeos
