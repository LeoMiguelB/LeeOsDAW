#include "model/PianoRoll.h"

#include <algorithm>
#include <cmath>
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
                                bool isSlide,
                                bool isStepOneShot)
{
    PianoRollNote note;
    note.id = nextId_++;
    note.startTick = std::max<int64_t>(0, startTick);
    note.durationTicks = std::max<int64_t>(1, durationTicks);
    note.midiNote = std::clamp(midiNote, kMinMidiNote, kMaxMidiNote);
    note.velocity = std::clamp(velocity, 0.0f, 1.0f);
    note.isSlide = isSlide;
    note.isStepOneShot = isSlide ? false : isStepOneShot;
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

    addNote(startTick, defaultDuration, midiNote, velocity, false, false);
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
    note->isStepOneShot = false;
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

bool PianoRollClip::setNoteVelocityById(uint32_t id, float velocity)
{
    auto it = std::find_if(notes_.begin(), notes_.end(), [id](const PianoRollNote& n) {
        return n.id == id;
    });
    if (it == notes_.end())
        return false;

    it->velocity = std::clamp(velocity, 0.01f, 1.0f);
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
    if (note->isSlide)
        note->isStepOneShot = false;
    return true;
}

bool PianoRollClip::hasStepHit(int step) const noexcept
{
    if (step < 0 || step >= kMaxSteps)
        return false;
    const int64_t tick = static_cast<int64_t>(step) * static_cast<int64_t>(kTicksPerSixteenth);
    for (const auto& n : notes_)
    {
        if (n.startTick == tick && n.midiNote == 60)
            return true;
    }
    return false;
}

void PianoRollClip::setStepHit(int step, bool active)
{
    if (step < 0 || step >= kMaxSteps)
        return;
    const int64_t tick = static_cast<int64_t>(step) * static_cast<int64_t>(kTicksPerSixteenth);
    if (active)
    {
        if (!hasStepHit(step))
            addNote(tick, static_cast<int64_t>(kTicksPerSixteenth), 60, 1.0f, false, true);
    }
    else
    {
        notes_.erase(std::remove_if(notes_.begin(),
                                    notes_.end(),
                                    [tick](const PianoRollNote& n) {
                                        return n.startTick == tick && n.midiNote == 60;
                                    }),
                     notes_.end());
    }
}

bool PianoRollClip::toggleStepHit(int step)
{
    if (step < 0 || step >= kMaxSteps)
        return false;
    const bool next = !hasStepHit(step);
    setStepHit(step, next);
    return next;
}

uint64_t PianoRollClip::deriveStepMask(int patternSteps) const noexcept
{
    const int limit = std::clamp(patternSteps, 1, kMaxSteps);
    const int64_t stepTicks = static_cast<int64_t>(kTicksPerSixteenth);
    uint64_t mask = 0ULL;
    for (const auto& n : notes_)
    {
        if (n.midiNote == 60 && n.startTick >= 0 && (n.startTick % stepTicks) == 0)
        {
            const int64_t s = n.startTick / stepTicks;
            if (s >= 0 && s < limit)
                mask |= (uint64_t{1} << s);
        }
    }
    return mask;
}

bool PianoRollClip::isStepGridCompatible(int patternSteps) const noexcept
{
    const int limit = std::clamp(patternSteps, 1, kMaxSteps);
    const int64_t stepTicks = static_cast<int64_t>(kTicksPerSixteenth);
    for (const auto& n : notes_)
    {
        if (!n.isStepOneShot || n.isSlide || n.midiNote != 60 || n.durationTicks != stepTicks)
            return false;
        if (n.startTick < 0 || (n.startTick % stepTicks) != 0)
            return false;
        const int64_t s = n.startTick / stepTicks;
        if (s < 0 || s >= limit)
            return false;
    }
    return true;
}

bool PianoRollClip::requiresPianoRollPreview(int patternSteps) const noexcept
{
    return !notes_.empty() && !isStepGridCompatible(patternSteps);
}

void PianoRollClip::migrateLegacyStepMask(uint64_t mask, int patternSteps)
{
    if (mask == 0ULL)
        return;
    const int limit = std::clamp(patternSteps, 1, kMaxSteps);
    for (int s = 0; s < limit; ++s)
    {
        if ((mask & (uint64_t{1} << s)) != 0ULL)
            setStepHit(s, true);
    }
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
            addNote(newStartTick, note.durationTicks, newMidiNote, note.velocity, note.isSlide, note.isStepOneShot);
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
            note.isStepOneShot = false;
            ++affected;
        }
    }
    return affected;
}

