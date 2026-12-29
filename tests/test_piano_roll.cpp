#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "model/PianoRoll.h"

#include <vector>

TEST_CASE("PianoRollClip addNote clamping, monotonic IDs, find, and remove", "[piano_roll]")
{
    leeos::PianoRollClip clip;
    REQUIRE(clip.empty());
    REQUIRE(clip.size() == 0);

    const uint32_t id1 = clip.addNote(-50, 0, -10, -0.5f, false);
    const uint32_t id2 = clip.addNote(240, 480, 200, 1.8f, true);
    REQUIRE(id1 > 0);
    REQUIRE(id2 > id1);
    REQUIRE_FALSE(clip.empty());
    REQUIRE(clip.size() == 2);

    const auto* n1 = clip.findNoteAt(0, 0);
    REQUIRE(n1 != nullptr);
    REQUIRE(n1->id == id1);
    REQUIRE(n1->startTick == 0);
    REQUIRE(n1->durationTicks == 1);
    REQUIRE(n1->midiNote == 0);
    REQUIRE(n1->velocity == Catch::Approx(0.0f));
    REQUIRE_FALSE(n1->isSlide);

    const auto* n2 = clip.findNoteAt(480, 127); // midpoint overlap inside [240, 720)
    REQUIRE(n2 != nullptr);
    REQUIRE(n2->id == id2);
    REQUIRE(n2->startTick == 240);
    REQUIRE(n2->durationTicks == 480);
    REQUIRE(n2->midiNote == 127);
    REQUIRE(n2->velocity == Catch::Approx(1.0f));
    REQUIRE(n2->isSlide);

    // End tick is exclusive for overlap queries.
    REQUIRE(clip.findNoteAt(720, 127) == nullptr);

    REQUIRE(clip.removeNoteById(id1));
    REQUIRE_FALSE(clip.removeNoteById(id1));
    REQUIRE(clip.size() == 1);

    clip.clear();
    REQUIRE(clip.empty());
}

TEST_CASE("PianoRollClip toggle, resize, move, nudgeVelocity, toggleSlide, and setNotes", "[piano_roll]")
{
    leeos::PianoRollClip clip;

    // Toggle inserts when empty and removes when overlapping.
    REQUIRE(clip.toggleNoteAt(240, 60, 480, 0.75f));
    REQUIRE(clip.size() == 1);

    auto* note = clip.findNoteAt(300, 60);
    REQUIRE(note != nullptr);
    const uint32_t noteId = note->id;
    REQUIRE(note->durationTicks == 480);
    REQUIRE(note->velocity == Catch::Approx(0.75f));

    // Resize up and down with >= 1 clamp.
    REQUIRE(clip.resizeNoteAt(300, 60, 240));
    REQUIRE(clip.findNoteAt(300, 60)->durationTicks == 720);
    REQUIRE(clip.resizeNoteAt(300, 60, -10000));
    REQUIRE(clip.findNoteAt(240, 60)->durationTicks == 1);
    REQUIRE_FALSE(clip.resizeNoteAt(240, 61, 240));

    // Nudge velocity with [0.0, 1.0] clamp.
    REQUIRE(clip.nudgeVelocityAt(240, 60, 0.5f));
    REQUIRE(clip.findNoteAt(240, 60)->velocity == Catch::Approx(1.0f));
    REQUIRE(clip.nudgeVelocityAt(240, 60, -2.0f));
    REQUIRE(clip.findNoteAt(240, 60)->velocity == Catch::Approx(0.0f));
    REQUIRE_FALSE(clip.nudgeVelocityAt(999, 60, 0.1f));

    // Toggle slide flag.
    REQUIRE(clip.toggleSlideAt(240, 60));
    REQUIRE(clip.findNoteAt(240, 60)->isSlide);
    REQUIRE(clip.toggleSlideAt(240, 60));
    REQUIRE_FALSE(clip.findNoteAt(240, 60)->isSlide);
    REQUIRE_FALSE(clip.toggleSlideAt(999, 60));

    // Move by ID with clamping.
    REQUIRE(clip.moveNoteById(noteId, 480, 72));
    REQUIRE(clip.findNoteAt(240, 60) == nullptr);
    REQUIRE(clip.findNoteAt(480, 72) != nullptr);
    REQUIRE(clip.moveNoteById(noteId, -100, 200));
    REQUIRE(clip.findNoteAt(0, 127) != nullptr);
    REQUIRE_FALSE(clip.moveNoteById(99999, 0, 60));

    // Toggle off removes existing overlapping note.
    REQUIRE_FALSE(clip.toggleNoteAt(0, 127));
    REQUIRE(clip.empty());

    // setNotes rebuilds nextId_ above max existing ID.
    leeos::PianoRollNote existing;
    existing.id = 42;
    existing.startTick = 960;
    existing.durationTicks = 240;
    existing.midiNote = 64;
    existing.velocity = 0.9f;
    clip.setNotes({existing});
    const uint32_t nextId = clip.addNote(1200, 240, 67);
    REQUIRE(nextId > 42);
}

