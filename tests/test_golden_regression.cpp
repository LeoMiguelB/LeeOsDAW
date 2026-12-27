#include "HeadlessSessionRunner.h"
#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <vector>

namespace leeos::test
{
namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kGoldenFrames = 96000; // 2 seconds @ 48 kHz
constexpr uint32_t kGoldenMagic = 0x4C454547u; // "LEEG"

std::vector<float> makeRefKick(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    double phase = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        const double freq = 52.0 + 125.0 * std::exp(-t * 30.0);
        const double env = std::exp(-t * 10.5);
        phase += 2.0 * std::numbers::pi * freq / kSampleRate;
        out[static_cast<size_t>(i)] = static_cast<float>(0.8 * env * std::sin(phase));
    }
    return out;
}

std::vector<float> makeRefSnare(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    uint32_t rng = 0x24681357u;
    for (int i = 0; i < numSamples; ++i)
    {
        rng = rng * 1664525u + 1013904223u;
        const float noise = (static_cast<float>(rng >> 8) / 8388608.0f) - 1.0f;
        const double t = static_cast<double>(i) / kSampleRate;
        const double tone = std::sin(2.0 * std::numbers::pi * 190.0 * t) * std::exp(-t * 24.0);
        const double env = std::exp(-t * 17.0);
        out[static_cast<size_t>(i)] = static_cast<float>(0.6 * env * (0.65 * noise + 0.35 * tone));
    }
    return out;
}

std::vector<float> makeRefHat(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    uint32_t rng = 0xDEADBEEFu;
    float prev = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        rng = rng * 1664525u + 1013904223u;
        const float noise = (static_cast<float>(rng >> 8) / 8388608.0f) - 1.0f;
        const float hp = noise - prev;
        prev = noise;
        const double t = static_cast<double>(i) / kSampleRate;
        const double env = std::exp(-t * 50.0);
        out[static_cast<size_t>(i)] = static_cast<float>(0.4 * env * hp);
    }
    return out;
}

std::vector<float> makeRef808(int numSamples)
{
    std::vector<float> out(static_cast<size_t>(numSamples), 0.0f);
    for (int i = 0; i < numSamples; ++i)
    {
        const double t = static_cast<double>(i) / kSampleRate;
        const double env = std::exp(-t * 4.0);
        out[static_cast<size_t>(i)] = static_cast<float>(0.75 * env * std::sin(2.0 * std::numbers::pi * 55.0 * t));
    }
    return out;
}

RenderedAudio buildAndRenderReferenceSession(const std::vector<int>& blockSchedule)
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_golden_fixtures";
    std::filesystem::create_directories(tempDir);

    const auto kickPath = tempDir / "ref_kick.wav";
    const auto snarePath = tempDir / "ref_snare.wav";
    const auto hatPath = tempDir / "ref_hat.wav";
    const auto sub808Path = tempDir / "ref_808.wav";

    HeadlessSessionRunner::writeWavFile(kickPath, kSampleRate, makeRefKick(12000));
    HeadlessSessionRunner::writeWavFile(snarePath, kSampleRate, makeRefSnare(10000));
    HeadlessSessionRunner::writeWavFile(hatPath, kSampleRate, makeRefHat(4000));
    HeadlessSessionRunner::writeWavFile(sub808Path, kSampleRate, makeRef808(24000));

    HeadlessSessionRunner runner(kSampleRate, 2048);

    runner.sendExCommand(":load 1 " + kickPath.string());
    runner.sendExCommand(":load 2 " + snarePath.string());
    runner.sendExCommand(":load 3 " + hatPath.string());
    runner.sendExCommand(":load 4 " + sub808Path.string());
    runner.pumpLoader();

    // Program 16-step beat via Vim commands (Enter toggles step; '0' returns? use 99h to jump to step 0)
    runner.sendKeys("\nv3ly4l3p");
    runner.sendKeys("j99h4l\n8l\n");
    runner.sendKeys("j99h\n2l\n99hvly2l3p");
    runner.sendKeys("j99h\n6l\n4l\n");

    // Set Cut Self on channel 4
    runner.sendExCommand(":cutself 4 on");

    // Set unequal-latency PDC (0 vs 512)
    REQUIRE(runner.state().setNodeLatencyForTest(2, 512));

    // Set fader/pan values
    runner.sendExCommand(":vol 1 -1.5");
    runner.sendExCommand(":pan 2 -0.25");
    runner.sendExCommand(":pan 3 0.35");

    // Trigger fixed MIDI notes at exact block positions
    runner.sendMidiNote(60, 0.85f, true, 0, 0);
    runner.sendMidiNote(60, 0.0f, false, 0, 32);

    // Start playback
    runner.sendKeys(" ");
    REQUIRE(runner.state().isPlaying());

    auto rendered = runner.renderFrames(kGoldenFrames, blockSchedule, true);

    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    return rendered;
}

