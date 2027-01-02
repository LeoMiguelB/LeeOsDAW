#include "engine/Logger.h"
#include "ui/WorkspaceComponent.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cstdlib>
#include <variant>

namespace leeos
{

class WorkspaceComponent::WorkspaceMouseFocusListener final : public juce::MouseListener
{
public:
    explicit WorkspaceMouseFocusListener(WorkspaceComponent& workspace)
        : workspace_(workspace)
    {
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        workspace_.grabKeyboardFocus();
    }

private:
    WorkspaceComponent& workspace_;
};

WorkspaceComponent::WorkspaceComponent(AudioEngine& engine,
                                       ProjectState& state,
                                       DeviceController* deviceController,
                                       PluginCatalog* pluginCatalog)
    : engine_(engine)
    , state_(state)
    , deviceController_(deviceController)
    , pluginCatalog_(pluginCatalog)
    , transportBar_([this](const ProjectCommand& cmd) { dispatchCommand(cmd); })
    , browserPane_(
          [this](const ProjectCommand& cmd) { dispatchCommand(cmd); },
          [this](FocusedPane pane, CursorPos cursor) { syncFocusFromMouse(pane, cursor); })
    , channelRackPane_(
          [this](const ProjectCommand& cmd) { dispatchCommand(cmd); },
          [this](FocusedPane pane, CursorPos cursor) { syncFocusFromMouse(pane, cursor); })
    , pianoRollPane_(
          [this](const ProjectCommand& cmd) { dispatchCommand(cmd); },
          [this](FocusedPane pane, CursorPos cursor) { syncFocusFromMouse(pane, cursor); })
    , playlistPane_(
          [this](const ProjectCommand& cmd) { dispatchCommand(cmd); },
          [this](FocusedPane pane, CursorPos cursor) { syncFocusFromMouse(pane, cursor); })
    , mixerPane_(
          [this](const ProjectCommand& cmd) { dispatchCommand(cmd); },
          [this](FocusedPane pane, CursorPos cursor) { syncFocusFromMouse(pane, cursor); })
    , fuzzyPalette_([this](const FuzzyEntry& entry) { executeFuzzyEntry(entry); })
    , samplePickerOverlay_(SamplePickerOverlay::Callbacks{
          [this](SamplePickerMode mode) {
              samplePickerModel_.setMode(mode);
              triggerSamplePickerPreview(false);
              refreshViews();
          },
          [this]() { launchOsAudioFileDialog(samplePickerModel_.targetChannel()); },
          [this]() {
              samplePickerModel_.setAutoAudition(!samplePickerModel_.autoAudition());
              refreshViews();
          },
          [this](int scope) {
              samplePickerModel_.setRootScope(scope);
              triggerSamplePickerPreview(false);
              refreshViews();
          },
          [this]() { launchOsFolderDialog(); },
          [this]() {
              handleSamplePickerResult(samplePickerModel_.confirmCurrentDirectory());
              refreshViews();
          },
          [this](int rowIdx) {
              samplePickerModel_.selectRow(rowIdx);
              triggerSamplePickerPreview(false);
              refreshViews();
          },
          [this](int rowIdx) {
              handleSamplePickerResult(samplePickerModel_.activateRow(rowIdx, false, false));
              refreshViews();
          },
          [this](int deltaRows, int visibleRows) {
              samplePickerModel_.scrollBy(deltaRows, visibleRows);
              refreshViews();
          },
          [this]() {
              closeSamplePickerModal(true);
              refreshViews();
          }})
    , exportProgressOverlay_(ExportProgressOverlay::Callbacks{
          [this]() { state_.cancelExport(); }
      })
    , pathsManagerOverlay_(PathsManagerOverlay::Callbacks{
          [this](PathsManagerTab tab) {
              state_.pathsManager().setActiveTab(tab);
              refreshViews();
          },
          [this](int rowIdx) {
              state_.pathsManager().setSelectedRow(rowIdx);
              refreshViews();
          },
          [this](int rowIdx) {
              state_.pathsManager().setSelectedRow(rowIdx);
              KeyInput ent;
              ent.isEnter = true;
              const int blCount = pluginCatalog_ ? static_cast<int>(pluginCatalog_->blacklist().size()) : 0;
              handlePathsManagerResult(state_.pathsManager().handleKey(ent, blCount));
              refreshViews();
          },
          [this](int rowIdx) {
              const auto act = state_.pathsManager().togglePluginPath(rowIdx);
              state_.applyCommand(cmd::ShowStatusMessage{act.message, !act.ok});
              refreshViews();
          },
          [this]() {
              const auto tab = state_.pathsManager().activeTab();
              if (tab == PathsManagerTab::PluginPaths)
                  openDirectoryPickerModal(DirectoryPickPurpose::AddPluginPath, {}, true);
              else if (tab == PathsManagerTab::SampleRoots)
                  openDirectoryPickerModal(DirectoryPickPurpose::AddSampleRoot, {}, true);
              else
                  openDirectoryPickerModal(
                      state_.pathsManager().selectedRow() == 0
                          ? DirectoryPickPurpose::SetRecordingsDir
                          : DirectoryPickPurpose::SetExportDir,
                      {}, true);
              refreshViews();
          },
          [this]() {
              KeyInput del;
              del.ch = 'd';
              const int blCount = pluginCatalog_ ? static_cast<int>(pluginCatalog_->blacklist().size()) : 0;
              handlePathsManagerResult(state_.pathsManager().handleKey(del, blCount));
              refreshViews();
          },
          [this]() {
              dispatchCommand(cmd::ScanPlugins{});
              refreshViews();
          },
          [this]() {
              state_.sampleLibraryIndex().rebuildAsync(state_.libraryRoots());
              refreshViews();
          },
          [this]() {
              state_.pathsManager().setShowingBlacklist(!state_.pathsManager().showingBlacklist());
              refreshViews();
          },
          [this]() {
              dispatchCommand(cmd::ClearPluginBlacklist{});
              state_.pathsManager().setShowingBlacklist(false);
              refreshViews();
          },
          [this](int deltaRows, int visibleRows) {
              const int blCount = pluginCatalog_ ? static_cast<int>(pluginCatalog_->blacklist().size()) : 0;
              state_.pathsManager().scrollBy(deltaRows, visibleRows, blCount);
              refreshViews();
          },
          [this]() {
              closePathsManagerModal();
              refreshViews();
          }})
    , helpOverlay_(HelpOverlay::Callbacks{
          [this]() {
              closeHelpModal();
              refreshViews();
          },
          [this](int deltaLines, int visibleLines) {
              helpModel_.scrollBy(deltaLines, visibleLines);
              refreshViews();
          }})
    , exitConfirmOverlay_(ExitConfirmOverlay::Callbacks{
          [this](ExitConfirmAction action) {
              handleExitConfirmAction(action);
              refreshViews();
          }})
    , clipboardReader_([]() { return juce::SystemClipboard::getTextFromClipboard().toStdString(); })
    , fileDialogBackend_(std::make_unique<JuceFileDialogBackend>())
{
    setWantsKeyboardFocus(true);

    addAndMakeVisible(transportBar_);
    addChildComponent(browserPane_);
    addAndMakeVisible(channelRackPane_);
    addChildComponent(pianoRollPane_);
    addChildComponent(playlistPane_);
    addAndMakeVisible(mixerPane_);
    addAndMakeVisible(statuslineBar_);
    addChildComponent(fuzzyPalette_);
    addChildComponent(samplePickerOverlay_);
    addChildComponent(pathsManagerOverlay_);
    addChildComponent(exportProgressOverlay_);
    addChildComponent(helpOverlay_);
    addChildComponent(exitConfirmOverlay_);
    mouseFocusListener_ = std::make_unique<WorkspaceMouseFocusListener>(*this);
    addMouseListener(mouseFocusListener_.get(), true);

    state_.setOpenEditorCallback([this](IPluginNode* plugin, const std::string& title) {
        openPluginEditorWindow(plugin, title);
    });
    state_.setCloseEditorCallback([this](IPluginNode* plugin) {
        closePluginEditorWindow(plugin);
    });
    state_.setExternalEditorClosedCallback([this](IPluginNode* plugin) {
        if (plugin != nullptr && plugin == activeExternalEditorPlugin_)
            activeExternalEditorPlugin_ = nullptr;
        router_.closeFuzzyPalette();
        grabKeyboardFocus();
        refreshViews();
    });
    state_.setEditorAttachedChangedCallback([this](bool attached) {
        applyPluginEditorAttached(attached);
    });

    transportBar_.setOnRequestPatternRename([this]() {
        router_.openCommandBarWithText("patrename ");
        refreshViews();
    });

    channelRackPane_.setOnAuditionChannel([this](int ch) {
        scheduleAuditionNote(ch, 60, 0.9f);
    });
    channelRackPane_.setOnRequestRename([this](int ch) {
        router_.openCommandBarWithText("rename " + std::to_string(ch + 1) + " ");
        refreshViews();
    });

    pianoRollPane_.setAuditionCallback([this](int ch, int midiNote, float vel) {
        scheduleAuditionNote(ch, midiNote, vel);
    });

    // Help content: embedded src/ui/help_pages/*.md (single source of truth).
    // Loaded into the pure model only; no window is created in the ctor.
    helpModel_.setEmbeddedPages();

    refreshViews();

    startTimerHz(30);
}

WorkspaceComponent::~WorkspaceComponent()
{
    stopTimer();
    const auto removeMouseListenerRecursively = [this](auto&& self, juce::Component& component) -> void {
        component.removeMouseListener(mouseFocusListener_.get());
        for (int i = 0; i < component.getNumChildComponents(); ++i)
            self(self, *component.getChildComponent(i));
    };
    removeMouseListenerRecursively(removeMouseListenerRecursively, *this);
    mouseFocusListener_.reset();
    closePluginEditorWindow(nullptr);
    state_.setEditorAttachedChangedCallback(nullptr);
    state_.setExternalEditorClosedCallback(nullptr);
    state_.setCloseEditorCallback(nullptr);
    state_.setOpenEditorCallback(nullptr);
}

void WorkspaceComponent::resized()
{
    auto area = getLocalBounds();
    transportBar_.setBounds(area.removeFromTop(40));
    statuslineBar_.setBounds(area.removeFromBottom(28));

    const bool showBr = state_.browserVisible();
    const bool showPr = state_.pianoRollVisible();
    const bool showPl = state_.playlistVisible();

    lastPaneRects_ = paneLayout_.computeRects(
        area.getX(), area.getY(), area.getWidth(), area.getHeight(), showBr, showPr, showPl);

    browserPane_.setVisible(showBr);
    if (showBr)
        browserPane_.setBounds(lastPaneRects_.browser.x, lastPaneRects_.browser.y,
                               lastPaneRects_.browser.w, lastPaneRects_.browser.h);

    channelRackPane_.setBounds(lastPaneRects_.channelRack.x, lastPaneRects_.channelRack.y,
                               lastPaneRects_.channelRack.w, lastPaneRects_.channelRack.h);

    pianoRollPane_.setVisible(showPr);
    if (showPr)
        pianoRollPane_.setBounds(lastPaneRects_.pianoRoll.x, lastPaneRects_.pianoRoll.y,
                                 lastPaneRects_.pianoRoll.w, lastPaneRects_.pianoRoll.h);

    playlistPane_.setVisible(showPl);
    if (showPl)
        playlistPane_.setBounds(lastPaneRects_.playlist.x, lastPaneRects_.playlist.y,
                                lastPaneRects_.playlist.w, lastPaneRects_.playlist.h);

    mixerPane_.setBounds(lastPaneRects_.mixer.x, lastPaneRects_.mixer.y,
                         lastPaneRects_.mixer.w, lastPaneRects_.mixer.h);

    const int palW = std::min(560, std::max(300, getWidth() - 80));
    const int palH = std::min(320, std::max(180, getHeight() - 120));
    fuzzyPalette_.setBounds((getWidth() - palW) / 2, (getHeight() - palH) / 2, palW, palH);
    fuzzyPalette_.toFront(false);

    samplePickerOverlay_.setBounds(getLocalBounds());
    samplePickerOverlay_.toFront(false);
    pathsManagerOverlay_.setBounds(getLocalBounds());
    pathsManagerOverlay_.toFront(false);
    exportProgressOverlay_.setBounds(getLocalBounds());
    exportProgressOverlay_.toFront(false);
    helpOverlay_.setBounds(getLocalBounds());
    helpOverlay_.toFront(false);
    exitConfirmOverlay_.setBounds(getLocalBounds());
    exitConfirmOverlay_.toFront(false);
    if (router_.mode() == InputMode::Help)
        syncHelpOverlayLayout();

    notifyHostWindowMovedOrResized();
}

void WorkspaceComponent::paint(juce::Graphics& g)
{
    g.fillAll(theme::kBgWindow);

    const auto drawHandle = [&](const LayoutRect& lr, bool vertical)
    {
        if (lr.empty())
            return;
        g.setColour(theme::kBorderUnfocused);
        if (vertical)
            g.fillRect(lr.x + lr.w / 2, lr.y, 1, lr.h);
        else
            g.fillRect(lr.x, lr.y + lr.h / 2, lr.w, 1);
    };

    drawHandle(lastPaneRects_.browserSplitter, true);
    drawHandle(lastPaneRects_.centerMixerSplitter, true);
    drawHandle(lastPaneRects_.rackBelowSplitter, false);
    drawHandle(lastPaneRects_.pianoRollBelowSplitter, false);
}

void WorkspaceComponent::mouseMove(const juce::MouseEvent& event)
{
    const PaneSplitterId id = paneLayout_.hitTestSplitter(event.x, event.y, lastPaneRects_);
    if (id == PaneSplitterId::BrowserRight || id == PaneSplitterId::CenterMixer)
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    else if (id == PaneSplitterId::RackBelow || id == PaneSplitterId::PianoRollBelow)
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

void WorkspaceComponent::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    activeSplitter_ = paneLayout_.hitTestSplitter(event.x, event.y, lastPaneRects_);
}

void WorkspaceComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (activeSplitter_ == PaneSplitterId::None)
        return;
    simulateSplitterDrag(activeSplitter_, event.x, event.y);
}

