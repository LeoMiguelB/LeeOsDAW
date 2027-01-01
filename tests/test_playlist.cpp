#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "model/Playlist.h"

using namespace leeos;

TEST_CASE("PlaylistModel clip add, slice, mute, resize, and Visual yank/paste", "[phase3][playlist]")
{
    PlaylistModel pl;

    PlaylistClip p1;
    p1.kind = PlaylistClipKind::Pattern;
    p1.trackIndex = 0;
    p1.startTick = 0;
    p1.durationTicks = kTicksPerBar * 2;
    p1.patternIndex = 0;
    const uint32_t id1 = pl.addClip(p1);
    REQUIRE(id1 == 1);
    REQUIRE(pl.songEndTick() == kTicksPerBar * 2);

    // Slice at bar 1
    REQUIRE(pl.sliceClipAt(0, kTicksPerBar));
    REQUIRE(pl.clips().size() == 2);
    REQUIRE(pl.findClipAt(0, 0)->durationTicks == kTicksPerBar);
    REQUIRE(pl.findClipAt(0, kTicksPerBar)->patternOffsetTicks == kTicksPerBar);

    // Mute second half
    REQUIRE(pl.toggleMuteAt(0, kTicksPerBar));
    REQUIRE(pl.findClipAt(0, kTicksPerBar)->muted);

    // Yank track 0 bar 0..0 and paste 2x at track 1 bar 2
    auto yanked = pl.yankRange(0, 0, 0, 0);
    REQUIRE(yanked.clips.size() == 1);
    const int pasted = pl.paste(yanked, 1, kTicksPerBar * 2, 2);
    REQUIRE(pasted == 2);
    REQUIRE(pl.findClipAt(1, kTicksPerBar * 2) != nullptr);
    REQUIRE(pl.findClipAt(1, kTicksPerBar * 3) != nullptr);
}

TEST_CASE("compilePlaylistPlan flattens multi-pattern clips and evaluates automation breakpoints", "[phase3][playlist]")
{
    std::vector<PatternData> patterns(2);
    patterns[0].name = "Drums";
    patterns[0].lengthSteps = 16;
    patterns[0].channelSteps[0] = (1ULL << 0) | (1ULL << 4); // Kick on beat 1 & 2

    patterns[1].name = "Melody";
    patterns[1].lengthSteps = 16;
    patterns[1].channelPianoRolls[1].addNote(0, 480, 64, 0.9f, false);

    PlaylistModel pl;
    PlaylistClip c0;
    c0.kind = PlaylistClipKind::Pattern;
    c0.trackIndex = 0;
    c0.startTick = 0;
    c0.durationTicks = kTicksPerBar;
    c0.patternIndex = 0;
    pl.addClip(c0);

    PlaylistClip c1;
    c1.kind = PlaylistClipKind::Pattern;
    c1.trackIndex = 0;
    c1.startTick = kTicksPerBar;
    c1.durationTicks = kTicksPerBar;
    c1.patternIndex = 1;
    pl.addClip(c1);

    PlaylistClip autoClip;
    autoClip.kind = PlaylistClipKind::Automation;
    autoClip.trackIndex = 1;
    autoClip.startTick = 0;
    autoClip.durationTicks = kTicksPerBar * 2;
    autoClip.autoTargetKind = AutomationTargetKind::MixerGainDb;
    autoClip.autoTargetNodeId = 1;
    autoClip.autoPoints = {{0, 0.0f}, {kTicksPerBar * 2, 1.0f}};
    pl.addClip(autoClip);

    auto compiled = compilePlaylistPlan(pl, patterns, 4);
    REQUIRE(compiled != nullptr);
    REQUIRE(compiled->songLengthTicks == kTicksPerBar * 2);
    // Pattern 0 has 2 kick hits; Pattern 1 has 1 NoteOn + 1 NoteOff = 4 events total
    REQUIRE(compiled->songNoteEvents.size() == 4);
    REQUIRE(compiled->songNoteEvents[0].tick == 0);
    REQUIRE(compiled->songNoteEvents[1].tick == 960);
    REQUIRE(compiled->songNoteEvents[2].tick == kTicksPerBar);
    REQUIRE(compiled->songNoteEvents[2].kind == ScheduledEventKind::NoteOn);
    REQUIRE(compiled->songNoteEvents[3].tick == kTicksPerBar + 480);
    REQUIRE(compiled->songNoteEvents[3].kind == ScheduledEventKind::NoteOff);

    // Automation lane linear interpolation
    REQUIRE(compiled->automationLanes.size() == 1);
    REQUIRE(compiled->automationLanes[0].evaluateAt(0) == Catch::Approx(0.0f));
    REQUIRE(compiled->automationLanes[0].evaluateAt(kTicksPerBar) == Catch::Approx(0.5f));
    REQUIRE(compiled->automationLanes[0].evaluateAt(kTicksPerBar * 2) == Catch::Approx(1.0f));
}

