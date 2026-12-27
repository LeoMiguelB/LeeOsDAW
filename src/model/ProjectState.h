#pragma once

#include "engine/AudioEngine.h"
#include "engine/EngineConstants.h"
#include "engine/MixerDag.h"
#include "engine/SampleData.h"
#include "engine/SampleLoader.h"
#include "model/ProjectCommand.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace leeos
{

inline float dbToLinear(float db) noexcept
{
    return (db <= -60.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
}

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
};

class ProjectState
{
public:
    ProjectState(AudioEngine& engine, SampleLoader& loader, bool createDefaultChannels = true);
    ~ProjectState();

    ProjectState(const ProjectState&) = delete;
    ProjectState& operator=(const ProjectState&) = delete;

    void applyCommand(const ProjectCommand& cmd);
    void pollSampleLoader();
    size_t reapTrashQueue();

    bool rebuildAndPushPlan();
    bool setNodeLatencyForTest(int nodeId, int latencySamples);
    bool addMixerEdge(int fromNode, int toNode);

    const std::vector<ChannelModel>& channels() const noexcept { return channels_; }
    int channelCount() const noexcept { return static_cast<int>(channels_.size()); }
    bool stepAt(int ch, int step) const noexcept;
    int patternLength() const noexcept { return patternLength_; }
    double bpm() const noexcept { return bpm_; }
    bool isPlaying() const noexcept { return isPlaying_; }

    const std::array<MixerNodeSpec, kNumMixerNodes>& mixerNodes() const noexcept { return mixerNodes_; }
    const std::vector<MixerEdgeSpec>& mixerEdges() const noexcept { return mixerEdges_; }

    size_t livePlanCount() const noexcept { return livePlans_.size(); }
    size_t liveSampleCount() const noexcept { return liveSamples_.size(); }

    const std::string& lastStatusMessage() const noexcept { return lastStatusMessage_; }
    const std::string& lastError() const noexcept { return lastError_; }
    bool quitRequested() const noexcept { return quitRequested_; }
    FocusedPane focusedPane() const noexcept { return focusedPane_; }
    void clearError() noexcept { lastError_.clear(); }

private:
    void pushChannelParams(int ch);
    void pushChannelSteps(int ch);

    AudioEngine& engine_;
    SampleLoader& loader_;

    std::vector<ChannelModel> channels_;
    int patternLength_ = kDefaultPatternSteps;
    double bpm_ = 120.0;
    bool isPlaying_ = false;
    FocusedPane focusedPane_ = FocusedPane::ChannelRack;
    bool quitRequested_ = false;

    std::array<MixerNodeSpec, kNumMixerNodes> mixerNodes_{};
    std::vector<MixerEdgeSpec> mixerEdges_;

    std::vector<std::unique_ptr<CompiledAudioPlan>> livePlans_;
    std::vector<std::shared_ptr<const SampleData>> liveSamples_;

    std::string lastStatusMessage_;
    std::string lastError_;
};

} // namespace leeos
