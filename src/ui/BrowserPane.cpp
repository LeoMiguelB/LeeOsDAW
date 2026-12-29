#include "ui/BrowserPane.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>

namespace leeos
{

BrowserPane::BrowserPane(CommandCallback dispatchCommand, FocusSyncCallback onSyncFocus)
    : dispatchCommand_(std::move(dispatchCommand))
    , onSyncFocus_(std::move(onSyncFocus))
{
    setWantsKeyboardFocus(false);
}

int BrowserPane::visibleRowCount() const noexcept
{
    const int listH = std::max(0, getHeight() - kHeaderHeight - 8);
    return std::max(1, listH / kRowHeight);
}

void BrowserPane::setSampleDirectory(const std::string& dir)
{
    if (dir == model_.currentDirectory())
        return;
    model_.setDirectory(dir);
    repaint();
}

void BrowserPane::setLibraryRoots(const std::vector<std::string>& roots)
{
    model_.setLibraryRoots(roots);
    repaint();
}

void BrowserPane::setPluginItems(std::vector<BrowserItem> plugins)
{
    model_.setPluginItems(std::move(plugins));
    repaint();
}

void BrowserPane::updateViewState(const ProjectState& state, const ModalInputRouter& router)
{
    focused_ = (router.focusedPane() == FocusedPane::Browser);
    cursor_ = router.cursor();
    model_.setLibraryRoots(state.libraryRoots());

    if (!state.browserDirectory().empty() && state.browserDirectory() != model_.currentDirectory())
        model_.setDirectory(state.browserDirectory());
    else if (model_.currentDirectory().empty() && !state.libraryRoots().empty())
        model_.setDirectory(state.libraryRoots().front());

    model_.ensureVisible(cursor_.browserIndex, visibleRowCount());
    repaint();
}

void BrowserPane::syncCursorToDirectory()
{
    CursorPos next = cursor_;
    next.browserIndex = 0;
    cursor_ = next;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Browser, next);
    repaint();
}

void BrowserPane::auditionItem(int index)
{
    if (!dispatchCommand_)
        return;
    const BrowserAction action = model_.auditionIndex(index);
    if (action.kind == BrowserActionKind::AuditionAudio)
        dispatchCommand_(cmd::AuditionSample{action.pathOrId});
}

void BrowserPane::activateItem(int index)
{
    const BrowserAction action = model_.activateIndex(index);
    if (action.kind == BrowserActionKind::ChangedDirectory)
    {
        syncCursorToDirectory();
        return;
    }

    if (!dispatchCommand_)
        return;

    if (action.kind == BrowserActionKind::LoadAudio)
        dispatchCommand_(cmd::LoadSample{cursor_.channel, action.pathOrId});
    else if (action.kind == BrowserActionKind::LoadInstrument)
        dispatchCommand_(cmd::LoadInstrumentPlugin{cursor_.channel, action.pathOrId});
    else if (action.kind == BrowserActionKind::AppendFx)
    {
        const CommandTarget target = (cursor_.mixerStrip == 0)
            ? CommandTarget{TargetKind::Master, 0}
            : CommandTarget{TargetKind::MixerInsert, cursor_.mixerStrip};
        dispatchCommand_(cmd::AppendFxPlugin{target, action.pathOrId});
    }
}

bool BrowserPane::descendIfDirectory(int index)
{
    const auto* item = model_.itemAt(index);
    if (item == nullptr || (!item->isDirectory && !item->isLibraryRoot))
        return false;
    const BrowserAction action = model_.activateIndex(index);
    if (action.kind == BrowserActionKind::ChangedDirectory)
    {
        syncCursorToDirectory();
        return true;
    }
    return false;
}

bool BrowserPane::ascendToParent()
{
    if (!model_.ascendToParent())
        return false;
    syncCursorToDirectory();
    return true;
}

void BrowserPane::simulateRowSingleClick(int row)
{
    if (row < 0 || row >= model_.itemCount())
        return;
    CursorPos next = cursor_;
    next.browserIndex = row;
    cursor_ = next;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Browser, next);
    auditionItem(row);
    repaint();
}

void BrowserPane::simulateRowDoubleClick(int row)
{
    if (row < 0 || row >= model_.itemCount())
        return;
    CursorPos next = cursor_;
    next.browserIndex = row;
    cursor_ = next;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Browser, next);
    activateItem(row);
    repaint();
}

void BrowserPane::simulateWheelScroll(float deltaY)
{
    if (std::abs(deltaY) < 1e-4f)
        return;
    const int deltaRows = (deltaY > 0.0f) ? -2 : 2;
    model_.scrollBy(deltaRows, visibleRowCount());
    repaint();
}