TEST_CASE("compilePlaylistPlan emits both step hits and Piano Roll notes on one channel (FL both-sound)", "[phase3][playlist][both-sound]")
{
    std::vector<PatternData> patterns(1);
    patterns[0].name = "Both";
    patterns[0].lengthSteps = 16;
    patterns[0].channelSteps[0] = (1ULL << 0);                              // projected step mask
    patterns[0].channelPianoRolls[0].addNote(0, 240, 60, 1.0f, false, true); // unified step one-shot note
    patterns[0].channelPianoRolls[0].addNote(0, 240, 67, 0.9f, false);       // authored note at same tick

    PlaylistModel pl;
    PlaylistClip c0;
    c0.kind = PlaylistClipKind::Pattern;
    c0.trackIndex = 0;
    c0.startTick = 0;
    c0.durationTicks = kTicksPerBar;
    c0.patternIndex = 0;
    pl.addClip(c0);

    auto compiled = compilePlaylistPlan(pl, patterns, 4);
    REQUIRE(compiled != nullptr);

    // Step hit (pitch 60, NoteOn-only) + authored NoteOn(67) + NoteOff(67)
    int stepOns60 = 0;
    int noteOns67 = 0;
    for (const auto& ev : compiled->songNoteEvents)
    {
        if (ev.kind == ScheduledEventKind::NoteOn && ev.midiNote == 60)
            ++stepOns60;
        if (ev.kind == ScheduledEventKind::NoteOn && ev.midiNote == 67)
            ++noteOns67;
    }
    REQUIRE(stepOns60 == 1);
    REQUIRE(noteOns67 == 1);
}

TEST_CASE("compilePlaylistPlan skips tombstoned pattern slots and keeps their clips silent", "[phase3][playlist][tombstone]")
{
    std::vector<PatternData> patterns(2);
    patterns[0].name = "Live";
    patterns[0].lengthSteps = 16;
    patterns[0].channelSteps[0] = (1ULL << 0);
    patterns[1].name = "Deleted";
    patterns[1].tombstone = true;
    patterns[1].lengthSteps = 16;
    patterns[1].channelSteps[0] = (1ULL << 2);

    PlaylistModel pl;
    PlaylistClip live;
    live.kind = PlaylistClipKind::Pattern;
    live.trackIndex = 0;
    live.startTick = 0;
    live.durationTicks = kTicksPerBar;
    live.patternIndex = 0;
    pl.addClip(live);
    PlaylistClip dead;
    dead.kind = PlaylistClipKind::Pattern;
    dead.trackIndex = 1;
    dead.startTick = 0;
    dead.durationTicks = kTicksPerBar;
    dead.patternIndex = 1;
    pl.addClip(dead);

    auto compiled = compilePlaylistPlan(pl, patterns, 4);
    REQUIRE(compiled != nullptr);
    int stepOns = 0;
    for (const auto& ev : compiled->songNoteEvents)
        if (ev.kind == ScheduledEventKind::NoteOn && ev.midiNote == 60)
            ++stepOns;
    REQUIRE(stepOns == 1); // only the live pattern's hit
}

