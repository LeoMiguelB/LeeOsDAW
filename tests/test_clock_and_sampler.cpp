#include "TestHelpers.h"
#include "engine/EngineConstants.h"
#include "engine/PatternEvaluator.h"
#include "engine/SampleLoader.h"
#include "engine/SamplerVoicePool.h"
#include "engine/TransportClock.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace
{

constexpr double kTwoPi = 6.28318530717958647692;

std::shared_ptr<leeos::SampleData> makeImpulseSample(double sampleRate = 48000.0, int numFrames = 64)
{
    auto s = std::make_shared<leeos::SampleData>();
    s->sampleRate = sampleRate;
    s->numChannels = 2;
    s->numFrames = numFrames;
    s->left.assign(static_cast<size_t>(numFrames), 0.0f);
    s->right.assign(static_cast<size_t>(numFrames), 0.0f);
    if (numFrames > 0)
    {
        s->left[0] = 1.0f;
        s->right[0] = 1.0f;
    }
    return s;
}

std::shared_ptr<leeos::SampleData> makeSineSample(double freqHz, double sampleRate, int numFrames)
{
    auto s = std::make_shared<leeos::SampleData>();
    s->sampleRate = sampleRate;
    s->numChannels = 2;
    s->numFrames = numFrames;
    s->left.resize(static_cast<size_t>(numFrames));
    s->right.resize(static_cast<size_t>(numFrames));
    for (int i = 0; i < numFrames; ++i)
    {
        const float v = static_cast<float>(std::sin(kTwoPi * freqHz * static_cast<double>(i) / sampleRate));
        s->left[static_cast<size_t>(i)] = v;
        s->right[static_cast<size_t>(i)] = v;
    }
    return s;
}

std::vector<uint8_t> readFileBytes(const juce::File& file)
{
    std::ifstream ifs(file.getFullPathName().toStdString(), std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
}

} // namespace

TEST_CASE("TransportClock: exact sample offsets across block sizes and pattern wrapping", "[clock]")
{
    constexpr double sampleRate = 48000.0;
    constexpr double bpm = 120.0; // 2 beats/sec = 8 sixteenths/sec = 6000 samples/step
    const std::array<int, 5> blockSizes = {64, 127, 128, 512, 1024};

    for (int blockSize : blockSizes)
    {
        leeos::TransportClock clock;
        clock.prepare(sampleRate);
        clock.setBpm(bpm);
        clock.setPatternSteps(16);
        clock.reset();
        clock.setPlaying(true);

        std::vector<int> firedSteps;
        std::vector<int64_t> firedSamplePositions;

        int64_t totalSamples = 0;
        const int64_t targetSamples = 48000 * 2 + 24000; // 2.5 seconds = 20 steps (wraps 16 -> 0..3)

        std::array<leeos::StepCrossingEvent, 64> events{};
        while (totalSamples < targetSamples)
        {
            const int n = static_cast<int>(std::min<int64_t>(blockSize, targetSamples - totalSamples));
            int count = 0;
            {
                leeos::test::RtAllocGuard guard;
                count = clock.advanceBlock(n, events.data(), static_cast<int>(events.size()));
                REQUIRE(guard.allocations() == 0);
            }

            for (int i = 0; i < count; ++i)
            {
                firedSteps.push_back(events[static_cast<size_t>(i)].stepIndex);
                firedSamplePositions.push_back(totalSamples + events[static_cast<size_t>(i)].sampleOffset);
            }
            totalSamples += n;
        }

        REQUIRE(firedSteps.size() == 20);
        for (size_t i = 0; i < firedSteps.size(); ++i)
        {
            REQUIRE(firedSteps[i] == static_cast<int>(i % 16));
            REQUIRE(firedSamplePositions[i] == static_cast<int64_t>(i) * 6000);
        }
    }
}

TEST_CASE("TransportClock: live mid-playback BPM change has zero cumulative drift", "[clock]")
{
    constexpr double sampleRate = 48000.0;
    leeos::TransportClock clock;
    clock.prepare(sampleRate);
    clock.setBpm(120.0);
    clock.setPatternSteps(16);
    clock.reset();
    clock.setPlaying(true);

    std::array<leeos::StepCrossingEvent, 64> events{};
    // Advance 1 second at 120 BPM = 2 beats = 1920 ticks
    for (int b = 0; b < 375; ++b)
        clock.advanceBlock(128, events.data(), 64);

    REQUIRE(clock.currentTick() == Catch::Approx(1920.0).margin(1e-5));
    // 16 steps * 240 = 3840 ticks per pattern; 1920 ticks = step 8
    REQUIRE(clock.currentStep() == 8);
    REQUIRE(clock.currentBar() == 1);
    REQUIRE(clock.currentBeat() == 3);

    // Change BPM mid-playback to 150 BPM -> 2.5 beats/sec = 2400 ticks/sec
    clock.setBpm(150.0);
    for (int b = 0; b < 375; ++b)
        clock.advanceBlock(128, events.data(), 64);

    // Total ticks = 1920 + 2400 = 4320. 4320 % 3840 = 480 (step 2)
    REQUIRE(clock.currentTick() == Catch::Approx(480.0).margin(1e-5));
    REQUIRE(clock.currentStep() == 2);
    REQUIRE(clock.currentBar() == 2);
    REQUIRE(clock.currentBeat() == 1);
}

TEST_CASE("SampleLoader: non-destructive WAV decode via ManualSampleExecutor and error handling", "[sample_loader]")
{
    const juce::File tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const juce::File wavFile = tempDir.getChildFile("leeos_test_sample_loader.wav");
    wavFile.deleteFile();

    // Generate a deterministic 44100 Hz stereo WAV
    {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(wavFile.createOutputStream());
        REQUIRE(fos != nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 44100.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);

        juce::AudioBuffer<float> buf(2, 256);
        for (int i = 0; i < 256; ++i)
        {
            const float val = (i == 0) ? 0.5f : 0.0f;
            buf.setSample(0, i, val);
            buf.setSample(1, i, -val);
        }
        REQUIRE(writer->writeFromAudioSampleBuffer(buf, 0, 256));
    }

    const std::vector<uint8_t> bytesBefore = readFileBytes(wavFile);

    auto manualExec = std::make_unique<leeos::ManualSampleExecutor>();
    leeos::SampleLoader loader(std::move(manualExec));

    loader.loadAsync(3, wavFile.getFullPathName().toStdString());
    REQUIRE(loader.drainCompleted().empty());

    loader.pumpExecutor();
    const auto results = loader.drainCompleted();
    REQUIRE(results.size() == 1);
    REQUIRE(results[0].ok());
    REQUIRE(results[0].channelIndex == 3);
    REQUIRE(results[0].data->sampleRate == Catch::Approx(44100.0));
    REQUIRE(results[0].data->numFrames == 256);
    REQUIRE(results[0].data->left[0] == Catch::Approx(0.5f).margin(1e-3f));
    REQUIRE(results[0].data->right[0] == Catch::Approx(-0.5f).margin(1e-3f));

    // Source file on disk must be untouched
    const std::vector<uint8_t> bytesAfter = readFileBytes(wavFile);
    REQUIRE(bytesBefore == bytesAfter);
    wavFile.deleteFile();

    // Missing file error
    const auto missingRes = leeos::SampleLoader::decodeFileSync("/nonexistent/leeos_missing.wav");
    REQUIRE_FALSE(missingRes.ok());
    REQUIRE_FALSE(missingRes.error.empty());

    // Corrupt file error
    const juce::File corruptFile = tempDir.getChildFile("leeos_corrupt.wav");
    corruptFile.replaceWithText("NOT_A_VALID_WAV_HEADER");
    const auto corruptRes = leeos::SampleLoader::decodeFileSync(corruptFile.getFullPathName().toStdString());
    REQUIRE_FALSE(corruptRes.ok());
    REQUIRE_FALSE(corruptRes.error.empty());
    corruptFile.deleteFile();
}

TEST_CASE("SamplerVoicePool: polyphonic overlap, sample-rate + semitone pitch, and click-free Cut Self", "[sampler]")
{
    constexpr double engineRate = 48000.0;
    leeos::SamplerVoicePool pool;
    pool.prepare(engineRate);

    // 1) Polyphonic overlap (cutSelf = false)
    auto impulse = makeImpulseSample(engineRate, 64);
    auto& ch0 = pool.channelState(0);
    ch0.active = true;
    ch0.cutSelf = false;
    pool.setChannelSample(0, impulse.get());

    pool.triggerVoice(0, 60, 1.0f, 0);
    pool.triggerVoice(0, 60, 1.0f, 0);
    REQUIRE(pool.activeVoiceCount(0) == 2);

    std::array<float, 64> outL{};
    std::array<float, 64> outR{};
    {
        leeos::test::RtAllocGuard guard;
        pool.renderChannelBlock(0, outL.data(), outR.data(), 64, false);
        REQUIRE(guard.allocations() == 0);
    }
    // Constant-power center pan: cos(pi/4) = sqrt(0.5) ~= 0.70710678; two voices = sqrt(2)
    REQUIRE(outL[0] == Catch::Approx(std::sqrt(2.0f)).margin(1e-4f));

    // 2) Sample-rate compensation (44100 -> 48000) + semitone shift (+12 = 2x speed)
    auto rampSample = std::make_shared<leeos::SampleData>();
    rampSample->sampleRate = 44100.0;
    rampSample->numChannels = 2;
    rampSample->numFrames = 1000;
    rampSample->left.resize(1000);
    rampSample->right.resize(1000);
    for (int i = 0; i < 1000; ++i)
    {
        rampSample->left[static_cast<size_t>(i)] = static_cast<float>(i);
        rampSample->right[static_cast<size_t>(i)] = static_cast<float>(i);
    }

    auto& ch1 = pool.channelState(1);
    ch1.active = true;
    ch1.pitchSemitones = 12; // +12 semitones = 2x
    pool.setChannelSample(1, rampSample.get());
    pool.triggerVoice(1, 60, 1.0f, 0);

    std::array<float, 16> rampL{};
    std::array<float, 16> rampR{};
    pool.renderChannelBlock(1, rampL.data(), rampR.data(), 16, false);

    const float expectedStep = static_cast<float>((44100.0 / 48000.0) * 2.0 * std::cos(3.14159265f * 0.25f));
    REQUIRE(rampL[1] - rampL[0] == Catch::Approx(expectedStep).margin(1e-3f));

    // 3) Cut Self click-free continuity on 50 Hz sine wave
    auto sine = makeSineSample(50.0, engineRate, 48000);
    auto& ch2 = pool.channelState(2);
    ch2.active = true;
    ch2.cutSelf = true;
    pool.setChannelSample(2, sine.get());

    pool.triggerVoice(2, 60, 1.0f, 0);
    std::vector<float> sineL(512, 0.0f);
    std::vector<float> sineR(512, 0.0f);
    pool.renderChannelBlock(2, sineL.data(), sineR.data(), 512, false);

    // Retrigger at offset 64 while sine is non-zero
    pool.triggerVoice(2, 60, 1.0f, 64);
    std::vector<float> chokeL(512, 0.0f);
    std::vector<float> chokeR(512, 0.0f);
    pool.renderChannelBlock(2, chokeL.data(), chokeR.data(), 512, false);

    float maxDerivative = 0.0f;
    for (size_t i = 1; i < chokeL.size(); ++i)
        maxDerivative = std::max(maxDerivative, std::abs(chokeL[i] - chokeL[i - 1]));

    // Without micro-fade, hard-cutting a non-zero sine would jump by ~0.5+. With 3ms raised-cosine, derivative stays small.
    REQUIRE(maxDerivative < 0.05f);
}

TEST_CASE("PatternEvaluator: step bitmask and live MIDI triggering at exact sampleOffset", "[pattern_evaluator]")
{
    leeos::SamplerVoicePool pool;
    pool.prepare(48000.0);

    auto impulse = makeImpulseSample(48000.0, 32);
    auto& ch0 = pool.channelState(0);
    ch0.active = true;
    ch0.stepMask = (uint64_t{1} << 2);
    pool.setChannelSample(0, impulse.get());

    leeos::PatternEvaluator evaluator;
    const std::array<leeos::StepCrossingEvent, 1> crossings = {{{2, 37}}};
    const std::array<leeos::MidiNoteEvent, 1> midiEvents = {{{-1, 60, 1.0f, true, 91}}};

    {
        leeos::test::RtAllocGuard guard;
        evaluator.evaluateStepCrossings(crossings.data(), 1, 1, pool);
        evaluator.evaluateMidiEvents(midiEvents.data(), 1, 0, 1, pool);
        REQUIRE(guard.allocations() == 0);
    }

    std::array<float, 128> outL{};
    std::array<float, 128> outR{};
    pool.renderChannelBlock(0, outL.data(), outR.data(), 128, false);

    const float expectedAmp = std::sqrt(0.5f);
    REQUIRE(outL[37] == Catch::Approx(expectedAmp).margin(1e-4f));
    REQUIRE(outL[91] == Catch::Approx(expectedAmp).margin(1e-4f));
    REQUIRE(outL[0] == 0.0f);
    REQUIRE(outL[38] == 0.0f);
}

TEST_CASE("TransportClock pause preserves tick while reset rewinds to 1:1:1", "[clock][transport]")
{
    leeos::TransportClock clock;
    clock.prepare(48000.0);
    clock.setBpm(120.0);
    clock.setPatternSteps(16);

    clock.setPlaying(true);
    std::array<leeos::StepCrossingEvent, 16> events{};
    (void)clock.advanceBlock(24000, events.data(), 16); // 0.5 s = 1 beat = 960 ticks
    const double pausedTick = clock.currentTick();
    REQUIRE(pausedTick == Catch::Approx(960.0).margin(1e-3));

    // Pause in place: tick stays held and resumes seamlessly.
    clock.setPlaying(false);
    (void)clock.advanceBlock(4800, events.data(), 16);
    REQUIRE(clock.currentTick() == Catch::Approx(pausedTick).margin(1e-3));

    clock.setPlaying(true);
    (void)clock.advanceBlock(24000, events.data(), 16);
    REQUIRE(clock.currentTick() == Catch::Approx(1920.0).margin(1e-3));

    // Stop-and-rewind resets to tick 0 / bar 1 / beat 1 / step 0.
    clock.setPlaying(false);
    clock.reset();
    REQUIRE(clock.currentTick() == 0.0);
    REQUIRE(clock.currentBar() == 1);
    REQUIRE(clock.currentBeat() == 1);
    REQUIRE(clock.currentStep() == 0);
}

TEST_CASE("TransportClock seekToTick aligns step boundaries and clamps negative ticks", "[clock][seek]")
{
    leeos::TransportClock clock;
    clock.prepare(48000.0);
    clock.setBpm(120.0);
    clock.setPatternSteps(16);

    clock.seekToTick(-500);
    REQUIRE(clock.totalTicks() == 0.0);
    REQUIRE(clock.currentBar() == 1);
    REQUIRE(clock.currentBeat() == 1);

    // Seek directly to Bar 3 (tick 7680 = step 32)
    clock.seekToTick(7680);
    REQUIRE(clock.totalTicks() == Catch::Approx(7680.0));
    REQUIRE(clock.currentBar() == 3);
    REQUIRE(clock.currentBeat() == 1);

    clock.setPlaying(true);
    std::array<leeos::StepCrossingEvent, 16> events{};
    const int n = clock.advanceBlock(512, events.data(), 16);
    REQUIRE(n >= 1);
    REQUIRE(events[0].stepIndex == 0); // 32 % 16 == 0
    REQUIRE(events[0].sampleOffset == 0);

    // Seek mid-step (tick 120, between step 0 and step 1) does NOT re-fire step 0
    clock.seekToTick(120);
    const int nMid = clock.advanceBlock(512, events.data(), 16);
    REQUIRE(nMid == 0);
}

TEST_CASE("SampleLoader loadPreviewAsync computes 64 waveform bins, bitsPerSample, and peak dBFS", "[sample_loader][preview]")
{
    auto wavPath = std::filesystem::temp_directory_path() / "leeos_preview_test.wav";
    {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(new juce::FileOutputStream(juce::File(wavPath.string())));
        REQUIRE(fos->openedOk());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 48000.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(2, 4800);
        for (int i = 0; i < 4800; ++i)
        {
            const float env = 1.0f - static_cast<float>(i) / 4800.0f;
            const float val = 0.5f * env * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
            buf.setSample(0, i, val);
            buf.setSample(1, i, val);
        }
        writer->writeFromAudioSampleBuffer(buf, 0, 4800);
    }

    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    loader.loadPreviewAsync(42, wavPath.string());
    loader.loadPreviewAsync(43, "/nonexistent/missing_sample.wav");
    loader.pumpExecutor();

    auto results = loader.drainCompletedPreviews();
    REQUIRE(results.size() == 2);
    REQUIRE(results[0].requestId == 42);
    REQUIRE(results[0].ok());
    REQUIRE(results[0].info.bitsPerSample == 16);
    REQUIRE(results[0].info.numChannels == 2);
    REQUIRE(results[0].info.numFrames == 4800);
    REQUIRE(results[0].info.sampleRate == Catch::Approx(48000.0));
    REQUIRE(results[0].info.durationSeconds == Catch::Approx(0.1).margin(1e-4));
    REQUIRE(results[0].info.peakDbFs == Catch::Approx(-6.02f).margin(0.3f));
    REQUIRE(results[0].info.waveformPeaks.front() > results[0].info.waveformPeaks.back());

    REQUIRE(results[1].requestId == 43);
    REQUIRE_FALSE(results[1].ok());
    REQUIRE_FALSE(results[1].error.empty());

    std::error_code ec;
    std::filesystem::remove(wavPath, ec);
}

TEST_CASE("SampleLoader loadAudioClipAsync decodes sample, 64 waveform bins, duration, and errors", "[sample_loader][playlist]")
{
    auto wavPath = std::filesystem::temp_directory_path() / "leeos_audioclip_async_test.wav";
    {
        juce::WavAudioFormat wavFormat;
        std::unique_ptr<juce::FileOutputStream> fos(new juce::FileOutputStream(juce::File(wavPath.string())));
        REQUIRE(fos->openedOk());
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(fos.release(), 48000.0, 2, 16, {}, 0));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(2, 24000);
        for (int i = 0; i < 24000; ++i)
        {
            const float env = 1.0f - static_cast<float>(i) / 24000.0f;
            const float val = 0.8f * env;
            buf.setSample(0, i, val);
            buf.setSample(1, i, -val);
        }
        writer->writeFromAudioSampleBuffer(buf, 0, 24000);
    }

    leeos::SampleLoader loader(std::make_unique<leeos::ManualSampleExecutor>());
    loader.loadAudioClipAsync(7, wavPath.string());
    loader.loadAudioClipAsync(8, "/nonexistent/missing_clip.wav");
    REQUIRE(loader.drainCompletedAudioClips().empty());

    loader.pumpExecutor();
    auto results = loader.drainCompletedAudioClips();
    REQUIRE(results.size() == 2);

    REQUIRE(results[0].clipId == 7);
    REQUIRE(results[0].ok());
    REQUIRE(results[0].data != nullptr);
    REQUIRE(results[0].durationSeconds == Catch::Approx(0.5).margin(1e-4));
    REQUIRE(results[0].waveformPeaks.size() == 64);
    REQUIRE(results[0].waveformPeaks.front() == Catch::Approx(1.0f).margin(0.05f));
    REQUIRE(results[0].waveformPeaks.front() > results[0].waveformPeaks.back());

    REQUIRE(results[1].clipId == 8);
    REQUIRE_FALSE(results[1].ok());
    REQUIRE_FALSE(results[1].error.empty());

    std::error_code ec;
    std::filesystem::remove(wavPath, ec);
}

