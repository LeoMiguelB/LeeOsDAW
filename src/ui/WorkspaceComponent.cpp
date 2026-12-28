#include "engine/Logger.h"
#include "ui/WorkspaceComponent.h"
#include "ui/Theme.h"

#include <algorithm>
#include <variant>

namespace leeos
{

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
        if (isShowing())
            grabKeyboardFocus();
        refreshViews();
    });

    refreshViews();
    startTimerHz(30);
}

WorkspaceComponent::~WorkspaceComponent()
{
    stopTimer();
    closePluginEditorWindow(nullptr);
    state_.setExternalEditorClosedCallback(nullptr);
    state_.setCloseEditorCallback(nullptr);
    state_.setOpenEditorCallback(nullptr);
}

void WorkspaceComponent::resized()
{
    auto area = getLocalBounds();
    transportBar_.setBounds(area.removeFromTop(40));
    statuslineBar_.setBounds(area.removeFromBottom(28));

    if (state_.browserVisible())
    {
        browserPane_.setVisible(true);
        const int browserW = std::clamp(area.getWidth() / 5, 160, 260);
        browserPane_.setBounds(area.removeFromLeft(browserW));
    }
    else
    {
        browserPane_.setVisible(false);
    }

    const int leftWidth = static_cast<int>(static_cast<float>(area.getWidth()) * 0.52f);
    auto leftArea = area.removeFromLeft(leftWidth);
    mixerPane_.setBounds(area);

    const bool showPr = state_.pianoRollVisible();
    const bool showPl = state_.playlistVisible();
    pianoRollPane_.setVisible(showPr);
    playlistPane_.setVisible(showPl);

    if (showPr && showPl)
    {
        const int h = leftArea.getHeight() / 3;
        channelRackPane_.setBounds(leftArea.removeFromTop(h));
        pianoRollPane_.setBounds(leftArea.removeFromTop(h));
        playlistPane_.setBounds(leftArea);
    }
    else if (showPr)
    {
        const int h = leftArea.getHeight() / 2;
        channelRackPane_.setBounds(leftArea.removeFromTop(h));
        pianoRollPane_.setBounds(leftArea);
    }
    else if (showPl)
    {
        const int h = leftArea.getHeight() / 2;
        channelRackPane_.setBounds(leftArea.removeFromTop(h));
        playlistPane_.setBounds(leftArea);
    }
    else
    {
        channelRackPane_.setBounds(leftArea);
    }

    const int palW = std::min(560, std::max(300, getWidth() - 80));
    const int palH = std::min(320, std::max(180, getHeight() - 120));
    fuzzyPalette_.setBounds((getWidth() - palW) / 2, (getHeight() - palH) / 2, palW, palH);
    fuzzyPalette_.toFront(false);
}

void WorkspaceComponent::paint(juce::Graphics& g)
{
    g.fillAll(theme::kBgWindow);
}

bool WorkspaceComponent::keyPressed(const juce::KeyPress& key)
{
    if (router_.mode() == InputMode::FuzzyPalette)
    {
        if (key == juce::KeyPress::downKey || (key.getModifiers().isCtrlDown() && (key.getKeyCode() == 'N' || key.getKeyCode() == 'n')))
        {
            fuzzyPalette_.moveSelection(1);
            return true;
        }
        if (key == juce::KeyPress::upKey || (key.getModifiers().isCtrlDown() && (key.getKeyCode() == 'P' || key.getKeyCode() == 'p')))
        {
            fuzzyPalette_.moveSelection(-1);
            return true;
        }
        if (key == juce::KeyPress::returnKey)
        {
            activateFuzzyPaletteSelection();
            return true;
        }
    }

    KeyInput input;
    input.ctrl = key.getModifiers().isCtrlDown();
    input.shift = key.getModifiers().isShiftDown();

    if (key == juce::KeyPress::escapeKey)
        input.isEscape = true;
    else if (key == juce::KeyPress::returnKey)
        input.isEnter = true;
    else if (key == juce::KeyPress::backspaceKey)
        input.isBackspace = true;
    else if (key == juce::KeyPress::spaceKey)
    {
        input.isSpace = true;
        input.ch = ' ';
    }
    else if (key == juce::KeyPress::tabKey)
        input.isTab = true;
    else if (input.ctrl && (key.getKeyCode() >= 'A' && key.getKeyCode() <= 'Z'))
        input.ch = static_cast<char>(key.getKeyCode() - 'A' + 'a');
    else if (input.ctrl && (key.getKeyCode() >= 'a' && key.getKeyCode() <= 'z'))
        input.ch = static_cast<char>(key.getKeyCode());
    else
    {
        const auto textChar = key.getTextCharacter();
        if (textChar >= 32 && textChar < 127)
            input.ch = static_cast<char>(textChar);
        else if (key.getKeyCode() >= 32 && key.getKeyCode() < 127)
            input.ch = static_cast<char>(key.getKeyCode());
    }

    handleKeyInput(input);
    return true;
}