void PianoRollViewport::clamp(int64_t patternTotalTicks) noexcept
{
    visibleNotes = std::clamp(visibleNotes, 1, 128);
    baseMidiNote = std::clamp(baseMidiNote, 0, std::max(0, 128 - visibleNotes));

    const int64_t total = std::max<int64_t>(4 * static_cast<int64_t>(kTicksPerSixteenth), patternTotalTicks);
    const int64_t minVis = 4 * static_cast<int64_t>(kTicksPerSixteenth);
    visibleTicks = std::clamp(visibleTicks, minVis, total);
    const int64_t maxFirstTick = std::max<int64_t>(0, total - visibleTicks);
    firstVisibleTick = std::clamp(firstVisibleTick, int64_t{0}, maxFirstTick);
}

void PianoRollViewport::followCursor(int midiNote, int64_t tick, int64_t patternTotalTicks) noexcept
{
    clamp(patternTotalTicks);
    const int note = std::clamp(midiNote, kMinMidiNote, kMaxMidiNote);
    if (note < baseMidiNote)
        baseMidiNote = note;
    else if (note >= baseMidiNote + visibleNotes)
        baseMidiNote = note - visibleNotes + 1;

    const int64_t total = std::max<int64_t>(1, patternTotalTicks);
    const int64_t t = std::clamp(tick, int64_t{0}, total - 1);
    if (t < firstVisibleTick)
        firstVisibleTick = t;
    else if (t >= firstVisibleTick + visibleTicks)
        firstVisibleTick = t - visibleTicks + static_cast<int64_t>(kTicksPerSixteenth);
    clamp(patternTotalTicks);
}

void PianoRollViewport::scrollPitch(int deltaSemitones) noexcept
{
    baseMidiNote = std::clamp(baseMidiNote + deltaSemitones, 0, std::max(0, 128 - visibleNotes));
}

void PianoRollViewport::scrollTicks(int64_t deltaTicks, int64_t patternTotalTicks) noexcept
{
    firstVisibleTick += deltaTicks;
    clamp(patternTotalTicks);
}

void PianoRollViewport::zoomTicks(int dir, int64_t patternTotalTicks) noexcept
{
    if (dir == 0)
        return;
    const int64_t minVis = 4 * static_cast<int64_t>(kTicksPerSixteenth);
    const int64_t maxVis = std::max<int64_t>(minVis, patternTotalTicks);
    if (dir < 0)
        visibleTicks = std::max(minVis, visibleTicks / 2);
    else
        visibleTicks = std::min(maxVis, visibleTicks * 2);
    clamp(patternTotalTicks);
}

void PianoRollViewport::resetZoom(int64_t patternTotalTicks) noexcept
{
    visibleTicks = kTicksPerBar;
    clamp(patternTotalTicks);
}

void PianoRollViewport::fitRange(int64_t patternTotalTicks) noexcept
{
    firstVisibleTick = 0;
    visibleTicks = std::max<int64_t>(4 * static_cast<int64_t>(kTicksPerSixteenth), patternTotalTicks);
    clamp(patternTotalTicks);
}

void PianoRollViewport::centerOnCursor(int midiNote, int64_t tick, int64_t patternTotalTicks) noexcept
{
    clamp(patternTotalTicks);
    const int note = std::clamp(midiNote, kMinMidiNote, kMaxMidiNote);
    baseMidiNote = note - visibleNotes / 2;
    firstVisibleTick = std::max<int64_t>(0, tick) - visibleTicks / 2;
    clamp(patternTotalTicks);
}

float PianoRollGridGeometry::rowHeight() const noexcept
{
    return (visibleNotes > 0) ? (static_cast<float>(height) / static_cast<float>(visibleNotes)) : 0.0f;
}

int64_t PianoRollGridGeometry::tickToX(int64_t tick) const noexcept
{
    if (visibleTicks <= 0 || width <= 0)
        return x;
    const double rel = static_cast<double>(tick - firstVisibleTick) / static_cast<double>(visibleTicks);
    return x + static_cast<int64_t>(std::llround(rel * static_cast<double>(width)));
}

int PianoRollGridGeometry::pitchToY(int midiNote) const noexcept
{
    const float rowH = rowHeight();
    const int rowFromTop = (baseMidiNote + visibleNotes - 1) - midiNote;
    return y + static_cast<int>(std::floor(static_cast<float>(rowFromTop) * rowH));
}