void WorkspaceComponent::mouseUp(const juce::MouseEvent&)
{
    activeSplitter_ = PaneSplitterId::None;
}

bool WorkspaceComponent::keyPressed(const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    const bool isCtrl = key.getModifiers().isCtrlDown();
    const bool isShift = key.getModifiers().isShiftDown();

    if (state_.isExporting())
    {
        if (code == juce::KeyPress::escapeKey)
            state_.cancelExport();
        return true;
    }

    const bool isPaste = (isCtrl && (code == 'V' || code == 'v'))
                      || (isShift && code == juce::KeyPress::insertKey);
    if (isPaste && (router_.mode() == InputMode::CommandBar
                    || router_.mode() == InputMode::FuzzyPalette
                    || router_.mode() == InputMode::SamplePicker))
    {
        handlePasteText(clipboardReader_ ? clipboardReader_() : std::string{});
        return true;
    }

    if (router_.mode() == InputMode::FuzzyPalette)
    {
        if (code == juce::KeyPress::downKey || (isCtrl && (code == 'N' || code == 'n')))
        {
            fuzzyPalette_.moveSelection(1);
            return true;
        }
        if (code == juce::KeyPress::upKey || (isCtrl && (code == 'P' || code == 'p')))
        {
            fuzzyPalette_.moveSelection(-1);
            return true;
        }
        if (code == juce::KeyPress::returnKey)
        {
            activateFuzzyPaletteSelection();
            return true;
        }
    }

    KeyInput input;
    input.ctrl = isCtrl;
    input.shift = isShift;
    input.alt = key.getModifiers().isAltDown();

    if (code == juce::KeyPress::escapeKey)
        input.isEscape = true;
    else if (code == juce::KeyPress::returnKey)
        input.isEnter = true;
    else if (code == juce::KeyPress::backspaceKey)
        input.isBackspace = true;
    else if (code == juce::KeyPress::spaceKey)
    {
        input.isSpace = true;
        input.ch = ' ';
    }
    else if (code == juce::KeyPress::tabKey)
        input.isTab = true;
    else if (code == juce::KeyPress::upKey)
        input.isUp = true;
    else if (code == juce::KeyPress::downKey)
        input.isDown = true;
    else if (code == juce::KeyPress::leftKey)
        input.isLeft = true;
    else if (code == juce::KeyPress::rightKey)
        input.isRight = true;
    else if (code == juce::KeyPress::F1Key)
        input.isFunction1 = true;
    else if (input.ctrl && (code >= 'A' && code <= 'Z'))
        input.ch = static_cast<char>(code - 'A' + 'a');
    else if (input.ctrl && (code >= 'a' && code <= 'z'))
        input.ch = static_cast<char>(code);
    else if (input.ctrl && (code >= '0' && code <= '9'))
        input.ch = static_cast<char>(code);
    else
    {
        const auto textChar = key.getTextCharacter();
        if (textChar >= 32 && textChar < 127)
            input.ch = static_cast<char>(textChar);
        else if (code >= 32 && code < 127)
            input.ch = static_cast<char>(code);
    }

    if (router_.mode() == InputMode::PlayQwerty
        && !input.ctrl && !input.alt
        && !input.isEscape && !input.isSpace && !input.isTab
        && !input.isLeft && !input.isRight && !input.isUp && !input.isDown
        && input.ch != 0
        && router_.qwertyConfig().mapKeyToMidiNote(input.ch) >= 0)
    {
        if (!heldKeys_.onKeyDown(code, input.ch))
            return true; // Suppress OS key auto-repeat NoteOn
    }

    handleKeyInput(input);
    return true;
}

bool WorkspaceComponent::keyStateChanged(bool)
{
    if (router_.mode() != InputMode::PlayQwerty)
        return false;

    const auto released = heldKeys_.pollReleased([](int keyCode) {
        return juce::KeyPress::isKeyCurrentlyDown(keyCode);
    });
    for (const auto& entry : released)
    {
        KeyInput up;
        up.ch = entry.second;
        up.isKeyUp = true;
        handleKeyInput(up);
    }
    return !released.empty();
}

void WorkspaceComponent::focusLost(FocusChangeType)
{
    state_.commitUndoTransaction();
    if (router_.mode() == InputMode::PlayQwerty)
    {
        heldKeys_.clear();
        dispatchCommand(cmd::AllNotesOff{});
    }
}

void WorkspaceComponent::handlePasteText(std::string_view rawText)
{
    if (router_.mode() == InputMode::SamplePicker)
    {
        handleSamplePickerResult(samplePickerModel_.applyPaste(rawText));
        refreshViews();
        return;
    }

    router_.pasteText(rawText);
    if (router_.mode() == InputMode::FuzzyPalette)
    {
        fuzzyPalette_.setQuery(router_.fuzzyQuery());
        fuzzyPalette_.setVisible(true);
        fuzzyPalette_.toFront(false);
    }
    refreshViews();
}

