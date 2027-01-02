#pragma once

#include "engine/AudioTypes.h"
#include "engine/MixerDag.h"
#include "engine/OfflineExporter.h"
#include "engine/PluginNode.h"
#include "model/GridSnap.h"
#include "model/PaneLayout.h"
#include "model/PianoRoll.h"
#include "model/Playlist.h"
#include "model/QwertyPiano.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace leeos
{

enum class DirectoryPickPurpose : uint8_t;

enum class InputMode : uint8_t
{
    Normal,
    InsertStep,
    PlayQwerty,
    Visual,
    PlaylistGrab,
    CommandBar,
    FuzzyPalette,
    SamplePicker,
    PathsManager,
    Help,
    ExitConfirm
};

enum class GrabKind : uint8_t
{
    Move,
    ResizeEnd,
    StretchEnd
};

enum class ViewportZoomAction : uint8_t
{
    ZoomIn,
    ZoomOut,
    Reset,
    Fit,
    CenterOnCursor
};

inline const char* inputModeName(InputMode mode) noexcept
{
    switch (mode)
    {
    case InputMode::Normal:       return "NORMAL";
    case InputMode::InsertStep:   return "INSERT";
    case InputMode::PlayQwerty:   return "PLAY";
    case InputMode::Visual:       return "VISUAL";
    case InputMode::PlaylistGrab: return "GRAB";
    case InputMode::CommandBar:   return "COMMAND";
    case InputMode::FuzzyPalette: return "PALETTE";
    case InputMode::SamplePicker: return "PICKER";
    case InputMode::PathsManager: return "PATHS";
    case InputMode::Help:         return "HELP";
    case InputMode::ExitConfirm:  return "EXIT CONFIRM";
    }
    return "NORMAL";
}

enum class FocusedPane : uint8_t
{
    ChannelRack,
    Mixer,
    PianoRoll,
    Browser,
    Playlist
};

inline const char* focusedPaneName(FocusedPane pane) noexcept
{
    switch (pane)
    {
    case FocusedPane::ChannelRack: return "CHANNEL RACK";
    case FocusedPane::Mixer:       return "MIXER";
    case FocusedPane::PianoRoll:   return "PIANO ROLL";
    case FocusedPane::Browser:     return "BROWSER";
    case FocusedPane::Playlist:    return "PLAYLIST";
    }
    return "CHANNEL RACK";
}

struct CursorPos
{
    int channel = 0;         // 0-based [0, numChannels - 1]
    int step = 0;            // 0-based [0, patternLength - 1]
    int mixerStrip = 1;      // 0 = Master, 1..16 = Inserts
    int64_t noteTick = 0;    // Piano Roll cursor tick (0..patternLength*240 - 1)
    int midiNote = 60;       // Piano Roll cursor pitch (0..127, C4 = 60)
    int browserIndex = 0;    // Browser list selection index
    int fxSlot = 0;          // 0-based selected FX slot on focused mixer strip
    int playlistTrack = 0;   // 0-based [0, kMaxPlaylistTracks - 1]
    int64_t playlistTick = 0; // Playlist cursor tick (bar-snapped by default)
};

struct VisualSelection
{
    bool active = false;
    int anchorChannel = 0;
    int anchorStep = 0;
    int endChannel = 0;
    int endStep = 0;
    int64_t anchorTick = 0;
    int64_t endTick = 0;
    int anchorMidiNote = 60;
    int endMidiNote = 60;
    int anchorPlaylistTrack = 0;
    int endPlaylistTrack = 0;
    int64_t anchorPlaylistTick = 0;
    int64_t endPlaylistTick = 0;
};

struct YankBuffer
{
    int numChannels = 0;
    int numSteps = 0;
    std::vector<bool> steps; // row-major: ch * numSteps + st
};

struct KeyInput
{
    char ch = 0;
    bool isEscape = false;
    bool isEnter = false;
    bool isBackspace = false;
    bool isSpace = false;
    bool isTab = false;
    bool ctrl = false;
    bool shift = false;
    bool alt = false;
    bool isKeyUp = false;
    bool isUp = false;
    bool isDown = false;
    bool isLeft = false;
    bool isRight = false;
    // Appended last: existing aggregate initializations are positional
    // (KeyInput{ch, ..., ctrl}) and must not shift.
    bool isFunction1 = false;
};

enum class TargetKind : uint8_t
{
    Channel,
    MixerInsert,
    Master
};

struct CommandTarget
{
    TargetKind kind = TargetKind::Channel;
    int index = 0; // Channel: 0-based; MixerInsert: 1..16; Master: 0
};

enum class CutSelfAction : uint8_t
{
    Off,
    On,
    Toggle
};

// FL Studio-style step fill presets ("Fill each 2 steps", etc.).
// Replace: hits on, other steps in range off. Add: hits on, others kept.
// Toggle: hits flip. every == 0 clears the whole range.
enum class StepFillMode : uint8_t
{
    Replace,
    Add,
    Toggle
};

enum class FuzzyPaletteFilter : uint8_t
{
    All,
    EffectsOnly,
    InstrumentsOnly
};

namespace cmd
{

struct MoveCursor
{
    FocusedPane pane = FocusedPane::ChannelRack;
    int channel = 0;
    int step = 0;
    int mixerStrip = 1;
    int64_t noteTick = 0;
    int midiNote = 60;
    int browserIndex = 0;
};

struct ToggleStep
{
    int channel = 0;
    int step = 0;
};

struct SetStep
{
    int channel = 0;
    int step = 0;
    bool active = false;
};

struct ClearStepsRange
{
    int minChannel = 0;
    int maxChannel = 0;
    int minStep = 0;
    int maxStep = 0;
};

struct PasteSteps
{
    int startChannel = 0;
    int startStep = 0;
    int repeatCount = 1;
    YankBuffer buffer;
};

// Fill a channel (or channel range) with a periodic step preset, FL-style:
// hits land at minStep + offset, then every `every` steps, within
// [minStep, maxStep] (maxStep < minStep means "to the end of the pattern").
// `every == 0` clears all steps in range.
struct FillChannelSteps
{
    int minChannel = 0;          // 0-based, inclusive
    int maxChannel = 0;          // 0-based, inclusive
    bool useFocusedChannel = false; // true: ignore min/max, use the focused cursor channel
    int every = 2;               // 1..64 (0 = clear)
    int offset = 0;              // 0-based phase relative to minStep, normalized mod every
    StepFillMode mode = StepFillMode::Replace;
    int minStep = 0;             // 0-based, inclusive
    int maxStep = -1;            // 0-based, inclusive; -1 = pattern end
};

struct SetChannelInsert
{
    int channel = 0;
    int targetInsert = 0; // 0 = Master, 1..16 = Insert
};

struct CycleChannelInsert
{
    int channel = 0;
    int delta = 1;
};

struct RouteMixerNode
{
    int fromNode = 1; // 1..16
    int toNode = 0;   // 0..16
};

struct SetFaderDb
{
    CommandTarget target;
    float gainDb = 0.0f;
};

struct NudgeFaderDb
{
    CommandTarget target;
    float deltaDb = 0.0f;
};

struct SetPan
{
    CommandTarget target;
    float pan = 0.0f;
};

struct NudgePan
{
    CommandTarget target;
    float deltaPan = 0.0f;
};

struct ToggleMute
{
    CommandTarget target;
};

struct ToggleSolo
{
    CommandTarget target;
};

struct SetCutSelf
{
    int channel = 0;
    CutSelfAction action = CutSelfAction::Toggle;
};

struct SetBpm
{
    double bpm = 120.0;
};

struct SetPatternLength
{
    int steps = 16;
};

struct AddChannel
{
    std::string name;
};

struct LoadSample
{
    int channel = 0;
    std::string path;
};

struct TogglePlay
{
};

struct FocusPane
{
    FocusedPane pane = FocusedPane::ChannelRack;
};

struct TriggerLiveNote
{
    int channel = 0;
    int midiNote = 60;
    float velocity = 1.0f;
    bool isNoteOn = true;
};

struct AllNotesOff
{
};

struct Quit
{
    bool force = false;
};

struct WriteAndQuit
{
};

struct ShowStatusMessage
{
    std::string message;
    bool isError = false;
};

// Phase 2: Undo / Redo & Project Persistence
struct Undo
{
};

struct Redo
{
};

struct SaveProject
{
    std::string path;
    bool forceDialog = false;
};

struct LoadProject
{
    std::string path;
    bool forceDialog = false;
};

// Phase 2: Plugins & FX Chains
struct ScanPlugins
{
    std::string directory;
};

struct LoadInstrumentPlugin
{
    int channel = 0;
    std::string query;
};

struct AppendFxPlugin
{
    CommandTarget target;
    std::string query;
};

struct ToggleFxBypass
{
    CommandTarget target;
    int slot = 0; // 0-based
};

struct RemoveFxPlugin
{
    CommandTarget target;
    int slot = 0; // 0-based
};

struct SetPluginParam
{
    CommandTarget target;
    int slot = 0; // 0-based (ignored for Channel instrument)
    std::string paramQuery;
    float valueNormalized = 0.0f;
};

struct OpenPluginEditor
{
    CommandTarget target;
    int slot = 0; // 0-based
};

// Phase 2: Panes & Fuzzy Palette
struct TogglePianoRoll
{
};

struct ToggleBrowser
{
    std::string directory;
};

struct OpenFuzzyPalette
{
    FuzzyPaletteFilter filter = FuzzyPaletteFilter::All;
};

// Phase 2: 960 PPQN Piano Roll
struct TogglePianoRollNote
{
    int channel = 0;
    int64_t tick = 0;
    int midiNote = 60;
    int64_t durationTicks = 240;
    float velocity = 0.85f;
};

struct ToggleNoteSlide
{
    int channel = 0;
    int64_t tick = 0;
    int midiNote = 60;
};

struct ResizeNote
{
    int channel = 0;
    int64_t tick = 0;
    int midiNote = 60;
    int64_t deltaTicks = 240;
};

struct NudgeNoteVelocity
{
    int channel = 0;
    int64_t tick = 0;
    int midiNote = 60;
    float delta = 0.05f;
};

struct DeletePianoRollRange
{
    int channel = 0;
    int64_t minTick = 0;
    int64_t maxTick = 0;
    int minMidiNote = 0;
    int maxMidiNote = 127;
};

struct PastePianoRollNotes
{
    int channel = 0;
    int64_t targetTick = 0;
    int targetMidiNote = 60;
    int repeatCount = 1;
    PianoRollYankBuffer buffer;
};

struct TransposePianoRollRange
{
    int channel = 0;
    int64_t minTick = 0;
    int64_t maxTick = 0;
    int minMidiNote = 0;
    int maxMidiNote = 127;
    int semitones = 0;
};

struct QuantizePianoRollRange
{
    int channel = 0;
    int64_t minTick = 0;
    int64_t maxTick = 0;
    int minMidiNote = 0;
    int maxMidiNote = 127;
    int64_t gridTicks = 240;
};

// Phase 3: Multi-Pattern, Playlist, Stretch, Sends, Sidechain, Recording & Export
struct SelectPattern
{
    int patternIndex = 0; // 0-based
    std::string name;
};

struct ClonePattern
{
    int sourceIndex = 0; // 0-based
    bool useActiveSource = false;
    std::string name;
};

struct DeletePattern
{
    int patternIndex = 0; // 0-based
};

struct RenamePattern
{
    int patternIndex = 0; // 0-based
    bool useActivePattern = false;
    std::string name;
};

struct CyclePattern
{
    int delta = 1;
};

struct CreateNewPattern
{
    std::string name;
};

struct DeleteChannel
{
    int channelIndex = 0;
    bool useFocusedChannel = false;
};

struct CloneChannel
{
    int channelIndex = 0;
    bool useFocusedChannel = false;
};

struct MoveChannel
{
    int fromIndex = 0;
    int toIndex = 0;
};

struct SetTransportMode
{
    TransportMode mode = TransportMode::Pattern;
    bool toggle = false;
};

struct TogglePlaylist
{
};

struct TogglePlaylistClip
{
    int trackIndex = 0;
    int64_t startTick = 0;
    int64_t durationTicks = kTicksPerBar;
    int patternIndex = -1; // -1 = active pattern
};

struct AddAudioClip
{
    int trackIndex = 0;
    int64_t startTick = 0;
    std::string samplePath;
    int targetInsert = kMasterNodeId;
};

struct MovePlaylistClip
{
    uint32_t clipId = 0;
    int newTrack = 0;
    int64_t newStartTick = 0;
};

struct AddAutomationClip
{
    int trackIndex = 0;
    int64_t startTick = 0;
    int64_t durationTicks = kTicksPerBar;
    AutomationTargetKind targetKind = AutomationTargetKind::MixerGainDb;
    int targetNodeId = 1;
    float startValue = 0.0f;
    float endValue = 1.0f;
};

struct SetClipStretch
{
    uint32_t clipId = 1;
    bool enabled = true;
    float stretchRatio = 1.0f;
    float pitchSemitones = 0.0f;
    double originalBpm = 0.0;
    bool useCursorClip = false;
};

struct SetClipRoute
{
    uint32_t clipId = 0;
    int targetInsert = kMasterNodeId;
    bool useCursorClip = false;
};

struct SetClipGain
{
    uint32_t clipId = 0;
    float gainDb = 0.0f;
    bool useCursorClip = false;
};

struct SetAutomationPoints
{
    uint32_t clipId = 0;
    std::vector<AutomationPoint> points;
};

struct CreateAutomationClipForStrip
{
    int targetNodeId = 1;
    AutomationTargetKind targetKind = AutomationTargetKind::MixerGainDb;
    int64_t startTick = -1; // -1 = auto (cursor bar if playlist visible, else Bar 1)
};

struct MutePlaylistClip
{
    int trackIndex = 0;
    int64_t tick = 0;
};

struct SlicePlaylistClip
{
    int trackIndex = 0;
    int64_t sliceTick = 0;
};

struct ResizePlaylistClip
{
    int trackIndex = 0;
    int64_t tick = 0;
    int64_t deltaTicks = kTicksPerBar;
};

struct TogglePlaylistStretchMode
{
};

struct StretchPlaylistClip
{
    int trackIndex = 0;
    int64_t tick = 0;
    int64_t deltaTicks = kTicksPerBar;
};

struct FitAudioClipBars
{
    double targetBars = 1.0;
};

struct ResizeOrStretchPlaylistClipById
{
    uint32_t clipId = 0;
    int64_t newDurationTicks = kTicksPerBar;
    bool stretch = false;
};

struct DeletePlaylistRange
{
    int minTrack = 0;
    int maxTrack = 0;
    int64_t minTick = 0;
    int64_t maxTick = 0;
};

struct PastePlaylistClips
{
    int targetTrack = 0;
    int64_t targetTick = 0;
    int repeatCount = 1;
    PlaylistYankBuffer buffer;
};

struct AddMixerSend
{
    int fromNode = 1;
    int toNode = 0;
    float gainDb = 0.0f;
    SendTapPoint tapPoint = SendTapPoint::PostFader;
};

struct RemoveMixerSend
{
    int fromNode = 1;
    int toNode = 0;
};

struct ArmMixerInsert
{
    int insertNodeId = 0; // 1..16, or 0 = disarm
};

struct ToggleRecording
{
    std::string outputPath;
};

struct ExportAudio
{
    std::string outputPath;
    ExportFormat format = ExportFormat::Wav32Float;
    bool forceDialog = false;
};

struct SetSandboxMode
{
    SandboxMode mode = SandboxMode::PerPlugin;
};

enum class EditorAttachAction : uint8_t
{
    Attach,
    Detach,
    Toggle
};

struct SetPluginEditorAttached
{
    EditorAttachAction action = EditorAttachAction::Toggle;
};

struct ReloadPlugin
{
    CommandTarget target{};
    int slot = 0; // 0-based for FX slots (ignored for Channel instrument)
    bool useFocusedTarget = false;
};

struct TogglePause
{
};

struct SetGridSnap
{
    GridSnap snap = GridSnap::Sixteenth;
    bool cycle = false;
    int targetPane = 0; // 0 = focused timeline pane, 1 = Piano Roll, 2 = Playlist
};

struct RenameChannel
{
    int channel = 0;
    std::string name;
    bool useFocusedChannel = false;
};

struct ClearPianoRollChannel
{
    int channel = 0;
    bool useFocusedChannel = false;
};

struct SetChannelPitch
{
    int channel = 0;
    bool useFocusedChannel = false;
    int semitones = 0;
};

struct ResizePianoRollRange
{
    int channel = 0;
    int64_t minTick = 0;
    int64_t maxTick = 0;
    int minMidiNote = 0;
    int maxMidiNote = 127;
    int64_t deltaTicks = 240;
};

struct ResizePlaylistRange
{
    int minTrack = 0;
    int maxTrack = 0;
    int64_t minTick = 0;
    int64_t maxTick = 0;
    int64_t deltaTicks = kTicksPerBar;
};

struct ResizePane
{
    PaneResizeAction action = PaneResizeAction::Equalize;
    FocusedPane pane = FocusedPane::ChannelRack;
    int count = 1;
};

struct ToggleStepView
{
};

struct OpenChannelPianoRoll
{
    int channel = 0;
};

struct OpenSamplePicker
{
    int targetChannel = 0;
    bool useFocusedChannel = true;
    bool openOsDialog = false;
    bool forPlaylist = false;
    int playlistTrack = 0;
    int64_t playlistTick = 0;
};

struct OpenFileDialog
{
    int targetChannel = 0;
    bool pickDirectory = false;
    bool forPlaylist = false;
    int playlistTrack = 0;
    int64_t playlistTick = 0;
};

struct AddLibraryRoot
{
    std::string directory;
};

struct RemoveLibraryRoot
{
    int index = 0;
};

struct ListLibraryRoots
{
};

struct AuditionSample
{
    std::string path;
};

struct StopAudition
{
};

struct LoadSampleNewChannel
{
    std::string path;
};

struct SetPlayheadTick
{
    int64_t tick = 0;
    bool startPlaying = false;
};

struct BeginUndoTransaction
{
};

struct CommitUndoTransaction
{
};

struct CancelUndoTransaction
{
};

struct ViewportZoom
{
    FocusedPane pane = FocusedPane::Playlist;
    ViewportZoomAction action = ViewportZoomAction::ZoomIn;
    int count = 1;
};

struct ReorderMixerFx
{
    CommandTarget target;
    int fromSlot = 0;
    int toSlot = 0;
};

struct MovePianoRollNote
{
    int channel = 0;
    uint32_t noteId = 0;
    int64_t newStartTick = 0;
    int newMidiNote = 60;
};

struct NudgePianoRollVelocityRange
{
    int channel = 0;
    int64_t minTick = 0;
    int64_t maxTick = 0;
    int minMidiNote = 0;
    int maxMidiNote = 127;
    float delta = 0.05f;
};

struct DeleteNoteAtCursor
{
    int channel = 0;
    int64_t tick = 0;
    int midiNote = 60;
};

struct DeleteClipAtCursor
{
    int trackIndex = 0;
    int64_t tick = 0;
};

struct SetGhostNotes
{
    CutSelfAction action = CutSelfAction::Toggle;
};

struct SetNoteVelocity
{
    int channel = 0;
    uint32_t noteId = 0;
    float velocity = 0.85f;
};

struct OpenPathsManager
{
    int initialTab = 0; // 0 = PluginPaths, 1 = SampleRoots, 2 = RecordingsExport
};

struct OpenHelp
{
    int pageIndex = 0; // 0-based; clamped by HelpModel
};

struct OpenDirectoryPicker
{
    int purpose = 0; // cast from DirectoryPickPurpose
    std::string initialDir;
};

struct AddPluginPath
{
    std::string directory;
};

struct RemovePluginPath
{
    int index = 0;
};

struct TogglePluginPath
{
    int index = 0;
};

struct ListPluginPaths
{
};

struct ClearPluginBlacklist
{
};

struct TogglePlayQwerty
{
};

struct ConfigureQwertyPiano
{
    std::optional<int> baseOctave;
    std::optional<int> velocity;
    std::optional<QwertyScale> scale;
    std::optional<int> rootNote;
    bool cycleScale = false;
    bool cycleRoot = false;
};

struct ToggleMidiRecording
{
    std::optional<bool> setState; // nullopt = toggle
};

struct ToggleMetronome
{
};

struct SetMetronomeEnabled
{
    bool enabled = false;
};

struct SetMetronomeCountIn
{
    int bars = 0; // 0 disables count-in
};

struct SetAutoSaveEnabled
{
    bool enabled = true;
};

struct SetAutoSaveInterval
{
    int seconds = 60;
};

struct ShowAutoSaveStatus
{
};

struct ListAutoSaves
{
};

struct RecoverAutoSave
{
    int index = 1; // 1-based newest-first snapshot index
};

} // namespace cmd

using ProjectCommand = std::variant<
    cmd::MoveCursor,
    cmd::ToggleStep,
    cmd::SetStep,
    cmd::ClearStepsRange,
    cmd::PasteSteps,
    cmd::FillChannelSteps,
    cmd::SetChannelInsert,
    cmd::CycleChannelInsert,
    cmd::RouteMixerNode,
    cmd::SetFaderDb,
    cmd::NudgeFaderDb,
    cmd::SetPan,
    cmd::NudgePan,
    cmd::ToggleMute,
    cmd::ToggleSolo,
    cmd::SetCutSelf,
    cmd::SetBpm,
    cmd::SetPatternLength,
    cmd::AddChannel,
    cmd::LoadSample,
    cmd::TogglePlay,
    cmd::FocusPane,
    cmd::TriggerLiveNote,
    cmd::AllNotesOff,
    cmd::Quit,
    cmd::ShowStatusMessage,
    cmd::Undo,
    cmd::Redo,
    cmd::SaveProject,
    cmd::LoadProject,
    cmd::ScanPlugins,
    cmd::LoadInstrumentPlugin,
    cmd::AppendFxPlugin,
    cmd::ToggleFxBypass,
    cmd::RemoveFxPlugin,
    cmd::SetPluginParam,
    cmd::OpenPluginEditor,
    cmd::TogglePianoRoll,
    cmd::ToggleBrowser,
    cmd::OpenFuzzyPalette,
    cmd::TogglePianoRollNote,
    cmd::ToggleNoteSlide,
    cmd::ResizeNote,
    cmd::NudgeNoteVelocity,
    cmd::DeletePianoRollRange,
    cmd::PastePianoRollNotes,
    cmd::TransposePianoRollRange,
    cmd::QuantizePianoRollRange,
    cmd::SelectPattern,
    cmd::ClonePattern,
    cmd::DeletePattern,
    cmd::RenamePattern,
    cmd::CyclePattern,
    cmd::CreateNewPattern,
    cmd::DeleteChannel,
    cmd::CloneChannel,
    cmd::MoveChannel,
    cmd::SetTransportMode,
    cmd::TogglePlaylist,
    cmd::TogglePlaylistClip,
    cmd::AddAudioClip,
    cmd::MovePlaylistClip,
    cmd::AddAutomationClip,
    cmd::SetClipStretch,
    cmd::SetClipRoute,
    cmd::SetClipGain,
    cmd::SetAutomationPoints,
    cmd::CreateAutomationClipForStrip,
    cmd::MutePlaylistClip,
    cmd::SlicePlaylistClip,
    cmd::ResizePlaylistClip,
    cmd::TogglePlaylistStretchMode,
    cmd::StretchPlaylistClip,
    cmd::FitAudioClipBars,
    cmd::ResizeOrStretchPlaylistClipById,
    cmd::DeletePlaylistRange,
    cmd::PastePlaylistClips,
    cmd::AddMixerSend,
    cmd::RemoveMixerSend,
    cmd::ArmMixerInsert,
    cmd::ToggleRecording,
    cmd::ExportAudio,
    cmd::SetSandboxMode,
    cmd::SetPluginEditorAttached,
    cmd::ReloadPlugin,
    cmd::TogglePause,
    cmd::SetGridSnap,
    cmd::RenameChannel,
    cmd::ClearPianoRollChannel,
    cmd::SetChannelPitch,
    cmd::ResizePianoRollRange,
    cmd::ResizePlaylistRange,
    cmd::ResizePane,
    cmd::ToggleStepView,
    cmd::OpenChannelPianoRoll,
    cmd::OpenSamplePicker,
    cmd::OpenFileDialog,
    cmd::AddLibraryRoot,
    cmd::RemoveLibraryRoot,
    cmd::ListLibraryRoots,
    cmd::AuditionSample,
    cmd::StopAudition,
    cmd::LoadSampleNewChannel,
    cmd::SetPlayheadTick,
    cmd::BeginUndoTransaction,
    cmd::CommitUndoTransaction,
    cmd::CancelUndoTransaction,
    cmd::ViewportZoom,
    cmd::ReorderMixerFx,
    cmd::MovePianoRollNote,
    cmd::NudgePianoRollVelocityRange,
    cmd::DeleteNoteAtCursor,
    cmd::DeleteClipAtCursor,
    cmd::SetGhostNotes,
    cmd::SetNoteVelocity,
    cmd::OpenPathsManager,
    cmd::OpenHelp,
    cmd::OpenDirectoryPicker,
    cmd::AddPluginPath,
    cmd::RemovePluginPath,
    cmd::TogglePluginPath,
    cmd::ListPluginPaths,
    cmd::ClearPluginBlacklist,
    cmd::TogglePlayQwerty,
    cmd::ConfigureQwertyPiano,
    cmd::ToggleMidiRecording,
    cmd::ToggleMetronome,
    cmd::SetMetronomeEnabled,
    cmd::SetMetronomeCountIn,
    cmd::WriteAndQuit,
    cmd::SetAutoSaveEnabled,
    cmd::SetAutoSaveInterval,
    cmd::ShowAutoSaveStatus,
    cmd::ListAutoSaves,
    cmd::RecoverAutoSave>;


} // namespace leeos
