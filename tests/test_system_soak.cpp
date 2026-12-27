#include "HeadlessSessionRunner.h"
#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <numbers>
#include <string>
#include <vector>

namespace leeos::test
{
namespace
{

constexpr double kSampleRate = 48000.0;

std::vector<float> makeKickWav(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    double phase = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        const double freq = 50.0 + 130.0 * std::exp(-t * 32.0);
        const double env = std::exp(-t * 11.0);
        phase += 2.0 * std::numbers::pi * freq / kSampleRate;
        out[static_cast<size_t>(i)] = static_cast<float>(0.85 * env * std::sin(phase));
    }
    return out;
}

std::vector<float> makeSnareWav(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    uint32_t rng = 0x13572468u;
    for (int i = 0; i < numSamples; ++i)
    {
        rng = rng * 1664525u + 1013904223u;
        const float noise = (static_cast<float>(rng >> 8) / 8388608.0f) - 1.0f;
        const double t = static_cast<double>(i) / kSampleRate;
        const double tone = std::sin(2.0 * std::numbers::pi * 185.0 * t) * std::exp(-t * 25.0);
        const double env = std::exp(-t * 18.0);
        out[static_cast<size_t>(i)] = static_cast<float>(0.65 * env * (0.6 * noise + 0.4 * tone));
    }
    return out;
}

std::vector<float> makeHatWav(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    uint32_t rng = 0xCAFEBABEu;
    float prev = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        rng = rng * 1664525u + 1013904223u;
        const float noise = (static_cast<float>(rng >> 8) / 8388608.0f) - 1.0f;
        const float hp = noise - prev;
        prev = noise;
        const double t = static_cast<double>(i) / kSampleRate;
        const double env = std::exp(-t * 55.0);
        out[static_cast<size_t>(i)] = static_cast<float>(0.45 * env * hp);
    }
    return out;
}

std::vector<float> make808Wav(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    for (int i = 0; i < numSamples; ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        const double env = std::exp(-t * 4.5);
        out[static_cast<size_t>(i)] = static_cast<float>(0.8 * env * std::sin(2.0 * std::numbers::pi * 55.0 * t));
    }
    return out;
}

float trackPeak(const RenderedAudio& audio, float currentPeak) noexcept
{
    for (size_t i = 0; i < audio.left.size(); ++i)
    {
        currentPeak = std::max(currentPeak, std::abs(audio.left[i]));
        currentPeak = std::max(currentPeak, std::abs(audio.right[i]));
    }
    return currentPeak;
}

} // namespace