void WorkspaceComponent::handleKeyInput(const KeyInput& key)
{
    if (router_.mode() == InputMode::ExitConfirm)
    {
        handleExitConfirmAction(exitConfirmModel_.handleKey(key));
        refreshViews();
        return;
    }

    // F1 toggles the in-DAW help overlay from any mode.
    if (key.isFunction1)
    {
        if (state_.isExporting())
    {
        exportProgressOverlay_.setViewData(state_.exportSnapshot());
        exportProgressOverlay_.setVisible(true);
        exportProgressOverlay_.toFront(false);
    }
    else
    {
        exportProgressOverlay_.setVisible(false);
    }

    if (router_.mode() == InputMode::Help)
            closeHelpModal();
        else
            openHelpModal(0);
        refreshViews();
        return;
    }

    if (state_.isExporting())
    {
        exportProgressOverlay_.setViewData(state_.exportSnapshot());
        exportProgressOverlay_.setVisible(true);
        exportProgressOverlay_.toFront(false);
    }
    else
    {
        exportProgressOverlay_.setVisible(false);
    }

    if (router_.mode() == InputMode::Help)
    {
        const auto res = helpModel_.handleKey(key, helpOverlay_.visibleLines());
        if (res.closeModal)
            closeHelpModal();
        refreshViews();
        return;
    }

    if (router_.mode() == InputMode::PathsManager)
    {
        const int blCount = pluginCatalog_ ? static_cast<int>(pluginCatalog_->blacklist().size()) : 0;
        handlePathsManagerResult(state_.pathsManager().handleKey(key, blCount));
        refreshViews();
        return;
    }

    if (router_.mode() == InputMode::SamplePicker)
    {
        if (key.ctrl && (key.ch == 'v' || key.ch == 'V'))
        {
            handlePasteText(clipboardReader_ ? clipboardReader_() : std::string{});
            return;
        }
        handleSamplePickerResult(samplePickerModel_.handleKey(key));
        refreshViews();
        return;
    }

    if ((router_.mode() == InputMode::CommandBar || router_.mode() == InputMode::FuzzyPalette)
        && key.ctrl && (key.ch == 'v' || key.ch == 'V'))
    {
        handlePasteText(clipboardReader_ ? clipboardReader_() : std::string{});
        return;
    }

    if (router_.mode() == InputMode::FuzzyPalette)
    {
        if ((key.ctrl && (key.ch == 'n' || key.ch == 'N' || key.ch == 'j' || key.ch == 'J')) || key.isDown)
        {
            fuzzyPalette_.moveSelection(1);
            return;
        }
        if ((key.ctrl && (key.ch == 'p' || key.ch == 'P' || key.ch == 'k' || key.ch == 'K')) || key.isUp)
        {
            fuzzyPalette_.moveSelection(-1);
            return;
        }
        if (key.ctrl && (key.ch == 'd' || key.ch == 'D'))
        {
            fuzzyPalette_.pageSelection(1);
            return;
        }
        if (key.ctrl && (key.ch == 'u' || key.ch == 'U'))
        {
            fuzzyPalette_.pageSelection(-1);
            return;
        }
        if (key.isTab)
        {
            fuzzyPalette_.cycleTab(key.shift ? -1 : 1);
            return;
        }
        if (key.isEnter)
        {
            activateFuzzyPaletteSelection();
            return;
        }
    }

    if (router_.focusedPane() == FocusedPane::Browser && router_.mode() == InputMode::Normal
        && !router_.ctrlWPending() && !router_.gPrefixPending() && router_.bracketPrefix() == 0)
    {
        if (key.isEnter)
        {
            browserPane_.activateItem(router_.cursor().browserIndex);
            refreshViews();
            return;
        }
        if (key.isSpace && !key.ctrl)
        {
            const auto action = browserPane_.model().auditionIndex(router_.cursor().browserIndex);
            if (action.kind == BrowserActionKind::AuditionAudio)
            {
                browserPane_.auditionItem(router_.cursor().browserIndex);
                refreshViews();
                return;
            }
        }
        if (!key.ctrl && key.ch == 'l')
        {
            if (browserPane_.descendIfDirectory(router_.cursor().browserIndex))
            {
                refreshViews();
                return;
            }
        }
        if (!key.ctrl && (key.ch == 'h' || key.ch == '-' || key.isBackspace))
        {
            if (browserPane_.ascendToParent())
            {
                refreshViews();
                return;
            }
        }
    }

    const InputMode prevMode = router_.mode();
    const auto cmds = router_.handleKey(key, makeGridContext());
    if (prevMode == InputMode::PlayQwerty && router_.mode() != InputMode::PlayQwerty)
        heldKeys_.clear();
    state_.setFocusedCursorForReload(router_.cursor());
    for (const auto& cmd : cmds)
        dispatchCommand(cmd);

    if (router_.mode() == InputMode::FuzzyPalette)
    {
        if (state_.fuzzyPaletteRequested())
        {
            state_.clearFuzzyPaletteRequest();
            rebuildFuzzyEntries();
        }
        fuzzyPalette_.setQuery(router_.fuzzyQuery());
        fuzzyPalette_.setVisible(true);
        fuzzyPalette_.toFront(false);
    }
    else
    {
        fuzzyPalette_.setVisible(false);
    }

    if (auto pickReq = state_.consumeSamplePickerRequest())
    {
        openSamplePickerModal(pickReq->targetChannel, pickReq->forPlaylist, pickReq->playlistTrack, pickReq->playlistTick);
    }
    if (auto pmReq = state_.consumePathsManagerRequest())
    {
        openPathsManagerModal(pmReq->initialTab);
    }
    if (auto helpReq = state_.consumeHelpRequest())
    {
        openHelpModal(helpReq->pageIndex);
    }
    if (auto dirReq = state_.consumeDirectoryPickerRequest())
    {
        openDirectoryPickerModal(dirReq->purpose, dirReq->initialDir, false);
    }

    if (auto dlgReq = state_.consumeFileDialogRequest())
    {
        switch (dlgReq->kind)
        {
        case ProjectState::FileDialogRequest::Kind::OpenDirectory:
            launchOsFolderDialog();
            break;
        case ProjectState::FileDialogRequest::Kind::SaveProject:
            launchOsSaveProjectDialog();
            break;
        case ProjectState::FileDialogRequest::Kind::OpenProject:
            launchOsOpenProjectDialog();
            break;
        case ProjectState::FileDialogRequest::Kind::SaveExportWav:
            launchOsExportWavDialog(dlgReq->exportFormat);
            break;
        case ProjectState::FileDialogRequest::Kind::OpenAudio:
            if (dlgReq->pickDirectory)
                launchOsFolderDialog();
            else
                launchOsAudioFileDialog(dlgReq->targetChannel, dlgReq->forPlaylist, dlgReq->playlistTrack, dlgReq->playlistTick);
            break;
        }
    }

    refreshViews();
}

void WorkspaceComponent::dispatchCommand(const ProjectCommand& cmd)
{
    state_.setFocusedCursorForReload(router_.cursor());

    if (std::holds_alternative<cmd::TogglePlayQwerty>(cmd))
    {
        std::vector<ProjectCommand> followUps;
        router_.togglePlayQwerty(followUps);
        if (router_.mode() != InputMode::PlayQwerty)
            heldKeys_.clear();
        for (const auto& fc : followUps)
            dispatchCommand(fc);
        refreshViews();
        return;
    }

    if (const auto* qcfg = std::get_if<cmd::ConfigureQwertyPiano>(&cmd))
    {
        std::vector<ProjectCommand> followUps;
        router_.applyQwertyConfig(*qcfg, followUps);
        if (!followUps.empty())
            heldKeys_.clear();
        for (const auto& fc : followUps)
            dispatchCommand(fc);
        refreshViews();
        return;
    }

    if (const auto* resize = std::get_if<cmd::ResizePane>(&cmd))
    {
        paneLayout_.applyResize(resize->action, resize->pane, resize->count);
        resized();
        refreshViews();
        return;
    }

    if (const auto* zoom = std::get_if<cmd::ViewportZoom>(&cmd))
    {
        const auto cur = router_.cursor();
        if (zoom->pane == FocusedPane::Playlist)
            playlistPane_.applyViewportZoom(zoom->action, zoom->count, state_.playlist().songEndTick(), cur.playlistTrack, cur.playlistTick);
        else if (zoom->pane == FocusedPane::PianoRoll)
            pianoRollPane_.applyViewportZoom(zoom->action, zoom->count, cur.midiNote, cur.noteTick);
        refreshViews();
        return;
    }

    const bool prevPr = state_.pianoRollVisible();
    const bool prevBr = state_.browserVisible();
    const bool prevPl = state_.playlistVisible();

    state_.applyCommand(cmd);

    if (std::holds_alternative<cmd::AllNotesOff>(cmd))
        clearAuditions();
    else if (const auto* prToggle = std::get_if<cmd::TogglePianoRollNote>(&cmd))
    {
        if (prToggle->channel >= 0 && prToggle->channel < state_.channelCount()
            && state_.channels()[static_cast<std::size_t>(prToggle->channel)].pianoRoll.findNoteAt(prToggle->tick, prToggle->midiNote) != nullptr)
        {
            scheduleAuditionNote(prToggle->channel, prToggle->midiNote, prToggle->velocity);
        }
    }
    else if (const auto* tr = std::get_if<cmd::TransposePianoRollRange>(&cmd))
    {
        if (tr->channel >= 0 && tr->channel < state_.channelCount())
        {
            const int previewNote = std::clamp(router_.cursor().midiNote, 0, 127);
            scheduleAuditionNote(tr->channel, previewNote, 0.8f);
        }
    }

    if (const auto* snapCmd = std::get_if<cmd::SetGridSnap>(&cmd))
    {
        const FocusedPane targetPane = (snapCmd->targetPane == 1) ? FocusedPane::PianoRoll
                                     : (snapCmd->targetPane == 2) ? FocusedPane::Playlist
                                     : router_.focusedPane();
        const GridSnap newSnap = (targetPane == FocusedPane::Playlist)
            ? state_.playlistSnap()
            : state_.pianoRollSnap();
        router_.resnapCursorToGrid(targetPane, newSnap, makeGridContext());
    }

    if (std::holds_alternative<cmd::DeleteChannel>(cmd) || router_.cursor().channel >= state_.channelCount())
        router_.syncFocusAndCursor(router_.focusedPane(), router_.cursor(), makeGridContext());

    if (std::holds_alternative<cmd::OpenChannelPianoRoll>(cmd))
        router_.syncFocusAndCursor(FocusedPane::PianoRoll, router_.cursor(), makeGridContext());

    if (state_.pianoRollVisible() != prevPr || state_.browserVisible() != prevBr || state_.playlistVisible() != prevPl)
        resized();

    if (state_.exitConfirmationRequested())
    {
        openExitConfirmModal();
    }
    else if (state_.quitRequested())
    {
        state_.clearQuitRequest();
        if (onQuitRequested_)
            onQuitRequested_();
        else if (auto* app = juce::JUCEApplication::getInstance())
            app->quit();
    }

    if (auto pmReq = state_.consumePathsManagerRequest())
    {
        openPathsManagerModal(pmReq->initialTab);
    }
    if (auto helpReq = state_.consumeHelpRequest())
    {
        openHelpModal(helpReq->pageIndex);
    }
    if (auto dirReq = state_.consumeDirectoryPickerRequest())
    {
        openDirectoryPickerModal(dirReq->purpose, dirReq->initialDir, false);
    }

    if (auto dlgReq = state_.consumeFileDialogRequest())
    {
        switch (dlgReq->kind)
        {
        case ProjectState::FileDialogRequest::Kind::OpenDirectory:
            launchOsFolderDialog();
            break;
        case ProjectState::FileDialogRequest::Kind::SaveProject:
            launchOsSaveProjectDialog();
            break;
        case ProjectState::FileDialogRequest::Kind::OpenProject:
            launchOsOpenProjectDialog();
            break;
        case ProjectState::FileDialogRequest::Kind::SaveExportWav:
            launchOsExportWavDialog(dlgReq->exportFormat);
            break;
        case ProjectState::FileDialogRequest::Kind::OpenAudio:
            if (dlgReq->pickDirectory)
                launchOsFolderDialog();
            else
                launchOsAudioFileDialog(dlgReq->targetChannel, dlgReq->forPlaylist, dlgReq->playlistTrack, dlgReq->playlistTick);
            break;
        }
    }

    refreshViews();
}