TEST_CASE("PianoRollClip Visual Block yank, paste with repeatCount, and deleteRange", "[piano_roll][visual]")
{
    leeos::PianoRollClip clip;
    // Two-note phrase spanning ticks [0, 480) (stride = 480).
    clip.addNote(0, 240, 60, 0.8f, false);
    clip.addNote(240, 240, 64, 0.9f, true);
    // Outside selection
    clip.addNote(1920, 240, 48, 0.7f, false);

    const auto yanked = clip.yankRange(0, 240, 60, 67);
    REQUIRE(yanked.baseTick == 0);
    REQUIRE(yanked.basePitch == 60);
    REQUIRE(yanked.notes.size() == 2);

    // Counted paste (repeatCount = 2) with auto stride (480 ticks) at tick 480, pitch 62 (+2 semitones).
    const int inserted2 = clip.paste(yanked, 480, 62, 2);
    REQUIRE(inserted2 == 4);

    // Repeat 0: ticks 480 (pitch 62) and 720 (pitch 66, slide)
    REQUIRE(clip.findNoteAt(480, 62) != nullptr);
    REQUIRE(clip.findNoteAt(720, 66) != nullptr);
    REQUIRE(clip.findNoteAt(720, 66)->isSlide);

    // Repeat 1: ticks 960 (pitch 62) and 1200 (pitch 66, slide)
    REQUIRE(clip.findNoteAt(960, 62) != nullptr);
    REQUIRE(clip.findNoteAt(1200, 66) != nullptr);
    REQUIRE(clip.findNoteAt(1200, 66)->isSlide);

    // Counted paste (repeatCount = 3) with explicit stride = 240 ticks on a single-note yank.
    leeos::PianoRollClip singleClip;
    singleClip.addNote(0, 120, 60, 0.85f, false);
    const auto singleYank = singleClip.yankRange(0, 0, 60, 60);
    // Auto stride rounds 120-tick span up to kTicksPerSixteenth (240).
    const int inserted3 = singleClip.paste(singleYank, 240, 60, 3);
    REQUIRE(inserted3 == 3);
    REQUIRE(singleClip.findNoteAt(240, 60) != nullptr);
    REQUIRE(singleClip.findNoteAt(480, 60) != nullptr);
    REQUIRE(singleClip.findNoteAt(720, 60) != nullptr);

    // deleteRange removes only notes inside the selection rectangle.
    const int deleted = clip.deleteRange(480, 1200, 62, 66);
    REQUIRE(deleted == 4);
    REQUIRE(clip.size() == 3);
    REQUIRE(clip.findNoteAt(0, 60) != nullptr);
    REQUIRE(clip.findNoteAt(240, 64) != nullptr);
    REQUIRE(clip.findNoteAt(1920, 48) != nullptr);
}

TEST_CASE("PianoRollClip Visual Block transposeRange and quantizeRange", "[piano_roll][visual]")
{
    leeos::PianoRollClip clip;
    clip.addNote(0, 240, 60);
    clip.addNote(240, 240, 64);
    clip.addNote(480, 240, 125); // near upper MIDI clamp
    clip.addNote(720, 240, 2);   // near lower MIDI clamp
    clip.addNote(960, 240, 60);  // outside tick range

    // Transpose +5 semitones on [0, 480] x [60, 127].
    const int transposedUp = clip.transposeRange(0, 480, 60, 127, 5);
    REQUIRE(transposedUp == 3);
    REQUIRE(clip.findNoteAt(0, 65) != nullptr);
    REQUIRE(clip.findNoteAt(240, 69) != nullptr);
    REQUIRE(clip.findNoteAt(480, 127) != nullptr); // clamped at 127
    REQUIRE(clip.findNoteAt(960, 60) != nullptr);  // untouched

    // Transpose -10 semitones on low note to verify clamping at 0.
    const int transposedDown = clip.transposeRange(720, 720, 0, 12, -10);
    REQUIRE(transposedDown == 1);
    REQUIRE(clip.findNoteAt(720, 0) != nullptr);

    // Quantize off-grid ticks to 240-tick (1/16th) grid.
    leeos::PianoRollClip qClip;
    qClip.addNote(105, 120, 60); // closer to 0
    qClip.addNote(130, 120, 62); // closer to 240
    qClip.addNote(360, 120, 64); // exact midpoint -> rounds up to 480
    qClip.addNote(700, 120, 48); // outside pitch range

    const int quantized = qClip.quantizeRange(0, 500, 60, 72, 240);
    REQUIRE(quantized == 3);
    REQUIRE(qClip.findNoteAt(0, 60) != nullptr);
    REQUIRE(qClip.findNoteAt(240, 62) != nullptr);
    REQUIRE(qClip.findNoteAt(480, 64) != nullptr);
    REQUIRE(qClip.findNoteAt(700, 48) != nullptr);
}

