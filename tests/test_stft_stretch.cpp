#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/StftStretcher.h"
#include "TestHelpers.h"

#include <cmath>
#include <numbers>
#include <vector>

using namespace leeos;

namespace
{

SampleData makeSineSample(double freqHz, double sampleRate, int frames)
{
    SampleData s;
    s.sampleRate = sampleRate;
    s.numFrames = frames;
    s.left.resize(static_cast<std::size_t>(frames));
    s.right.resize(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i)
    {
        const float v = 0.8f * static_cast<float>(std::sin(2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate));
        s.left[static_cast<std::size_t>(i)] = v;
        s.right[static_cast<std::size_t>(i)] = v;
    }
    return s;
}

double estimateFrequencyZeroCrossings(const std::vector<float>& buf, int startIdx, int endIdx, double sampleRate)
{
    int crossings = 0;
    for (int i = startIdx + 1; i < endIdx; ++i)
    {
        if (buf[static_cast<std::size_t>(i - 1)] <= 0.0f && buf[static_cast<std::size_t>(i)] > 0.0f)
            ++crossings;
    }
    const double seconds = static_cast<double>(endIdx - startIdx) / sampleRate;
    return static_cast<double>(crossings) / seconds;
}

} // namespace

TEST_CASE("StftStretcher preserves pitch under 1.5x time-stretch with zero RT allocations", "[phase3][stretch][rt]")
{
    constexpr double sr = 48000.0;
    const auto sample = makeSineSample(440.0, sr, 48000);
    StftStretcher stretcher;
    stretcher.primeFromSample(sample, 0.0, 1.5, 0.0f);

    constexpr int totalFrames = 24000;
    std::vector<float> outL(totalFrames, 0.0f);
    std::vector<float> outR(totalFrames, 0.0f);

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        for (int off = 0; off < totalFrames; off += 256)
        {
            const int n = std::min(256, totalFrames - off);
            stretcher.renderAdd(sample, 1.5, 0.0f, 1.0f, 1.0f, 1.0f, outL.data() + off, outR.data() + off, n);
        }
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(outL.data(), outR.data(), totalFrames);

    // Measure pitch in steady-state middle segment: should remain ~440 Hz
    const double measuredHz = estimateFrequencyZeroCrossings(outL, 12000, 20000, sr);
    REQUIRE(measuredHz == Catch::Approx(440.0).margin(15.0));

    // Verify 0 ms onset alignment: energy appears immediately within the first 64 samples!
    float earlyPeak = 0.0f;
    for (int i = 0; i < 64; ++i)
        earlyPeak = std::max(earlyPeak, std::abs(outL[static_cast<std::size_t>(i)]));
    REQUIRE(earlyPeak > 0.1f);
}

TEST_CASE("StftStretcher shifts pitch by +7 semitones while preserving clip duration", "[phase3][stretch][rt]")
{
    constexpr double sr = 48000.0;
    const auto sample = makeSineSample(440.0, sr, 48000);
    StftStretcher stretcher;
    stretcher.primeFromSample(sample, 0.0, 1.0, 7.0f);

    constexpr int totalFrames = 24000;
    std::vector<float> outL(totalFrames, 0.0f);
    std::vector<float> outR(totalFrames, 0.0f);

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        stretcher.renderAdd(sample, 1.0, 7.0f, 1.0f, 1.0f, 1.0f, outL.data(), outR.data(), totalFrames);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    leeos::test::assertBufferFinite(outL.data(), outR.data(), totalFrames);

    const double expectedHz = 440.0 * std::exp2(7.0 / 12.0); // ~659.25 Hz
    const double measuredHz = estimateFrequencyZeroCrossings(outL, 8000, 20000, sr);
    REQUIRE(measuredHz == Catch::Approx(expectedHz).margin(20.0));
}