void WorkspaceComponent::simulateStepClick(int channel, int step)
{
    channelRackPane_.simulateStepClick(channel, step);
}

void WorkspaceComponent::simulateFillSteps(int channel, int every, StepFillMode mode)
{
    channelRackPane_.simulateFillSteps(channel, every, mode);
}

void WorkspaceComponent::simulateMiniPreviewClick(int channel)
{
    channelRackPane_.simulateMiniPreviewClick(channel);
}

void WorkspaceComponent::simulateSplitterDrag(PaneSplitterId splitter, int x, int y)
{
    const auto area = getLocalBounds().withTrimmedTop(40).withTrimmedBottom(28);
    paneLayout_.dragSplitter(splitter,
                             x,
                             y,
                             area.getX(),
                             area.getY(),
                             area.getWidth(),
                             area.getHeight(),
                             state_.browserVisible(),
                             state_.pianoRollVisible(),
                             state_.playlistVisible());
    resized();
    repaint();
}

void WorkspaceComponent::simulateMixerFaderDrag(int stripIndex, float gainDb)
{
    mixerPane_.simulateFaderDrag(stripIndex, gainDb);
}

void WorkspaceComponent::simulatePianoRollClick(int64_t tick, int midiNote)
{
    pianoRollPane_.simulateNoteClick(tick, midiNote);
}

void WorkspaceComponent::simulatePlaylistClick(int trackIndex, int64_t startTick)
{
    playlistPane_.simulateClipClick(trackIndex, startTick);
}

void WorkspaceComponent::simulatePlaylistFileDrop(const std::vector<std::string>& paths, int trackIndex, int64_t startTick)
{
    playlistPane_.simulateFileDrop(paths, trackIndex, startTick);
}

void WorkspaceComponent::simulateChannelRackFileDrop(const std::vector<std::string>& paths, int targetRow)
{
    channelRackPane_.simulateFileDrop(paths, targetRow);
}

void WorkspaceComponent::simulatePlaylistClipDrag(uint32_t clipId, int newTrack, int64_t newStartTick)
{
    playlistPane_.simulateClipDrag(clipId, newTrack, newStartTick);
}

bool WorkspaceComponent::activateFuzzyPaletteSelection()
{
    const bool ok = fuzzyPalette_.activateSelected();
    if (router_.mode() == InputMode::FuzzyPalette)
        router_.closeFuzzyPalette();
    fuzzyPalette_.setVisible(false);
    refreshViews();
    return ok;
}

bool WorkspaceComponent::simulateFuzzyRowClick(int row)
{
    const bool ok = fuzzyPalette_.simulateRowClick(row);
    if (router_.mode() == InputMode::FuzzyPalette)
        router_.closeFuzzyPalette();
    fuzzyPalette_.setVisible(false);
    refreshViews();
    return ok;
}

void WorkspaceComponent::rebuildFuzzyEntries()
{
    const auto filter = state_.fuzzyPaletteFilter();
    std::vector<FuzzyEntry> entries;

    if (filter == FuzzyPaletteFilter::EffectsOnly)
    {
        const int strip = std::clamp(router_.cursor().mixerStrip, 0, kNumMixerInserts);
        const std::string target = (strip == 0) ? "Master" : ("Insert " + std::to_string(strip));
        fuzzyPalette_.setContextTitle("Select FX Plugin -> " + target);
        fuzzyPalette_.setTabFilterEnabled(false);
        fuzzyPalette_.setEmptyHint("No plugins found — run :paths or :scan! to add plugin folders");
    }
    else if (filter == FuzzyPaletteFilter::InstrumentsOnly)
    {
        const int ch = std::clamp(router_.cursor().channel, 0, std::max(0, state_.channelCount() - 1));
        fuzzyPalette_.setContextTitle("Select Instrument -> Ch " + std::to_string(ch + 1));
        fuzzyPalette_.setTabFilterEnabled(false);
        fuzzyPalette_.setEmptyHint("No plugins found — run :paths or :scan! to add plugin folders");
    }
    else
    {
        fuzzyPalette_.setContextTitle("Command & Plugin Selector");
        fuzzyPalette_.setTabFilterEnabled(true);
        fuzzyPalette_.setEmptyHint({});
    }

    if (filter == FuzzyPaletteFilter::All)
    {
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_play", "Play / Stop (Toggle)", "Transport", "action:toggle_play", "Space"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_transport_mode", "Toggle Pattern / Song Mode", "Transport", "action:toggle_transport_mode", "Ctrl-t"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_pr", "Toggle Piano Roll", "View", "action:toggle_pr", "gp"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_playlist", "Toggle Playlist", "View", "action:toggle_playlist", "ga"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_browser", "Toggle Browser", "View", "action:toggle_browser", "gb"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "new_pattern", "New Pattern", "Pattern", "action:new_pattern", "gn"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "clone_pattern", "Clone Active Pattern", "Pattern", "action:clone_pattern", ":patclone"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "next_pattern", "Next Pattern", "Pattern", "action:next_pattern", "]p"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "prev_pattern", "Previous Pattern", "Pattern", "action:prev_pattern", "[p"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_recording", "Toggle Recording", "Audio", "action:toggle_recording", ":rec"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_qwerty", "Toggle QWERTY Piano Mode (Ctrl+T)", "MIDI", "action:toggle_qwerty", "Ctrl-t"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_midirec", "Toggle MIDI Recording (Ctrl+R)", "MIDI", "action:toggle_midirec", "Ctrl-r"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "qwerty_cycle_scale", "QWERTY Piano: Cycle Scale Preset", "MIDI", "action:qwerty_cycle_scale", "Tab"});
        for (int s = 0; s < kQwertyScaleCount; ++s)
        {
            const auto sc = static_cast<QwertyScale>(s);
            const std::string sName = qwertyScaleName(sc);
            entries.push_back(FuzzyEntry{
                FuzzyEntryKind::Action,
                "qwerty_scale_" + std::to_string(s),
                "QWERTY Scale: " + sName,
                "MIDI",
                "action:qwerty_scale:" + std::to_string(s),
                ":qwerty scale"});
        }
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "export_wav", "Export WAV", "Audio", "action:export_wav", ":export"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "undo", "Undo", "Edit", "action:undo", "u"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "redo", "Redo", "Edit", "action:redo", "Ctrl-r"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "scan", "Scan Plugins", "Plugins", "action:scan", ":scan"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "editor_toggle_attach",
            state_.pluginEditorAttached() ? "Plugin Editor: Detach Window" : "Plugin Editor: Attach Overlay",
            "Plugins", "action:editor_toggle_attach", ":editor toggle"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "paths", "Manage Directories & Plugin Paths", "System", "action:paths", ":paths"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "fill2", "Fill Channel Steps: Every 2 Steps", "Steps", "action:fill2", "F"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "fill4", "Fill Channel Steps: Every 4 Steps", "Steps", "action:fill4", "4F"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "fill8", "Fill Channel Steps: Every 8 Steps", "Steps", "action:fill8", ":fill"});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "fill_clear", "Clear Channel Steps", "Steps", "action:fill_clear", ""});
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "clear_pr", "Clear Piano Roll (:clearpr)", "Piano Roll", "action:clear_pr", ":clearpr"});
    }

    if (pluginCatalog_ != nullptr)
    {
        for (const auto& desc : pluginCatalog_->plugins())
        {
            if (filter == FuzzyPaletteFilter::EffectsOnly && desc.isInstrument)
                continue;
            if (filter == FuzzyPaletteFilter::InstrumentsOnly && !desc.isInstrument)
                continue;
            const std::string fmtBadge = pluginFormatName(desc.format);
            const std::string roleLabel = desc.isInstrument ? "Instrument" : "Effect";
            entries.push_back(FuzzyEntry{
                FuzzyEntryKind::Plugin,
                desc.id,
                desc.name,
                fmtBadge + " · " + roleLabel,
                (desc.isInstrument ? "inst:" : "fx:") + desc.id,
                fmtBadge,
                0,
                -1,
                desc.isInstrument});
        }
    }

    if (filter == FuzzyPaletteFilter::All)
    {
        const int ch = std::clamp(router_.cursor().channel, 0, std::max(0, state_.channelCount() - 1));
        if (ch < state_.channelCount() && state_.channels()[static_cast<std::size_t>(ch)].instrumentPlugin != nullptr)
        {
            IPluginNode* inst = state_.channels()[static_cast<std::size_t>(ch)].instrumentPlugin;
            for (int i = 0; i < inst->paramCount(); ++i)
            {
                const auto info = inst->paramInfo(i);
                entries.push_back(FuzzyEntry{
                    FuzzyEntryKind::Parameter,
                    "param_" + std::to_string(info.id),
                    inst->descriptor().name + ": " + info.name,
                    info.formattedValue,
                    "param:ch:" + std::to_string(ch) + ":" + std::to_string(i),
                    "PARAM",
                    info.id,
                    0,
                    true});
            }
        }
    }

    fuzzyPalette_.setEntries(std::move(entries));
}

