#pragma once

#include "engine/EngineConstants.h"
#include "engine/SampleData.h"

#include <array>
#include <cstdint>
#include <vector>

namespace leeos
{

class StftStretcher
{
public:
    static constexpr int kFftSize = 1024;
    static constexpr int kHalfBins = kFftSize / 2 + 1;
    static constexpr int kHopSize = 256; // 4x overlap-add
    static constexpr int kOutputRingSize = 8192; // power of two

    StftStretcher();

    void reset() noexcept;

    // Pre-primes the phase vocoder from an in-RAM SampleData at startFrame so the very
    // first output sample aligns at 0 ms effective latency.
    void primeFromSample(const SampleData& sample,
                         double startFrame,
                         double stretchRatio,
                         float pitchSemitones) noexcept;

    // Renders numSamples stereo samples (additive into outL/outR) with zero RT allocations.
    // Returns false when the underlying SampleData has finished playing.
    bool renderAdd(const SampleData& sample,
                   double stretchRatio,
                   float pitchSemitones,
                   float gainLinear,
                   float panL,
                   float panR,
                   float* outL,
                   float* outR,
                   int numSamples) noexcept;

    double analysisPosition() const noexcept { return analysisPos_; }
    bool isPrimed() const noexcept { return primed_; }

private:
    struct ChannelVocoder
    {
        std::array<float, kFftSize> fftReal{};
        std::array<float, kFftSize> fftImag{};
        std::array<float, kHalfBins> prevAnalysisPhase{};
        std::array<float, kHalfBins> sumSynthesisPhase{};
        std::array<float, kFftSize> overlapAdd{};
        std::array<float, kOutputRingSize> outRing{};
    };

    void synthesizeOneHop(const SampleData& sample, double analysisHop) noexcept;
    void fftInPlace(float* real, float* imag, bool inverse) const noexcept;

    std::array<float, kFftSize> window_{};
    std::array<float, kFftSize / 2> twiddleCos_{};
    std::array<float, kFftSize / 2> twiddleSin_{};
    std::array<uint16_t, kFftSize> bitRev_{};

    ChannelVocoder chL_;
    ChannelVocoder chR_;

    double analysisPos_ = 0.0;
    uint64_t ringWritePos_ = 0;
    double ringReadPos_ = 0.0;
    bool primed_ = false;
    bool firstHop_ = true;
};

} // namespace leeos
