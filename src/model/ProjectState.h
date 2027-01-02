#pragma once

#include "engine/AudioEngine.h"
#include "engine/EngineConstants.h"
#include "engine/MixerDag.h"
#include "engine/PluginNode.h"
#include "engine/PluginSandboxManager.h"
#include "engine/SampleData.h"
#include "engine/SampleLoader.h"
#include "model/AutoSaveController.h"
#include "model/PathsManagerModel.h"
#include "model/PianoRoll.h"
#include "model/Playlist.h"
#include "model/ProjectCommand.h"
#include "model/ProjectSerializer.h"
#include "model/SampleLibraryIndex.h"
#include "model/UndoStack.h"

#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace leeos
{

inline float dbToLinear(float db) noexcept
{
    return (db <= -60.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
}

struct FxSlotModel
{
    IPluginNode* plugin = nullptr;
    std::string pluginId;
    std::string pluginName;
    std::string pluginPath;
    std::string format;
    bool bypassed = false;
};

struct ChannelModel
{
    std::string name;
    std::string samplePath;
    uint64_t stepMask = 0;
    const SampleData* activeSample = nullptr;
    float gainDb = 0.0f;
    float pan = 0.0f;
    int pitchSemitones = 0;
    bool mute = false;
    bool solo = false;
    bool cutSelf = false;
    int targetInsert = kMasterNodeId;

    // Phase 2
    PianoRollClip pianoRoll;
    IPluginNode* instrumentPlugin = nullptr;
    std::string instrumentPluginId;
    std::string instrumentPluginName;
    std::string instrumentPluginPath;
    std::string instrumentPluginFormat;

    // FL-style synced [AUDIO] Channel Rack rows
    ChannelKind kind = ChannelKind::Sampler;
    std::string linkedAudioSamplePath;
    uint32_t linkedAudioClipId = 0;
};

class ProjectState
{
public:
    using PluginFactory = std::function<std::shared_ptr<IPluginNode>(
        const std::string& queryOrId, bool isInstrument, std::string& outError)>;
    using PluginScanCallback = std::function<std::string(const std::string& directory)>;
    using OpenEditorCallback = std::function<void(IPluginNode* plugin, const std::string& title)>;
    using CloseEditorCallback = std::function<void(IPluginNode* plugin)>;
    using EditorAttachedChangedCallback = std::function<void(bool attached)>;

    ProjectState(AudioEngine& engine, SampleLoader& loader, bool createDefaultChannels = true);
    ~ProjectState();

    ProjectState(const ProjectState&) = delete;
    ProjectState& operator=(const ProjectState&) = delete;

    void setPluginFactory(PluginFactory factory) { pluginFactory_ = std::move(factory); }
    void setPluginScanCallback(PluginScanCallback cb) { pluginScanCallback_ = std::move(cb); }
    void setClearBlacklistCallback(std::function<void()> cb) { clearBlacklistCallback_ = std::move(cb); }
    void setOpenEditorCallback(OpenEditorCallback cb) { openEditorCallback_ = std::move(cb); }
    void setCloseEditorCallback(CloseEditorCallback cb) { closeEditorCallback_ = std::move(cb); }
    void setExternalEditorClosedCallback(CloseEditorCallback cb) { externalEditorClosedCallback_ = std::move(cb); }
    void setEditorAttachedChangedCallback(EditorAttachedChangedCallback cb) { editorAttachedChangedCallback_ = std::move(cb); }

    bool pluginEditorAttached() const noexcept { return pluginEditorAttached_; }
    void setPluginEditorAttachedFromWindow(bool attached);

    PluginSandboxManager& sandboxManager() noexcept { return sandboxManager_; }
    const PluginSandboxManager& sandboxManager() const noexcept { return sandboxManager_; }
    HealthPollSummary pollPluginHealth();
    bool reloadPlugin(const CommandTarget& target, int slot, bool useFocusedTarget = false);
    void refreshPluginStateCaches();
    void setFocusedCursorForReload(CursorPos cursor) noexcept { focusedCursor_ = cursor; }

    void applyCommand(const ProjectCommand& cmd);
    void pollSampleLoader();
    size_t reapTrashQueue();

    bool rebuildAndPushPlan();
    void rebuildAndPushNoteSchedule();
    void rebuildAndPushPlaylistPlan();
    bool setNodeLatencyForTest(int nodeId, int latencySamples);
    bool addMixerEdge(int fromNode, int toNode);
    bool addMixerSend(int fromNode, int toNode, float gainDb, SendTapPoint tapPoint);
    bool removeMixerSend(int fromNode, int toNode);

    // Phase 3: Multi-pattern, Playlist, Recording & Export
    void selectPattern(int patternIndex, const std::string& name = {});
    bool cyclePattern(int delta);
    bool createNewPattern(const std::string& name = {});
    int livePatternCount() const noexcept;
    bool deleteChannel(int ch);
    bool cloneChannel(int ch);
    bool moveChannel(int fromIndex, int toIndex);
    void setTransportMode(TransportMode mode);
    ExportResult exportToWav(const std::string& path,
                             ExportFormat format,
                             const ExportProgressCallback& onProgress = {},
                             const std::atomic<bool>* cancelFlag = nullptr);

    struct ExportSnapshot
    {
        bool active = false;
        bool cancelled = false;
        int framesDone = 0;
        int totalFrames = 0;
        float fraction = 0.0f;
        ExportPhase phase = ExportPhase::Rendering;
        ExportFormat format = ExportFormat::Wav32Float;
        std::string outputPath;
    };

    bool startExportAsync(const std::string& path, ExportFormat format);
    bool pollExport();
    void cancelExport();
    bool isExporting() const noexcept { return exportActive_.load(std::memory_order_acquire); }
    void setExportingForTest(bool exporting) noexcept { exportActive_.store(exporting, std::memory_order_release); }
    ExportSnapshot exportSnapshot() const;
    bool startRecording(const std::string& outputPath, bool spawnWriterThread = true);
    CompletedRecording stopRecordingAndImportClip();

    // Direct Phase 2 plugin / Piano Roll helpers (also used by commands & tests)
    bool setChannelInstrumentPlugin(int ch, std::shared_ptr<IPluginNode> plugin);
    bool appendMixerFxPlugin(int nodeId, std::shared_ptr<IPluginNode> plugin);
    bool toggleMixerFxBypass(int nodeId, int slot);
    bool removeMixerFxPlugin(int nodeId, int slot);
    bool reorderMixerFxPlugin(int nodeId, int fromSlot, int toSlot);
    bool setPluginParamNormalized(const CommandTarget& target, int slot, const std::string& paramQuery, float value);
    IPluginNode* resolvePlugin(const CommandTarget& target, int slot) const noexcept;

    // Undo / Redo & Serialization
    void beginUndoTransaction();
    void commitUndoTransaction();
    void cancelUndoTransaction();
    ProjectSnapshot captureSnapshot() const;
    bool restoreSnapshot(const ProjectSnapshot& snapshot);
    bool undo();
    bool redo();
    bool canUndo() const noexcept { return undoStack_.canUndo(); }
    bool canRedo() const noexcept { return undoStack_.canRedo(); }
    size_t undoDepth() const noexcept { return undoStack_.undoSize(); }
    size_t redoDepth() const noexcept { return undoStack_.redoSize(); }

    SerializeResult saveToFile(const std::string& path = {});
    DeserializeResult loadFromFile(const std::string& path);
    const std::string& currentProjectPath() const noexcept { return currentProjectPath_; }

    void configureAutoSave(const std::filesystem::path& configJsonPath,
                           const std::filesystem::path& autosavesDir);
    AutoSaveController& autoSaveController() noexcept { return autoSave_; }
    const AutoSaveController& autoSaveController() const noexcept { return autoSave_; }
    bool isDirtySinceAutoSave() const noexcept { return stateRevision_ != lastAutoSavedRevision_; }
    uint64_t stateRevision() const noexcept { return stateRevision_; }
    bool pollAutoSave();
    bool writeAutoSaveSnapshot(std::string* outPath = nullptr, std::string* outError = nullptr);

    // Read-only accessors
    const std::vector<ChannelModel>& channels() const noexcept { return channels_; }
    std::vector<ChannelModel>& channelsMutable() noexcept { return channels_; }
    int channelCount() const noexcept { return static_cast<int>(channels_.size()); }
    bool stepAt(int ch, int step) const noexcept;
    int patternLength() const noexcept { return patternLength_; }
    double bpm() const noexcept { return bpm_; }
    bool isPlaying() const noexcept { return isPlaying_; }

    const std::array<MixerNodeSpec, kNumMixerNodes>& mixerNodes() const noexcept { return mixerNodes_; }
    const std::array<std::vector<FxSlotModel>, kNumMixerNodes>& mixerFxSlots() const noexcept { return mixerFxSlots_; }
    const std::vector<MixerEdgeSpec>& mixerEdges() const noexcept { return mixerEdges_; }

    size_t livePlanCount() const noexcept { return livePlans_.size(); }
    size_t liveSampleCount() const noexcept { return liveSamples_.size(); }
    size_t livePluginCount() const noexcept { return livePlugins_.size(); }
    size_t liveScheduleCount() const noexcept { return liveSchedules_.size(); }
    size_t livePlaylistPlanCount() const noexcept { return livePlaylistPlans_.size(); }

    TransportMode transportMode() const noexcept { return transportMode_; }
    int activePatternIndex() const noexcept { return activePatternIndex_; }
    const std::vector<PatternData>& patterns() const noexcept { return patterns_; }
    const PlaylistModel& playlist() const noexcept { return playlist_; }
    PlaylistModel& playlistMutable() noexcept { return playlist_; }
    bool playlistVisible() const noexcept { return playlistVisible_; }
    bool playlistStretchMode() const noexcept { return playlistStretchMode_; }
    int armedInsert() const noexcept { return engine_.recorder().armedInsert(); }
    bool isRecording() const noexcept { return engine_.recorder().isRecording(); }
    bool isMidiRecording() const noexcept { return midiRecording_; }
    const std::bitset<128>& heldLiveNotes() const noexcept { return heldLiveNotes_; }

    const std::string& lastStatusMessage() const noexcept { return lastStatusMessage_; }
    const std::string& lastError() const noexcept { return lastError_; }
    bool isDirty() const noexcept { return dirty_; }
    void markDirty() noexcept { dirty_ = true; }
    void clearDirty() noexcept { dirty_ = false; }
    bool quitRequested() const noexcept { return quitRequested_; }
    void clearQuitRequest() noexcept { quitRequested_ = false; }
    bool exitConfirmationRequested() const noexcept { return exitConfirmationRequested_; }
    void clearExitConfirmationRequest() noexcept { exitConfirmationRequested_ = false; }
    bool pendingQuitAfterSave() const noexcept { return pendingQuitAfterSave_; }
    void cancelPendingQuitAfterSave() noexcept { pendingQuitAfterSave_ = false; }
    FocusedPane focusedPane() const noexcept { return focusedPane_; }
    bool pianoRollVisible() const noexcept { return pianoRollVisible_; }
    bool browserVisible() const noexcept { return browserVisible_; }
    const std::string& browserDirectory() const noexcept { return browserDirectory_; }
    bool fuzzyPaletteRequested() const noexcept { return fuzzyPaletteRequested_; }
    FuzzyPaletteFilter fuzzyPaletteFilter() const noexcept { return fuzzyPaletteFilter_; }
    void clearFuzzyPaletteRequest() noexcept { fuzzyPaletteRequested_ = false; }
    bool ghostNotesEnabled() const noexcept { return ghostNotesEnabled_; }
    void setGhostNotesEnabled(bool enabled) noexcept { ghostNotesEnabled_ = enabled; }
    bool metronomeEnabled() const noexcept { return metronomeEnabled_; }
    void setMetronomeEnabled(bool enabled) noexcept { metronomeEnabled_ = enabled; }
    int metronomeCountInBars() const noexcept { return metronomeCountInBars_; }
    int countInBarsRemaining() const noexcept
    {
        return engine_.telemetry().countInBarsRemaining.load(std::memory_order_relaxed);
    }
    void setMetronomeCountInBars(int bars) noexcept { metronomeCountInBars_ = bars; }

    struct SamplePickerRequest
    {
        int targetChannel = 0;
        bool openOsDialog = false;
        bool forPlaylist = false;
        int playlistTrack = 0;
        int64_t playlistTick = 0;
    };
    std::optional<SamplePickerRequest> consumeSamplePickerRequest() noexcept
    {
        auto req = samplePickerRequest_;
        samplePickerRequest_.reset();
        return req;
    }

    struct FileDialogRequest
    {
        enum class Kind : uint8_t
        {
            OpenAudio,
            OpenDirectory,
            SaveProject,
            OpenProject,
            SaveExportWav
        };

        Kind kind = Kind::OpenAudio;
        int targetChannel = 0;
        bool pickDirectory = false;
        bool forPlaylist = false;
        int playlistTrack = 0;
        int64_t playlistTick = 0;
        ExportFormat exportFormat = ExportFormat::Wav32Float;
    };
    std::optional<FileDialogRequest> consumeFileDialogRequest() noexcept
    {
        auto req = fileDialogRequest_;
        fileDialogRequest_.reset();
        return req;
    }

    struct PathsManagerRequest
    {
        int initialTab = 0;
    };

    struct HelpRequest
    {
        int pageIndex = 0;
    };

    std::optional<HelpRequest> consumeHelpRequest() noexcept
    {
        auto req = helpRequest_;
        helpRequest_.reset();
        return req;
    }

    struct DirectoryPickerRequest
    {
        DirectoryPickPurpose purpose = DirectoryPickPurpose::AddSampleRoot;
        std::string initialDir;
    };

    std::optional<PathsManagerRequest> consumePathsManagerRequest() noexcept
    {
        auto req = pathsManagerRequest_;
        pathsManagerRequest_.reset();
        return req;
    }

    std::optional<DirectoryPickerRequest> consumeDirectoryPickerRequest() noexcept
    {
        auto req = directoryPickerRequest_;
        directoryPickerRequest_.reset();
        return req;
    }

    PathsManagerModel& pathsManager() noexcept { return pathsManager_; }
    const PathsManagerModel& pathsManager() const noexcept { return pathsManager_; }
    void setPathsFilePath(const std::filesystem::path& pathsJsonPath,
                          const std::filesystem::path& legacyBrowserRootsPath = {},
                          const std::vector<std::string>& defaultPluginPaths = {});

    // Library roots & async sample index
    void setLibraryRootsFilePath(const std::filesystem::path& path);
    void replaceSampleIndexExecutor(std::unique_ptr<ISampleIndexExecutor> executor);
    bool loadLibraryRootsFromDisk();
    bool saveLibraryRootsToDisk() const;
    bool addLibraryRoot(const std::string& dir);
    bool removeLibraryRoot(int index);
    bool pollLibraryIndex();
    const std::vector<std::string>& libraryRoots() const noexcept { return libraryRoots_; }
    SampleLibraryIndex& sampleLibraryIndex() noexcept { return *sampleLibraryIndex_; }
    const SampleLibraryIndex& sampleLibraryIndex() const noexcept { return *sampleLibraryIndex_; }

    // Preview decoding & RT-safe audition
    uint64_t requestSamplePreview(const std::string& path, bool auditionWhenReady);
    void auditionCurrentPreview();
    void auditionSampleData(std::shared_ptr<const SampleData> data);
    void stopAudition();
    const std::optional<SamplePreviewInfo>& latestPreviewInfo() const noexcept { return latestPreviewInfo_; }
    void clearLatestPreview() noexcept;
    uint64_t latestPreviewRequestId() const noexcept { return latestPreviewRequestId_; }
    size_t liveAuditionSampleCount() const noexcept { return liveAuditionSamples_.size(); }

    void clearError() noexcept { lastError_.clear(); }
    GridSnap pianoRollSnap() const noexcept { return pianoRollSnap_; }
    GridSnap playlistSnap() const noexcept { return playlistSnap_; }
    bool stepViewOverride() const noexcept { return stepViewOverride_; }

private:
    void pushChannelParams(int ch);
    void pushChannelSteps(int ch);
    void syncMixerNodeFxSpecs(int nodeId);
    void syncActivePatternFromChannels();
    void syncChannelsFromActivePattern();
    void pushAllChannelsToEngine();
    bool isSampleReferenced(const SampleData* ptr) const noexcept;
    void pruneUnusedRetiredSamples();
    void pruneUnusedRetiredPlugins();
    bool isUndoableCommand(const ProjectCommand& cmd) const noexcept;

    AudioEngine& engine_;
    SampleLoader& loader_;

    std::vector<ChannelModel> channels_;
    int patternLength_ = kDefaultPatternSteps;
    double bpm_ = 120.0;
    bool isPlaying_ = false;
    FocusedPane focusedPane_ = FocusedPane::ChannelRack;
    bool pianoRollVisible_ = false;
    bool browserVisible_ = false;
    bool playlistVisible_ = false;
    bool playlistStretchMode_ = false;
    bool ghostNotesEnabled_ = true;
    bool metronomeEnabled_ = false;
    int metronomeCountInBars_ = 0;
    bool stepViewOverride_ = false;
    GridSnap pianoRollSnap_ = GridSnap::Sixteenth;
    GridSnap playlistSnap_ = GridSnap::Bar;
    std::string browserDirectory_;
    bool fuzzyPaletteRequested_ = false;
    FuzzyPaletteFilter fuzzyPaletteFilter_ = FuzzyPaletteFilter::All;
    bool explicitTransportMode_ = false;
    std::optional<SamplePickerRequest> samplePickerRequest_;
    std::optional<FileDialogRequest> fileDialogRequest_;
    std::optional<PathsManagerRequest> pathsManagerRequest_;
    std::optional<HelpRequest> helpRequest_;
    std::optional<DirectoryPickerRequest> directoryPickerRequest_;
    bool dirty_ = false;
    bool quitRequested_ = false;
    bool exitConfirmationRequested_ = false;
    bool pendingQuitAfterSave_ = false;

    PathsManagerModel pathsManager_;
    std::filesystem::path rootsFilePath_;
    std::vector<std::string> libraryRoots_;
    std::unique_ptr<SampleLibraryIndex> sampleLibraryIndex_;

    uint64_t latestPreviewRequestId_ = 0;
    bool autoAuditionPending_ = false;
    std::optional<SamplePreviewInfo> latestPreviewInfo_;
    std::shared_ptr<const SampleData> latestPreviewSample_;
    std::vector<std::shared_ptr<const SampleData>> liveAuditionSamples_;

    TransportMode transportMode_ = TransportMode::Pattern;
    int activePatternIndex_ = 0;
    std::vector<PatternData> patterns_;
    PlaylistModel playlist_;
    std::vector<std::unique_ptr<CompiledPlaylistPlan>> livePlaylistPlans_;

    std::array<MixerNodeSpec, kNumMixerNodes> mixerNodes_{};
    std::array<std::vector<FxSlotModel>, kNumMixerNodes> mixerFxSlots_{};
    std::vector<MixerEdgeSpec> mixerEdges_;

    std::vector<std::unique_ptr<CompiledAudioPlan>> livePlans_;
    std::vector<std::shared_ptr<const SampleData>> liveSamples_;
    std::vector<std::shared_ptr<IPluginNode>> livePlugins_;
    std::vector<std::unique_ptr<CompiledNoteSchedule>> liveSchedules_;
    std::unordered_map<std::string, std::shared_ptr<const SampleData>> sampleCacheByPath_;

    UndoStack undoStack_;
    bool inUndoTransaction_ = false;
    bool transactionMutated_ = false;
    std::optional<size_t> transactionCmdIndex_;
    std::optional<ProjectSnapshot> pendingTransactionSnapshot_;
    std::string currentProjectPath_;
    AutoSaveController autoSave_;
    uint64_t stateRevision_ = 0;
    uint64_t lastAutoSavedRevision_ = 0;

    PluginFactory pluginFactory_;
    PluginScanCallback pluginScanCallback_;
    std::function<void()> clearBlacklistCallback_;
    OpenEditorCallback openEditorCallback_;
    CloseEditorCallback closeEditorCallback_;
    CloseEditorCallback externalEditorClosedCallback_;
    EditorAttachedChangedCallback editorAttachedChangedCallback_;
    bool pluginEditorAttached_ = true;
    PluginSandboxManager sandboxManager_;
    CursorPos focusedCursor_{};

    struct ActiveRecordedNote
    {
        int64_t startTick = 0;
        float velocity = 0.8f;
    };
    int64_t currentPatternTickForRecording() const noexcept;
    void finalizeRecordedNote(int channel, int midiNote, int64_t endTick);
    void finalizeAllRecordedNotes(int64_t endTick);

    bool midiRecording_ = false;
    bool offlineBounceMode_ = false;
    std::bitset<128> heldLiveNotes_{};
    std::unordered_map<int, ActiveRecordedNote> activeRecordedNotes_;

    std::string lastStatusMessage_;
    std::string lastError_;

    std::atomic<bool> exportActive_{false};
    std::atomic<bool> exportDone_{false};
    std::atomic<bool> exportCancelRequested_{false};
    std::atomic<int> exportFramesDone_{0};
    std::atomic<int> exportTotalFrames_{0};
    std::atomic<int> exportPhase_{0};
    ExportFormat exportFormat_ = ExportFormat::Wav32Float;
    std::string exportOutputPath_;
    ExportResult pendingExportResult_;
    mutable std::mutex exportMutex_;
    std::thread exportThread_;
};

} // namespace leeos