TEST_CASE("TransportClock count-in pre-roll emits beat steps then starts at position 0", "[clock][countin]")
{
    // 120 BPM at 48 kHz: step = 6000 samples, beat = 24000, bar (4 beats) = 96000.
    constexpr int kBlock = 512;
    leeos::TransportClock clock;
    clock.prepare(48000.0);
    clock.setBpm(120.0);
    clock.setPatternSteps(16);
    clock.reset();
    clock.setCountInBars(1);
    clock.setPlaying(true);

    REQUIRE(clock.isInCountIn());
    REQUIRE(clock.countInBarsRemaining() == 1);
    REQUIRE(clock.countInEndTick() == Catch::Approx(0.0));
    // Display helpers never go negative during pre-roll.
    REQUIRE(clock.currentBar() == 1);
    REQUIRE(clock.currentBeat() == 1);

    std::vector<int64_t> beatPositions;
    std::array<leeos::StepCrossingEvent, 64> events{};
    int64_t total = 0;
    while (total < 96000)
    {
        const int blockNow = static_cast<int>(std::min<int64_t>(kBlock, 96000 - total));
        const int n = clock.advanceBlock(blockNow, events.data(), static_cast<int>(events.size()));
        for (int i = 0; i < n; ++i)
        {
            if (events[static_cast<size_t>(i)].stepIndex % 4 == 0)
                beatPositions.push_back(total + events[static_cast<size_t>(i)].sampleOffset);
        }
        total += blockNow;
    }
    // Clicks on every beat during the pre-roll bar (the #11 contract), and
    // the pre-roll ends exactly at the transport start position.
    REQUIRE(beatPositions == std::vector<int64_t>{0, 24000, 48000, 72000});
    REQUIRE_FALSE(clock.isInCountIn());
    REQUIRE(clock.countInBarsRemaining() == 0);
    REQUIRE(clock.totalTicks() == Catch::Approx(0.0).margin(1e-3));

    // Step 0 fires at the start position once pre-roll has elapsed.
    const int n = clock.advanceBlock(kBlock, events.data(), static_cast<int>(events.size()));
    REQUIRE(n >= 1);
    REQUIRE(events[0].stepIndex == 0);
    REQUIRE(events[0].sampleOffset == 0);
}

