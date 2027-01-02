#include "ui/SamplePickerOverlay.h"
#include "ui/Theme.h"
#include "ui/Utf8Text.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace leeos
{
namespace
{

std::string formatDuration(double seconds)
{
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.2fs", std::max(0.0, seconds));
    return std::string(buf);
}

std::string formatSampleRate(double sr)
{
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.1f kHz", sr / 1000.0);
    return std::string(buf);
}

std::string formatPeakDb(float db)
{
    if (db <= -119.0f)
        return "-inf dBFS";
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.1f dBFS", db);
    return std::string(buf);
}

std::string rootLeafLabel(const std::string& path)
{
    const std::filesystem::path p(path);
    const std::string name = p.filename().string();
    return name.empty() ? path : name;
}

} // namespace

SamplePickerOverlay::SamplePickerOverlay(Callbacks callbacks)
    : callbacks_(std::move(callbacks))
{
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(true, false);
}

void SamplePickerOverlay::setViewData(const SamplePickerModel& model,
                                      const std::string& targetChannelLabel,
                                      float auditionProgress)
{
    mode_ = model.mode();
    targetKind_ = model.targetKind();
    directoryPurpose_ = model.directoryPurpose();
    directoryInfo_ = model.currentDirectoryInfo();
    targetChannelLabel_ = targetChannelLabel;
    fuzzyQuery_ = model.fuzzyQuery();
    treeDir_ = model.treeDirectory();
    treeFilter_ = model.treeFilter();
    treeFilterActive_ = model.isTreeFilterActive();
    autoAudition_ = model.autoAudition();
    activeRootScope_ = model.activeRootScope();
    roots_ = model.roots();
    totalIndexed_ = model.totalIndexedCount();
    rows_ = model.rows();
    selectedIndex_ = model.selectedIndex();
    scrollOffset_ = model.scrollOffset();
    previewInfo_ = model.previewInfo();
    auditionProgress_ = auditionProgress;
    repaint();
}

SamplePickerOverlay::HitRegions SamplePickerOverlay::computeLayout() const
{
    HitRegions hr;
    const auto bounds = getLocalBounds();
    const int modalW = std::min(860, std::max(420, bounds.getWidth() - 60));
    const int modalH = std::min(520, std::max(300, bounds.getHeight() - 80));
    hr.modal = juce::Rectangle<int>(
        (bounds.getWidth() - modalW) / 2,
        (bounds.getHeight() - modalH) / 2,
        modalW,
        modalH);

    auto area = hr.modal;
    auto header = area.removeFromTop(32).reduced(10, 5);
    hr.osButton = header.removeFromRight(120);
    header.removeFromRight(6);
    if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
    {
        hr.selectDirBtn = header.removeFromRight(138);
    }
    else
    {
        hr.treePill = header.removeFromRight(52);
        header.removeFromRight(4);
        hr.fuzzyPill = header.removeFromRight(58);
    }

    area.removeFromTop(34); // prompt bar
    area.removeFromBottom(44); // footer hints

    const int leftW = static_cast<int>(area.getWidth() * 0.58f);
    auto leftCol = area.removeFromLeft(leftW);
    auto rightCol = area;

    auto previewHead = rightCol.reduced(10, 8).removeFromTop(22);
    hr.auditionPill = previewHead.removeFromRight(102);

    if (mode_ == SamplePickerMode::Tree)
        leftCol.removeFromTop(24); // breadcrumb

    auto rootsBar = leftCol.removeFromBottom(28).reduced(6, 4);
    hr.addRootBtn = rootsBar.removeFromRight(100);
    int rx = rootsBar.getX();
    auto addChip = [&](int scopeIdx, const juce::String& text) {
        const int w = std::min(110, std::max(46, text.length() * 7 + 12));
        if (rx + w <= rootsBar.getRight())
        {
            hr.rootButtons.emplace_back(scopeIdx, juce::Rectangle<int>(rx, rootsBar.getY(), w, rootsBar.getHeight()));
            rx += w + 4;
        }
    };
    addChip(0, "[0] All");
    for (std::size_t i = 0; i < roots_.size() && i < 9; ++i)
        addChip(static_cast<int>(i + 1), "[" + juce::String(static_cast<int>(i + 1)) + "] " + juce::String(rootLeafLabel(roots_[i])));

    hr.listArea = leftCol.reduced(6, 4);
    hr.rowHeight = 24;
    hr.visibleRows = std::max(1, hr.listArea.getHeight() / hr.rowHeight);
    return hr;
}

void SamplePickerOverlay::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.setColour(juce::Colour(0x940a0b10));
    g.fillRect(bounds);

    const HitRegions hr = computeLayout();
    const auto modal = hr.modal;

    // Modal frame
    g.setColour(juce::Colour(0xf7161923));
    g.fillRoundedRectangle(modal.toFloat(), 6.0f);
    g.setColour(theme::kModePalette);
    g.drawRoundedRectangle(modal.toFloat().reduced(1.0f), 6.0f, 2.0f);

    // Header bar
    auto header = modal.withHeight(32);
    g.setColour(theme::kBgHeader);
    g.fillRoundedRectangle(header.toFloat(), 5.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(header.getX()), static_cast<float>(header.getBottom()),
               static_cast<float>(header.getRight()), static_cast<float>(header.getBottom()), 1.0f);

    const bool isDirMode = (targetKind_ == SamplePickerTargetKind::DirectorySelect);
    g.setColour(theme::kModePalette);
    g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
    g.drawText(isDirMode ? "DIRECTORY PICKER" : "SAMPLE PICKER",
               header.getX() + 12, header.getY(), 132, header.getHeight(),
               juce::Justification::centredLeft);

    const juce::Rectangle<int> targetChip(header.getX() + 144, header.getY() + 6, 160, 20);
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(targetChip.toFloat(), 3.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawRoundedRectangle(targetChip.toFloat(), 3.0f, 1.0f);
    g.setColour(theme::kCursorBorder);
    g.setFont(juce::FontOptions(10.5f).withStyle("Bold"));
    const auto targetLabel = isDirMode
        ? ui_text::fromUtf8(directoryPickPurposeLabel(directoryPurpose_))
        : ui_text::fromUtf8(targetChannelLabel_);
    g.drawText(ui_text::fromUtf8("-> ") + targetLabel, targetChip.reduced(6, 0),
               juce::Justification::centredLeft, true);

    const auto drawPill = [&](const juce::Rectangle<int>& r, const juce::String& label, bool active, juce::Colour accent) {
        g.setColour(active ? accent.withAlpha(0.18f) : theme::kBgControl);
        g.fillRoundedRectangle(r.toFloat(), 3.0f);
        g.setColour(active ? accent : theme::kBorderUnfocused);
        g.drawRoundedRectangle(r.toFloat(), 3.0f, 1.0f);
        g.setColour(active ? accent : theme::kTextMuted);
        g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
        g.drawText(label, r, juce::Justification::centred);
    };
    if (isDirMode)
    {
        drawPill(hr.selectDirBtn, "[Select This Folder]", true, theme::kMeterLow);
    }
    else
    {
        drawPill(hr.fuzzyPill, "FUZZY", mode_ == SamplePickerMode::Fuzzy, theme::kModePalette);
        drawPill(hr.treePill, "TREE", mode_ == SamplePickerMode::Tree, theme::kModePalette);
    }
    drawPill(hr.osButton, "Ctrl-o OS Dialog", true, theme::kAccent);

    // Prompt bar
    auto promptBar = juce::Rectangle<int>(modal.getX(), modal.getY() + 32, modal.getWidth(), 34);
    g.setColour(theme::kBgPane);
    g.fillRect(promptBar);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(promptBar.getX()), static_cast<float>(promptBar.getBottom()),
               static_cast<float>(promptBar.getRight()), static_cast<float>(promptBar.getBottom()), 1.0f);

    const juce::String glyph = (mode_ == SamplePickerMode::Fuzzy) ? "> " : "/ ";
    const std::string& activeQuery = (mode_ == SamplePickerMode::Fuzzy) ? fuzzyQuery_ : treeFilter_;
    const bool showPlaceholder = activeQuery.empty() && mode_ == SamplePickerMode::Tree && !treeFilterActive_;
    g.setColour(theme::kModePalette);
    g.setFont(juce::FontOptions(13.0f).withStyle("Bold"));
    g.drawText(glyph, promptBar.getX() + 12, promptBar.getY(), 18, promptBar.getHeight(),
               juce::Justification::centredLeft);

    const juce::String promptText = showPlaceholder
        ? juce::String("press / to filter current dir...")
        : juce::String(activeQuery);
    g.setColour(showPlaceholder ? theme::kTextMuted : theme::kTextPrimary);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(promptText, promptBar.getX() + 28, promptBar.getY(), promptBar.getWidth() - 250,
               promptBar.getHeight(), juce::Justification::centredLeft, true);

    const juce::String scopeLabel = (activeRootScope_ == 0)
        ? ("All Roots (" + juce::String(static_cast<int>(roots_.size())) + ")")
        : ("Root #" + juce::String(activeRootScope_));
    const juce::String countLabel = (mode_ == SamplePickerMode::Fuzzy)
        ? (juce::String(static_cast<int>(rows_.size())) + " / " + juce::String(static_cast<int>(totalIndexed_)))
        : (juce::String(static_cast<int>(rows_.size())) + " items");
    g.setColour(theme::kModeVisual);
    g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
    g.drawText(scopeLabel, promptBar.getRight() - 206, promptBar.getY() + 7, 108, 20,
               juce::Justification::centred);
    g.setColour(theme::kTextMuted);
    g.drawText(countLabel, promptBar.getRight() - 94, promptBar.getY() + 7, 84, 20,
               juce::Justification::centredRight);

    // Split divider & body
    auto body = juce::Rectangle<int>(modal.getX(), promptBar.getBottom(), modal.getWidth(), modal.getHeight() - 32 - 34 - 44);
    const int leftW = static_cast<int>(body.getWidth() * 0.58f);
    auto leftCol = body.withWidth(leftW);
    auto rightCol = body.withTrimmedLeft(leftW);

    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(leftCol.getRight()), static_cast<float>(body.getY()),
               static_cast<float>(leftCol.getRight()), static_cast<float>(body.getBottom()), 1.0f);

    if (mode_ == SamplePickerMode::Tree)
    {
        auto crumb = leftCol.removeFromTop(24);
        g.setColour(juce::Colour(0xff1a1d28));
        g.fillRect(crumb);
        g.setColour(theme::kAccent);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(juce::String(treeDir_), crumb.reduced(10, 0), juce::Justification::centredLeft, true);
    }

    // Left results list
    if (rows_.empty())
    {
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(12.0f));
        const juce::String emptyMsg = (mode_ == SamplePickerMode::Fuzzy && roots_.empty())
            ? "No sample roots yet. Press Ctrl-b or Ctrl-o OS Dialog."
            : "No matches";
        g.drawText(emptyMsg, hr.listArea.reduced(8), juce::Justification::topLeft);
    }
    else
    {
        const int startIdx = std::clamp(scrollOffset_, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
        const int endIdx = std::min(static_cast<int>(rows_.size()), startIdx + hr.visibleRows);
        const juce::Font rowFont(juce::FontOptions(11.5f));
        for (int i = startIdx; i < endIdx; ++i)
        {
            const auto& row = rows_[static_cast<std::size_t>(i)];
            const int visIdx = i - startIdx;
            const juce::Rectangle<int> rowRect(
                hr.listArea.getX(),
                hr.listArea.getY() + visIdx * hr.rowHeight,
                hr.listArea.getWidth(),
                hr.rowHeight - 2);

            const bool selected = (i == selectedIndex_);
            if (selected)
            {
                g.setColour(theme::kBorderFocused.withAlpha(0.28f));
                g.fillRoundedRectangle(rowRect.toFloat(), 4.0f);
                g.setColour(theme::kBorderFocused);
                g.drawRoundedRectangle(rowRect.toFloat(), 4.0f, 1.0f);
            }

            int x = rowRect.getX() + 6;
            if (selected)
            {
                g.setColour(theme::kCursorBorder);
                g.setFont(juce::FontOptions(11.0f).withStyle("Bold"));
                g.drawText(">", x, rowRect.getY(), 10, rowRect.getHeight(), juce::Justification::centredLeft);
            }
            x += 12;

            g.setColour(row.isDirectory ? theme::kModeCommand : theme::kModePalette);
            g.setFont(juce::FontOptions(9.5f).withStyle("Bold"));
            g.drawText(juce::String(row.extBadge), x, rowRect.getY(), 34, rowRect.getHeight(),
                       juce::Justification::centredLeft);
            x += 36;

            const int subW = row.subLabel.empty() ? 0 : 120;
            const int nameRight = rowRect.getRight() - subW - 6;

            // Match offsets are UTF-8 byte positions; render and highlight complete code points.
            g.setFont(rowFont);
            int cx = x;
            for (const auto& codePoint : ui_text::codePoints(row.displayName))
            {
                if (cx >= nameRight)
                    break;
                const juce::String ch(juce::String::charToString(codePoint.value));
                const int cw = std::max(5, static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(rowFont, ch))));
                const bool hl = ui_text::isCodePointHighlighted(row.matchPositions, codePoint.byteOffset,
                                                                codePoint.byteLength);
                g.setColour(hl ? theme::kModePalette : (row.isDirectory ? theme::kModeCommand : theme::kTextPrimary));
                g.drawText(ch, cx, rowRect.getY(), cw + 2, rowRect.getHeight(), juce::Justification::centredLeft);
                if (hl)
                    g.fillRect(cx, rowRect.getBottom() - 4, cw, 1);
                cx += cw;
            }

            if (!row.subLabel.empty())
            {
                g.setColour(theme::kTextMuted);
                g.setFont(juce::FontOptions(9.5f));
                g.drawText(juce::String(row.subLabel), nameRight, rowRect.getY(), subW, rowRect.getHeight(),
                           juce::Justification::centredRight, true);
            }
        }
    }

    // Roots bookmark bar
    auto rootsBar = juce::Rectangle<int>(leftCol.getX(), body.getBottom() - 28, leftCol.getWidth(), 28);
    g.setColour(juce::Colour(0xff1a1d28));
    g.fillRect(rootsBar);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(rootsBar.getX()), static_cast<float>(rootsBar.getY()),
               static_cast<float>(rootsBar.getRight()), static_cast<float>(rootsBar.getY()), 1.0f);

    for (const auto& [scopeIdx, rect] : hr.rootButtons)
    {
        const bool isActive = (scopeIdx == activeRootScope_);
        const juce::String label = (scopeIdx == 0)
            ? juce::String("[0] All")
            : ("[" + juce::String(scopeIdx) + "] " + juce::String(rootLeafLabel(roots_[static_cast<std::size_t>(scopeIdx - 1)])));
        drawPill(rect, label, isActive, theme::kModeVisual);
    }
    g.setColour(theme::kModePalette);
    g.setFont(juce::FontOptions(9.5f).withStyle("Bold"));
    g.drawText("Ctrl-b add root", hr.addRootBtn, juce::Justification::centredRight);

    // Right preview column
    auto preview = rightCol.reduced(10, 8);
    if (isDirMode)
    {
        auto previewHead = preview.removeFromTop(22);
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
        g.drawText("DIRECTORY INFO", previewHead, juce::Justification::centredLeft);

        preview.removeFromTop(6);
        auto drawMetaRow = [&](const juce::String& key, const juce::String& val) {
            auto r = preview.removeFromTop(20);
            g.setColour(theme::kTextMuted);
            g.setFont(juce::FontOptions(10.0f));
            g.drawText(key, r.removeFromLeft(88), juce::Justification::centredLeft);
            g.setColour(theme::kTextPrimary);
            g.drawText(val, r, juce::Justification::centredLeft, true);
        };
        drawMetaRow("Path", juce::String(treeDir_));
        drawMetaRow("Subfolders", juce::String(directoryInfo_.subdirCount));
        drawMetaRow("Audio Files", juce::String(directoryInfo_.audioFileCount));
        drawMetaRow("Plugin Entries", juce::String(directoryInfo_.pluginEntryCount));

        auto actionsBox = preview.removeFromBottom(84);
        g.setColour(theme::kBorderUnfocused);
        g.drawLine(static_cast<float>(actionsBox.getX()), static_cast<float>(actionsBox.getY()),
                   static_cast<float>(actionsBox.getRight()), static_cast<float>(actionsBox.getY()), 1.0f);
        actionsBox.removeFromTop(6);
        g.setFont(juce::FontOptions(10.0f));
        g.setColour(theme::kTextMuted);
        g.drawText("Enter on ./   Confirm current dir", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("Enter / l     Open highlighted subdir", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("Space / C-Ent Confirm highlighted dir", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("h / - / BS    Parent dir", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("Ctrl-o        Native OS folder dialog", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
    }
    else
    {
    auto previewHead = preview.removeFromTop(22);
    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
    g.drawText("PREVIEW", previewHead.getX(), previewHead.getY(), 80, previewHead.getHeight(),
               juce::Justification::centredLeft);
    drawPill(hr.auditionPill, autoAudition_ ? "AUDITION: ON" : "AUDITION: OFF",
             autoAudition_, autoAudition_ ? theme::kMeterLow : theme::kTextMuted);

    preview.removeFromTop(6);
    auto waveBox = preview.removeFromTop(92);
    g.setColour(theme::kBgWindow);
    g.fillRoundedRectangle(waveBox.toFloat(), 4.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawRoundedRectangle(waveBox.toFloat(), 4.0f, 1.0f);

    const int midY = waveBox.getCentreY();
    g.drawLine(static_cast<float>(waveBox.getX() + 4), static_cast<float>(midY),
               static_cast<float>(waveBox.getRight() - 4), static_cast<float>(midY), 1.0f);

    if (previewInfo_.has_value())
    {
        const auto innerWave = waveBox.reduced(6, 8);
        const int bins = SamplePreviewInfo::kWaveformBins;
        const float binW = static_cast<float>(innerWave.getWidth()) / static_cast<float>(bins);
        g.setColour(theme::kModePalette);
        for (int b = 0; b < bins; ++b)
        {
            const float peak = std::clamp(previewInfo_->waveformPeaks[static_cast<std::size_t>(b)], 0.0f, 1.0f);
            const float halfH = std::max(1.0f, peak * (static_cast<float>(innerWave.getHeight()) * 0.5f));
            const float bx = static_cast<float>(innerWave.getX()) + static_cast<float>(b) * binW;
            g.fillRect(bx, static_cast<float>(midY) - halfH, std::max(1.5f, binW - 1.0f), halfH * 2.0f);
        }

        if (auditionProgress_ >= 0.0f && auditionProgress_ <= 1.0f)
        {
            const float px = static_cast<float>(innerWave.getX())
                           + auditionProgress_ * static_cast<float>(innerWave.getWidth());
            g.setColour(theme::kCursorBorder);
            g.drawLine(px, static_cast<float>(waveBox.getY() + 2),
                       px, static_cast<float>(waveBox.getBottom() - 2), 1.5f);
        }

        preview.removeFromTop(10);
        auto drawMetaRow = [&](const juce::String& key, const juce::String& val) {
            auto r = preview.removeFromTop(18);
            g.setColour(theme::kTextMuted);
            g.setFont(juce::FontOptions(10.0f));
            g.drawText(key, r.removeFromLeft(62), juce::Justification::centredLeft);
            g.setColour(theme::kTextPrimary);
            g.drawText(val, r, juce::Justification::centredLeft, true);
        };
        drawMetaRow("File", juce::String(previewInfo_->fileName));
        drawMetaRow("Folder", juce::String(previewInfo_->folderPath));
        const std::string fmtText = formatSampleRate(previewInfo_->sampleRate)
            + " · " + std::to_string(previewInfo_->bitsPerSample) + "-bit"
            + " · " + (previewInfo_->numChannels > 1 ? "Stereo" : "Mono");
        const auto fmt = ui_text::fromUtf8(fmtText);
        drawMetaRow("Format", fmt);
        drawMetaRow("Length", juce::String(formatDuration(previewInfo_->durationSeconds))
            + " (" + juce::String(previewInfo_->numFrames) + " smps)");
        drawMetaRow("Peak", juce::String(formatPeakDb(previewInfo_->peakDbFs)));
    }
    else
    {
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(11.0f));
        g.drawText("Select an audio file to preview", waveBox, juce::Justification::centred);
    }

    auto actionsBox = preview.removeFromBottom(62);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(actionsBox.getX()), static_cast<float>(actionsBox.getY()),
               static_cast<float>(actionsBox.getRight()), static_cast<float>(actionsBox.getY()), 1.0f);
    actionsBox.removeFromTop(6);
    g.setFont(juce::FontOptions(10.0f));
    g.setColour(theme::kTextMuted);
    if (targetKind_ == SamplePickerTargetKind::Playlist)
    {
        g.drawText("Enter        Drop clip & close", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("Ctrl-Enter   Drop & next track (stay)", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("Shift-Enter  Drop on next track & close", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
    }
    else
    {
        g.drawText("Enter        Load into target & close", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("Ctrl-Enter   Load & stay open", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
        g.drawText("Shift-Enter  Load as new channel", actionsBox.removeFromTop(16), juce::Justification::centredLeft);
    }
    }

    // Footer bar
    auto footer = juce::Rectangle<int>(modal.getX(), modal.getBottom() - 44, modal.getWidth(), 44);
    g.setColour(theme::kBgHeader);
    g.fillRoundedRectangle(footer.toFloat(), 5.0f);
    g.setColour(theme::kBorderUnfocused);
    g.drawLine(static_cast<float>(footer.getX()), static_cast<float>(footer.getY()),
               static_cast<float>(footer.getRight()), static_cast<float>(footer.getY()), 1.0f);

    g.setColour(theme::kTextMuted);
    g.setFont(juce::FontOptions(10.0f));
    const std::string line1 = (mode_ == SamplePickerMode::Fuzzy)
        ? "C-j/k Up/Down nav · Tab Fuzzy/Tree · Space query · C-Space audition · C-a auto"
        : "j/k nav · l/Enter open · h/- parent · / filter · Space/C-Space audition · C-a auto";
    g.drawText(ui_text::fromUtf8(line1), footer.getX() + 10, footer.getY() + 4, footer.getWidth() - 20, 16,
               juce::Justification::centredLeft);
    g.drawText(ui_text::fromUtf8("C-0..9 root scope · C-b add root · C-o OS picker · C-v paste path · Esc close"),
               footer.getX() + 10, footer.getY() + 22, footer.getWidth() - 20, 16,
               juce::Justification::centredLeft);
}

void SamplePickerOverlay::mouseDown(const juce::MouseEvent& event)
{
    const HitRegions hr = computeLayout();
    const auto pos = event.getPosition();

    if (!hr.modal.contains(pos))
    {
        if (callbacks_.onClose)
            callbacks_.onClose();
        return;
    }
    if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
    {
        if (hr.selectDirBtn.contains(pos))
        {
            if (callbacks_.onConfirmCurrentDir)
                callbacks_.onConfirmCurrentDir();
            return;
        }
    }
    else
    {
        if (hr.fuzzyPill.contains(pos))
        {
            if (callbacks_.onSwitchMode)
                callbacks_.onSwitchMode(SamplePickerMode::Fuzzy);
            return;
        }
        if (hr.treePill.contains(pos))
        {
            if (callbacks_.onSwitchMode)
                callbacks_.onSwitchMode(SamplePickerMode::Tree);
            return;
        }
    }
    if (hr.osButton.contains(pos))
    {
        if (callbacks_.onOpenOsDialog)
            callbacks_.onOpenOsDialog();
        return;
    }
    if (hr.auditionPill.contains(pos))
    {
        if (callbacks_.onToggleAutoAudition)
            callbacks_.onToggleAutoAudition();
        return;
    }
    if (hr.addRootBtn.contains(pos))
    {
        if (callbacks_.onAddRoot)
            callbacks_.onAddRoot();
        return;
    }
    for (const auto& [scopeIdx, rect] : hr.rootButtons)
    {
        if (rect.contains(pos))
        {
            if (callbacks_.onSelectRootScope)
                callbacks_.onSelectRootScope(scopeIdx);
            return;
        }
    }
    if (hr.listArea.contains(pos))
    {
        const int visRow = (pos.y - hr.listArea.getY()) / hr.rowHeight;
        const int rowIdx = scrollOffset_ + visRow;
        if (rowIdx >= 0 && rowIdx < static_cast<int>(rows_.size()) && callbacks_.onSelectRow)
            callbacks_.onSelectRow(rowIdx);
    }
}

void SamplePickerOverlay::mouseDoubleClick(const juce::MouseEvent& event)
{
    const HitRegions hr = computeLayout();
    const auto pos = event.getPosition();
    if (!hr.listArea.contains(pos))
        return;
    const int visRow = (pos.y - hr.listArea.getY()) / hr.rowHeight;
    const int rowIdx = scrollOffset_ + visRow;
    if (rowIdx >= 0 && rowIdx < static_cast<int>(rows_.size()) && callbacks_.onActivateRow)
        callbacks_.onActivateRow(rowIdx);
}

void SamplePickerOverlay::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    simulateWheelScroll(wheel.deltaY);
}

void SamplePickerOverlay::simulateWheelScroll(float deltaY)
{
    if (std::abs(deltaY) < 1e-4f || rows_.empty())
        return;
    const auto hr = computeLayout();
    const int deltaRows = (deltaY > 0.0f) ? -3 : 3;
    const int maxOffset = std::max(0, static_cast<int>(rows_.size()) - hr.visibleRows);
    scrollOffset_ = std::clamp(scrollOffset_ + deltaRows, 0, maxOffset);
    if (callbacks_.onScrollBy)
        callbacks_.onScrollBy(deltaRows, hr.visibleRows);
    repaint();
}

} // namespace leeos
