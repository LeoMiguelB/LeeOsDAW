#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace leeos
{

enum class InputMode : uint8_t
{
    Normal,
    InsertStep,
    PlayQwerty,
    Visual,
    CommandBar
};

inline const char* inputModeName(InputMode mode) noexcept
{
    switch (mode)
    {
    case InputMode::Normal:     return "NORMAL";
    case InputMode::InsertStep: return "INSERT";
    case InputMode::PlayQwerty: return "PLAY";
    case InputMode::Visual:     return "VISUAL";
    case InputMode::CommandBar: return "COMMAND";
    }
    return "NORMAL";
}

enum class FocusedPane : uint8_t
{
    ChannelRack,
    Mixer
};

inline const char* focusedPaneName(FocusedPane pane) noexcept
{
    switch (pane)
    {
    case FocusedPane::ChannelRack: return "CHANNEL RACK";
    case FocusedPane::Mixer:       return "MIXER";
    }
    return "CHANNEL RACK";
}

struct CursorPos
{
    int channel = 0;     // 0-based [0, numChannels - 1]
    int step = 0;        // 0-based [0, patternLength - 1]
    int mixerStrip = 1;  // 0 = Master, 1..16 = Inserts
};

struct VisualSelection
{
    bool active = false;
    int anchorChannel = 0;
    int anchorStep = 0;
    int endChannel = 0;
    int endStep = 0;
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
    bool isKeyUp = false;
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

namespace cmd
{

struct MoveCursor
{
    FocusedPane pane = FocusedPane::ChannelRack;
    int channel = 0;
    int step = 0;
    int mixerStrip = 1;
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
};

struct ShowStatusMessage
{
    std::string message;
    bool isError = false;
};

} // namespace cmd

using ProjectCommand = std::variant<
    cmd::MoveCursor,
    cmd::ToggleStep,
    cmd::SetStep,
    cmd::ClearStepsRange,
    cmd::PasteSteps,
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
    cmd::ShowStatusMessage>;

} // namespace leeos
