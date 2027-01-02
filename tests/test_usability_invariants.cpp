#include <catch2/catch_test_macros.hpp>

#include "HeadlessSessionRunner.h"
#include "TestHelpers.h"
#include "engine/AudioEngine.h"
#include "engine/TestPluginNode.h"

#include <cmath>
#include <limits>
#include <vector>

using namespace leeos;
using namespace leeos::test;

TEST_CASE("Audio sanity helpers accept clean sine and catch anomalies", "[usability][helpers]")
{
    constexpr int kSamples = 1024;
    std::vector<float> left(kSamples, 0.0f);
    std::vector<float> right(kSamples, 0.0f);

    for (int i = 0; i < kSamples; ++i)
    {
        const float s = 0.5f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        left[static_cast<std::size_t>(i)] = s;
        right[static_cast<std::size_t>(i)] = s;
    }

    const AudioSanityReport report = analyzeBuffer(left.data(), kSamples);
    REQUIRE(report.finite);
    REQUIRE(report.peak <= 1.0f);
    REQUIRE(report.rms > 0.1f);
    REQUIRE(std::abs(report.dcOffset) < 0.05f);
    REQUIRE(report.maxJump < 0.1f);
    assertAudioSanity(left.data(), right.data(), kSamples);

    SECTION("NaN sample is detected")
    {
        left[10] = std::numeric_limits<float>::quiet_NaN();
        REQUIRE_FALSE(analyzeBuffer(left.data(), kSamples).finite);
    }

    SECTION("Peak clipping is detected")
    {
        left[20] = 1.25f;
        REQUIRE(analyzeBuffer(left.data(), kSamples).peak > 1.0f);
    }

    SECTION("DC offset is detected")
    {
        for (float& s : left)
            s += 0.25f;
        REQUIRE(std::abs(analyzeBuffer(left.data(), kSamples).dcOffset) > 0.05f);
    }

    SECTION("Boundary click jump is detected")
    {
        left[50] = -0.95f;
        left[51] = 0.95f;
        REQUIRE(analyzeBuffer(left.data(), kSamples).maxJump > 1.5f);
    }
}

TEST_CASE("Onset latency helper finds first audible sample within one block", "[usability][onset]")
{
    constexpr int kBlockSize = 128;
    std::vector<float> buf(kBlockSize * 2, 0.0f);
    REQUIRE(findFirstAudibleSample(buf.data(), static_cast<int>(buf.size())) == -1);

    buf[64] = 0.25f;
    REQUIRE(findFirstAudibleSample(buf.data(), static_cast<int>(buf.size())) == 64);
    assertOnsetWithinBlocks(buf.data(), buf.data(), static_cast<int>(buf.size()), kBlockSize, 1);
}

TEST_CASE("Live MIDI note onset occurs within one audio block", "[usability][midi]")
{
    constexpr int kBlockSize = 128;
    HeadlessSessionRunner runner(48000.0, 1024);
    runner.installDefaultTestPluginFactory();

    runner.parseAndApply(":plugin TestSynth");
    runner.sendMidiNote(60, 0.9f, true, 0, 0);

    const RenderedAudio audio = runner.renderFrames(kBlockSize * 4, {kBlockSize}, true);
    assertAudioSanity(audio.left.data(), audio.right.data(), static_cast<int>(audio.left.size()), 1.0f, 1e-4f);
    assertOnsetWithinBlocks(audio.left.data(), audio.right.data(), static_cast<int>(audio.left.size()), kBlockSize, 1);
}

TEST_CASE("Count-in downbeat alignment helper verifies transport tick", "[usability][countin]")
{
    HeadlessSessionRunner runner(48000.0, 1024);
    REQUIRE(runner.verifyCountInDownbeatAlignment(1, 128, 0, 2));
}

TEST_CASE("Idle rendering with activePlan == nullptr is finite and RT-safe", "[usability][idle]")
{
    constexpr int kBlockSize = 128;
    AudioEngine engine;
    engine.prepareToPlay(48000.0, kBlockSize);

    std::vector<float> left(kBlockSize, 0.0f);
    std::vector<float> right(kBlockSize, 0.0f);

    std::size_t allocs = 0;
    {
        RtAllocGuard guard;
        engine.processBlock(left.data(), right.data(), kBlockSize);
        allocs = guard.allocations();
    }

    REQUIRE(allocs == 0);
    assertAudioSanity(left.data(), right.data(), kBlockSize, 1.0f, 0.0f, 0.05f, 1.5f);
}

TEST_CASE("Strict TestPluginNode contract catches violations and passes valid offline ordering", "[usability][plugin-contract]")
{
    TestPluginNode synth(TestPluginMode::Synth, "ContractSynth", 0);
    synth.setStrictContractMode(true);

    std::vector<float> left(128, 0.0f);
    std::vector<float> right(128, 0.0f);

    SECTION("processBlock before prepare records violation")
    {
        PluginEventSlice empty{};
        synth.processBlock(left.data(), right.data(), 128, empty);
        REQUIRE_FALSE(synth.sawPrepareBeforeProcess());
        REQUIRE(synth.contractViolationCount() >= 1u);
    }

    SECTION("out-of-bounds and non-monotonic event offsets record violations")
    {
        synth.prepare(48000.0, 128);
        PluginEvent events[2]{};
        events[0].kind = PluginEventKind::NoteOn;
        events[0].sampleOffset = 200; // out of bounds for 128
        events[1].kind = PluginEventKind::NoteOff;
        events[1].sampleOffset = 10;  // non-monotonic (< 200)
        PluginEventSlice slice{events, 2, nullptr, nullptr};

        synth.processBlock(left.data(), right.data(), 128, slice);
        REQUIRE(synth.sawInvalidEventOffset());
        REQUIRE(synth.sawNonMonotonicEventOffset());
        REQUIRE(synth.contractViolationCount() >= 2u);
    }

    SECTION("offline bounce strict ordering passes with zero violations")
    {
        const auto saved = synth.saveStateBytes();
        synth.resetContractTracking();
        synth.setStrictContractMode(true);

        synth.setOfflineBounceMode(true);
        REQUIRE(synth.loadStateBytes(saved));
        synth.prepare(48000.0, 128);

        PluginEvent ev{};
        ev.kind = PluginEventKind::NoteOn;
        ev.sampleOffset = 0;
        ev.midiNote = 60;
        ev.velocity = 0.8f;
        PluginEventSlice slice{&ev, 1, nullptr, nullptr};
        synth.processBlock(left.data(), right.data(), 128, slice);

        REQUIRE(synth.sawOfflineModeBeforeLoadState());
        REQUIRE(synth.sawPrepareBeforeProcess());
        REQUIRE_FALSE(synth.sawInvalidEventOffset());
        REQUIRE_FALSE(synth.sawNonMonotonicEventOffset());
        REQUIRE(synth.contractViolationCount() == 0u);
        assertAudioSanity(left.data(), right.data(), 128, 1.0f, 1e-4f);
    }

    SECTION("calling setOfflineBounceMode(true) after loadStateBytes records violation")
    {
        const auto saved = synth.saveStateBytes();
        synth.resetContractTracking();
        synth.setStrictContractMode(true);

        REQUIRE(synth.loadStateBytes(saved));
        synth.setOfflineBounceMode(true);
        REQUIRE_FALSE(synth.sawOfflineModeBeforeLoadState());
        REQUIRE(synth.contractViolationCount() >= 1u);
    }
}