TEST_CASE("compileNoteSchedule sorts NoteOff before NoteOn before SlideTarget and marks active channels", "[piano_roll][schedule]")
{
    std::vector<leeos::PianoRollClip> clips(4);

    // Channel 0: back-to-back notes on same pitch + a slide note at tick 240.
    clips[0].addNote(0, 240, 60, 0.8f, false);
    clips[0].addNote(240, 240, 60, 0.9f, false);
    clips[0].addNote(240, 480, 72, 0.7f, true);
    // Note extending past pattern boundary (16 steps = 3840 ticks) clamps NoteOff to 3840.
    clips[0].addNote(3600, 960, 64, 0.85f, false);
    // Note starting at or beyond patternLengthTicks is ignored.
    clips[0].addNote(3840, 240, 67, 0.85f, false);

    // Channel 1: empty (must leave channelUsesPianoRoll[1] == false).
    // Channel 2: single note.
    clips[2].addNote(0, 480, 48, 1.0f, false);
    // Channel 3: empty.

    auto schedule = leeos::compileNoteSchedule(clips, 16);
    REQUIRE(schedule != nullptr);
    REQUIRE(schedule->patternLengthTicks == 3840);

    REQUIRE(schedule->channelUsesPianoRoll[0]);
    REQUIRE_FALSE(schedule->channelUsesPianoRoll[1]);
    REQUIRE(schedule->channelUsesPianoRoll[2]);
    REQUIRE_FALSE(schedule->channelUsesPianoRoll[3]);

    // Expected events:
    // tick 0:    NoteOn ch0 m60, NoteOn ch2 m48
    // tick 240:  NoteOff ch0 m60, NoteOn ch0 m60, SlideTarget ch0 m72 (dur 480)
    // tick 480:  NoteOff ch0 m60, NoteOff ch2 m48
    // tick 3600: NoteOn ch0 m64
    // tick 3840: NoteOff ch0 m64
    REQUIRE(schedule->events.size() == 9);

    // Verify tick 0 ordering (channel 0 before channel 2).
    REQUIRE(schedule->events[0].tick == 0);
    REQUIRE(schedule->events[0].kind == leeos::ScheduledEventKind::NoteOn);
    REQUIRE(schedule->events[0].channelIndex == 0);
    REQUIRE(schedule->events[0].midiNote == 60);

    REQUIRE(schedule->events[1].tick == 0);
    REQUIRE(schedule->events[1].kind == leeos::ScheduledEventKind::NoteOn);
    REQUIRE(schedule->events[1].channelIndex == 2);
    REQUIRE(schedule->events[1].midiNote == 48);

    // Verify exact tick 240 ordering: NoteOff -> NoteOn -> SlideTarget.
    REQUIRE(schedule->events[2].tick == 240);
    REQUIRE(schedule->events[2].kind == leeos::ScheduledEventKind::NoteOff);
    REQUIRE(schedule->events[2].channelIndex == 0);
    REQUIRE(schedule->events[2].midiNote == 60);

    REQUIRE(schedule->events[3].tick == 240);
    REQUIRE(schedule->events[3].kind == leeos::ScheduledEventKind::NoteOn);
    REQUIRE(schedule->events[3].channelIndex == 0);
    REQUIRE(schedule->events[3].midiNote == 60);

    REQUIRE(schedule->events[4].tick == 240);
    REQUIRE(schedule->events[4].kind == leeos::ScheduledEventKind::SlideTarget);
    REQUIRE(schedule->events[4].channelIndex == 0);
    REQUIRE(schedule->events[4].midiNote == 72);
    REQUIRE(schedule->events[4].slideDurationTicks == 480);

    // Verify tick 480 NoteOffs.
    REQUIRE(schedule->events[5].tick == 480);
    REQUIRE(schedule->events[5].kind == leeos::ScheduledEventKind::NoteOff);
    REQUIRE(schedule->events[5].channelIndex == 0);

    REQUIRE(schedule->events[6].tick == 480);
    REQUIRE(schedule->events[6].kind == leeos::ScheduledEventKind::NoteOff);
    REQUIRE(schedule->events[6].channelIndex == 2);

    // Verify boundary-clamped NoteOn/NoteOff.
    REQUIRE(schedule->events[7].tick == 3600);
    REQUIRE(schedule->events[7].kind == leeos::ScheduledEventKind::NoteOn);
    REQUIRE(schedule->events[7].midiNote == 64);

    REQUIRE(schedule->events[8].tick == 3840);
    REQUIRE(schedule->events[8].kind == leeos::ScheduledEventKind::NoteOff);
    REQUIRE(schedule->events[8].midiNote == 64);
}