TEST_CASE("System soak: 2-minute accelerated multi-channel session", "[soak][system]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_soak_fixtures";
    std::filesystem::create_directories(tempDir);

    const auto kickPath = tempDir / "kick.wav";
    const auto snarePath = tempDir / "snare.wav";
    const auto hatPath = tempDir / "hat.wav";
    const auto sub808Path = tempDir / "808.wav";

    HeadlessSessionRunner::writeWavFile(kickPath, kSampleRate, makeKickWav(12000));
    HeadlessSessionRunner::writeWavFile(snarePath, kSampleRate, makeSnareWav(10000));
    HeadlessSessionRunner::writeWavFile(hatPath, kSampleRate, makeHatWav(4000));
    HeadlessSessionRunner::writeWavFile(sub808Path, kSampleRate, make808Wav(24000));

    HeadlessSessionRunner runner(kSampleRate, 2048);

    // Load samples across channels 1..4
    runner.sendExCommand(":load 1 " + kickPath.string());
    runner.sendExCommand(":load 2 " + snarePath.string());
    runner.sendExCommand(":load 3 " + hatPath.string());
    runner.sendExCommand(":load 4 " + sub808Path.string());
    runner.pumpLoader();

    REQUIRE(runner.state().channels()[0].activeSample != nullptr);
    REQUIRE(runner.state().channels()[1].activeSample != nullptr);
    REQUIRE(runner.state().channels()[2].activeSample != nullptr);
    REQUIRE(runner.state().channels()[3].activeSample != nullptr);

    // Program beat patterns with Vim motions and Visual yank/paste
    // Ch 0 (Kick): step 0 active, yank 4 steps, paste 3 times -> 0, 4, 8, 12
    runner.sendKeys("xv3ly4l3p");
    // Ch 1 (Snare): move down, step 4 & 12
    runner.sendKeys("j04lx8lx");
    // Ch 2 (Hat): move down, step 0 & 2, yank 2 steps, paste across
    runner.sendKeys("j0x2lx0vly2l3p");
    // Ch 3 (808): move down, step 0, 6, 10
    runner.sendKeys("j0x6lx4lx");

    // Enable Cut Self on 808
    runner.sendExCommand(":cutself 4 on");
    REQUIRE(runner.state().channels()[3].cutSelf);

    // Start playback
    runner.sendKeys(" ");
    REQUIRE(runner.state().isPlaying());

    constexpr int kTotalSoakFrames = 120 * 48000; // 5,760,000 frames (2 minutes @ 48 kHz)
    int renderedFrames = 0;
    float maxPeak = 0.0f;

    // Segment 1: 30s @ 120 BPM, mixed block sizes {64, 2048, 127, 512}
    {
        const int segFrames = 30 * 48000;
        const auto audio = runner.renderFrames(segFrames, {64, 2048, 127, 512}, true);
        maxPeak = trackPeak(audio, maxPeak);
        renderedFrames += segFrames;
    }

    // Live MIDI note in Normal mode
    runner.sendMidiNote(60, 0.9f, true, 0, 0);
    runner.sendMidiNote(60, 0.0f, false, 0, 64);

    // Sweep BPM to 140 & live prepare(48000, 1024)
    runner.sendExCommand(":bpm 140");
    runner.prepare(kSampleRate, 1024);

    // Segment 2: 30s @ 140 BPM, Visual mode active + live MIDI
    runner.sendKeys("v2l");
    REQUIRE(runner.router().mode() == InputMode::Visual);
    runner.sendMidiNote(62, 0.85f, true, 1, 16);
    {
        const int segFrames = 30 * 48000;
        const auto audio = runner.renderFrames(segFrames, {512, 127, 64, 1024}, true);
        maxPeak = trackPeak(audio, maxPeak);
        renderedFrames += segFrames;
    }
    runner.sendKeys("\x1b"); // Exit Visual mode

    // Attempt cyclic routing: ins1 -> ins2, then ins2 -> ins1 (must reject cycle)
    runner.sendExCommand(":route ins1 ins2");
    REQUIRE(runner.state().lastError().empty());
    runner.sendExCommand(":route ins2 ins1");
    REQUIRE_FALSE(runner.state().lastError().empty());
    runner.state().clearError();

    // Sweep BPM to 96 & reassign unequal-latency PDC path mid-session
    runner.sendExCommand(":bpm 96");
    REQUIRE(runner.state().setNodeLatencyForTest(2, 512));

    // Live MIDI note while CommandBar mode is open
    runner.sendKeys(":");
    REQUIRE(runner.router().mode() == InputMode::CommandBar);
    runner.sendMidiNote(64, 0.95f, true, 3, 0);

    // Segment 3: 30s @ 96 BPM
    {
        const int segFrames = 30 * 48000;
        const auto audio = runner.renderFrames(segFrames, {127, 64, 512}, true);
        maxPeak = trackPeak(audio, maxPeak);
        renderedFrames += segFrames;
    }
    runner.sendKeys("\x1b"); // Exit CommandBar

    // Sweep BPM to 128 & restore maxBlockSize 2048
    runner.sendExCommand(":bpm 128");
    runner.prepare(kSampleRate, 2048);

    // Segment 4: remaining frames to reach exactly 5,760,000 frames
    {
        const int segFrames = kTotalSoakFrames - renderedFrames;
        const auto audio = runner.renderFrames(segFrames, {64, 2048, 127, 512}, true);
        maxPeak = trackPeak(audio, maxPeak);
        renderedFrames += segFrames;
    }

    REQUIRE(renderedFrames == kTotalSoakFrames);
    REQUIRE(maxPeak > 0.05f);
    REQUIRE(maxPeak < 16.0f);

    runner.reapTrash();
    REQUIRE(runner.state().livePlanCount() == 1);

    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
}

} // namespace leeos::test