std::optional<PianoRollCell> PianoRollGridGeometry::pointToCell(int px, int py, int64_t snapTicks) const noexcept
{
    if (width <= 0 || height <= 0 || visibleNotes <= 0 || visibleTicks <= 0)
        return std::nullopt;
    if (px < x || px >= x + width || py < y || py >= y + height)
        return std::nullopt;

    const float rowH = rowHeight();
    const int rowFromTop = std::clamp(
        static_cast<int>(static_cast<float>(py - y) / std::max(1.0f, rowH)),
        0,
        visibleNotes - 1);
    const int midiNote = std::clamp((baseMidiNote + visibleNotes - 1) - rowFromTop, kMinMidiNote, kMaxMidiNote);

    const double relX = static_cast<double>(px - x) / static_cast<double>(width);
    const int64_t relTick = std::clamp(
        static_cast<int64_t>(std::floor(relX * static_cast<double>(visibleTicks))),
        int64_t{0},
        std::max<int64_t>(0, visibleTicks - 1));
    const int64_t rawTick = firstVisibleTick + relTick;
    const int64_t snap = std::max<int64_t>(1, snapTicks);
    const int64_t startTick = std::max<int64_t>(0, (rawTick / snap) * snap);
    return PianoRollCell{startTick, rawTick, midiNote};
}

std::optional<int64_t> PianoRollGridGeometry::pointToRulerTick(int px, int64_t snapTicks) const noexcept
{
    if (width <= 0 || visibleTicks <= 0)
        return std::nullopt;
    if (px < x || px >= x + width)
        return std::nullopt;

    const double relX = static_cast<double>(px - x) / static_cast<double>(width);
    const int64_t relTick = std::clamp(
        static_cast<int64_t>(std::floor(relX * static_cast<double>(visibleTicks))),
        int64_t{0},
        std::max<int64_t>(0, visibleTicks - 1));
    const int64_t rawTick = firstVisibleTick + relTick;
    const int64_t snap = std::max<int64_t>(1, snapTicks);
    return std::max<int64_t>(0, (rawTick / snap) * snap);
}

bool PianoRollGridGeometry::hitTestNoteEdge(int px, int noteRightX, int rightEdgePx) const noexcept
{
    const int zone = std::max(1, rightEdgePx);
    return px >= noteRightX - zone && px <= noteRightX + 2;
}

int VelocityLaneGeometry::tickToX(int64_t tick) const noexcept
{
    if (visibleTicks <= 0 || width <= 0)
        return x;
    const double rel = static_cast<double>(tick - firstVisibleTick) / static_cast<double>(visibleTicks);
    return x + static_cast<int>(std::llround(rel * static_cast<double>(width)));
}

int VelocityLaneGeometry::velocityToY(float velocity) const noexcept
{
    const float v = std::clamp(velocity, 0.01f, 1.0f);
    const float usableH = std::max(1.0f, static_cast<float>(height - 6));
    return (y + height - 3) - static_cast<int>(std::llround(v * usableH));
}

float VelocityLaneGeometry::yToVelocity(int py) const noexcept
{
    const float usableH = std::max(1.0f, static_cast<float>(height - 6));
    const float norm = static_cast<float>((y + height - 3) - py) / usableH;
    return std::clamp(norm, 0.01f, 1.0f);
}

uint32_t VelocityLaneGeometry::hitTestStalk(const std::vector<PianoRollNote>& notes, int px, int hitRadiusPx) const noexcept
{
    if (width <= 0 || visibleTicks <= 0)
        return 0;
    const int rad = std::max(1, hitRadiusPx);
    uint32_t bestId = 0;
    int bestDist = rad + 1;
    const int64_t endTick = firstVisibleTick + visibleTicks;
    for (const auto& note : notes)
    {
        if (note.startTick < firstVisibleTick || note.startTick >= endTick)
            continue;
        const int sx = tickToX(note.startTick);
        const int dist = std::abs(px - sx);
        if (dist <= rad && dist < bestDist)
        {
            bestDist = dist;
            bestId = note.id;
        }
    }
    return bestId;
}

int PianoRollClip::nudgeVelocityRange(int64_t minTick,
                                      int64_t maxTick,
                                      int minPitch,
                                      int maxPitch,
                                      float deltaVelocity)
{
    normalizeBounds(minTick, maxTick, minPitch, maxPitch);

    int affected = 0;
    for (auto& note : notes_)
    {
        if (noteInRect(note, minTick, maxTick, minPitch, maxPitch))
        {
            note.velocity = std::clamp(note.velocity + deltaVelocity, 0.0f, 1.0f);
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

                if (!note.isStepOneShot)
                {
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