TEST_CASE("PlaylistModel resizeRange prolongs and shrinks highlighted clips with 240-tick min clamp", "[playlist][visual]")
{
    PlaylistModel pl;
    PlaylistClip c0;
    c0.trackIndex = 0;
    c0.startTick = 0;
    c0.durationTicks = kTicksPerBar;
    PlaylistClip c1;
    c1.trackIndex = 1;
    c1.startTick = kTicksPerBar;
    c1.durationTicks = kTicksPerBar;
    PlaylistClip cOut;
    cOut.trackIndex = 3;
    cOut.startTick = 0;
    cOut.durationTicks = kTicksPerBar;

    const auto id0 = pl.addClip(c0);
    const auto id1 = pl.addClip(c1);
    const auto idOut = pl.addClip(cOut);

    REQUIRE(pl.resizeRange(0, 1, 0, kTicksPerBar, kTicksPerBar) == 2);
    REQUIRE(pl.findClipById(id0)->durationTicks == kTicksPerBar * 2);
    REQUIRE(pl.findClipById(id1)->durationTicks == kTicksPerBar * 2);
    REQUIRE(pl.findClipById(idOut)->durationTicks == kTicksPerBar);

    REQUIRE(pl.resizeRange(0, 1, 0, kTicksPerBar, -999999) == 2);
    REQUIRE(pl.findClipById(id0)->durationTicks == kNoneSnapMicroStepTicks);
    REQUIRE(pl.findClipById(id1)->durationTicks == kNoneSnapMicroStepTicks);
}

TEST_CASE("PlaylistGridGeometry, snapDraggedClipTick, moveClip, and Master default routing", "[playlist][dnd]")
{
    PlaylistClip defaultClip;
    REQUIRE(defaultClip.targetInsert == kMasterNodeId);

    PlaylistGridGeometry geom;
    geom.x = 120;
    geom.y = 26;
    geom.width = 800;
    geom.height = 400;
    geom.visibleTracks = 8;
    geom.visibleBars = 8;

    REQUIRE_FALSE(geom.pointToSlot(119, 50, kTicksPerBar).has_value());
    REQUIRE_FALSE(geom.pointToSlot(920, 50, kTicksPerBar).has_value());
    REQUIRE_FALSE(geom.pointToSlot(200, 25, kTicksPerBar).has_value());
    REQUIRE_FALSE(geom.pointToSlot(200, 426, kTicksPerBar).has_value());

    const auto slot = geom.pointToSlot(270, 126, kTicksPerBar); // x=150/800 => bar 1.5, y=100/400 => track 2
    REQUIRE(slot.has_value());
    REQUIRE(slot->trackIndex == 2);
    REQUIRE(slot->startTick == kTicksPerBar);
    REQUIRE(slot->rawTick == kTicksPerBar + kTicksPerBar / 2);

    const auto halfBarSlot = geom.pointToSlot(270, 126, kTicksPerBar / 2);
    REQUIRE(halfBarSlot.has_value());
    REQUIRE(halfBarSlot->startTick == kTicksPerBar + kTicksPerBar / 2);

    // Grab offset preserved and rounded to nearest snap grid unit, clamped at >= 0
    REQUIRE(PlaylistGridGeometry::snapDraggedClipTick(kTicksPerBar * 2 + 1200, 1200, kTicksPerBar) == kTicksPerBar * 2);
    REQUIRE(PlaylistGridGeometry::snapDraggedClipTick(100, 2000, kTicksPerBar) == 0);
    REQUIRE(PlaylistGridGeometry::snapDraggedClipTick(kTicksPerBar + 1000, 0, kTicksPerBar / 2) == kTicksPerBar + kTicksPerBar / 2);

    PlaylistModel pl;
    PlaylistClip c;
    c.kind = PlaylistClipKind::Audio;
    c.trackIndex = 0;
    c.startTick = 0;
    c.durationTicks = kTicksPerBar;
    const uint32_t id = pl.addClip(c);

    REQUIRE(pl.moveClip(id, 3, kTicksPerBar * 2));
    REQUIRE(pl.findClipById(id)->trackIndex == 3);
    REQUIRE(pl.findClipById(id)->startTick == kTicksPerBar * 2);

    REQUIRE(pl.moveClip(id, 999, -500));
    REQUIRE(pl.findClipById(id)->trackIndex == kMaxPlaylistTracks - 1);
    REQUIRE(pl.findClipById(id)->startTick == 0);

    REQUIRE_FALSE(pl.moveClip(99999, 1, 0));
}

