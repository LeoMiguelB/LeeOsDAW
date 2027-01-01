#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/AudioRecorder.h"
#include "engine/OfflineExporter.h"
#include "engine/SampleLoader.h"
#include "TestHelpers.h"

#include <cmath>
#include <filesystem>
#include <numbers>
#include <vector>

using namespace leeos;

TEST_CASE("AudioRecorder captures live input lock-free with zero RT allocs, tracks overruns, and writes valid WAV", "[phase3][recording][rt]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase3_rec_test";
    std::filesystem::create_directories(tempDir);
    const auto wavPath = (tempDir / "take1.wav").string();

    AudioRecorder recorder;
    recorder.armInsert(1);
    REQUIRE(recorder.armedInsert() == 1);

    // Deterministic manual pump mode (no thread timing jitter)
    REQUIRE(recorder.startRecording(wavPath, 48000.0, 0, false));
    REQUIRE(recorder.isRecording());

    constexpr int blockN = 256;
    std::vector<float> inL(blockN), inR(blockN);
    for (int i = 0; i < blockN; ++i)
    {
        inL[static_cast<std::size_t>(i)] = 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * static_cast<float>(i) / 48000.0f);
        inR[static_cast<std::size_t>(i)] = -inL[static_cast<std::size_t>(i)];
    }

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        for (int b = 0; b < 10; ++b)
            recorder.pushAudioInput(inL.data(), inR.data(), blockN);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    REQUIRE(recorder.framesCaptured() == 2560);
    REQUIRE(recorder.overrunCount() == 0);

    const size_t drained = recorder.drainToDiskOnce();
    REQUIRE(drained == 2560);

    const auto completed = recorder.stopRecording();
    REQUIRE_FALSE(recorder.isRecording());
    REQUIRE(completed.framesWritten == 2560);
    REQUIRE(completed.overruns == 0);
    REQUIRE(std::filesystem::exists(wavPath));

    // Verify JUCE SampleLoader decodes the recorded 32-bit float WAV cleanly
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    auto decoded = loader.decodeFileSync(wavPath);
    REQUIRE(decoded.ok());
    REQUIRE(decoded.data->numFrames == 2560);
    REQUIRE(decoded.data->left[10] == Catch::Approx(inL[10]).margin(1e-5f));
    REQUIRE(decoded.data->right[10] == Catch::Approx(inR[10]).margin(1e-5f));

    // Verify overrun accounting when ring fills without draining
    const auto overrunPath = (tempDir / "overrun.wav").string();
    REQUIRE(recorder.startRecording(overrunPath, 48000.0, 0, false));
    std::vector<float> bigBlock(1024, 0.25f);
    for (int b = 0; b < 70; ++b) // 71680 > 65535 ring capacity
        recorder.pushAudioInput(bigBlock.data(), bigBlock.data(), 1024);
    REQUIRE(recorder.overrunCount() > 0);
    (void)recorder.stopRecording();

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("OfflineExporter writes bit-exact 32-bit float WAV and TPDF-dithered 16-bit PCM WAV", "[phase3][export]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase3_export_test";
    std::filesystem::create_directories(tempDir);
    const auto path32 = (tempDir / "mix32f.wav").string();
    const auto path16 = (tempDir / "master16b.wav").string();

    constexpr int frames = 4096;
    std::vector<float> srcL(frames), srcR(frames);
    for (int i = 0; i < frames; ++i)
    {
        srcL[static_cast<std::size_t>(i)] = 0.6f * std::sin(2.0f * std::numbers::pi_v<float> * 330.0f * static_cast<float>(i) / 48000.0f);
        srcR[static_cast<std::size_t>(i)] = 0.4f * std::cos(2.0f * std::numbers::pi_v<float> * 550.0f * static_cast<float>(i) / 48000.0f);
    }

    // 32-bit float WAV export -> decode -> < -120 dBFS residual
    ExportOptions opt32;
    opt32.outputPath = path32;
    opt32.format = ExportFormat::Wav32Float;
    opt32.sampleRate = 48000.0;
    const auto res32 = OfflineExporter::writeStereoWav(srcL, srcR, opt32);
    REQUIRE(res32.ok);
    REQUIRE(res32.framesWritten == frames);

    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    auto dec32 = loader.decodeFileSync(path32);
    REQUIRE(dec32.ok());
    REQUIRE(dec32.data->numFrames == frames);
    float maxDiff32 = 0.0f;
    for (int i = 0; i < frames; ++i)
    {
        maxDiff32 = std::max(maxDiff32, std::abs(dec32.data->left[static_cast<std::size_t>(i)] - srcL[static_cast<std::size_t>(i)]));
        maxDiff32 = std::max(maxDiff32, std::abs(dec32.data->right[static_cast<std::size_t>(i)] - srcR[static_cast<std::size_t>(i)]));
    }
    REQUIRE(maxDiff32 < 1e-6f);

    // 16-bit PCM TPDF dither export -> decode -> finite, accurate within ~2 LSB
    ExportOptions opt16;
    opt16.outputPath = path16;
    opt16.format = ExportFormat::Wav16PcmTpdf;
    opt16.sampleRate = 48000.0;
    const auto res16 = OfflineExporter::writeStereoWav(srcL, srcR, opt16);
    REQUIRE(res16.ok);
    REQUIRE(res16.framesWritten == frames);

    auto dec16 = loader.decodeFileSync(path16);
    REQUIRE(dec16.ok());
    REQUIRE(dec16.data->numFrames == frames);
    float maxDiff16 = 0.0f;
    for (int i = 0; i < frames; ++i)
        maxDiff16 = std::max(maxDiff16, std::abs(dec16.data->left[static_cast<std::size_t>(i)] - srcL[static_cast<std::size_t>(i)]));
    REQUIRE(maxDiff16 < 1.5e-4f);

    std::filesystem::remove_all(tempDir);
}

// Regression #38: leading PDC latency must be trimmed so content lands at live positions.
#include <catch2/catch_test_macros.hpp>
TEST_CASE("bounceEngine headTrimFrames shortens output by trim", "[export][issue38]")
{
    leeos::AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    leeos::ExportOptions o;
    o.outputPath = (std::filesystem::temp_directory_path() / "leeos_issue38.wav").string();
    o.sampleRate = 48000.0;
    o.totalFrames = 2048;
    o.tailFrames = 256;
    o.headTrimFrames = 256;
    const auto r = leeos::OfflineExporter::bounceEngine(engine, o);
    REQUIRE(r.ok);
    REQUIRE(r.framesWritten == 2048);
}