juce::Rectangle<int> BrowserPane::pathsButtonBounds() const noexcept
{
    return juce::Rectangle<int>(std::max(0, getWidth() - 56), 4, 50, kHeaderHeight - 8);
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
    g.drawText("BROWSER (" + juce::String(model_.itemCount()) + ")",
               header.reduced(8, 0).withTrimmedRight(56),
               juce::Justification::centredLeft);

    const auto pathsBtn = pathsButtonBounds();
    g.setColour(theme::kBgControl);
    g.fillRoundedRectangle(pathsBtn.toFloat(), 3.0f);
    g.setColour(theme::kAccent);
    g.drawRoundedRectangle(pathsBtn.toFloat(), 3.0f, 1.0f);
    g.setColour(theme::kAccent);
    g.setFont(juce::FontOptions(10.0f).withStyle("Bold"));
    g.drawText("Paths", pathsBtn, juce::Justification::centred);

    auto listArea = bounds.withTrimmedTop(kHeaderHeight).reduced(4);
    const auto& items = model_.items();
    if (items.empty())
    {
        g.setColour(theme::kTextMuted);
        g.setFont(juce::FontOptions(11.5f));
        g.drawText("Use :browser <dir>, :roots add, or :scan",
                   listArea.reduced(4),
                   juce::Justification::topLeft);
    }
    else
    {
        const int maxRows = visibleRowCount();
        const int startIdx = std::clamp(model_.scrollOffset(), 0, std::max(0, static_cast<int>(items.size()) - 1));
        for (int vis = 0; vis < maxRows && (startIdx + vis) < static_cast<int>(items.size()); ++vis)
        {
            const int i = startIdx + vis;
            const auto& item = items[static_cast<std::size_t>(i)];
            auto rowRect = juce::Rectangle<int>(listArea.getX(), listArea.getY() + vis * kRowHeight,
                                                listArea.getWidth(), kRowHeight - 2);
            const bool selected = (i == cursor_.browserIndex);
            if (selected)
            {
                g.setColour(focused_ ? theme::kBorderFocused.withAlpha(0.35f) : theme::kBgControl);
                g.fillRoundedRectangle(rowRect.toFloat(), 3.0f);
            }

            juce::Colour textCol = theme::kTextPrimary;
            juce::String prefix = "[WAV] ";
            if (item.isLibraryRoot)
            {
                textCol = theme::kModeVisual;
                prefix = "";
            }
            else if (item.isDirectory)
            {
                textCol = theme::kModeCommand;
                prefix = "[DIR] ";
            }
            else if (item.isPlugin)
            {
                textCol = theme::kModePalette;
                prefix = item.isInstrument ? "[SYN] " : "[FX]  ";
            }

            g.setColour(textCol);
            g.setFont(juce::FontOptions(11.5f));
            g.drawText(prefix + juce::String(item.label), rowRect.reduced(6, 0),
                       juce::Justification::centredLeft, true);
        }
    }

    g.setColour(focused_ ? theme::kBorderFocused : theme::kBorderUnfocused);
    g.drawRect(bounds, focused_ ? 2 : 1);
}

void BrowserPane::mouseDown(const juce::MouseEvent& e)
{
    pressedRow_ = -1;
    didDrag_ = false;

    if (pathsButtonBounds().contains(e.getPosition()))
    {
        if (dispatchCommand_)
            dispatchCommand_(cmd::OpenPathsManager{1});
        return;
    }

    auto listArea = getLocalBounds().withTrimmedTop(kHeaderHeight).reduced(4);
    if (!listArea.contains(e.getPosition()))
        return;

    const int row = model_.scrollOffset() + (e.y - listArea.getY()) / kRowHeight;
    if (row < 0 || row >= model_.itemCount())
        return;

    pressedRow_ = row;
    pressPos_ = e.getPosition();

    CursorPos next = cursor_;
    next.browserIndex = row;
    cursor_ = next;
    if (onSyncFocus_)
        onSyncFocus_(FocusedPane::Browser, next);
}

void BrowserPane::mouseDrag(const juce::MouseEvent& e)
{
    if (pressedRow_ < 0 || pressedRow_ >= model_.itemCount() || didDrag_)
        return;

    const auto* item = model_.itemAt(pressedRow_);
    if (item == nullptr || item->isPlugin || item->isDirectory)
        return;

    if (e.getPosition().getDistanceFrom(pressPos_) < 4)
        return;

    didDrag_ = true;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
    {
        container->startDragging(juce::String("leeos_audio:") + juce::String(item->pathOrId), this);
    }
}

void BrowserPane::mouseUp(const juce::MouseEvent&)
{
    if (pressedRow_ >= 0 && !didDrag_)
        auditionItem(pressedRow_);
    pressedRow_ = -1;
    didDrag_ = false;
}

void BrowserPane::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto listArea = getLocalBounds().withTrimmedTop(kHeaderHeight).reduced(4);
    if (!listArea.contains(e.getPosition()))
        return;

    const int row = model_.scrollOffset() + (e.y - listArea.getY()) / kRowHeight;
    if (row < 0 || row >= model_.itemCount())
        return;

    simulateRowDoubleClick(row);
}

void BrowserPane::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    simulateWheelScroll(wheel.deltaY);
}

} // namespace leeos
