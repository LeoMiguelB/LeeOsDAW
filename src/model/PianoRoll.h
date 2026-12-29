#pragma once

#include "engine/EngineConstants.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace leeos
{

struct PianoRollNote
{
    uint32_t id = 0;
    int64_t startTick = 0;
    int64_t durationTicks = 240;
    int midiNote = 60;
    float velocity = 0.85f;
    bool isSlide = false;
};

struct PianoRollYankBuffer
{
    int64_t baseTick = 0;
    int basePitch = 60;
    std::vector<PianoRollNote> notes;
};

enum class ScheduledEventKind : uint8_t
{
    NoteOn,
    NoteOff,
    SlideTarget
};

struct ScheduledNoteEvent
{
    int64_t tick = 0;
    int channelIndex = 0;
    int midiNote = 60;
    float velocity = 1.0f;
    ScheduledEventKind kind = ScheduledEventKind::NoteOn;
    int64_t slideDurationTicks = 0;
};

struct CompiledNoteSchedule
{
    std::array<bool, kMaxChannels> channelUsesPianoRoll{};
    std::vector<ScheduledNoteEvent> events;
    int64_t patternLengthTicks = 3840;
};

class PianoRollClip
{
public:
    uint32_t addNote(int64_t startTick,
                     int64_t durationTicks,
                     int midiNote,
                     float velocity = 0.85f,
                     bool isSlide = false);

    bool removeNoteById(uint32_t id);

    bool toggleNoteAt(int64_t startTick,
                      int midiNote,
                      int64_t defaultDuration = 240,
                      float velocity = 0.85f);

    PianoRollNote* findNoteAt(int64_t tick, int midiNote) noexcept;
    const PianoRollNote* findNoteAt(int64_t tick, int midiNote) const noexcept;

    bool resizeNoteAt(int64_t tick, int midiNote, int64_t deltaTicks);
    bool moveNoteById(uint32_t id, int64_t newStartTick, int newMidiNote);
    bool nudgeVelocityAt(int64_t tick, int midiNote, float deltaVelocity);
    bool toggleSlideAt(int64_t tick, int midiNote);

    PianoRollYankBuffer yankRange(int64_t minTick,
                                  int64_t maxTick,
                                  int minPitch,
                                  int maxPitch) const;

    int deleteRange(int64_t minTick, int64_t maxTick, int minPitch, int maxPitch);

    int paste(const PianoRollYankBuffer& buf,
              int64_t targetTick,
              int targetPitch,
              int repeatCount = 1,
              int64_t repeatStrideTicks = 0);

    int transposeRange(int64_t minTick,
                       int64_t maxTick,
                       int minPitch,
                       int maxPitch,
                       int semitones);

    int quantizeRange(int64_t minTick,
                      int64_t maxTick,
                      int minPitch,
                      int maxPitch,
                      int64_t gridTicks);

    int resizeRange(int64_t minTick,
                    int64_t maxTick,
                    int minPitch,
                    int maxPitch,
                    int64_t deltaTicks,
                    int64_t minDuration = 1);

    bool empty() const noexcept { return notes_.empty(); }
    size_t size() const noexcept { return notes_.size(); }
    void clear() { notes_.clear(); }

    const std::vector<PianoRollNote>& notes() const noexcept { return notes_; }
    void setNotes(std::vector<PianoRollNote> notes);

private:
    std::vector<PianoRollNote> notes_;
    uint32_t nextId_ = 1;
};

std::unique_ptr<CompiledNoteSchedule> compileNoteSchedule(
    const std::vector<PianoRollClip>& channelClips,
    int patternSteps);

} // namespace leeos
