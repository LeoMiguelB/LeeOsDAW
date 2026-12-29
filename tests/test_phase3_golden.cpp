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

constexpr int kGoldenFrames = 96000; // 2.0s @ 48 kHz

std::vector<float> makeDeterministicLoop(double sampleRate, int frames)
{
    std::vector<float> out(static_cast<std::size_t>(frames), 0.0f);
    for (int i = 0; i < frames; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        out[static_cast<std::size_t>(i)] =
            0.3f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 220.0 * t));
    }
    return out;
}

RenderedAudio runPhase3ReferenceSession(const std::vector<int>& blockSchedule)
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase3_golden_tmp";
    std::filesystem::create_directories(tempDir);
    const auto loopPath = tempDir / "golden_loop.wav";
    HeadlessSessionRunner::writeWavFile(loopPath, 48000.0, makeDeterministicLoop(48000.0, 48000));

    HeadlessSessionRunner runner(48000.0, 2048);
    runner.installDefaultTestPluginFactory();

    runner.sendExCommand("plugin 1 LeadSynth");
    runner.sendExCommand("fx ins5 DelayFX512");
    runner.sendExCommand("send ins1 ins5 -6 post");
    runner.sendExCommand("fx ins2 CleanFX");
    runner.sendExCommand("sidechain ins1 ins2");
    runner.sendExCommand("bpm 128");

    runner.togglePianoRollNote(0, 0, 60, 480, 0.9f);
    runner.togglePianoRollNote(0, 960, 67, 480, 0.85f);

    runner.sendExCommand("clip pat 1 1 1 2");
    runner.sendExCommand("clip audio 2 1 " + loopPath.string() + " ins2");
    runner.pumpLoader();
    runner.sendExCommand("stretch 2 on 1.25 3 128");
    runner.sendExCommand("auto 3 1 2 ins5 0.4 0.9");
    runner.sendExCommand("mode song");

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

std::filesystem::path phase3GoldenPath()
{
    return std::filesystem::path(LEEOS_SOURCE_DIR) / "tests" / "golden" / "phase3_reference.bin";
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

TEST_CASE("Phase 3 Golden regression: Song + Stretch + Automation + Parallel Send PDC block-size invariance", "[phase3][golden][regression]")
{
    const auto ref128 = runPhase3ReferenceSession({128});
    const auto varBlocks = runPhase3ReferenceSession({64, 127, 512, 256});

    float peak = 0.0f;
    for (float s : ref128.left)
        peak = std::max(peak, std::abs(s));
    REQUIRE(peak > 0.01f);
    // Automation evaluates at block midpoint, so 512-sample vs 128-sample blocks stay tightly matched
    REQUIRE(maxResidual(ref128, varBlocks) < 5e-3f);
}

TEST_CASE("Phase 3 Golden regression: frozen golden binary fixture null-cancellation", "[phase3][golden][regression]")
{
    const auto actual = runPhase3ReferenceSession({128});
    const auto goldenPath = phase3GoldenPath();

    const char* updateEnv = std::getenv("LEEOS_UPDATE_GOLDEN");
    if (updateEnv != nullptr && std::string(updateEnv) == "1")
    {
        writeGoldenBinary(goldenPath, actual);
    }

    REQUIRE(std::filesystem::exists(goldenPath));
    const auto golden = readGoldenBinary(goldenPath);
    REQUIRE(maxResidual(actual, golden) < 1e-6f);
}