TEST_CASE("PlaylistViewport scroll, zoom, auto-follow, and scrolled geometry", "[playlist][viewport]")
{
    PlaylistViewport vp;
    REQUIRE(vp.firstVisibleTrack == 0);
    REQUIRE(vp.visibleTracks == 8);
    REQUIRE(vp.firstVisibleBar == 0);
    REQUIRE(vp.visibleBars == 8);

    // Follow cursor to Track 12 (idx 11), Bar 24 (idx 23)
    vp.followCursor(11, int64_t{23} * kTicksPerBar);
    REQUIRE(vp.firstVisibleTrack == 4);
    REQUIRE(vp.firstVisibleBar == 16);

    // Zoom cycle: 8 -> 16 -> 32 -> clamped 32, then 16 -> 8 -> 4 -> clamped 4
    vp.zoomBars(1);
    REQUIRE(vp.visibleBars == 16);
    vp.zoomBars(1);
    REQUIRE(vp.visibleBars == 32);
    vp.zoomBars(1);
    REQUIRE(vp.visibleBars == 32);
    vp.zoomBars(-1);
    vp.zoomBars(-1);
    vp.zoomBars(-1);
    REQUIRE(vp.visibleBars == 4);

    // Scroll bars clamp at [0, 256 - visibleBars]
    vp.scrollBars(500);
    REQUIRE(vp.firstVisibleBar == 256 - 4);
    vp.scrollBars(-500);
    REQUIRE(vp.firstVisibleBar == 0);

    // Scrolled PlaylistGridGeometry maps clicks & ruler ticks accurately
    PlaylistGridGeometry geom{100, 50, 800, 400, 4, 8, 16, 8};
    const auto slot = geom.pointToSlot(150, 110, kTicksPerBar);
    REQUIRE(slot.has_value());
    REQUIRE(slot->trackIndex == 5); // firstVisibleTrack(4) + local(1)
    REQUIRE(slot->startTick == int64_t{16} * kTicksPerBar);

    const auto rulerTick = geom.pointToRulerTick(500, kTicksPerBar); // halfway across 8 bars starting at bar 16
    REQUIRE(rulerTick.has_value());
    REQUIRE(*rulerTick == int64_t{20} * kTicksPerBar);
}

TEST_CASE("Audio clip slicing advances sourceOffsetSamples and recomputes windowed 64-bin waveformPeaks", "[playlist][slice]")
{
    SampleData sample;
    sample.sampleRate = 48000.0;
    sample.numFrames = 192000; // 4.0s = 2 bars at 120 BPM
    sample.left.assign(static_cast<std::size_t>(sample.numFrames), 0.0f);
    // First half quiet (0.1), second half loud (0.9) with a ramp in the middle
    for (int i = 0; i < 96000; ++i)
        sample.left[static_cast<std::size_t>(i)] = (i < 48000) ? 0.05f : 0.1f;
    for (int i = 96000; i < 192000; ++i)
        sample.left[static_cast<std::size_t>(i)] = (i < 144000) ? 0.2f : 0.9f;

    PlaylistModel pl;
    PlaylistClip clip;
    clip.kind = PlaylistClipKind::Audio;
    clip.trackIndex = 0;
    clip.startTick = 0;
    clip.durationTicks = 2 * kTicksPerBar;
    clip.sample = &sample;
    pl.addClip(clip);

    REQUIRE(pl.sliceClipAt(0, kTicksPerBar, 120.0, 48000.0));
    REQUIRE(pl.clips().size() == 2);

    const auto* left = pl.findClipAt(0, 0);
    const auto* right = pl.findClipAt(0, kTicksPerBar);
    REQUIRE(left != nullptr);
    REQUIRE(right != nullptr);
    REQUIRE(left->sourceOffsetSamples == 0);
    REQUIRE(right->sourceOffsetSamples == 96000);
    REQUIRE(left->hasWaveformPeaks);
    REQUIRE(right->hasWaveformPeaks);
    // Left half normalized peaks: start ~0.5, end ~1.0
    REQUIRE(left->waveformPeaks[0] == Catch::Approx(0.5f).margin(0.05f));
    REQUIRE(left->waveformPeaks[63] == Catch::Approx(1.0f).margin(0.05f));
    // Right half normalized peaks: start ~0.222, end ~1.0
    REQUIRE(right->waveformPeaks[0] == Catch::Approx(0.2f / 0.9f).margin(0.05f));
    REQUIRE(right->waveformPeaks[63] == Catch::Approx(1.0f).margin(0.05f));
}

