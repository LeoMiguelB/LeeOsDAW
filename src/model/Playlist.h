#pragma once

#include "engine/EngineConstants.h"
#include "engine/PluginNode.h"
#include "engine/SampleData.h"
#include "engine/StftStretcher.h"
#include "model/GridSnap.h"
#include "model/PianoRoll.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace leeos
{

struct PlaylistSlot
{
    int trackIndex = 0;
    int64_t startTick = 0;
    int64_t rawTick = 0;
};

struct PlaylistViewport
{
    static constexpr int kMaxBars = 256;
    static constexpr std::array<int, 6> kZoomBarLevels = {1, 2, 4, 8, 16, 32};

    int firstVisibleTrack = 0;
    int visibleTracks = 8;
    int firstVisibleBar = 0;
    int visibleBars = 8;

    void clamp() noexcept;
    void followCursor(int track, int64_t tick) noexcept;
    void scrollTracks(int delta) noexcept;
    void scrollBars(int delta) noexcept;
    void zoomBars(int dir) noexcept; // dir < 0 zooms in (fewer bars), dir > 0 zooms out (more bars)
    void resetZoom() noexcept;
    void fitRange(int64_t songEndTick) noexcept;
    void centerOnCursor(int track, int64_t tick) noexcept;
};

struct PlaylistGridGeometry
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int firstVisibleTrack = 0;
    int visibleTracks = 8;
    int firstVisibleBar = 0;
    int visibleBars = 8;

    std::optional<PlaylistSlot> pointToSlot(int px, int py, int64_t snapTicks) const noexcept;
    std::optional<int64_t> pointToRulerTick(int px, int64_t snapTicks) const noexcept;
    static int64_t snapDraggedClipTick(int64_t rawTick, int64_t grabOffsetTicks, int64_t snapTicks) noexcept;
    static bool hitTestClipRightEdge(int px, int clipRightX, int rightEdgePx = 6) noexcept;
};

struct PatternData
{
    std::string name = "Pattern 1";
    bool tombstone = false; // deleted slot: indices stay stable, revived fresh on select
    int lengthSteps = kDefaultPatternSteps;
    std::array<uint64_t, kMaxChannels> channelSteps{};
    std::array<PianoRollClip, kMaxChannels> channelPianoRolls{};
};

enum class PlaylistClipKind : uint8_t
{
    Pattern = 0,
    Audio = 1,
    Automation = 2
};

enum class AutomationTargetKind : uint8_t
{
    MixerGainDb = 0,
    MixerPan = 1,
    PluginParam = 2
};

struct AutomationPoint
{
    int64_t tickOffset = 0; // relative to clip startTick
    float value = 0.0f;     // normalized [0.0, 1.0]
};

struct AutomationPixelPoint
{
    float x = 0.0f;
    float y = 0.0f;
};

struct AutomationClipGeometry
{
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float padY = 5.0f;
    int64_t clipDurationTicks = kTicksPerBar;

    AutomationPixelPoint pointToPixel(const AutomationPoint& pt) const noexcept;
    AutomationPoint pixelToPoint(float px, float py) const noexcept;
    int hitTestPoint(const std::vector<AutomationPoint>& points, float px, float py, float radiusPx = 7.0f) const noexcept;

    static std::vector<AutomationPoint> normalizePoints(std::vector<AutomationPoint> points, int64_t clipDurationTicks);
    static std::vector<AutomationPoint> insertAutomationPoint(const std::vector<AutomationPoint>& points, AutomationPoint newPt, int64_t clipDurationTicks);
    static std::vector<AutomationPoint> moveAutomationPoint(const std::vector<AutomationPoint>& points, int index, int64_t newTickOffset, float newValue, int64_t clipDurationTicks);
    static std::vector<AutomationPoint> deleteAutomationPoint(const std::vector<AutomationPoint>& points, int index, int64_t clipDurationTicks);
};

struct PlaylistClip
{
    uint32_t id = 0;
    PlaylistClipKind kind = PlaylistClipKind::Pattern;
    int trackIndex = 0;
    int64_t startTick = 0;
    int64_t durationTicks = kTicksPerBar;
    bool muted = false;
    std::string label;

    // Pattern clip fields
    int patternIndex = 0;
    int64_t patternOffsetTicks = 0;

    // Audio clip fields
    std::string samplePath;
    const SampleData* sample = nullptr;
    int64_t sourceOffsetSamples = 0;
    float gainDb = 0.0f;
    float pan = 0.0f;
    int targetInsert = kMasterNodeId;
    bool stretchEnabled = false;
    float stretchRatio = 1.0f;
    float pitchSemitones = 0.0f;
    double originalBpm = 0.0; // >0 enables live BPM-locked stretching
    std::array<float, 64> waveformPeaks{};
    bool hasWaveformPeaks = false;
    bool pendingDecode = false;
    bool durationManuallyEdited = false;