TEST_CASE("TransportClock count-in cancellation: pause, countin 0, seek, reset", "[clock][countin]")
{
    leeos::TransportClock clock;
    clock.prepare(48000.0);
    clock.setBpm(120.0);
    clock.setPatternSteps(16);
    std::array<leeos::StepCrossingEvent, 64> events{};

    SECTION("pause mid-pre-roll jumps to start; resume plays immediately with no pre-roll")
    {
        clock.reset();
        clock.setCountInBars(2);
        clock.setPlaying(true);
        REQUIRE(clock.isInCountIn());
        (void)clock.advanceBlock(24000, events.data(), static_cast<int>(events.size()));
        clock.setPlaying(false); // pause
        REQUIRE_FALSE(clock.isInCountIn());
        REQUIRE(clock.totalTicks() == Catch::Approx(0.0).margin(1e-3));
        clock.setPlaying(true); // resume: no resumed pre-roll (design D3)
        REQUIRE_FALSE(clock.isInCountIn());
        clock.setPlaying(false);
        clock.reset(); // fresh stop->play counts in again
        clock.setPlaying(true);
        REQUIRE(clock.isInCountIn());
        REQUIRE(clock.countInBarsRemaining() == 2);
    }

    SECTION("setCountInBars(0) mid-pre-roll starts the pattern immediately")
    {
        clock.reset();
        clock.setCountInBars(1);
        clock.setPlaying(true);
        (void)clock.advanceBlock(12000, events.data(), static_cast<int>(events.size()));
        clock.setCountInBars(0);
        REQUIRE_FALSE(clock.isInCountIn());
        REQUIRE(clock.totalTicks() == Catch::Approx(0.0).margin(1e-3));
        REQUIRE(clock.isPlaying());
    }

    SECTION("seek and reset cancel pre-roll; count-in 0 is immediate")
    {
        clock.reset();
        clock.setCountInBars(1);
        clock.seekToTick(3840); // bar 2
        clock.setPlaying(true);
        REQUIRE(clock.isInCountIn());
        REQUIRE(clock.countInEndTick() == Catch::Approx(3840.0));
        clock.seekToTick(3840);
        REQUIRE_FALSE(clock.isInCountIn());

        clock.setPlaying(false);
        clock.reset();
        clock.setCountInBars(0);
        clock.setPlaying(true);
        REQUIRE_FALSE(clock.isInCountIn());
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(0.0));
    }

    SECTION("countInRemainingTicks decreases monotonically and resets to 0 on cancel/complete")
    {
        // Default 120 BPM at 48 kHz -> 0.04 ticks/sample, 1 bar (3840 ticks) = 96000 samples.
        clock.reset();
        clock.setCountInBars(1);
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(0.0));

        clock.setPlaying(true);
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(3840.0).margin(1e-3));

        (void)clock.advanceBlock(48000, events.data(), static_cast<int>(events.size()));
        REQUIRE(clock.isInCountIn());
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(1920.0).margin(1e-3));

        (void)clock.advanceBlock(45000, events.data(), static_cast<int>(events.size()));
        REQUIRE(clock.isInCountIn());
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(120.0).margin(1e-3));

        (void)clock.advanceBlock(3000, events.data(), static_cast<int>(events.size()));
        REQUIRE_FALSE(clock.isInCountIn());
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(0.0));

        // Pause cancels count-in -> 0 remaining ticks
        clock.setPlaying(false);
        clock.reset();
        clock.setCountInBars(1);
        clock.setPlaying(true);
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(3840.0).margin(1e-3));
        clock.setPlaying(false);
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(0.0));

        // seekToTick cancels count-in -> 0 remaining ticks
        clock.reset();
        clock.setCountInBars(1);
        clock.setPlaying(true);
        clock.seekToTick(960);
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(0.0));

        // setCountInBars(0) cancels count-in -> 0 remaining ticks
        clock.reset();
        clock.setCountInBars(1);
        clock.setPlaying(true);
        clock.setCountInBars(0);
        REQUIRE(clock.countInRemainingTicks() == Catch::Approx(0.0));
    }
}
