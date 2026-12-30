#pragma once

#include "engine/EngineConstants.h"
#include "engine/SampleData.h"

#include <array>
#include <cstdint>
#include <memory>

namespace signalsmith::stretch
{
template <typename Sample, class RandomEngine>
struct SignalsmithStretch;
} // namespace signalsmith::stretch

namespace leeos
{

class StftStretcher
{
public:
    static constexpr int kInternalOutChunk = 256;
    static constexpr int kMaxInputChunk = 2048; // supports up to 8x rate safely
    static constexpr int kOutputRingSize = 8192; // power of two

    explicit StftStretcher(double sampleRate = 48000.0);
    ~StftStretcher();

    StftStretcher(const StftStretcher&) = delete;
    StftStretcher& operator=(const StftStretcher&) = delete;
    StftStretcher(StftStretcher&&) noexcept;
    StftStretcher& operator=(StftStretcher&&) noexcept;

    // Configures internal Signalsmith Stretch buffers off the audio thread.
    void prepare(double sampleRate);

    void reset() noexcept;

    // Pre-primes the stretcher from an in-RAM SampleData at startFrame so the very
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

    double sampleRate() const noexcept { return sampleRate_; }
    double analysisPosition() const noexcept { return analysisPos_; }
    bool isPrimed() const noexcept { return primed_; }

private:
    void synthesizeOneChunk(const SampleData& sample, double playbackRate) noexcept;

    struct Impl;
    std::unique_ptr<Impl> impl_;

    double sampleRate_ = 48000.0;

    std::array<float, kMaxInputChunk> inBufL_{};
    std::array<float, kMaxInputChunk> inBufR_{};
    std::array<float, kInternalOutChunk> outChunkL_{};
    std::array<float, kInternalOutChunk> outChunkR_{};

    std::array<float, kOutputRingSize> outRingL_{};
    std::array<float, kOutputRingSize> outRingR_{};

    double analysisPos_ = 0.0;
    uint64_t ringWritePos_ = 0;
    uint64_t ringReadPos_ = 0;
    bool primed_ = false;
};

} // namespace leeos
