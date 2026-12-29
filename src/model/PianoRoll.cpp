#include "model/PianoRoll.h"

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace leeos
{
namespace
{

constexpr int kMinMidiNote = 0;
constexpr int kMaxMidiNote = 127;

bool noteInRect(const PianoRollNote& note,
                int64_t minTick,
                int64_t maxTick,
                int minPitch,
                int maxPitch) noexcept
{
    return note.startTick >= minTick && note.startTick <= maxTick &&
           note.midiNote >= minPitch && note.midiNote <= maxPitch;
}

bool noteOverlapsPoint(const PianoRollNote& note, int64_t tick, int midiNote) noexcept
{
    return note.midiNote == midiNote && tick >= note.startTick &&
           tick < note.startTick + note.durationTicks;
}

int kindSortOrder(ScheduledEventKind kind) noexcept
{
    switch (kind)
    {
        case ScheduledEventKind::NoteOff:
            return 0;
        case ScheduledEventKind::NoteOn:
            return 1;
        case ScheduledEventKind::SlideTarget:
            return 2;
    }
    return 3;
}

void normalizeBounds(int64_t& minTick, int64_t& maxTick, int& minPitch, int& maxPitch) noexcept
{
    if (minTick > maxTick)
        std::swap(minTick, maxTick);
    if (minPitch > maxPitch)
        std::swap(minPitch, maxPitch);
}

} // namespace

uint32_t PianoRollClip::addNote(int64_t startTick,
                                int64_t durationTicks,
                                int midiNote,
                                float velocity,
                                bool isSlide)
{
    PianoRollNote note;
    note.id = nextId_++;
    note.startTick = std::max<int64_t>(0, startTick);
    note.durationTicks = std::max<int64_t>(1, durationTicks);
    note.midiNote = std::clamp(midiNote, kMinMidiNote, kMaxMidiNote);
    note.velocity = std::clamp(velocity, 0.0f, 1.0f);
    note.isSlide = isSlide;
    notes_.push_back(note);
    return note.id;
}

bool PianoRollClip::removeNoteById(uint32_t id)
{
    auto it = std::find_if(notes_.begin(), notes_.end(), [id](const PianoRollNote& n) {
        return n.id == id;
    });
    if (it == notes_.end())
        return false;

    notes_.erase(it);
    return true;
}

bool PianoRollClip::toggleNoteAt(int64_t startTick,
                                 int midiNote,
                                 int64_t defaultDuration,
                                 float velocity)
{
    auto it = std::find_if(notes_.begin(), notes_.end(), [startTick, midiNote](const PianoRollNote& n) {
        return noteOverlapsPoint(n, startTick, midiNote);
    });
    if (it != notes_.end())
    {
        notes_.erase(it);
        return false;
    }

    addNote(startTick, defaultDuration, midiNote, velocity, false);
    return true;
}

PianoRollNote* PianoRollClip::findNoteAt(int64_t tick, int midiNote) noexcept
{
    for (auto& note : notes_)
    {
        if (noteOverlapsPoint(note, tick, midiNote))
            return &note;
    }
    return nullptr;
}

const PianoRollNote* PianoRollClip::findNoteAt(int64_t tick, int midiNote) const noexcept
{
    for (const auto& note : notes_)
    {
        if (noteOverlapsPoint(note, tick, midiNote))
            return &note;
    }
    return nullptr;
}

bool PianoRollClip::resizeNoteAt(int64_t tick, int midiNote, int64_t deltaTicks)
{
    PianoRollNote* note = findNoteAt(tick, midiNote);
    if (note == nullptr)
        return false;

    note->durationTicks = std::max<int64_t>(1, note->durationTicks + deltaTicks);
    return true;
}

bool PianoRollClip::moveNoteById(uint32_t id, int64_t newStartTick, int newMidiNote)
{
    auto it = std::find_if(notes_.begin(), notes_.end(), [id](const PianoRollNote& n) {
        return n.id == id;
    });
    if (it == notes_.end())
        return false;

    it->startTick = std::max<int64_t>(0, newStartTick);
    it->midiNote = std::clamp(newMidiNote, kMinMidiNote, kMaxMidiNote);
    return true;
}

bool PianoRollClip::nudgeVelocityAt(int64_t tick, int midiNote, float deltaVelocity)
{
    PianoRollNote* note = findNoteAt(tick, midiNote);
    if (note == nullptr)
        return false;

    note->velocity = std::clamp(note->velocity + deltaVelocity, 0.0f, 1.0f);
    return true;
}

bool PianoRollClip::toggleSlideAt(int64_t tick, int midiNote)
{
    PianoRollNote* note = findNoteAt(tick, midiNote);
    if (note == nullptr)
        return false;

    note->isSlide = !note->isSlide;
    return true;
}

PianoRollYankBuffer PianoRollClip::yankRange(int64_t minTick,
                                             int64_t maxTick,
                                             int minPitch,
                                             int maxPitch) const
{
    normalizeBounds(minTick, maxTick, minPitch, maxPitch);

    PianoRollYankBuffer buf;
    buf.baseTick = minTick;
    buf.basePitch = minPitch;

    for (const auto& note : notes_)
    {
        if (noteInRect(note, minTick, maxTick, minPitch, maxPitch))
            buf.notes.push_back(note);
    }

    return buf;
}

int PianoRollClip::deleteRange(int64_t minTick, int64_t maxTick, int minPitch, int maxPitch)
{
    normalizeBounds(minTick, maxTick, minPitch, maxPitch);

    const auto oldSize = notes_.size();
    notes_.erase(std::remove_if(notes_.begin(),
                                notes_.end(),
                                [minTick, maxTick, minPitch, maxPitch](const PianoRollNote& n) {
                                    return noteInRect(n, minTick, maxTick, minPitch, maxPitch);
                                }),
                 notes_.end());
    return static_cast<int>(oldSize - notes_.size());
}

int PianoRollClip::paste(const PianoRollYankBuffer& buf,
                         int64_t targetTick,
                         int targetPitch,
                         int repeatCount,
                         int64_t repeatStrideTicks)
{
    if (buf.notes.empty() || repeatCount <= 0)
        return 0;

    int64_t stride = repeatStrideTicks;
    if (stride <= 0)
    {
        int64_t minNoteStart = std::numeric_limits<int64_t>::max();
        int64_t maxNoteEnd = std::numeric_limits<int64_t>::min();
        for (const auto& note : buf.notes)
        {
            minNoteStart = std::min(minNoteStart, note.startTick);
            maxNoteEnd = std::max(maxNoteEnd, note.startTick + std::max<int64_t>(1, note.durationTicks));
        }

        const int64_t sixteenth = static_cast<int64_t>(kTicksPerSixteenth);
        const int64_t span = std::max<int64_t>(1, maxNoteEnd - minNoteStart);
        stride = ((span + sixteenth - 1) / sixteenth) * sixteenth;
    }

    int inserted = 0;
    for (int rep = 0; rep < repeatCount; ++rep)
    {
        const int64_t repOffset = static_cast<int64_t>(rep) * stride;
        for (const auto& note : buf.notes)
        {
            const int64_t newStartTick = targetTick + (note.startTick - buf.baseTick) + repOffset;
            const int newMidiNote = targetPitch + (note.midiNote - buf.basePitch);
            addNote(newStartTick, note.durationTicks, newMidiNote, note.velocity, note.isSlide);
            ++inserted;
        }
    }

    return inserted;
}

int PianoRollClip::transposeRange(int64_t minTick,
                                  int64_t maxTick,
                                  int minPitch,
                                  int maxPitch,
                                  int semitones)
{
    normalizeBounds(minTick, maxTick, minPitch, maxPitch);

    int affected = 0;
    for (auto& note : notes_)
    {
        if (noteInRect(note, minTick, maxTick, minPitch, maxPitch))
        {
            note.midiNote = std::clamp(note.midiNote + semitones, kMinMidiNote, kMaxMidiNote);
            ++affected;
        }
    }
    return affected;
}

int PianoRollClip::quantizeRange(int64_t minTick,
                                 int64_t maxTick,
                                 int minPitch,
                                 int maxPitch,
                                 int64_t gridTicks)
{
    normalizeBounds(minTick, maxTick, minPitch, maxPitch);

    if (gridTicks <= 0)
        return 0;

    int affected = 0;
    for (auto& note : notes_)
    {
        if (noteInRect(note, minTick, maxTick, minPitch, maxPitch))
        {
            const int64_t snapped = ((note.startTick + gridTicks / 2) / gridTicks) * gridTicks;
            note.startTick = std::max<int64_t>(0, snapped);
            ++affected;
        }
    }
    return affected;
}

int PianoRollClip::resizeRange(int64_t minTick,
                               int64_t maxTick,
                               int minPitch,
                               int maxPitch,
                               int64_t deltaTicks,
                               int64_t minDuration)
{
    normalizeBounds(minTick, maxTick, minPitch, maxPitch);
    const int64_t clampedMin = std::max<int64_t>(1, minDuration);

    int affected = 0;
    for (auto& note : notes_)
    {
        if (noteInRect(note, minTick, maxTick, minPitch, maxPitch))
        {
            note.durationTicks = std::max<int64_t>(clampedMin, note.durationTicks + deltaTicks);
            ++affected;
        }
    }
    return affected;
}

void PianoRollClip::setNotes(std::vector<PianoRollNote> notes)
{
    uint32_t maxId = 0;
    for (auto& note : notes)
    {
        note.startTick = std::max<int64_t>(0, note.startTick);
        note.durationTicks = std::max<int64_t>(1, note.durationTicks);
        note.midiNote = std::clamp(note.midiNote, kMinMidiNote, kMaxMidiNote);
        note.velocity = std::clamp(note.velocity, 0.0f, 1.0f);
        maxId = std::max(maxId, note.id);
    }

    nextId_ = std::max<uint32_t>(1, maxId + 1);

    for (auto& note : notes)
    {
        if (note.id == 0)
            note.id = nextId_++;
    }

    notes_ = std::move(notes);
}

std::unique_ptr<CompiledNoteSchedule> compileNoteSchedule(
    const std::vector<PianoRollClip>& channelClips,
    int patternSteps)
{
    auto schedule = std::make_unique<CompiledNoteSchedule>();
    const int clampedSteps = std::max(1, patternSteps);
    schedule->patternLengthTicks =
        static_cast<int64_t>(clampedSteps) * static_cast<int64_t>(kTicksPerSixteenth);

    const int numChannels = std::min(static_cast<int>(channelClips.size()), kMaxChannels);
    for (int c = 0; c < numChannels; ++c)
    {
        const auto& clip = channelClips[static_cast<size_t>(c)];
        if (clip.empty())
            continue;

        schedule->channelUsesPianoRoll[static_cast<size_t>(c)] = true;

        for (const auto& note : clip.notes())
        {
            if (note.startTick < 0 || note.startTick >= schedule->patternLengthTicks)
                continue;

            if (note.isSlide)
            {
                schedule->events.push_back(ScheduledNoteEvent{
                    note.startTick,
                    c,
                    note.midiNote,
                    note.velocity,
                    ScheduledEventKind::SlideTarget,
                    note.durationTicks});
            }
            else
            {
                schedule->events.push_back(ScheduledNoteEvent{
                    note.startTick,
                    c,
                    note.midiNote,
                    note.velocity,
                    ScheduledEventKind::NoteOn,
                    0});

                const int64_t offTick =
                    std::min(note.startTick + note.durationTicks, schedule->patternLengthTicks);
                schedule->events.push_back(ScheduledNoteEvent{
                    offTick,
                    c,
                    note.midiNote,
                    0.0f,
                    ScheduledEventKind::NoteOff,
                    0});
            }
        }
    }

    std::sort(schedule->events.begin(),
              schedule->events.end(),
              [](const ScheduledNoteEvent& a, const ScheduledNoteEvent& b) {
                  return std::make_tuple(a.tick, kindSortOrder(a.kind), a.channelIndex, a.midiNote) <
                         std::make_tuple(b.tick, kindSortOrder(b.kind), b.channelIndex, b.midiNote);
              });

    return schedule;
}

} // namespace leeos