void WorkspaceComponent::handleKeyInput(const KeyInput& key)
{
    if (router_.mode() == InputMode::FuzzyPalette)
    {
        if (key.ctrl && (key.ch == 'n' || key.ch == 'N'))
        {
            fuzzyPalette_.moveSelection(1);
            return;
        }
        if (key.ctrl && (key.ch == 'p' || key.ch == 'P'))
        {
            fuzzyPalette_.moveSelection(-1);
            return;
        }
        if (key.isEnter)
        {
            activateFuzzyPaletteSelection();
            return;
        }
    }

    if (router_.focusedPane() == FocusedPane::Browser && router_.mode() == InputMode::Normal && key.isEnter)
    {
        browserPane_.activateItem(router_.cursor().browserIndex);
        refreshViews();
        return;
    }

    const auto cmds = router_.handleKey(key, makeGridContext());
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

    refreshViews();
}

void WorkspaceComponent::dispatchCommand(const ProjectCommand& cmd)
{
    const bool prevPr = state_.pianoRollVisible();
    const bool prevBr = state_.browserVisible();
    const bool prevPl = state_.playlistVisible();

    state_.applyCommand(cmd);

    if (state_.pianoRollVisible() != prevPr || state_.browserVisible() != prevBr || state_.playlistVisible() != prevPl)
        resized();

    if (std::holds_alternative<cmd::Quit>(cmd))
    {
        if (onQuitRequested_)
            onQuitRequested_();
        else if (auto* app = juce::JUCEApplication::getInstance())
            app->quit();
    }

    refreshViews();
}

void WorkspaceComponent::simulateStepClick(int channel, int step)
{
    channelRackPane_.simulateStepClick(channel, step);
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

bool WorkspaceComponent::activateFuzzyPaletteSelection()
{
    const bool ok = fuzzyPalette_.activateSelected();
    router_.closeFuzzyPalette();
    fuzzyPalette_.setVisible(false);
    refreshViews();
    return ok;
}

void WorkspaceComponent::rebuildFuzzyEntries()
{
    std::vector<FuzzyEntry> entries;
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_play", "Toggle Play / Stop", "Transport", "action:toggle_play"});
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_pr", "Toggle Piano Roll (gp)", "View", "action:toggle_pr"});
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "toggle_browser", "Toggle Browser (gb)", "View", "action:toggle_browser"});
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "undo", "Undo (u)", "Edit", "action:undo"});
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "redo", "Redo (Ctrl-r)", "Edit", "action:redo"});
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "scan", "Scan Plugins (:scan)", "Plugins", "action:scan"});

    if (pluginCatalog_ != nullptr)
    {
        for (const auto& desc : pluginCatalog_->plugins())
        {
            entries.push_back(FuzzyEntry{
                FuzzyEntryKind::Plugin,
                desc.id,
                desc.name,
                desc.isInstrument ? "Instrument" : "Effect",
                (desc.isInstrument ? "inst:" : "fx:") + desc.id,
                0,
                -1,
                desc.isInstrument});
        }
    }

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
                info.id,
                0,
                true});
        }
    }

    fuzzyPalette_.setEntries(std::move(entries));
}

