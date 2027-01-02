#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <new>

#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#if defined(__has_feature)
#if !__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer)
#define LEEOS_ENABLE_ALLOC_TRAP 1
#endif
#else
#define LEEOS_ENABLE_ALLOC_TRAP 1
#endif
#endif

namespace leeos::test
{

#if defined(LEEOS_ENABLE_ALLOC_TRAP)
inline constexpr bool kAllocTrapActive = true;

inline thread_local bool g_allocTrapEnabled = false;
inline thread_local std::size_t g_allocCount = 0;

class RtAllocGuard
{
public:
    RtAllocGuard() noexcept
        : prevEnabled_(g_allocTrapEnabled)
        , prevCount_(g_allocCount)
    {
        g_allocTrapEnabled = true;
        g_allocCount = 0;
    }

    ~RtAllocGuard() noexcept
    {
        g_allocTrapEnabled = prevEnabled_;
        g_allocCount = prevCount_;
    }

    RtAllocGuard(const RtAllocGuard&) = delete;
    RtAllocGuard& operator=(const RtAllocGuard&) = delete;

    std::size_t allocations() const noexcept
    {
        return g_allocCount;
    }

private:
    bool prevEnabled_ = false;
    std::size_t prevCount_ = 0;
};
#else
inline constexpr bool kAllocTrapActive = false;

class RtAllocGuard
{
public:
    RtAllocGuard() noexcept = default;
    ~RtAllocGuard() noexcept = default;
    RtAllocGuard(const RtAllocGuard&) = delete;
    RtAllocGuard& operator=(const RtAllocGuard&) = delete;

    std::size_t allocations() const noexcept
    {
        return 0;
    }
};
#endif

inline bool isBufferFinite(const float* data, int numSamples) noexcept
{
    if (data == nullptr || numSamples < 0)
        return false;

    for (int i = 0; i < numSamples; ++i)
    {
        if (!std::isfinite(data[i]))
            return false;
    }
    return true;
}

inline void assertBufferFinite(const float* left, const float* right, int numSamples)
{
    REQUIRE(isBufferFinite(left, numSamples));
    REQUIRE(isBufferFinite(right, numSamples));
}

struct AudioSanityReport
{
    bool finite = true;
    float peak = 0.0f;
    float rms = 0.0f;
    float dcOffset = 0.0f;
    float maxJump = 0.0f;
};

inline AudioSanityReport analyzeBuffer(const float* data, int numSamples) noexcept
{
    AudioSanityReport report;
    if (data == nullptr || numSamples <= 0)
    {
        report.finite = (data != nullptr && numSamples == 0);
        return report;
    }

    double sum = 0.0;
    double sumSq = 0.0;
    float peak = 0.0f;
    float maxJump = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float s = data[i];
        if (!std::isfinite(s))
        {
            report.finite = false;
            continue;
        }
        const float absS = std::abs(s);
        if (absS > peak)
            peak = absS;
        sum += static_cast<double>(s);
        sumSq += static_cast<double>(s) * static_cast<double>(s);
        if (i > 0 && std::isfinite(data[i - 1]))
        {
            const float jump = std::abs(s - data[i - 1]);
            if (jump > maxJump)
                maxJump = jump;
        }
    }

    const double invN = 1.0 / static_cast<double>(numSamples);
    report.peak = peak;
    report.rms = static_cast<float>(std::sqrt(sumSq * invN));
    report.dcOffset = static_cast<float>(sum * invN);
    report.maxJump = maxJump;
    return report;
}

inline void assertAudioSanity(const float* left,
                              const float* right,
                              int numSamples,
                              float maxPeak = 1.0f,
                              float minRms = 0.0f,
                              float maxDcOffset = 0.05f,
                              float maxJump = 1.5f)
{
    const AudioSanityReport l = analyzeBuffer(left, numSamples);
    const AudioSanityReport r = analyzeBuffer(right, numSamples);

    REQUIRE(l.finite);
    REQUIRE(r.finite);
    REQUIRE(l.peak <= maxPeak);
    REQUIRE(r.peak <= maxPeak);
    REQUIRE(l.rms >= minRms);
    REQUIRE(r.rms >= minRms);
    REQUIRE(std::abs(l.dcOffset) <= maxDcOffset);
    REQUIRE(std::abs(r.dcOffset) <= maxDcOffset);
    REQUIRE(l.maxJump <= maxJump);
    REQUIRE(r.maxJump <= maxJump);
}

inline int findFirstAudibleSample(const float* data, int numSamples, float threshold = 1e-4f) noexcept
{
    if (data == nullptr || numSamples <= 0)
        return -1;

    for (int i = 0; i < numSamples; ++i)
    {
        if (std::isfinite(data[i]) && std::abs(data[i]) > threshold)
            return i;
    }
    return -1;
}

inline void assertOnsetWithinBlocks(const float* left,
                                    const float* right,
                                    int numSamples,
                                    int blockSize,
                                    int maxBlocks = 1,
                                    float threshold = 1e-4f)
{
    REQUIRE(blockSize > 0);
    REQUIRE(maxBlocks >= 1);

    const int onsetL = findFirstAudibleSample(left, numSamples, threshold);
    const int onsetR = findFirstAudibleSample(right, numSamples, threshold);

    int onset = -1;
    if (onsetL >= 0 && onsetR >= 0)
        onset = (onsetL < onsetR) ? onsetL : onsetR;
    else if (onsetL >= 0)
        onset = onsetL;
    else
        onset = onsetR;

    REQUIRE(onset >= 0);
    REQUIRE(onset < blockSize * maxBlocks);
}

} // namespace leeos::test