void WorkspaceComponent::executeFuzzyEntry(const FuzzyEntry& entry)
{
    if (entry.payload == "action:toggle_play")
        dispatchCommand(cmd::TogglePlay{});
    else if (entry.payload == "action:toggle_transport_mode")
        dispatchCommand(cmd::SetTransportMode{TransportMode::Pattern, true});
    else if (entry.payload == "action:toggle_pr")
        dispatchCommand(cmd::TogglePianoRoll{});
    else if (entry.payload == "action:toggle_playlist")
        dispatchCommand(cmd::TogglePlaylist{});
    else if (entry.payload == "action:toggle_browser")
        dispatchCommand(cmd::ToggleBrowser{});
    else if (entry.payload == "action:new_pattern")
        dispatchCommand(cmd::CreateNewPattern{});
    else if (entry.payload == "action:clone_pattern")
        dispatchCommand(cmd::ClonePattern{0, true, {}});
    else if (entry.payload == "action:next_pattern")
        dispatchCommand(cmd::CyclePattern{1});
    else if (entry.payload == "action:prev_pattern")
        dispatchCommand(cmd::CyclePattern{-1});
    else if (entry.payload == "action:toggle_recording")
        dispatchCommand(cmd::ToggleRecording{});
    else if (entry.payload == "action:toggle_qwerty")
        dispatchCommand(cmd::TogglePlayQwerty{});
    else if (entry.payload == "action:toggle_midirec")
        dispatchCommand(cmd::ToggleMidiRecording{});
    else if (entry.payload == "action:qwerty_cycle_scale")
    {
        cmd::ConfigureQwertyPiano cfg;
        cfg.cycleScale = true;
        dispatchCommand(cfg);
    }
    else if (entry.payload.rfind("action:qwerty_scale:", 0) == 0)
    {
        const int idx = std::clamp(std::atoi(entry.payload.c_str() + 20), 0, kQwertyScaleCount - 1);
        cmd::ConfigureQwertyPiano cfg;
        cfg.scale = static_cast<QwertyScale>(idx);
        dispatchCommand(cfg);
    }
    else if (entry.payload == "action:export_wav")
        router_.openCommandBarWithText("export ");
    else if (entry.payload == "action:undo")
        dispatchCommand(cmd::Undo{});
    else if (entry.payload == "action:redo")
        dispatchCommand(cmd::Redo{});
    else if (entry.payload == "action:scan")
        dispatchCommand(cmd::ScanPlugins{});
    else if (entry.payload == "action:editor_toggle_attach")
        dispatchCommand(cmd::SetPluginEditorAttached{cmd::EditorAttachAction::Toggle});
    else if (entry.payload == "action:paths")
        dispatchCommand(cmd::OpenPathsManager{0});
    else if (entry.payload == "action:fill2")
        dispatchCommand(cmd::FillChannelSteps{0, 0, true, 2, 0, StepFillMode::Replace, 0, -1});
    else if (entry.payload == "action:fill4")
        dispatchCommand(cmd::FillChannelSteps{0, 0, true, 4, 0, StepFillMode::Replace, 0, -1});
    else if (entry.payload == "action:fill8")
        dispatchCommand(cmd::FillChannelSteps{0, 0, true, 8, 0, StepFillMode::Replace, 0, -1});
    else if (entry.payload == "action:fill_clear")
        dispatchCommand(cmd::FillChannelSteps{0, 0, true, 0, 0, StepFillMode::Replace, 0, -1});
    else if (entry.payload == "action:clear_pr")
        dispatchCommand(cmd::ClearPianoRollChannel{0, true});
    else if (entry.payload.rfind("inst:", 0) == 0)
    {
        const std::string pluginId = entry.payload.substr(5);
        int targetCh = router_.cursor().channel;
        if (state_.channelCount() == 0)
        {
            dispatchCommand(cmd::AddChannel{});
            targetCh = 0;
        }
        dispatchCommand(cmd::LoadInstrumentPlugin{targetCh, pluginId});
    }
    else if (entry.payload.rfind("fx:", 0) == 0)
    {
        const CommandTarget target = (router_.cursor().mixerStrip == 0)
            ? CommandTarget{TargetKind::Master, 0}
            : CommandTarget{TargetKind::MixerInsert, router_.cursor().mixerStrip};
        dispatchCommand(cmd::AppendFxPlugin{target, entry.payload.substr(3)});
    }
    else if (entry.payload.rfind("param:", 0) == 0)
    {
        const int ch = std::clamp(router_.cursor().channel, 0, std::max(0, state_.channelCount() - 1));
        std::string paramName = entry.label;
        const auto sep = paramName.find(": ");
        if (sep != std::string::npos)
            paramName = paramName.substr(sep + 2);
        router_.openCommandBarWithText("param " + std::to_string(ch + 1) + " 0 " + paramName + " ");
    }
}

std::string WorkspaceComponent::formatTargetChannelLabel(int ch) const
{
    const int idx = std::clamp(ch, 0, std::max(0, state_.channelCount() - 1));
    if (idx < state_.channelCount())
        return "Ch " + std::to_string(idx + 1) + ": " + state_.channels()[static_cast<std::size_t>(idx)].name;
    return "Ch " + std::to_string(idx + 1);
}

std::string WorkspaceComponent::formatSamplePickerTargetLabel() const
{
    if (samplePickerModel_.targetKind() == SamplePickerTargetKind::Playlist)
    {
        const int trk = samplePickerModel_.targetPlaylistTrack() + 1;
        const int64_t bar = samplePickerModel_.targetPlaylistTick() / kTicksPerBar + 1;
        return "Playlist Trk " + std::to_string(trk) + " · Bar " + std::to_string(bar);
    }
    return formatTargetChannelLabel(samplePickerModel_.targetChannel());
}

void WorkspaceComponent::openSamplePickerModal(int targetChannel, bool forPlaylist, int playlistTrack, int64_t playlistTick)
{
    const int ch = std::clamp(targetChannel, 0, std::max(0, state_.channelCount() - 1));
    state_.pollLibraryIndex();
    if (forPlaylist)
    {
        samplePickerModel_.openForPlaylist(
            playlistTrack,
            playlistTick,
            state_.libraryRoots(),
            state_.sampleLibraryIndex().snapshot(),
            state_.browserDirectory());
    }
    else
    {
        samplePickerModel_.open(
            ch,
            state_.libraryRoots(),
            state_.sampleLibraryIndex().snapshot(),
            state_.browserDirectory());
    }
    router_.openSamplePicker();
    samplePickerOverlay_.setVisible(true);
    samplePickerOverlay_.toFront(false);
    triggerSamplePickerPreview(false);
}

void WorkspaceComponent::closeSamplePickerModal(bool stopAudition)
{
    router_.closeSamplePicker();
    samplePickerOverlay_.setVisible(false);
    if (stopAudition)
        state_.stopAudition();
    if (returnToPathsManagerOnClose_)
    {
        returnToPathsManagerOnClose_ = false;
        openPathsManagerModal(static_cast<int>(state_.pathsManager().activeTab()));
    }
}

void WorkspaceComponent::openDirectoryPickerModal(DirectoryPickPurpose purpose,
                                                  const std::string& initialDir,
                                                  bool returnToPathsManager)
{
    returnToPathsManagerOnClose_ = returnToPathsManager;
    pathsManagerOverlay_.setVisible(false);
    samplePickerModel_.openForDirectory(
        purpose,
        state_.libraryRoots(),
        initialDir.empty() ? state_.browserDirectory() : initialDir);
    router_.openSamplePicker();
    samplePickerOverlay_.setVisible(true);
    samplePickerOverlay_.toFront(false);
}