float maxNullResidual(const RenderedAudio& a, const RenderedAudio& b)
{
    REQUIRE(a.left.size() == b.left.size());
    REQUIRE(a.right.size() == b.right.size());

    float maxDiff = 0.0f;
    for (size_t i = 0; i < a.left.size(); ++i)
    {
        maxDiff = std::max(maxDiff, std::abs(a.left[i] - b.left[i]));
        maxDiff = std::max(maxDiff, std::abs(a.right[i] - b.right[i]));
    }
    return maxDiff;
}

float computePeak(const RenderedAudio& a) noexcept
{
    float peak = 0.0f;
    for (size_t i = 0; i < a.left.size(); ++i)
    {
        peak = std::max(peak, std::abs(a.left[i]));
        peak = std::max(peak, std::abs(a.right[i]));
    }
    return peak;
}

void writeGoldenBinary(const std::filesystem::path& path, const RenderedAudio& audio)
{
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path());
    }

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.is_open());

    const uint32_t magic = kGoldenMagic;
    const uint32_t numFrames = static_cast<uint32_t>(audio.left.size());

    out.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
    out.write(reinterpret_cast<const char*>(&numFrames), sizeof(numFrames));
    out.write(reinterpret_cast<const char*>(audio.left.data()),
              static_cast<std::streamsize>(numFrames * sizeof(float)));
    out.write(reinterpret_cast<const char*>(audio.right.data()),
              static_cast<std::streamsize>(numFrames * sizeof(float)));
    REQUIRE(out.good());
}

RenderedAudio readGoldenBinary(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.is_open());

    uint32_t magic = 0;
    uint32_t numFrames = 0;
    in.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    in.read(reinterpret_cast<char*>(&numFrames), sizeof(numFrames));
    REQUIRE(in.good());
    REQUIRE(magic == kGoldenMagic);
    REQUIRE(numFrames == static_cast<uint32_t>(kGoldenFrames));

    RenderedAudio audio;
    audio.left.resize(numFrames);
    audio.right.resize(numFrames);
    in.read(reinterpret_cast<char*>(audio.left.data()),
            static_cast<std::streamsize>(numFrames * sizeof(float)));
    in.read(reinterpret_cast<char*>(audio.right.data()),
            static_cast<std::streamsize>(numFrames * sizeof(float)));
    REQUIRE(in.good());
    return audio;
}

} // namespace

TEST_CASE("Golden regression: block-size invariance null test", "[golden][regression]")
{
    const auto constant128 = buildAndRenderReferenceSession({128});
    const auto mixedBlocks = buildAndRenderReferenceSession({64, 127, 512, 256});

    REQUIRE(computePeak(constant128) > 0.05f);
    REQUIRE(maxNullResidual(constant128, mixedBlocks) < 1e-6f);
}

TEST_CASE("Golden regression: frozen golden binary fixture null-cancellation", "[golden][regression]")
{
    const std::filesystem::path goldenPath =
        std::filesystem::path(LEEOS_SOURCE_DIR) / "tests/golden/phase1_reference.bin";

    const auto actual = buildAndRenderReferenceSession({128});
    REQUIRE(computePeak(actual) > 0.05f);

    if (std::getenv("LEEOS_UPDATE_GOLDEN") != nullptr)
    {
        writeGoldenBinary(goldenPath, actual);
        REQUIRE(std::filesystem::exists(goldenPath));
    }
    else
    {
        REQUIRE(std::filesystem::exists(goldenPath));
        const auto golden = readGoldenBinary(goldenPath);
        REQUIRE(maxNullResidual(actual, golden) < 1e-6f);
    }
}

} // namespace leeos::test
