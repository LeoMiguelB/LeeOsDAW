#pragma once

#include "engine/EngineConstants.h"
#include "engine/PluginNode.h"
#include "engine/SampleData.h"

#include <array>
#include <cstdint>

namespace leeos
{

struct ChannelRtState
{
    const SampleData* sample = nullptr;
    IPluginNode* instrumentPlugin = nullptr;
    uint64_t stepMask = 0;
    float gainLinear = 1.0f;
    float pan = 0.0f;
    int pitchSemitones = 0;
    bool mute = false;
    bool solo = false;
    bool cutSelf = false;
    int targetInsert = kMasterNodeId;
    bool active = false;
};

enum class VoiceState : uint8_t
{
    Idle,
    Playing,
    Choking
};

struct SamplerVoice
{
    VoiceState state = VoiceState::Idle;
    const SampleData* sample = nullptr;
    double readPos = 0.0;
    double phaseIncrement = 1.0;
    float velocity = 1.0f;
    int startOffset = 0;
    int chokeDelaySamples = 0;
    int chokeElapsed = 0;
    int chokeTotal = 1;
    int midiNote = 60;
    double currentSemitones = 60.0;
    double slideStartSemitones = 60.0;
    double slideTargetSemitones = 60.0;
    int slideDelaySamples = 0;
    int slideElapsed = 0;
    int slideTotalSamples = 0;
};

class SamplerVoicePool
{
public:
    void prepare(double sampleRate) noexcept;

    ChannelRtState& channelState(int channelIndex) noexcept;
    const ChannelRtState& channelState(int channelIndex) const noexcept;

    void setChannelSample(int channelIndex, const SampleData* sample) noexcept;
    void triggerVoice(int channelIndex, int midiNote, float velocity, int sampleOffset) noexcept;
    void releaseVoice(int channelIndex, int midiNote, int sampleOffset) noexcept;
    void triggerSlide(int channelIndex, int targetMidiNote, int slideDurationSamples, int sampleOffset) noexcept;
    void stopChannelVoices(int channelIndex) noexcept;
    void allNotesOff() noexcept;

    void renderChannelBlock(int channelIndex, float* outL, float* outR, int numSamples, bool anyChannelSoloed) noexcept;

    bool anyChannelSoloed() const noexcept;
    int activeVoiceCount(int channelIndex) const noexcept;

private:
    double engineSampleRate_ = 48000.0;
    std::array<ChannelRtState, kMaxChannels> channels_{};
    std::array<std::array<SamplerVoice, kMaxVoicesPerChannel>, kMaxChannels> voices_{};
};

} // namespace leeos