void WorkspaceComponent::handleDirectorySelected(const std::string& dir)
{
    if (dir.empty())
        return;

    const auto purpose = samplePickerModel_.directoryPurpose();
    switch (purpose)
    {
    case DirectoryPickPurpose::AddSampleRoot:
        state_.addLibraryRoot(dir);
        state_.pathsManager().addSampleRoot(dir);
        state_.pollLibraryIndex();
        break;
    case DirectoryPickPurpose::AddPluginPath:
    {
        const auto act = state_.pathsManager().addPluginPath(dir);
        state_.applyCommand(cmd::ShowStatusMessage{act.message, !act.ok});
        break;
    }
    case DirectoryPickPurpose::ScanPluginDir:
        dispatchCommand(cmd::ScanPlugins{dir});
        break;
    case DirectoryPickPurpose::OpenBrowserDir:
        dispatchCommand(cmd::ToggleBrowser{dir});
        break;
    case DirectoryPickPurpose::SetRecordingsDir:
    {
        const auto act = state_.pathsManager().setRecordingsDir(dir);
        state_.applyCommand(cmd::ShowStatusMessage{act.message, !act.ok});
        break;
    }
    case DirectoryPickPurpose::SetExportDir:
    {
        const auto act = state_.pathsManager().setExportDir(dir);
        state_.applyCommand(cmd::ShowStatusMessage{act.message, !act.ok});
        break;
    }
    }
}

void WorkspaceComponent::openPathsManagerModal(int initialTab)
{
    if (initialTab >= 0 && initialTab <= 2)
        state_.pathsManager().setActiveTab(static_cast<PathsManagerTab>(initialTab));
    router_.openPathsManager();
    pathsManagerOverlay_.setVisible(true);
    pathsManagerOverlay_.toFront(false);
}

void WorkspaceComponent::closePathsManagerModal()
{
    state_.pathsManager().setShowingBlacklist(false);
    router_.closePathsManager();
    pathsManagerOverlay_.setVisible(false);
}

void WorkspaceComponent::openHelpModal(int pageIndex)
{
    const bool wasPlayQwerty = (router_.mode() == InputMode::PlayQwerty);
    helpModel_.open(pageIndex);
    router_.openHelp();
    if (wasPlayQwerty)
    {
        heldKeys_.clear();
        state_.applyCommand(cmd::AllNotesOff{});
    }
    helpOverlay_.setVisible(true);
    helpOverlay_.toFront(false);
    grabKeyboardFocus(); // focus stays in the workspace; no OS window
}

void WorkspaceComponent::closeHelpModal()
{
    helpModel_.close();
    router_.closeHelp();
    helpOverlay_.setVisible(false);
    grabKeyboardFocus();
}

void WorkspaceComponent::openExitConfirmModal()
{
    state_.clearExitConfirmationRequest();
    const bool wasPlayQwerty = (router_.mode() == InputMode::PlayQwerty);
    const std::string projPath = state_.currentProjectPath();
    const std::string label = projPath.empty()
        ? "Untitled"
        : std::filesystem::path(projPath).filename().string();
    exitConfirmModel_.open(label);
    router_.openExitConfirm();
    if (wasPlayQwerty)
    {
        heldKeys_.clear();
        state_.applyCommand(cmd::AllNotesOff{});
    }
    exitConfirmOverlay_.setViewData(exitConfirmModel_);
    exitConfirmOverlay_.setVisible(true);
    exitConfirmOverlay_.toFront(false);
    grabKeyboardFocus();
}

void WorkspaceComponent::closeExitConfirmModal()
{
    exitConfirmModel_.close();
    router_.closeExitConfirm();
    exitConfirmOverlay_.setVisible(false);
    grabKeyboardFocus();
}

void WorkspaceComponent::handleExitConfirmAction(ExitConfirmAction action)
{
    switch (action)
    {
    case ExitConfirmAction::None:
        break;
    case ExitConfirmAction::Cancel:
        closeExitConfirmModal();
        break;
    case ExitConfirmAction::DiscardAndQuit:
        closeExitConfirmModal();
        dispatchCommand(cmd::Quit{true});
        break;
    case ExitConfirmAction::SaveAndQuit:
        closeExitConfirmModal();
        dispatchCommand(cmd::WriteAndQuit{});
        break;
    }
}

void WorkspaceComponent::handlePathsManagerResult(const PathsManagerKeyResult& res)
{
    if (!res.statusMessage.empty())
        state_.applyCommand(cmd::ShowStatusMessage{res.statusMessage, res.isError});
    if (res.openDirectoryPicker.has_value())
    {
        openDirectoryPickerModal(*res.openDirectoryPicker, {}, true);
        return;
    }
    if (res.scanAllEnabled)
        dispatchCommand(cmd::ScanPlugins{});
    if (!res.scanSinglePath.empty())
        dispatchCommand(cmd::ScanPlugins{res.scanSinglePath});
    if (res.reindexSamples)
        state_.sampleLibraryIndex().rebuildAsync(state_.libraryRoots());
    if (res.clearBlacklist)
        dispatchCommand(cmd::ClearPluginBlacklist{});
    if (res.openBrowserAtRoot && !res.browserRootPath.empty())
        dispatchCommand(cmd::ToggleBrowser{res.browserRootPath});
    if (res.closeModal)
        closePathsManagerModal();
}

void WorkspaceComponent::triggerSamplePickerPreview(bool forceAudition)
{
    const std::string path = samplePickerModel_.selectedAudioPath();
    if (path.empty())
    {
        state_.clearLatestPreview();
        samplePickerModel_.setPreviewInfo(std::nullopt);
        return;
    }

    if (forceAudition)
    {
        const auto& info = state_.latestPreviewInfo();
        if (info.has_value() && info->path == path)
        {
            state_.auditionCurrentPreview();
            return;
        }
        state_.requestSamplePreview(path, true);
        return;
    }

    state_.requestSamplePreview(path, samplePickerModel_.autoAudition());
}

void WorkspaceComponent::handleSamplePickerResult(const SamplePickerKeyResult& res)
{
    if (!res.confirmedDirectory.empty())
    {
        handleDirectorySelected(res.confirmedDirectory);
        if (res.closeModal)
            closeSamplePickerModal(true);
        return;
    }
    if (!res.addRootDir.empty())
    {
        state_.addLibraryRoot(res.addRootDir);
        state_.pollLibraryIndex();
        samplePickerModel_.setRootsAndIndex(state_.libraryRoots(), state_.sampleLibraryIndex().snapshot());
    }
    if (res.command.has_value())
        dispatchCommand(*res.command);
    if (res.selectionChanged)
        triggerSamplePickerPreview(false);
    if (res.triggerAudition)
        triggerSamplePickerPreview(true);
    if (res.openOsFileDialog)
    {
        const bool forPl = (samplePickerModel_.targetKind() == SamplePickerTargetKind::Playlist);
        launchOsAudioFileDialog(
            samplePickerModel_.targetChannel(),
            forPl,
            samplePickerModel_.targetPlaylistTrack(),
            samplePickerModel_.targetPlaylistTick());
    }
    if (res.openOsFolderDialog)
        launchOsFolderDialog();
    if (res.closeModal)
        closeSamplePickerModal(res.stopAudition);
}

void WorkspaceComponent::launchOsAudioFileDialog(int targetChannel, bool forPlaylist, int playlistTrack, int64_t playlistTick)
{
    if (!fileDialogBackend_ || fileDialogBackend_->isActive())
        return;

    const std::string initialDir = !samplePickerModel_.treeDirectory().empty()
        ? samplePickerModel_.treeDirectory()
        : (!state_.libraryRoots().empty() ? state_.libraryRoots().front() : state_.browserDirectory());

    auto safeThis = juce::Component::SafePointer<WorkspaceComponent>(this);
    fileDialogBackend_->openAudioFile(initialDir, [safeThis, targetChannel, forPlaylist, playlistTrack, playlistTick](std::optional<std::string> path) {
        if (safeThis == nullptr)
            return;
        if (path.has_value() && !path->empty())
        {
            if (forPlaylist)
                safeThis->dispatchCommand(cmd::AddAudioClip{playlistTrack, playlistTick, *path, kMasterNodeId});
            else
                safeThis->dispatchCommand(cmd::LoadSample{targetChannel, *path});
            safeThis->closeSamplePickerModal(true);
        }
        if (safeThis->isShowing())
            safeThis->grabKeyboardFocus();
        safeThis->refreshViews();
    });
}

void WorkspaceComponent::launchOsFolderDialog()
{
    if (!fileDialogBackend_ || fileDialogBackend_->isActive())
        return;

    const std::string initialDir = !samplePickerModel_.treeDirectory().empty()
        ? samplePickerModel_.treeDirectory()
        : (!state_.libraryRoots().empty() ? state_.libraryRoots().front() : state_.browserDirectory());

    const bool isDirMode = samplePickerModel_.isDirectorySelectMode();
    auto safeThis = juce::Component::SafePointer<WorkspaceComponent>(this);
    fileDialogBackend_->openDirectory(initialDir, [safeThis, isDirMode](std::optional<std::string> dir) {
        if (safeThis == nullptr)
            return;
        if (dir.has_value() && !dir->empty())
        {
            if (isDirMode)
            {
                safeThis->handleDirectorySelected(*dir);
                safeThis->closeSamplePickerModal(true);
            }
            else
            {
                safeThis->state_.addLibraryRoot(*dir);
                safeThis->state_.pollLibraryIndex();
                safeThis->samplePickerModel_.setRootsAndIndex(
                    safeThis->state_.libraryRoots(),
                    safeThis->state_.sampleLibraryIndex().snapshot());
            }
        }
        if (safeThis->isShowing())
            safeThis->grabKeyboardFocus();
        safeThis->refreshViews();
    });
}

void WorkspaceComponent::launchOsSaveProjectDialog()
{
    if (!fileDialogBackend_ || fileDialogBackend_->isActive())
        return;

    const std::string initialDir = state_.pathsManager().resolvedExportDir(
        state_.currentProjectPath(), state_.browserDirectory()).string();

    auto safeThis = juce::Component::SafePointer<WorkspaceComponent>(this);
    fileDialogBackend_->saveProjectFile(initialDir, [safeThis](std::optional<std::string> path) {
        if (safeThis == nullptr)
            return;
        if (path.has_value() && !path->empty())
        {
            std::filesystem::path p(*path);
            if (!p.has_extension())
                p.replace_extension(".leeos");
            safeThis->dispatchCommand(cmd::SaveProject{p.string(), false});
        }
        else
        {
            safeThis->state_.cancelPendingQuitAfterSave();
        }
        if (safeThis->isShowing())
            safeThis->grabKeyboardFocus();
        safeThis->refreshViews();
    });
}