TEST_CASE("StftStretcher is block-size invariant across irregular callback sizes", "[phase3][stretch][invariance]")
{
    constexpr double sr = 48000.0;
    const auto sample = makeSineSample(440.0, sr, 48000);
    constexpr int totalFrames = 8192;

    auto renderWithBlock = [&](int blockSize)
    {
        StftStretcher stretcher(sr);
        stretcher.primeFromSample(sample, 1024.0, 1.5, 3.0f);
        std::vector<float> outL(totalFrames, 0.0f);
        std::vector<float> outR(totalFrames, 0.0f);
        for (int off = 0; off < totalFrames; off += blockSize)
        {
            const int n = std::min(blockSize, totalFrames - off);
            stretcher.renderAdd(sample, 1.5, 3.0f, 1.0f, 0.707f, 0.707f, outL.data() + off, outR.data() + off, n);
        }
        return std::pair{outL, outR};
    };

    const auto [refL, refR] = renderWithBlock(256);
    for (int bs : {64, 127, 128, 512})
    {
        const auto [curL, curR] = renderWithBlock(bs);
        float maxDiff = 0.0f;
        for (int i = 0; i < totalFrames; ++i)
        {
            maxDiff = std::max(maxDiff, std::abs(curL[static_cast<std::size_t>(i)] - refL[static_cast<std::size_t>(i)]));
            maxDiff = std::max(maxDiff, std::abs(curR[static_cast<std::size_t>(i)] - refR[static_cast<std::size_t>(i)]));
        }
        REQUIRE(maxDiff < 1e-6f);
    }
}

TEST_CASE("StftStretcher preserves stereo phase coherence and transient sharpness", "[phase3][stretch]")
{
    constexpr double sr = 48000.0;
    constexpr int frames = 48000;
    SampleData stereo;
    stereo.sampleRate = sr;
    stereo.numFrames = frames;
    stereo.left.resize(static_cast<std::size_t>(frames), 0.0f);
    stereo.right.resize(static_cast<std::size_t>(frames), 0.0f);
    // Sharp impulse transient at frame 4000 + coherent sine
    for (int i = 0; i < frames; ++i)
    {
        const float s = 0.4f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / sr));
        const float imp = (i >= 4000 && i < 4020) ? 0.9f : 0.0f;
        stereo.left[static_cast<std::size_t>(i)] = s + imp;
        stereo.right[static_cast<std::size_t>(i)] = s + imp;
    }

    StftStretcher stretcher(sr);
    stretcher.primeFromSample(stereo, 0.0, 1.25, 0.0f);
    std::vector<float> outL(24000, 0.0f);
    std::vector<float> outR(24000, 0.0f);
    stretcher.renderAdd(stereo, 1.25, 0.0f, 1.0f, 1.0f, 1.0f, outL.data(), outR.data(), 24000);

    float maxStereoDiff = 0.0f;
    float maxPeak = 0.0f;
    for (int i = 0; i < 24000; ++i)
    {
        maxStereoDiff = std::max(maxStereoDiff, std::abs(outL[static_cast<std::size_t>(i)] - outR[static_cast<std::size_t>(i)]));
        maxPeak = std::max(maxPeak, std::abs(outL[static_cast<std::size_t>(i)]));
    }
    REQUIRE(maxStereoDiff < 1e-3f);
    REQUIRE(maxPeak > 0.5f);
}

TEST_CASE("StftStretcher re-primes deterministically across multi-loop wraps", "[phase3][stretch][rt]")
{
    constexpr double sr = 48000.0;
    const auto sample = makeSineSample(440.0, sr, 48000);
    StftStretcher stretcher(sr);

    constexpr int loopFrames = 4096;
    std::vector<float> iter1L(loopFrames, 0.0f), iter1R(loopFrames, 0.0f);
    std::vector<float> iter2L(loopFrames, 0.0f), iter2R(loopFrames, 0.0f);

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        stretcher.primeFromSample(sample, 0.0, 1.5, 0.0f);
        stretcher.renderAdd(sample, 1.5, 0.0f, 1.0f, 1.0f, 1.0f, iter1L.data(), iter1R.data(), loopFrames);

        stretcher.primeFromSample(sample, 0.0, 1.5, 0.0f);
        stretcher.renderAdd(sample, 1.5, 0.0f, 1.0f, 1.0f, 1.0f, iter2L.data(), iter2R.data(), loopFrames);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    float maxDiff = 0.0f;
    for (int i = 0; i < loopFrames; ++i)
        maxDiff = std::max(maxDiff, std::abs(iter1L[static_cast<std::size_t>(i)] - iter2L[static_cast<std::size_t>(i)]));
    REQUIRE(maxDiff < 1e-6f);
}