    // Automation clip fields
    AutomationTargetKind autoTargetKind = AutomationTargetKind::MixerGainDb;
    int autoTargetNodeId = 1; // mixer nodeId or channel index for instrument plugin
    int autoTargetSlot = 0;
    bool autoTargetIsChannel = false;
    uint32_t autoParamId = 0;
    std::string autoParamQuery;
    IPluginNode* autoTargetPlugin = nullptr;
    std::vector<AutomationPoint> autoPoints;
};

struct PlaylistYankBuffer
{
    int baseTrack = 0;
    int64_t baseTick = 0;
    std::vector<PlaylistClip> clips;
};

std::array<float, 64> computeWindowedWaveformPeaks(const SampleData& sample, int64_t offsetSamples, int64_t spanSamples) noexcept;

class PlaylistModel
{
public:
    uint32_t addClip(PlaylistClip clip);
    bool removeClipById(uint32_t id);
    PlaylistClip* findClipById(uint32_t id) noexcept;
    const PlaylistClip* findClipById(uint32_t id) const noexcept;
    PlaylistClip* findClipAt(int trackIndex, int64_t tick) noexcept;
    const PlaylistClip* findClipAt(int trackIndex, int64_t tick) const noexcept;

    bool toggleMuteAt(int trackIndex, int64_t tick);
    bool moveClip(uint32_t id, int newTrackIndex, int64_t newStartTick);
    bool resizeClipAt(int trackIndex, int64_t tick, int64_t deltaTicks);
    bool sliceClipAt(int trackIndex, int64_t sliceTick, double bpm = 120.0, double engineSampleRate = 48000.0);
    static bool stretchAudioClipToDuration(PlaylistClip& clip, int64_t targetDurationTicks, double currentBpm) noexcept;

    PlaylistYankBuffer yankRange(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick) const;
    int deleteRange(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick);
    int resizeRange(int minTrack, int maxTrack, int64_t minTick, int64_t maxTick, int64_t deltaTicks, int64_t minDuration = kNoneSnapMicroStepTicks);
    int paste(const PlaylistYankBuffer& buf, int targetTrack, int64_t targetTick, int repeatCount = 1, int64_t repeatStrideTicks = 0);

    int64_t songEndTick() const noexcept;
    const std::vector<PlaylistClip>& clips() const noexcept { return clips_; }
    std::vector<PlaylistClip>& clipsMutable() noexcept { return clips_; }
    void setClips(std::vector<PlaylistClip> clips);
    void clear() { clips_.clear(); }

private:
    std::vector<PlaylistClip> clips_;
    uint32_t nextId_ = 1;
};

struct CompiledAudioClipRuntime
{
    uint32_t clipId = 0;
    int64_t startTick = 0;
    int64_t endTick = 0;
    const SampleData* sample = nullptr;
    int64_t sourceOffsetSamples = 0;
    float gainLinear = 1.0f;
    float pan = 0.0f;
    int targetInsert = kMasterNodeId;
    bool stretchEnabled = false;
    float stretchRatio = 1.0f;
    float pitchSemitones = 0.0f;
    double originalBpm = 0.0;

    // Pre-allocated RT playback state
    std::unique_ptr<StftStretcher> stretcher;
    double readPos = 0.0;
    bool wasPlaying = false;
    int64_t lastLoopIdx = -1;
};

struct CompiledAutomationLane
{
    AutomationTargetKind targetKind = AutomationTargetKind::MixerGainDb;
    int targetNodeId = 1;
    IPluginNode* targetPlugin = nullptr;
    uint32_t paramId = 0;
    int64_t startTick = 0;
    int64_t endTick = 0;
    std::vector<AutomationPoint> points;

    float evaluateAt(int64_t songTick) const noexcept;
};

struct CompiledPlaylistPlan
{
    std::vector<ScheduledNoteEvent> songNoteEvents;
    std::vector<CompiledAudioClipRuntime> audioClips;
    std::vector<CompiledAutomationLane> automationLanes;
    int64_t songLengthTicks = kTicksPerBar;
};

std::unique_ptr<CompiledPlaylistPlan> compilePlaylistPlan(
    const PlaylistModel& playlist,
    const std::vector<PatternData>& patterns,
    int numActiveChannels,
    double sampleRate = 48000.0);

} // namespace leeos