TEST_CASE("PianoRollClip resizeRange prolongs and shrinks highlighted notes with min clamp", "[piano_roll][visual]")
{
    leeos::PianoRollClip clip;
    clip.addNote(0, 240, 60);
    clip.addNote(0, 480, 64);
    clip.addNote(240, 120, 67);
    clip.addNote(960, 240, 60); // outside selection

    REQUIRE(clip.resizeRange(0, 240, 60, 67, 480) == 3);
    REQUIRE(clip.findNoteAt(0, 60)->durationTicks == 720);
    REQUIRE(clip.findNoteAt(0, 64)->durationTicks == 960);
    REQUIRE(clip.findNoteAt(240, 67)->durationTicks == 600);
    REQUIRE(clip.findNoteAt(960, 60)->durationTicks == 240);

    // Shrinking clamps to min duration 1 tick.
    REQUIRE(clip.resizeRange(0, 240, 60, 67, -10000) == 3);
    REQUIRE(clip.findNoteAt(0, 60)->durationTicks == 1);
    REQUIRE(clip.findNoteAt(0, 64)->durationTicks == 1);
    REQUIRE(clip.findNoteAt(240, 67)->durationTicks == 1);
}

TEST_CASE("PianoRollViewport, PianoRollGridGeometry hitTestNoteEdge, and nudgeVelocityRange", "[piano_roll][viewport]")
{
    leeos::PianoRollViewport vp;
    const int64_t pat64 = 64 * static_cast<int64_t>(leeos::kTicksPerSixteenth);
    vp.visibleTicks = 3840;
    vp.followCursor(75, 10000, pat64);
    REQUIRE(vp.baseMidiNote <= 75);
    REQUIRE(vp.baseMidiNote + vp.visibleNotes > 75);
    REQUIRE(vp.firstVisibleTick <= 10000);
    REQUIRE(vp.firstVisibleTick + vp.visibleTicks > 10000);

    vp.zoomTicks(-1, pat64);
    REQUIRE(vp.visibleTicks == 1920);
    vp.scrollTicks(50000, pat64);
    REQUIRE(vp.firstVisibleTick == pat64 - 1920);

    leeos::PianoRollGridGeometry geom{50, 40, 800, 250, 48, 25, 1920, 3840};
    REQUIRE(geom.hitTestNoteEdge(200, 200));
    REQUIRE(geom.hitTestNoteEdge(194, 200));
    REQUIRE_FALSE(geom.hitTestNoteEdge(193, 200));
    const auto cell = geom.pointToCell(50, 40, 240);
    REQUIRE(cell.has_value());
    REQUIRE(cell->midiNote == 72);
    REQUIRE(cell->startTick == 1920);
    const auto rt = geom.pointToRulerTick(450, 240);
    REQUIRE(rt.has_value());
    REQUIRE(*rt == 3840);

    leeos::PianoRollClip clip;
    clip.addNote(0, 240, 60, 0.50f);
    clip.addNote(240, 240, 64, 0.98f);
    REQUIRE(clip.nudgeVelocityRange(0, 240, 60, 64, 0.10f) == 2);
    REQUIRE(clip.findNoteAt(0, 60)->velocity == Catch::Approx(0.60f).margin(1e-4f));
    REQUIRE(clip.findNoteAt(240, 64)->velocity == Catch::Approx(1.0f).margin(1e-4f));
}