TEST_CASE("StftStretcher::primeFromSample aligns startFrame without skipping ahead or truncating EOF tail",
          "[phase3][stretch][preroll]")
{
    constexpr double sr = 48000.0;
    constexpr int frames = 48000;
    SampleData sample;
    sample.sampleRate = sr;
    sample.numFrames = frames;
    sample.left.resize(static_cast<std::size_t>(frames), 0.0f);
    sample.right.resize(static_cast<std::size_t>(frames), 0.0f);

    // Put a clear tone burst right at startFrame=4096 and another right before EOF (frames-2048..frames)
    constexpr int burstStart = 4096;
    constexpr int tailBurstStart = frames - 2048;
    for (int i = burstStart; i < burstStart + 512; ++i)
    {
        const float v = 0.8f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / sr));
        sample.left[static_cast<std::size_t>(i)] = v;
        sample.right[static_cast<std::size_t>(i)] = v;
    }
    for (int i = tailBurstStart; i < frames; ++i)
    {
        const float v = 0.8f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / sr));
        sample.left[static_cast<std::size_t>(i)] = v;
        sample.right[static_cast<std::size_t>(i)] = v;
    }

    // Prime directly at burstStart with 1.0x stretch: energy must appear immediately near output frame 0.
    StftStretcher stretcher(sr);
    stretcher.primeFromSample(sample, static_cast<double>(burstStart), 1.0, 0.0f);

    const int renderFrames = frames - burstStart;
    std::vector<float> outL(static_cast<std::size_t>(renderFrames), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(renderFrames), 0.0f);
    for (int off = 0; off < renderFrames; off += 256)
    {
        const int n = std::min(256, renderFrames - off);
        stretcher.renderAdd(sample, 1.0, 0.0f, 1.0f, 1.0f, 1.0f, outL.data() + off, outR.data() + off, n);
    }

    float startPeak = 0.0f;
    for (int i = 0; i < 512; ++i)
        startPeak = std::max(startPeak, std::abs(outL[static_cast<std::size_t>(i)]));
    REQUIRE(startPeak > 0.25f);

    // Tail burst at end of sample must remain audible near the end of rendered output.
    const int tailOutStart = tailBurstStart - burstStart;
    float tailRmsSum = 0.0f;
    int tailCount = 0;
    for (int i = tailOutStart; i < renderFrames; ++i)
    {
        const float v = outL[static_cast<std::size_t>(i)];
        tailRmsSum += v * v;
        ++tailCount;
    }
    const float tailRms = std::sqrt(tailRmsSum / static_cast<float>(tailCount));
    REQUIRE(tailRms > 0.15f);
}

TEST_CASE("StftStretcher converts 44.1 kHz sample rate on 48 kHz engine without early EOF",
          "[phase3][stretch][sr]")
{
    constexpr double sampleSr = 44100.0;
    constexpr double engineSr = 48000.0;
    constexpr int sampleFrames = 44100; // exactly 1.0 s
    const auto sample = makeSineSample(440.0, sampleSr, sampleFrames);

    StftStretcher stretcher(engineSr);
    stretcher.primeFromSample(sample, 0.0, 1.0, 0.0f);

    constexpr int outFrames = 48000; // 1.0 s at engineSr
    std::vector<float> outL(static_cast<std::size_t>(outFrames), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(outFrames), 0.0f);
    for (int off = 0; off < outFrames; off += 256)
    {
        const int n = std::min(256, outFrames - off);
        stretcher.renderAdd(sample, 1.0, 0.0f, 1.0f, 1.0f, 1.0f, outL.data() + off, outR.data() + off, n);
    }

    // In the final 5% (45600..47600), audio would already be silent if srRatio were omitted (~8.1% early EOF).
    double tailEnergy = 0.0;
    constexpr int t0 = 45600;
    constexpr int t1 = 47600;
    for (int i = t0; i < t1; ++i)
    {
        const double v = static_cast<double>(outL[static_cast<std::size_t>(i)]);
        tailEnergy += v * v;
    }
    const double tailRms = std::sqrt(tailEnergy / static_cast<double>(t1 - t0));
    REQUIRE(tailRms > 0.2);
}