TEST_CASE("PlaylistModel::stretchAudioClipToDuration scales multiplicatively, clamps [0.25x,4.0x], preserves pitch, and stamps originalBpm", "[playlist][stretch]")
{
    PlaylistClip clip;
    clip.kind = PlaylistClipKind::Audio;
    clip.durationTicks = kTicksPerBar * 2;
    clip.stretchEnabled = false;
    clip.stretchRatio = 1.0f;
    clip.pitchSemitones = 3.5f;
    clip.originalBpm = 0.0;

    // Stretch from 2 bars to 4 bars at 128 BPM
    REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, kTicksPerBar * 4, 128.0));
    REQUIRE(clip.stretchEnabled);
    REQUIRE(clip.stretchRatio == Catch::Approx(2.0f));
    REQUIRE(clip.durationTicks == kTicksPerBar * 4);
    REQUIRE(clip.pitchSemitones == Catch::Approx(3.5f));
    REQUIRE(clip.originalBpm == Catch::Approx(128.0));
    REQUIRE(clip.durationManuallyEdited);

    // Attempt to stretch to 16 bars (would be 8.0x) -> clamps to 4.0x and achievable 8 bars
    REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, kTicksPerBar * 16, 140.0));
    REQUIRE(clip.stretchRatio == Catch::Approx(4.0f));
    REQUIRE(clip.durationTicks == kTicksPerBar * 8);
    // Already stamped originalBpm is NOT overwritten
    REQUIRE(clip.originalBpm == Catch::Approx(128.0));
    REQUIRE(clip.pitchSemitones == Catch::Approx(3.5f));

    // Hit lower clamp 0.25x
    REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, 240, 128.0));
    REQUIRE(clip.stretchRatio == Catch::Approx(0.25f));
    REQUIRE(clip.durationTicks == kTicksPerBar / 2);
}

TEST_CASE("Playlist stretch returns to rounded natural source duration at exactly 1x", "[playlist][stretch]")
{
    SampleData sample;
    sample.sampleRate = 48000.0;
    sample.numFrames = 48000;

    PlaylistClip clip;
    clip.kind = PlaylistClipKind::Audio;
    clip.sample = &sample;
    clip.sourceOffsetSamples = 23997;
    clip.pitchSemitones = 4.5f;

    constexpr double bpm = 123.0;
    constexpr int64_t naturalDurationTicks = 984;
    REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, 1770, bpm));
    REQUIRE(clip.stretchRatio != Catch::Approx(1.0f));

    for (int cycle = 0; cycle < 3; ++cycle)
    {
        REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, naturalDurationTicks, bpm));
        REQUIRE(clip.stretchEnabled);
        REQUIRE(clip.stretchRatio == 1.0f);
        REQUIRE(clip.durationTicks == naturalDurationTicks);
        REQUIRE(clip.pitchSemitones == Catch::Approx(4.5f));

        REQUIRE(PlaylistModel::stretchAudioClipToDuration(clip, 1770, bpm));
        REQUIRE(clip.stretchRatio != Catch::Approx(1.0f));
    }
}

TEST_CASE("PlaylistViewport supports 1-32 bar zoom levels, reset, fit, and centerOnCursor", "[playlist][zoom]")
{
    PlaylistViewport vp;
    REQUIRE(PlaylistViewport::kZoomBarLevels.size() == 6);
    REQUIRE(PlaylistViewport::kZoomBarLevels[0] == 1);
    REQUIRE(PlaylistViewport::kZoomBarLevels[5] == 32);

    vp.zoomBars(-1); REQUIRE(vp.visibleBars == 4);
    vp.zoomBars(-1); REQUIRE(vp.visibleBars == 2);
    vp.zoomBars(-1); REQUIRE(vp.visibleBars == 1);
    vp.zoomBars(-1); REQUIRE(vp.visibleBars == 1); // clamped

    vp.resetZoom();
    REQUIRE(vp.visibleBars == 8);

    vp.fitRange(kTicksPerBar * 12);
    REQUIRE(vp.firstVisibleBar == 0);
    REQUIRE(vp.visibleBars == 16);

    vp.centerOnCursor(5, kTicksPerBar * 20);
    REQUIRE(vp.firstVisibleBar == 20 - vp.visibleBars / 2);
}