void WorkspaceComponent::launchOsOpenProjectDialog()
{
    if (!fileDialogBackend_ || fileDialogBackend_->isActive())
        return;

    const std::string initialDir = state_.pathsManager().resolvedExportDir(
        state_.currentProjectPath(), state_.browserDirectory()).string();

    auto safeThis = juce::Component::SafePointer<WorkspaceComponent>(this);
    fileDialogBackend_->openProjectFile(initialDir, [safeThis](std::optional<std::string> path) {
        if (safeThis == nullptr)
            return;
        if (path.has_value() && !path->empty())
            safeThis->dispatchCommand(cmd::LoadProject{*path, false});
        if (safeThis->isShowing())
            safeThis->grabKeyboardFocus();
        safeThis->refreshViews();
    });
}

void WorkspaceComponent::launchOsExportWavDialog(ExportFormat format)
{
    if (!fileDialogBackend_ || fileDialogBackend_->isActive())
        return;

    const std::string initialDir = state_.pathsManager().resolvedExportDir(
        state_.currentProjectPath(), state_.browserDirectory()).string();

    auto safeThis = juce::Component::SafePointer<WorkspaceComponent>(this);
    fileDialogBackend_->saveExportWavFile(initialDir, [safeThis, format](std::optional<std::string> path) {
        if (safeThis == nullptr)
            return;
        if (path.has_value() && !path->empty())
        {
            std::filesystem::path p(*path);
            if (!p.has_extension())
                p.replace_extension(".wav");
            safeThis->dispatchCommand(cmd::ExportAudio{p.string(), format, false});
        }
        if (safeThis->isShowing())
            safeThis->grabKeyboardFocus();
        safeThis->refreshViews();
    });
}

EditorHostBounds WorkspaceComponent::currentHostEditorBounds() const
{
    const auto* top = getTopLevelComponent();
    const auto rect = (top != nullptr) ? top->getScreenBounds() : getScreenBounds();
    EditorHostBounds b{};
    b.x = static_cast<int32_t>(rect.getX());
    b.y = static_cast<int32_t>(rect.getY());
    b.width = static_cast<int32_t>(rect.getWidth());
    b.height = static_cast<int32_t>(rect.getHeight());
    return b;
}

uint64_t WorkspaceComponent::currentNativeParentHandle() const noexcept
{
    if (auto* peer = getPeer())
    {
        if (void* native = peer->getNativeHandle())
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(native));
    }
    return 0u;
}

void WorkspaceComponent::notifyHostWindowMovedOrResized()
{
    if (!state_.pluginEditorAttached())
        return;
    const auto bounds = currentHostEditorBounds();
    if (!bounds.valid())
        return;

    if (activeExternalEditorPlugin_ != nullptr)
        (void)activeExternalEditorPlugin_->setExternalEditorBounds(bounds);
    if (editorWindow_ != nullptr && editorWindow_->isAttached())
        editorWindow_->setHostBounds(bounds);
}

void WorkspaceComponent::applyPluginEditorAttached(bool attached)
{
    const auto bounds = currentHostEditorBounds();
    const uint64_t parentHandle = currentNativeParentHandle();
    if (activeExternalEditorPlugin_ != nullptr)
        (void)activeExternalEditorPlugin_->setExternalEditorAttached(attached, bounds, parentHandle);
    if (editorWindow_ != nullptr)
        editorWindow_->setAttached(attached, bounds, parentHandle, false);
}

void WorkspaceComponent::openPluginEditorWindow(IPluginNode* plugin, const std::string& title)
{
    closePluginEditorWindow(nullptr);
    const auto hostBounds = currentHostEditorBounds();
    const bool attached = state_.pluginEditorAttached();
    const uint64_t parentHandle = currentNativeParentHandle();

    if (plugin != nullptr && plugin->usesExternalEditorWindow())
    {
        if (plugin->openExternalEditor(title, hostBounds, attached, parentHandle))
        {
            activeExternalEditorPlugin_ = plugin;
            return;
        }
        std::string err = plugin->lastEditorError();
        if (err.empty())
            err = plugin->lastCrashReason();
        if (err.empty())
            err = "Failed to open plugin editor: " + title;
        state_.pollPluginHealth();
        state_.applyCommand(cmd::ShowStatusMessage{"Editor error: " + err, true});
        refreshViews();
        return;
    }

    activeEditorPlugin_ = plugin;
    auto safeThis = juce::Component::SafePointer<WorkspaceComponent>(this);
    editorWindow_ = std::make_unique<PluginEditorWindow>(
        plugin,
        title,
        [safeThis]() {
            juce::MessageManager::callAsync([safeThis]() {
                if (safeThis != nullptr)
                {
                    safeThis->closePluginEditorWindow(nullptr);
                    safeThis->router_.closeFuzzyPalette();
                    safeThis->grabKeyboardFocus();
                    safeThis->refreshViews();
                }
            });
        },
        hostBounds,
        attached,
        parentHandle,
        [safeThis](bool nowAttached) {
            juce::MessageManager::callAsync([safeThis, nowAttached]() {
                if (safeThis != nullptr)
                {
                    safeThis->state_.setPluginEditorAttachedFromWindow(nowAttached);
                    safeThis->refreshViews();
                }
            });
        });
}

void WorkspaceComponent::closePluginEditorWindow(IPluginNode* onlyIfMatching)
{
    if (activeExternalEditorPlugin_ != nullptr &&
        (onlyIfMatching == nullptr || onlyIfMatching == activeExternalEditorPlugin_))
    {
        IPluginNode* ext = activeExternalEditorPlugin_;
        activeExternalEditorPlugin_ = nullptr;
        ext->closeExternalEditor();
    }

    if (!editorWindow_)
        return;
    if (onlyIfMatching != nullptr && onlyIfMatching != activeEditorPlugin_)
        return;
    activeEditorPlugin_ = nullptr;
    editorWindow_.reset();
}

void WorkspaceComponent::refreshViews()
{
    const DeviceStatus devStatus = (deviceController_ != nullptr)
        ? deviceController_->status()
        : DeviceStatus{};

    transportBar_.updateFromState(state_, engine_.telemetry());
    if (state_.browserVisible())
        browserPane_.updateViewState(state_, router_);
    channelRackPane_.updateViewState(state_, router_, engine_.telemetry());
    if (state_.pianoRollVisible())
        pianoRollPane_.updateViewState(state_, router_, engine_.telemetry());
    if (state_.playlistVisible())
        playlistPane_.updateViewState(state_, router_, engine_.telemetry());
    mixerPane_.updateViewState(state_, router_, engine_.telemetry());
    statuslineBar_.updateViewState(router_, state_, devStatus);

    if (router_.mode() == InputMode::SamplePicker)
    {
        samplePickerModel_.setPreviewInfo(state_.latestPreviewInfo());
        samplePickerModel_.ensureVisible(12);
        samplePickerOverlay_.setViewData(
            samplePickerModel_,
            formatSamplePickerTargetLabel(),
            engine_.telemetry().auditionProgress.load(std::memory_order_relaxed));
        samplePickerOverlay_.setVisible(true);
        samplePickerOverlay_.toFront(false);
    }
    else
    {
        samplePickerOverlay_.setVisible(false);
    }

    if (router_.mode() == InputMode::PathsManager)
    {
        std::vector<std::string> bl;
        int discPlugins = 0;
        if (pluginCatalog_ != nullptr)
        {
            bl.assign(pluginCatalog_->blacklist().begin(), pluginCatalog_->blacklist().end());
            discPlugins = static_cast<int>(pluginCatalog_->plugins().size());
        }
        state_.pathsManager().ensureVisible(10, static_cast<int>(bl.size()));
        const auto recResolved = state_.pathsManager().resolvedRecordingsDir(state_.currentProjectPath()).string();
        const auto expResolved = state_.pathsManager().resolvedExportDir(state_.currentProjectPath(), state_.browserDirectory()).string();
        pathsManagerOverlay_.setViewData(
            state_.pathsManager(),
            recResolved,
            expResolved,
            bl,
            static_cast<int>(state_.sampleLibraryIndex().snapshot().size()),
            discPlugins);
        pathsManagerOverlay_.setVisible(true);
        pathsManagerOverlay_.toFront(false);
    }
    else
    {
        pathsManagerOverlay_.setVisible(false);
    }

    if (state_.isExporting())
    {
        exportProgressOverlay_.setViewData(state_.exportSnapshot());
        exportProgressOverlay_.setVisible(true);
        exportProgressOverlay_.toFront(false);
    }
    else
    {
        exportProgressOverlay_.setVisible(false);
    }

    if (router_.mode() == InputMode::Help)
    {
        syncHelpOverlayLayout();
        helpOverlay_.setVisible(true);
        helpOverlay_.toFront(false);
    }
    else
    {
        helpOverlay_.setVisible(false);
    }

    if (router_.mode() == InputMode::ExitConfirm)
    {
        exitConfirmOverlay_.setViewData(exitConfirmModel_);
        exitConfirmOverlay_.setVisible(true);
        exitConfirmOverlay_.toFront(false);
    }
    else
    {
        exitConfirmOverlay_.setVisible(false);
    }

    const bool dirty = state_.isDirty();
    const std::string& projectPath = state_.currentProjectPath();
    if (onTitleStateChanged_ && (dirty != lastNotifiedDirty_ || projectPath != lastNotifiedPath_))
    {
        lastNotifiedDirty_ = dirty;
        lastNotifiedPath_ = projectPath;
        onTitleStateChanged_(dirty, projectPath);
    }
}

