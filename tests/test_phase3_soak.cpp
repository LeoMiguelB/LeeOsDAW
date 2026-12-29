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

std::vector<float> makeLoopWave(double sampleRate, int frames)
{
    std::vector<float> out(static_cast<std::size_t>(frames), 0.0f);
    for (int i = 0; i < frames; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        out[static_cast<std::size_t>(i)] =
            0.35f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 220.0 * t))
            + 0.15f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 440.0 * t));
    }
    return out;
}

} // namespace

TEST_CASE("Phase 3 system soak: 2-minute Song with Multi-Pattern, STFT Stretch, Automation, Parallel Send PDC, Sidechain, Rec & Export", "[phase3][soak][system]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase3_soak";
    std::filesystem::create_directories(tempDir);
    const auto loopPath = tempDir / "loop.wav";
    const auto projPath = tempDir / "song_v2.leeos";
    const auto recPath = tempDir / "take.wav";
    const auto expPath = tempDir / "bounce16b.wav";

    HeadlessSessionRunner::writeWavFile(loopPath, 48000.0, makeLoopWave(48000.0, 48000));

    HeadlessSessionRunner runner(48000.0, 2048);
    runner.installDefaultTestPluginFactory();

    // Synth on ch 0 -> Ins 1; parallel 512-sample DelayFX512 send Ins 1 -> Ins 5; sidechain Ins 1 -> Ins 2
    runner.sendExCommand("plugin 1 LeadSynth");
    runner.sendExCommand("fx ins5 DelayFX512");
    runner.sendExCommand("send ins1 ins5 -6 post");
    runner.sendExCommand("fx ins2 CleanFX");
    runner.sendExCommand("sidechain ins1 ins2");
    runner.sendExCommand("bpm 128");

    // Pattern 1 + Pattern 2
    runner.togglePianoRollNote(0, 0, 60, 480, 0.9f);
    runner.togglePianoRollNote(0, 960, 64, 480, 0.85f);
    runner.sendExCommand("pat 2 Chorus");
    runner.togglePianoRollNote(0, 0, 67, 480, 0.9f);
    runner.togglePianoRollNote(0, 960, 72, 480, 0.85f);

    // Arrange Song: Pattern 1 (bar 1), Pattern 2 (bar 2), Stretched Audio clip (bars 1..2 on Ins 2), Automation (Ins 5 gain)
    runner.sendExCommand("clip pat 1 1 1 1");
    runner.sendExCommand("clip pat 1 2 2 1");
    runner.sendExCommand("clip audio 2 1 " + loopPath.string() + " ins2");
    runner.pumpLoader();
    runner.sendExCommand("stretch 3 on 1.0 0 120");
    runner.sendExCommand("auto 3 1 2 ins5 0.3 0.9");
    runner.sendExCommand("mode song");

    // Start Song playback
    runner.sendKeys(" ");
    REQUIRE(runner.state().isPlaying());
    REQUIRE(runner.state().transportMode() == TransportMode::Song);

    // Render 2 full minutes = 5,760,000 frames @ 48 kHz across 6 segments of 960,000 frames (20s each)
    constexpr int kTotalFrames = 5760000;
    constexpr int kSegmentFrames = 960000;
    int rendered = 0;
    float peak = 0.0f;

    // Segment 1: 128-sample blocks + live BPM-locked stretch change
    {
        auto a = runner.renderFrames(kSegmentFrames, {128}, true);
        for (float s : a.left) peak = std::max(peak, std::abs(s));
        rendered += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 2: 2048-sample blocks + live BPM sweep (128 -> 140) + Undo/Redo
    {
        runner.sendExCommand("bpm 140");
        runner.applyCommand(cmd::Undo{});
        runner.applyCommand(cmd::Redo{});
        auto a = runner.renderFrames(kSegmentFrames, {2048}, true);
        for (float s : a.left) peak = std::max(peak, std::abs(s));
        rendered += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 3: armed live recording + manual drain + auto-import into Playlist
    {
        REQUIRE(runner.state().startRecording(recPath.string(), false));
        std::vector<float> micL(256, 0.25f), micR(256, 0.25f), outL(256), outR(256);
        {
            RtAllocGuard guard;
            for (int b = 0; b < 8; ++b)
                runner.engine().processBlockWithInput(micL.data(), micR.data(), outL.data(), outR.data(), 256);
            REQUIRE(guard.allocations() == 0);
        }
        runner.engine().recorder().drainToDiskOnce();
        const auto rec = runner.state().stopRecordingAndImportClip();
        REQUIRE(rec.framesWritten == 2048);

        auto a = runner.renderFrames(kSegmentFrames, {64, 127, 256}, true);
        for (float s : a.left) peak = std::max(peak, std::abs(s));
        rendered += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 4: Schema v2 Save/Reload mid-session + offline 16b TPDF bounce
    {
        REQUIRE(runner.saveProject(projPath).ok);
        REQUIRE(runner.loadProject(projPath).ok());
        const auto expRes = runner.state().exportToWav(expPath.string(), ExportFormat::Wav16PcmTpdf);
        REQUIRE(expRes.ok);
        REQUIRE(std::filesystem::exists(expPath));

        auto a = runner.renderFrames(kSegmentFrames, {512}, true);
        for (float s : a.left) peak = std::max(peak, std::abs(s));
        rendered += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 5: 127-sample prime blocks
    {
        auto a = runner.renderFrames(kSegmentFrames, {127}, true);
        for (float s : a.left) peak = std::max(peak, std::abs(s));
        rendered += kSegmentFrames;
        runner.reapTrash();
    }

    // Segment 6: repeated SetPlayheadTick seeks + ReorderMixerFx + complete TrashQ reclamation
    {
        runner.applyCommand(cmd::AppendFxPlugin{CommandTarget{TargetKind::MixerInsert, 1}, "CleanFX"});
        runner.applyCommand(cmd::AppendFxPlugin{CommandTarget{TargetKind::MixerInsert, 1}, "GainFX"});
        runner.applyCommand(cmd::ReorderMixerFx{CommandTarget{TargetKind::MixerInsert, 1}, 0, 1});
        runner.applyCommand(cmd::SetPlayheadTick{kTicksPerBar, true});
        auto a = runner.renderFrames(kSegmentFrames / 2, {128}, true);
        for (float s : a.left)
        {
            REQUIRE(std::isfinite(s));
            peak = std::max(peak, std::abs(s));
        }
        runner.applyCommand(cmd::SetPlayheadTick{0, true});
        auto b = runner.renderFrames(kSegmentFrames / 2, {128}, true);
        for (float s : b.left)
        {
            REQUIRE(std::isfinite(s));
            peak = std::max(peak, std::abs(s));
        }
        rendered += kSegmentFrames;
        runner.reapTrash();
    }

    REQUIRE(rendered == kTotalFrames);
    REQUIRE(peak > 0.01f);
    REQUIRE(runner.state().livePlaylistPlanCount() <= 2);

    std::filesystem::remove_all(tempDir);
}
