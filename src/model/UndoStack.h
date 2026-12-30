#pragma once

#include "engine/AudioTypes.h"
#include "engine/EngineConstants.h"
#include "engine/MixerDag.h"
#include "model/PianoRoll.h"
#include "model/Playlist.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace leeos
{

struct PluginSnapshot
{
    std::string pluginId;
    std::string pluginName;
    std::string pluginPath;
    std::string format;
    bool bypassed = false;
    std::vector<uint8_t> stateBytes;
};

struct ChannelSnapshot
{
    std::string name;
    std::string samplePath;
    uint64_t stepMask = 0;
    std::vector<PianoRollNote> notes;
    float gainDb = 0.0f;
    float pan = 0.0f;
    int pitchSemitones = 0;
    bool mute = false;
    bool solo = false;
    bool cutSelf = false;
    int targetInsert = kMasterNodeId;
    std::optional<PluginSnapshot> instrumentPlugin;
    ChannelKind kind = ChannelKind::Sampler;
    std::string linkedAudioSamplePath;
    uint32_t linkedAudioClipId = 0;
};

struct MixerNodeSnapshot
{
    int nodeId = 0;
    int ownLatencySamples = 0;
    float gainLinear = 1.0f;
    float pan = 0.0f;
    bool mute = false;
    bool solo = false;
    std::vector<PluginSnapshot> fxSlots;
};

struct ProjectSnapshot
{
    int schemaVersion = 2;
    double bpm = 120.0;
    int patternLength = kDefaultPatternSteps;
    std::vector<ChannelSnapshot> channels;
    std::array<MixerNodeSnapshot, kNumMixerNodes> mixerNodes{};
    std::vector<MixerEdgeSpec> mixerEdges;

    // Phase 3
    TransportMode transportMode = TransportMode::Pattern;
    int activePatternIndex = 0;
    std::vector<PatternData> patterns;
    std::vector<PlaylistClip> playlistClips;
};

class UndoStack
{
public:
    static constexpr std::size_t kMaxHistory = 128;

    explicit UndoStack(std::size_t maxHistory = kMaxHistory) noexcept;

    void pushUndo(ProjectSnapshot beforeState);
    std::optional<ProjectSnapshot> undo(ProjectSnapshot currentState);
    std::optional<ProjectSnapshot> redo(ProjectSnapshot currentState);
    void clear() noexcept;

    bool canUndo() const noexcept { return !undoStack_.empty(); }
    bool canRedo() const noexcept { return !redoStack_.empty(); }
    std::size_t undoSize() const noexcept { return undoStack_.size(); }
    std::size_t redoSize() const noexcept { return redoStack_.size(); }
    std::size_t maxHistory() const noexcept { return maxHistory_; }

private:
    std::size_t maxHistory_ = kMaxHistory;
    std::deque<ProjectSnapshot> undoStack_;
    std::deque<ProjectSnapshot> redoStack_;
};

} // namespace leeos