void WorkspaceComponent::syncHelpOverlayLayout()
{
    helpOverlay_.setViewData(helpModel_);
    helpModel_.setVisualRowCounts(helpOverlay_.visualRowCount(), helpOverlay_.visibleLines());
    helpOverlay_.setViewData(helpModel_);
}

void WorkspaceComponent::setOnQuitCallback(std::function<void()> cb)
{
    onQuitRequested_ = std::move(cb);
}

void WorkspaceComponent::setOnTitleStateChangedCallback(std::function<void(bool isDirty, const std::string& projectPath)> cb)
{
    onTitleStateChanged_ = std::move(cb);
    lastNotifiedDirty_ = state_.isDirty();
    lastNotifiedPath_ = state_.currentProjectPath();
    if (onTitleStateChanged_)
        onTitleStateChanged_(lastNotifiedDirty_, lastNotifiedPath_);
}

void WorkspaceComponent::requestQuit()
{
    dispatchCommand(cmd::Quit{false});
    refreshViews();
}

void WorkspaceComponent::pollPluginHealth()
{
    if (activeExternalEditorPlugin_ != nullptr)
    {
        bool nowAttached = state_.pluginEditorAttached();
        if (activeExternalEditorPlugin_->pollExternalEditorAttachedChanged(nowAttached))
            state_.setPluginEditorAttachedFromWindow(nowAttached);
    }
    state_.pollPluginHealth();
    refreshViews();
}

void WorkspaceComponent::scheduleAuditionNote(int channel, int midiNote, float velocity)
{
    constexpr int kAuditionDurationTicks = 6; // ~180 ms at 30 Hz
    const int ch = std::clamp(channel, 0, std::max(0, state_.channelCount() - 1));
    const int note = std::clamp(midiNote, 0, 127);

    state_.applyCommand(cmd::TriggerLiveNote{ch, note, std::clamp(velocity, 0.0f, 1.0f), true});

    for (auto& pa : pendingAuditions_)
    {
        if (pa.channel == ch && pa.midiNote == note)
        {
            pa.ticksRemaining = kAuditionDurationTicks;
            return;
        }
    }
    pendingAuditions_.push_back(PendingAudition{ch, note, kAuditionDurationTicks});
}

void WorkspaceComponent::tickAuditions()
{
    if (pendingAuditions_.empty())
        return;

    std::vector<PendingAudition> remaining;
    remaining.reserve(pendingAuditions_.size());
    for (auto& pa : pendingAuditions_)
    {
        --pa.ticksRemaining;
        if (pa.ticksRemaining <= 0)
            state_.applyCommand(cmd::TriggerLiveNote{pa.channel, pa.midiNote, 0.0f, false});
        else
            remaining.push_back(pa);
    }
    pendingAuditions_ = std::move(remaining);
}

void WorkspaceComponent::clearAuditions()
{
    pendingAuditions_.clear();
}

void WorkspaceComponent::simulateAuditionTicks(int ticks)
{
    for (int i = 0; i < ticks; ++i)
        tickAuditions();
}

void WorkspaceComponent::timerCallback()
{
    state_.reapTrashQueue();
    state_.pollSampleLoader();
    if (state_.pollLibraryIndex() && router_.mode() == InputMode::SamplePicker)
        samplePickerModel_.setRootsAndIndex(state_.libraryRoots(), state_.sampleLibraryIndex().snapshot());
    state_.pollPluginHealth();
    state_.pollExport();
    state_.pollAutoSave();
    tickAuditions();
    Logger::instance().drainRtEvents();
    refreshViews();
}

GridContext WorkspaceComponent::makeGridContext() const
{
    GridContext ctx;
    ctx.numChannels = state_.channelCount();
    ctx.patternLength = state_.patternLength();
    ctx.readStep = [this](int ch, int step) { return state_.stepAt(ch, step); };
    ctx.hasPianoRollNote = [this](int ch, int64_t tick, int midiNote) {
        return ch >= 0 && ch < state_.channelCount()
            && state_.channels()[static_cast<std::size_t>(ch)].pianoRoll.findNoteAt(tick, midiNote) != nullptr;
    };
    ctx.pianoRollVisible = state_.pianoRollVisible();
    ctx.browserVisible = state_.browserVisible();
    ctx.playlistVisible = state_.playlistVisible();
    ctx.playlistStretchMode = state_.playlistStretchMode();
    ctx.gridSnapTicks = gridSnapTicks(state_.pianoRollSnap());
    ctx.playlistSnapTicks = gridSnapTicks(state_.playlistSnap());
    ctx.songEndTick = state_.playlist().songEndTick();
    ctx.browserItemCount = browserPane_.itemCount();
    ctx.browserVisibleRows = std::max(1, (browserPane_.getHeight() - 32) / 20);
    ctx.channelRackVisibleRows = std::max(1, (channelRackPane_.getHeight() - 32) / 28);
    ctx.findPlaylistClipAt = [this](int track, int64_t tick) -> std::optional<PlaylistGrabTarget> {
        const auto* clip = state_.playlist().findClipAt(track, tick);
        if (clip == nullptr)
            return std::nullopt;
        PlaylistGrabTarget t;
        t.clipId = clip->id;
        t.kind = clip->kind;
        t.trackIndex = clip->trackIndex;
        t.startTick = clip->startTick;
        t.durationTicks = clip->durationTicks;
        t.stretchRatio = clip->stretchRatio;
        return t;
    };
    ctx.isMixerFxSlotOccupied = [this](int mixerStrip, int fxSlot) -> bool {
        if (fxSlot < 0 || fxSlot >= kMaxFxSlotsPerInsert)
            return false;
        const auto& nodes = state_.mixerNodes();
        if (mixerStrip < 0 || mixerStrip >= static_cast<int>(nodes.size()))
            return false;
        return nodes[static_cast<std::size_t>(mixerStrip)].fxSlots[static_cast<std::size_t>(fxSlot)] != nullptr;
    };
    ctx.channelShowsPianoRollPreview = [this](int ch) {
        return !state_.stepViewOverride()
            && ch >= 0
            && ch < state_.channelCount()
            && state_.channels()[static_cast<std::size_t>(ch)].pianoRoll.requiresPianoRollPreview(state_.patternLength());
    };
    ctx.yankPianoRollNotes = [this](int ch, int64_t minT, int64_t maxT, int minN, int maxN) -> PianoRollYankBuffer {
        if (ch < 0 || ch >= state_.channelCount())
            return {};
        return state_.channels()[static_cast<std::size_t>(ch)].pianoRoll.yankRange(minT, maxT, minN, maxN);
    };
    ctx.yankPlaylistClips = [this](int minTr, int maxTr, int64_t minT, int64_t maxT) -> PlaylistYankBuffer {
        return state_.playlist().yankRange(minTr, maxTr, minT, maxT);
    };
    ctx.findPianoRollToken = [this](int ch, int64_t tick, int dir, bool toEnd) -> std::optional<std::pair<int64_t, int>> {
        if (ch < 0 || ch >= state_.channelCount())
            return std::nullopt;
        const auto& notes = state_.channels()[static_cast<std::size_t>(ch)].pianoRoll.notes();
        if (notes.empty())
            return std::nullopt;
        const int64_t snap = std::max<int64_t>(1, gridSnapTicks(state_.pianoRollSnap()));
        std::optional<std::pair<int64_t, int>> best;
        if (toEnd)
        {
            for (const auto& n : notes)
            {
                const int64_t endTick = std::max<int64_t>(
                    n.startTick,
                    ((n.startTick + std::max<int64_t>(1, n.durationTicks) - 1) / snap) * snap);
                if (endTick > tick)
                {
                    if (!best || endTick < best->first || (endTick == best->first && n.midiNote > best->second))
                        best = std::make_pair(endTick, n.midiNote);
                }
            }
        }
        else if (dir > 0)
        {
            for (const auto& n : notes)
            {
                if (n.startTick > tick)
                {
                    if (!best || n.startTick < best->first || (n.startTick == best->first && n.midiNote > best->second))
                        best = std::make_pair(n.startTick, n.midiNote);
                }
            }
        }
        else
        {
            for (const auto& n : notes)
            {
                if (n.startTick < tick)
                {
                    if (!best || n.startTick > best->first || (n.startTick == best->first && n.midiNote > best->second))
                        best = std::make_pair(n.startTick, n.midiNote);
                }
            }
        }
        return best;
    };
    ctx.findPlaylistClipToken = [this](int track, int64_t tick, int dir, bool toEnd) -> std::optional<int64_t> {
        const auto& clips = state_.playlist().clips();
        const int64_t plSnap = std::max<int64_t>(1, gridSnapTicks(state_.playlistSnap()));
        std::optional<int64_t> best;
        for (const auto& c : clips)
        {
            if (c.trackIndex != track)
                continue;
            if (toEnd)
            {
                const int64_t endTick = std::max<int64_t>(
                    c.startTick,
                    ((c.startTick + std::max<int64_t>(1, c.durationTicks) - 1) / plSnap) * plSnap);
                if (endTick > tick && (!best || endTick < *best))
                    best = endTick;
            }
            else if (dir > 0)
            {
                if (c.startTick > tick && (!best || c.startTick < *best))
                    best = c.startTick;
            }
            else
            {
                if (c.startTick < tick && (!best || c.startTick > *best))
                    best = c.startTick;
            }
        }
        return best;
    };
    return ctx;
}

void WorkspaceComponent::syncFocusFromMouse(FocusedPane pane, CursorPos cursor)
{
    router_.syncFocusAndCursor(pane, cursor, makeGridContext());
    state_.setFocusedCursorForReload(router_.cursor());
    grabKeyboardFocus();
    refreshViews();
}

} // namespace leeos
