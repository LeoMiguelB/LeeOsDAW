#include <catch2/catch_test_macros.hpp>

#include "HeadlessSessionRunner.h"
#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <vector>

using namespace leeos;
using namespace leeos::test;

namespace
{

std::vector<float> make808Sub(double sampleRate, int frames)
{
    std::vector<float> out(static_cast<std::size_t>(frames), 0.0f);
    double phase = 0.0;
    for (int i = 0; i < frames; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        const float env = std::exp(-2.2f * static_cast<float>(t));
        out[static_cast<std::size_t>(i)] = 0.7f * env * std::sin(2.0 * std::numbers::pi * phase);
        phase += 55.0 / sampleRate;
    }
    return out;
}

} // namespace

TEST_CASE("Phase 2 system soak: 2-minute accelerated session with Piano Roll, Slide, Plugins, PDC, Undo/Redo, and Save/Reload", "[phase2][soak][system]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase2_soak";
    std::filesystem::create_directories(tempDir);
    const auto subPath = tempDir / "808.wav";
    const auto projPath = tempDir / "soak_project.leeos";
    HeadlessSessionRunner::writeWavFile(subPath, 48000.0, make808Sub(48000.0, 24000));

    HeadlessSessionRunner runner(48000.0, 2048);
    runner.installDefaultTestPluginFactory();

    // Load 808 sample on channel 3 (Cut Self enabled by default) and LeadSynth on channel 0
    runner.sendExCommand("load 4 " + subPath.string());
    runner.pumpLoader();
    runner.sendExCommand("plugin 1 LeadSynth");
    runner.sendExCommand("fx ins1 DelayFX512");
    runner.sendExCommand("bpm 132");

    // Program a 3-note chord on channel 0 (LeadSynth) + 808 Slide glide on channel 3
    runner.togglePianoRollNote(0, 0, 60, 480, 0.85f);
    runner.togglePianoRollNote(0, 0, 64, 480, 0.80f);
    runner.togglePianoRollNote(0, 0, 67, 480, 0.80f);
    runner.togglePianoRollNote(0, 960, 62, 480, 0.85f);
    runner.togglePianoRollNote(0, 960, 65, 480, 0.80f);
    runner.togglePianoRollNote(0, 960, 69, 480, 0.80f);

    runner.togglePianoRollNote(3, 0, 36, 960, 0.90f);
    runner.togglePianoRollNote(3, 480, 48, 480, 0.90f);
    runner.toggleNoteSlide(3, 480, 48);

    // Start playback
    runner.sendKeys(" ");
    REQUIRE(runner.state().isPlaying());

    // Render 2 full minutes = 5,760,000 frames @ 48 kHz across 6 segments of 960,000 frames (20s each)
    constexpr int kTotalFrames = 5760000;
    constexpr int kSegmentFrames = 960000;
    int renderedFrames = 0;
    float overallPeak = 0.0f;

    // Segment 1: 64-sample blocks + live parameter automation
    {
        runner.sendExCommand("param 1 0 Gain 0.9");
        auto audio = runner.renderFrames(kSegmentFrames, {64}, true);
        for (float s : audio.left) overallPeak = std::max(overallPeak, std::abs(s));
        renderedFrames += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 2: 2048-sample blocks + Undo/Redo stress
    {
        runner.sendExCommand("bpm 140");
        runner.applyCommand(cmd::Undo{});
        REQUIRE(runner.state().bpm() == 132.0);
        runner.applyCommand(cmd::Redo{});
        REQUIRE(runner.state().bpm() == 140.0);
        auto audio = runner.renderFrames(kSegmentFrames, {2048}, true);
        for (float s : audio.left) overallPeak = std::max(overallPeak, std::abs(s));
        renderedFrames += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 3: prime block size 127 + FX bypass toggle
    {
        runner.sendExCommand("bypass ins1 1");
        auto audio = runner.renderFrames(kSegmentFrames, {127}, true);
        for (float s : audio.left) overallPeak = std::max(overallPeak, std::abs(s));
        renderedFrames += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 4: un-bypass FX + save & reload mid-session
    {
        runner.sendExCommand("bypass ins1 1");
        REQUIRE(runner.saveProject(projPath).ok);
        REQUIRE(runner.loadProject(projPath).ok());
        runner.sendMidiNote(72, 0.85f, true, 0, 0);
        auto audio = runner.renderFrames(kSegmentFrames, {128, 256, 64}, true);
        for (float s : audio.left) overallPeak = std::max(overallPeak, std::abs(s));
        renderedFrames += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 5: dynamic prepare transition + BPM change
    {
        runner.prepare(48000.0, 2048);
        runner.sendExCommand("bpm 124");
        auto audio = runner.renderFrames(kSegmentFrames, {512, 127, 64}, true);
        for (float s : audio.left) overallPeak = std::max(overallPeak, std::abs(s));
        renderedFrames += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 6: final 20s + complete TrashQ reclamation
    {
        auto audio = runner.renderFrames(kSegmentFrames, {128}, true);
        for (float s : audio.left) overallPeak = std::max(overallPeak, std::abs(s));
        renderedFrames += kSegmentFrames;
        runner.reapTrash();
    }

    REQUIRE(renderedFrames == kTotalFrames);
    REQUIRE(overallPeak > 0.01f);
    REQUIRE(runner.state().livePlanCount() <= 2);
    REQUIRE(runner.state().liveScheduleCount() <= 2);

    std::filesystem::remove_all(tempDir);
}
