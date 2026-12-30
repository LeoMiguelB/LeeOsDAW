#pragma once

#include "engine/EngineConstants.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace leeos
{

struct PianoRollCell
{
    int64_t startTick = 0;
    int64_t rawTick = 0;
    int midiNote = 60;
};

struct PianoRollViewport
{
    int baseMidiNote = 48; // C3
    int visibleNotes = 25;
    int64_t firstVisibleTick = 0;
    int64_t visibleTicks = 3840; // 1 bar default

    void clamp(int64_t patternTotalTicks) noexcept;
    void followCursor(int midiNote, int64_t tick, int64_t patternTotalTicks) noexcept;
    void scrollPitch(int deltaSemitones) noexcept;
    void scrollTicks(int64_t deltaTicks, int64_t patternTotalTicks) noexcept;
    void zoomTicks(int dir, int64_t patternTotalTicks) noexcept; // dir < 0 zooms in, dir > 0 zooms out
    void resetZoom(int64_t patternTotalTicks) noexcept;
    void fitRange(int64_t patternTotalTicks) noexcept;
    void centerOnCursor(int midiNote, int64_t tick, int64_t patternTotalTicks) noexcept;
};

struct PianoRollGridGeometry
{
    static constexpr int kRightEdgeHitPx = 6;

    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int baseMidiNote = 48;
    int visibleNotes = 25;
    int64_t firstVisibleTick = 0;
    int64_t visibleTicks = 3840;

    std::optional<PianoRollCell> pointToCell(int px, int py, int64_t snapTicks) const noexcept;
    std::optional<int64_t> pointToRulerTick(int px, int64_t snapTicks) const noexcept;
    bool hitTestNoteEdge(int px, int noteRightX, int rightEdgePx = kRightEdgeHitPx) const noexcept;
    int64_t tickToX(int64_t tick) const noexcept;
    int pitchToY(int midiNote) const noexcept;
    float rowHeight() const noexcept;
};

struct PianoRollNote;

struct VelocityLaneGeometry
{
    static constexpr int kDefaultLaneHeight = 44;
    static constexpr int kMinPaneHeightForLane = 140;

    int x = 0;
    int y = 0;
    int width = 0;
    int height = kDefaultLaneHeight;
    int64_t firstVisibleTick = 0;
    int64_t visibleTicks = 3840;

    int tickToX(int64_t tick) const noexcept;
    int velocityToY(float velocity) const noexcept;
    float yToVelocity(int py) const noexcept;
    uint32_t hitTestStalk(const std::vector<PianoRollNote>& notes, int px, int hitRadiusPx = 6) const noexcept;
};

struct PianoRollNote
{
    uint32_t id = 0;
    int64_t startTick = 0;
    int64_t durationTicks = 240;
    int midiNote = 60;
    float velocity = 0.85f;
    bool isSlide = false;
    bool isStepOneShot = false;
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
                     bool isSlide = false,
                     bool isStepOneShot = false);

    bool removeNoteById(uint32_t id);

    bool toggleNoteAt(int64_t startTick,
                      int midiNote,
                      int64_t defaultDuration = 240,
                      float velocity = 0.85f);

    PianoRollNote* findNoteAt(int64_t tick, int midiNote) noexcept;
    const PianoRollNote* findNoteAt(int64_t tick, int midiNote) const noexcept;

    bool resizeNoteAt(int64_t tick, int midiNote, int64_t deltaTicks);
    bool moveNoteById(uint32_t id, int64_t newStartTick, int newMidiNote);
    bool setNoteVelocityById(uint32_t id, float velocity);
    bool nudgeVelocityAt(int64_t tick, int midiNote, float deltaVelocity);
    bool toggleSlideAt(int64_t tick, int midiNote);

    // Unified Channel Rack step-sequencer projection & mutation helpers (single source of truth)
    bool hasStepHit(int step) const noexcept;
    void setStepHit(int step, bool active);
    bool toggleStepHit(int step);
    uint64_t deriveStepMask(int patternSteps = kMaxSteps) const noexcept;
    bool isStepGridCompatible(int patternSteps = kMaxSteps) const noexcept;
    bool requiresPianoRollPreview(int patternSteps = kMaxSteps) const noexcept;
    void migrateLegacyStepMask(uint64_t mask, int patternSteps = kMaxSteps);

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

    int nudgeVelocityRange(int64_t minTick,
                           int64_t maxTick,
                           int minPitch,
                           int maxPitch,
                           float deltaVelocity);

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