void WorkspaceComponent::executeFuzzyEntry(const FuzzyEntry& entry)
{
    if (entry.payload == "action:toggle_play")
        dispatchCommand(cmd::TogglePlay{});
    else if (entry.payload == "action:toggle_pr")
        dispatchCommand(cmd::TogglePianoRoll{});
    else if (entry.payload == "action:toggle_browser")
        dispatchCommand(cmd::ToggleBrowser{});
    else if (entry.payload == "action:undo")
        dispatchCommand(cmd::Undo{});
    else if (entry.payload == "action:redo")
        dispatchCommand(cmd::Redo{});
    else if (entry.payload == "action:scan")
        dispatchCommand(cmd::ScanPlugins{});
    else if (entry.payload.rfind("inst:", 0) == 0)
        dispatchCommand(cmd::LoadInstrumentPlugin{router_.cursor().channel, entry.payload.substr(5)});
    else if (entry.payload.rfind("fx:", 0) == 0)
    {
        const CommandTarget target = (router_.cursor().mixerStrip == 0)
            ? CommandTarget{TargetKind::Master, 0}
            : CommandTarget{TargetKind::MixerInsert, router_.cursor().mixerStrip};
        dispatchCommand(cmd::AppendFxPlugin{target, entry.payload.substr(3)});
    }
}

void WorkspaceComponent::openPluginEditorWindow(IPluginNode* plugin, const std::string& title)
{
    closePluginEditorWindow(nullptr);
    if (plugin != nullptr && plugin->usesExternalEditorWindow())
    {
        if (plugin->openExternalEditor(title))
        {
            activeExternalEditorPlugin_ = plugin;
            return;
        }
        state_.pollPluginHealth();
        refreshViews();
        return;
    }

    activeEditorPlugin_ = plugin;
    auto safeThis = juce::Component::SafePointer<WorkspaceComponent>(this);
    editorWindow_ = std::make_unique<PluginEditorWindow>(plugin, title, [safeThis]() {
        juce::MessageManager::callAsync([safeThis]() {
            if (safeThis != nullptr)
            {
                safeThis->closePluginEditorWindow(nullptr);
                safeThis->router_.closeFuzzyPalette();
                safeThis->grabKeyboardFocus();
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
}

void WorkspaceComponent::setOnQuitCallback(std::function<void()> cb)
{
    onQuitRequested_ = std::move(cb);
}

void WorkspaceComponent::pollPluginHealth()
{
    state_.pollPluginHealth();
    refreshViews();
}

void WorkspaceComponent::timerCallback()
{
    state_.reapTrashQueue();
    state_.pollSampleLoader();
    state_.pollPluginHealth();
    Logger::instance().drainRtEvents();
    refreshViews();
}

GridContext WorkspaceComponent::makeGridContext() const
{
    GridContext ctx;
    ctx.numChannels = state_.channelCount();
    ctx.patternLength = state_.patternLength();
    ctx.readStep = [this](int ch, int step) { return state_.stepAt(ch, step); };
    ctx.pianoRollVisible = state_.pianoRollVisible();
    ctx.browserVisible = state_.browserVisible();
    ctx.playlistVisible = state_.playlistVisible();
    ctx.gridSnapTicks = kTicksPerSixteenth;
    ctx.playlistSnapTicks = kTicksPerBar;
    ctx.browserItemCount = browserPane_.itemCount();
    ctx.yankPianoRollNotes = [this](int ch, int64_t minT, int64_t maxT, int minN, int maxN) -> PianoRollYankBuffer {
        if (ch < 0 || ch >= state_.channelCount())
            return {};
        return state_.channels()[static_cast<std::size_t>(ch)].pianoRoll.yankRange(minT, maxT, minN, maxN);
    };
    ctx.yankPlaylistClips = [this](int minTr, int maxTr, int64_t minT, int64_t maxT) -> PlaylistYankBuffer {
        return state_.playlist().yankRange(minTr, maxTr, minT, maxT);
    };
    return ctx;
}

void WorkspaceComponent::syncFocusFromMouse(FocusedPane pane, CursorPos cursor)
{
    router_.syncFocusAndCursor(pane, cursor, makeGridContext());
    state_.setFocusedCursorForReload(router_.cursor());
    refreshViews();
}

} // namespace leeos
