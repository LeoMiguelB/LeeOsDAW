#include "ui/BrowserPane.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace leeos
{

namespace
{

bool isAudioSampleExtension(const std::string& ext)
{
    std::string lower = ext;
    for (char& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower == ".wav" || lower == ".flac" || lower == ".aiff" || lower == ".aif" || lower == ".ogg";
}

} // namespace

BrowserPane::BrowserPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus)
    : dispatchCommand_(std::move(dispatchCommand))
    , onSyncFocus_(std::move(onSyncFocus))
{
    setWantsKeyboardFocus(false);
}

void BrowserPane::setSampleDirectory(const std::string& dir)
{
    if (dir == sampleDir_)
        return;
    sampleDir_ = dir;
    sampleItems_.clear();

    if (!sampleDir_.empty())
    {
        std::error_code ec;
        if (std::filesystem::is_directory(sampleDir_, ec))
        {
            for (const auto& entry : std::filesystem::directory_iterator(sampleDir_, ec))
            {
                if (!entry.is_regular_file(ec))
                    continue;
                const auto ext = entry.path().extension().string();
                if (!isAudioSampleExtension(ext))
                    continue;
                sampleItems_.push_back(BrowserItem{
                    false,
                    false,
                    entry.path().filename().string(),
                    entry.path().string()});
                if (sampleItems_.size() >= 256)
                    break;
            }
            std::sort(sampleItems_.begin(), sampleItems_.end(),
                      [](const BrowserItem& a, const BrowserItem& b) { return a.label < b.label; });
        }
    }

    rebuildItemList();
    repaint();
}

void BrowserPane::setPluginItems(std::vector<BrowserItem> plugins)
{
    pluginItems_ = std::move(plugins);
    rebuildItemList();
    repaint();
}

void BrowserPane::rebuildItemList()
{
    items_.clear();
    items_.reserve(sampleItems_.size() + pluginItems_.size());
    items_.insert(items_.end(), sampleItems_.begin(), sampleItems_.end());
    items_.insert(items_.end(), pluginItems_.begin(), pluginItems_.end());
}

void BrowserPane::updateViewState(const ProjectState& state, const ModalInputRouter& router)
{
    focused_ = (router.focusedPane() == FocusedPane::Browser);
    cursor_ = router.cursor();
    if (!state.browserDirectory().empty() && state.browserDirectory() != sampleDir_)
        setSampleDirectory(state.browserDirectory());
    else if (state.browserDirectory().empty() && !state.libraryRoots().empty()
             && state.libraryRoots().front() != sampleDir_)
        setSampleDirectory(state.libraryRoots().front());
    repaint();
}

void BrowserPane::activateItem(int index)
{
    if (index < 0 || index >= static_cast<int>(items_.size()) || !dispatchCommand_)
        return;

    const auto& item = items_[static_cast<std::size_t>(index)];
    if (!item.isPlugin)
    {
        dispatchCommand_(cmd::LoadSample{cursor_.channel, item.pathOrId});
    }
    else if (item.isInstrument)
    {
        dispatchCommand_(cmd::LoadInstrumentPlugin{cursor_.channel, item.pathOrId});
    }
    else
    {
        const CommandTarget target = (cursor_.mixerStrip == 0)
            ? CommandTarget{TargetKind::Master, 0}
            : CommandTarget{TargetKind::MixerInsert, cursor_.mixerStrip};
        dispatchCommand_(cmd::AppendFxPlugin{target, item.pathOrId});
    }
}

void BrowserPane::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll(theme::kBgPane);

    auto header = bounds.withHeight(kHeaderHeight);
    g.setColour(theme::kBgHeader);
    g.fillRect(header);
    g.setColour(focused_ ? theme::kBorderFocused : theme::kTextMuted);
    g.setFont(juce::FontOptions(12.5f).withStyle("Bold"));
    g.drawText("BROWSER (" + juce::String(static_cast<int>(items_.size())) + ")",
               header.reduced(8, 0),
               juce::Justification::centredLeft);

    auto listArea = bounds.withTrimmedTop(kHeaderHeight).reduced(4);
    if (items_.empty())
    {
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(11.5f));
        g.drawText("Use :browser <dir> or :scan",
                   listArea.reduced(4),
                   juce::Justification::topLeft);
    }
    else
    {
        const int maxRows = std::max(1, listArea.getHeight() / kRowHeight);
        for (int i = 0; i < static_cast<int>(items_.size()) && i < maxRows; ++i)
        {
            const auto& item = items_[static_cast<std::size_t>(i)];
            auto rowRect = juce::Rectangle<int>(listArea.getX(), listArea.getY() + i * kRowHeight,
                                                listArea.getWidth(), kRowHeight - 2);
            const bool selected = (i == cursor_.browserIndex);
            if (selected)
            {
                g.setColour(focused_ ? theme::kBorderFocused.withAlpha(0.35f) : theme::kBgControl);
                g.fillRoundedRectangle(rowRect.toFloat(), 3.0f);
            }

            g.setColour(item.isPlugin ? theme::kModePalette : theme::kTextPrimary);
            g.setFont(juce::FontOptions(11.5f));
            const juce::String prefix = item.isPlugin ? (item.isInstrument ? "[SYN] " : "[FX]  ") : "[WAV] ";
            g.drawText(prefix + juce::String(item.label), rowRect.reduced(6, 0), juce::Justification::centredLeft);
        }
    }

    g.setColour(focused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(bounds, focused_ ? 2 : 1);
}

void BrowserPane::mouseDown(const juce::MouseEvent& e)
{
    pressedRow_ = -1;
    didDrag_ = false;

    auto listArea = getLocalBounds().withTrimmedTop(kHeaderHeight).reduced(4);
    if (!listArea.contains(e.getPosition()))
        return;

    const int row = (e.y - listArea.getY()) / kRowHeight;
    if (row < 0 || row >= static_cast<int>(items_.size()))
        return;

    pressedRow_ = row;
    pressPos_ = e.getPosition();

    CursorPos next = cursor_;
    next.browserIndex = row;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Browser, next);
}

void BrowserPane::mouseDrag(const juce::MouseEvent& e)
{
    if (pressedRow_ < 0 || pressedRow_ >= static_cast<int>(items_.size()) || didDrag_)
        return;

    const auto& item = items_[static_cast<std::size_t>(pressedRow_)];
    if (item.isPlugin)
        return;

    if (e.getPosition().getDistanceFrom(pressPos_) < 4)
        return;

    didDrag_ = true;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
    {
        container->startDragging(juce::String("leeos_audio:") + juce::String(item.pathOrId), this);
    }
}

void BrowserPane::mouseUp(const juce::MouseEvent&)
{
    if (pressedRow_ >= 0 && !didDrag_)
        activateItem(pressedRow_);
    pressedRow_ = -1;
    didDrag_ = false;
}

} // namespace leeos
