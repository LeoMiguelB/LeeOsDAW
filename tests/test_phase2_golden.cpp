#include <catch2/catch_test_macros.hpp>

#include "HeadlessSessionRunner.h"
#include "TestHelpers.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <vector>

using namespace leeos;
using namespace leeos::test;

namespace
{

constexpr int kGoldenFrames = 96000; // 2.0 seconds @ 48 kHz

std::vector<float> makeDeterministic808(double sampleRate, int frames)
{
    std::vector<float> out(static_cast<std::size_t>(frames), 0.0f);
    double phase = 0.0;
    for (int i = 0; i < frames; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        const float env = std::exp(-2.5f * static_cast<float>(t));
        out[static_cast<std::size_t>(i)] = 0.75f * env * std::sin(2.0 * std::numbers::pi * phase);
        phase += 60.0 / sampleRate;
    }
    return out;
}

RenderedAudio runPhase2ReferenceSession(const std::vector<int>& blockSchedule)
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase2_golden_tmp";
    std::filesystem::create_directories(tempDir);
    const auto subPath = tempDir / "golden_808.wav";
    HeadlessSessionRunner::writeWavFile(subPath, 48000.0, makeDeterministic808(48000.0, 24000));

    HeadlessSessionRunner runner(48000.0, 2048);
    runner.installDefaultTestPluginFactory();

    // Channel 0: LeadSynth on Insert 1 with 512-sample DelayFX512 (triggers live PDC)
    runner.sendExCommand("plugin 1 LeadSynth");
    runner.sendExCommand("param 1 0 Gain 0.85");
    runner.sendExCommand("param 1 0 Brightness 0.4");
    runner.sendExCommand("fx ins1 DelayFX512");

    // Channel 3: 808 sample on Insert 4 (0-sample latency -> PDC aligns with Insert 1!)
    runner.sendExCommand("load 4 " + subPath.string());
    runner.pumpLoader();

    runner.sendExCommand("bpm 128");

    // Piano Roll chord + Slide on Synth and 808
    runner.togglePianoRollNote(0, 0, 60, 480, 0.9f);
    runner.togglePianoRollNote(0, 0, 64, 480, 0.85f);
    runner.togglePianoRollNote(0, 0, 67, 480, 0.85f);
    runner.togglePianoRollNote(0, 240, 72, 240, 0.9f);
    runner.toggleNoteSlide(0, 240, 72);

    runner.togglePianoRollNote(3, 0, 36, 960, 0.9f);
    runner.togglePianoRollNote(3, 480, 48, 480, 0.9f);
    runner.toggleNoteSlide(3, 480, 48);

    runner.sendKeys(" ");
    auto audio = runner.renderFrames(kGoldenFrames, blockSchedule, true);
    runner.reapTrash();
    std::filesystem::remove_all(tempDir);
    return audio;
}

float maxResidual(const RenderedAudio& a, const RenderedAudio& b)
{
    REQUIRE(a.left.size() == b.left.size());
    REQUIRE(a.right.size() == b.right.size());
    float maxDiff = 0.0f;
    for (std::size_t i = 0; i < a.left.size(); ++i)
    {
        maxDiff = std::max(maxDiff, std::abs(a.left[i] - b.left[i]));
        maxDiff = std::max(maxDiff, std::abs(a.right[i] - b.right[i]));
    }
    return maxDiff;
}

std::filesystem::path phase2GoldenPath()
{
    return std::filesystem::path(LEEOS_SOURCE_DIR) / "tests" / "golden" / "phase2_reference.bin";
}

void writeGoldenBinary(const std::filesystem::path& path, const RenderedAudio& audio)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.is_open());
    const uint32_t frames = static_cast<uint32_t>(audio.left.size());
    out.write(reinterpret_cast<const char*>(&frames), sizeof(frames));
    out.write(reinterpret_cast<const char*>(audio.left.data()), static_cast<std::streamsize>(frames * sizeof(float)));
    out.write(reinterpret_cast<const char*>(audio.right.data()), static_cast<std::streamsize>(frames * sizeof(float)));
    REQUIRE(out.good());
}

RenderedAudio readGoldenBinary(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.is_open());
    uint32_t frames = 0;
    in.read(reinterpret_cast<char*>(&frames), sizeof(frames));
    REQUIRE(in.good());
    RenderedAudio audio;
    audio.left.resize(frames, 0.0f);
    audio.right.resize(frames, 0.0f);
    in.read(reinterpret_cast<char*>(audio.left.data()), static_cast<std::streamsize>(frames * sizeof(float)));
    in.read(reinterpret_cast<char*>(audio.right.data()), static_cast<std::streamsize>(frames * sizeof(float)));
    REQUIRE(in.good());
    return audio;
}

} // namespace

TEST_CASE("Phase 2 Golden regression: block-size invariance null test", "[phase2][golden][regression]")
{
    const auto ref128 = runPhase2ReferenceSession({128});
    const auto varBlocks = runPhase2ReferenceSession({64, 127, 512, 256});

    float peak = 0.0f;
    for (float s : ref128.left)
        peak = std::max(peak, std::abs(s));
    REQUIRE(peak > 0.01f);
    REQUIRE(maxResidual(ref128, varBlocks) < 1e-6f);
}

TEST_CASE("Phase 2 Golden regression: frozen golden binary fixture null-cancellation", "[phase2][golden][regression]")
{
    const auto actual = runPhase2ReferenceSession({128});
    const auto goldenPath = phase2GoldenPath();

    const char* updateEnv = std::getenv("LEEOS_UPDATE_GOLDEN");
    if (updateEnv != nullptr && std::string(updateEnv) == "1")
    {
        writeGoldenBinary(goldenPath, actual);
    }

    REQUIRE(std::filesystem::exists(goldenPath));
    const auto golden = readGoldenBinary(goldenPath);
    REQUIRE(maxResidual(actual, golden) < 1e-6f);
}
