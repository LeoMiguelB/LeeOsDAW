#pragma once

#include <cstdint>
#include <type_traits>

namespace leeos
{

struct MidiNoteEvent
{
    int channelIndex = -1;
    int midiNote = 60;
    float velocity = 1.0f;
    bool isNoteOn = true;
    int sampleOffset = 0;
};

enum class TransportMode : uint8_t
{
    Pattern = 0,
    Song = 1
};

enum class ChannelKind : uint8_t
{
    Sampler = 0,
    InstrumentPlugin = 1,
    AudioClip = 2
};

enum class RetiredKind : uint8_t
{
    CompiledPlan,
    SampleDataPtr,
    AuditionSamplePtr,
    NoteSchedule,
    PluginNodePtr,
    PlaylistPlan
};

struct RetiredPtr
{
    RetiredKind kind = RetiredKind::CompiledPlan;
    const void* ptr = nullptr;
};

enum class AudioCommandType : uint8_t
{
    SwapPlan,
    SwapNoteSchedule,
    SwapPlaylistPlan,
    SetTransportMode,
    SetChannelSteps,
    SetActiveChannelCount,
    SetPatternLength,
    SetChannelSample,
    AuditionSample,
    StopAudition,
    SetChannelInstrumentPlugin,
    SetChannelParams,
    SetPluginParam,
    SetTransportPlaying,
    SetPlayheadTick,
    SetBpm,
    SetArmedChannel,
    TriggerLiveNote,
    AllNotesOff,
    SetMetronomeEnabled,
    // Effective count-in bars in intValue (metronome off forwards 0).
    SetCountInBars,
    // Live 2D expression state: floatValue1 = volumeGain, floatValue2 = axisB [-1,1],
    // doubleValue = axisC [0,1], boolValue1 = active.
    SetExpressionState
};

struct AudioCommand
{
    AudioCommandType type = AudioCommandType::AllNotesOff;
    int channelIndex = 0;
    uint64_t stepMask = 0;
    int intValue = 0;
    float floatValue1 = 0.0f;
    float floatValue2 = 0.0f;
    bool boolValue1 = false;
    bool boolValue2 = false;
    bool boolValue3 = false;
    double doubleValue = 0.0;
    const void* ptrValue = nullptr;
};

static_assert(std::is_trivially_copyable_v<MidiNoteEvent>, "MidiNoteEvent must be trivially copyable");
static_assert(std::is_trivially_copyable_v<RetiredPtr>, "RetiredPtr must be trivially copyable");
static_assert(std::is_trivially_copyable_v<AudioCommand>, "AudioCommand must be trivially copyable");

} // namespace leeos
