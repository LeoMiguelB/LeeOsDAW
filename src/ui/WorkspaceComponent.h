#pragma once

#include "engine/AudioEngine.h"
#include "engine/DeviceController.h"
#include "model/ExitConfirmModel.h"
#include "model/HelpModel.h"
#include "model/ModalInputRouter.h"
#include "model/PaneLayout.h"
#include "model/PluginCatalog.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"
#include "model/SamplePickerModel.h"
#include "ui/BrowserPane.h"
#include "ui/ChannelRackPane.h"
#include "ui/FuzzyPaletteOverlay.h"
#include "ui/IFileDialogBackend.h"
#include "ui/MixerPane.h"
#include "ui/ExportProgressOverlay.h"
#include "ui/PathsManagerOverlay.h"
#include "ui/PianoRollPane.h"
#include "ui/PlaylistPane.h"
#include "ui/PluginEditorWindow.h"
#include "ui/ExitConfirmOverlay.h"
#include "ui/HelpOverlay.h"
#include "ui/SamplePickerOverlay.h"
#include "ui/StatuslineBar.h"
#include "ui/TransportBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace leeos
{

class WorkspaceComponent : public juce::Component,
                           public juce::DragAndDropContainer,
                           private juce::Timer
{
public:
    WorkspaceComponent(AudioEngine& engine,
                       ProjectState& state,
                       DeviceController* deviceController = nullptr,
                       PluginCatalog* pluginCatalog = nullptr);
    ~WorkspaceComponent() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusLost(FocusChangeType cause) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

    void handleKeyInput(const KeyInput& key);
    void handlePasteText(std::string_view rawText);
    void dispatchCommand(const ProjectCommand& cmd);

    using ClipboardReader = std::function<std::string()>;
    void setClipboardReader(ClipboardReader reader) { clipboardReader_ = std::move(reader); }
    void setFileDialogBackend(std::unique_ptr<IFileDialogBackend> backend) { fileDialogBackend_ = std::move(backend); }

    void simulateStepClick(int channel, int step);
    void simulateFillSteps(int channel, int every, StepFillMode mode);
    void simulateMiniPreviewClick(int channel);
    void simulateSplitterDrag(PaneSplitterId splitter, int x, int y);
    void simulateMixerFaderDrag(int stripIndex, float gainDb);
    void simulatePianoRollClick(int64_t tick, int midiNote);
    void simulatePlaylistClick(int trackIndex, int64_t startTick);
    void simulatePlaylistFileDrop(const std::vector<std::string>& paths, int trackIndex, int64_t startTick);
    void simulateChannelRackFileDrop(const std::vector<std::string>& paths, int targetRow);
    void simulatePlaylistClipDrag(uint32_t clipId, int newTrack, int64_t newStartTick);
    void simulateAuditionTicks(int ticks);
    size_t pendingAuditionCount() const noexcept { return pendingAuditions_.size(); }
    bool activateFuzzyPaletteSelection();
    bool simulateFuzzyRowClick(int row);

    void refreshViews();
    void pollPluginHealth();
    void notifyHostWindowMovedOrResized();
    void setOnQuitCallback(std::function<void()> cb);
    void setOnTitleStateChangedCallback(std::function<void(bool isDirty, const std::string& projectPath)> cb);
    void requestQuit();

    const ModalInputRouter& router() const noexcept { return router_; }
    const ProjectState& state() const noexcept { return state_; }
    const AudioEngine& engine() const noexcept { return engine_; }
    const FuzzyPaletteOverlay& fuzzyPalette() const noexcept { return fuzzyPalette_; }
    const SamplePickerModel& samplePickerModel() const noexcept { return samplePickerModel_; }
    const SamplePickerOverlay& samplePickerOverlay() const noexcept { return samplePickerOverlay_; }
    SamplePickerOverlay& samplePickerOverlay() noexcept { return samplePickerOverlay_; }
    const PathsManagerOverlay& pathsManagerOverlay() const noexcept { return pathsManagerOverlay_; }
    PathsManagerOverlay& pathsManagerOverlay() noexcept { return pathsManagerOverlay_; }
    const ExportProgressOverlay& exportProgressOverlay() const noexcept { return exportProgressOverlay_; }
    ExportProgressOverlay& exportProgressOverlay() noexcept { return exportProgressOverlay_; }
    const HelpModel& helpModel() const noexcept { return helpModel_; }
    const HelpOverlay& helpOverlay() const noexcept { return helpOverlay_; }
    HelpOverlay& helpOverlay() noexcept { return helpOverlay_; }
    const ExitConfirmModel& exitConfirmModel() const noexcept { return exitConfirmModel_; }
    const ExitConfirmOverlay& exitConfirmOverlay() const noexcept { return exitConfirmOverlay_; }
    ExitConfirmOverlay& exitConfirmOverlay() noexcept { return exitConfirmOverlay_; }
    const PaneLayout& paneLayout() const noexcept { return paneLayout_; }
    PlaylistPane& playlistPane() noexcept { return playlistPane_; }
    PianoRollPane& pianoRollPane() noexcept { return pianoRollPane_; }
    ChannelRackPane& channelRackPane() noexcept { return channelRackPane_; }
    BrowserPane& browserPane() noexcept { return browserPane_; }
    MixerPane& mixerPane() noexcept { return mixerPane_; }
    TransportBar& transportBar() noexcept { return transportBar_; }
    StatuslineBar& statuslineBar() noexcept { return statuslineBar_; }

private:
    class WorkspaceMouseFocusListener;

    void timerCallback() override;
    GridContext makeGridContext() const;
    void syncFocusFromMouse(FocusedPane pane, CursorPos cursor);
    void rebuildFuzzyEntries();
    void executeFuzzyEntry(const FuzzyEntry& entry);
    void openSamplePickerModal(int targetChannel, bool forPlaylist = false, int playlistTrack = 0, int64_t playlistTick = 0);
    void openDirectoryPickerModal(DirectoryPickPurpose purpose, const std::string& initialDir = {}, bool returnToPathsManager = false);
    void handleDirectorySelected(const std::string& dir);
    void openPathsManagerModal(int initialTab = 0);
    void closePathsManagerModal();
    void openHelpModal(int pageIndex = 0);
    void closeHelpModal();
    void syncHelpOverlayLayout();
    void openExitConfirmModal();
    void closeExitConfirmModal();
    void handleExitConfirmAction(ExitConfirmAction action);
    void handlePathsManagerResult(const PathsManagerKeyResult& res);
    void closeSamplePickerModal(bool stopAudition);
    void handleSamplePickerResult(const SamplePickerKeyResult& res);
    void triggerSamplePickerPreview(bool forceAudition);
    void launchOsAudioFileDialog(int targetChannel, bool forPlaylist = false, int playlistTrack = 0, int64_t playlistTick = 0);
    void launchOsFolderDialog();
    void launchOsSaveProjectDialog();
    void launchOsOpenProjectDialog();
    void launchOsExportWavDialog(ExportFormat format);
    std::string formatTargetChannelLabel(int ch) const;
    std::string formatSamplePickerTargetLabel() const;
    EditorHostBounds currentHostEditorBounds() const;
    uint64_t currentNativeParentHandle() const noexcept;
    void applyPluginEditorAttached(bool attached);
    void openPluginEditorWindow(IPluginNode* plugin, const std::string& title);
    void closePluginEditorWindow(IPluginNode* onlyIfMatching = nullptr);
    void scheduleAuditionNote(int channel, int midiNote, float velocity);
    void tickAuditions();
    void clearAuditions();

    struct PendingAudition
    {
        int channel = 0;
        int midiNote = 60;
        int ticksRemaining = 6;
    };

    AudioEngine& engine_;
    ProjectState& state_;
    DeviceController* deviceController_ = nullptr;
    PluginCatalog* pluginCatalog_ = nullptr;
    ModalInputRouter router_;
    HeldKeyTracker heldKeys_;
    std::vector<PendingAudition> pendingAuditions_;
    std::function<void()> onQuitRequested_;
    std::function<void(bool isDirty, const std::string& projectPath)> onTitleStateChanged_;
    bool lastNotifiedDirty_ = false;
    std::string lastNotifiedPath_;

    TransportBar transportBar_;
    BrowserPane browserPane_;
    ChannelRackPane channelRackPane_;
    PianoRollPane pianoRollPane_;
    PlaylistPane playlistPane_;
    MixerPane mixerPane_;
    StatuslineBar statuslineBar_;
    FuzzyPaletteOverlay fuzzyPalette_;
    SamplePickerModel samplePickerModel_;
    SamplePickerOverlay samplePickerOverlay_;
    PathsManagerOverlay pathsManagerOverlay_;
    ExportProgressOverlay exportProgressOverlay_;
    HelpModel helpModel_;
    HelpOverlay helpOverlay_;
    ExitConfirmModel exitConfirmModel_;
    ExitConfirmOverlay exitConfirmOverlay_;
    bool returnToPathsManagerOnClose_ = false;
    ClipboardReader clipboardReader_;
    std::unique_ptr<IFileDialogBackend> fileDialogBackend_;
    IPluginNode* activeEditorPlugin_ = nullptr;
    IPluginNode* activeExternalEditorPlugin_ = nullptr;
    std::unique_ptr<PluginEditorWindow> editorWindow_;
    std::unique_ptr<WorkspaceMouseFocusListener> mouseFocusListener_;
    PaneLayout paneLayout_;
    WorkspacePaneRects lastPaneRects_{};
    PaneSplitterId activeSplitter_ = PaneSplitterId::None;
};

} // namespace leeos
