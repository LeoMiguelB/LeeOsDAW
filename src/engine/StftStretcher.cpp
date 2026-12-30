#include "engine/StftStretcher.h"

#include "signalsmith-stretch.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace leeos
{

namespace
{

inline float sampleAtLinear(const std::vector<float>& buf, double pos) noexcept
{
    if (buf.empty() || pos < 0.0)
        return 0.0f;
    const auto idx0 = static_cast<std::size_t>(pos);
    if (idx0 >= buf.size())
        return 0.0f;
    const float frac = static_cast<float>(pos - static_cast<double>(idx0));
    const float s0 = buf[idx0];
    const float s1 = (idx0 + 1 < buf.size()) ? buf[idx0 + 1] : 0.0f;
    return s0 + frac * (s1 - s0);
}

} // namespace

struct StftStretcher::Impl
{
    signalsmith::stretch::SignalsmithStretch<float> stretch;

    explicit Impl(double sampleRate)
        : stretch(0x5EED1E05L)
    {
        stretch.presetDefault(2, static_cast<float>(std::max(8000.0, sampleRate)));
    }
};

StftStretcher::StftStretcher(double sampleRate)
    : impl_(std::make_unique<Impl>(sampleRate)),
      sampleRate_(std::max(8000.0, sampleRate))
{
    reset();
}

StftStretcher::~StftStretcher() = default;
StftStretcher::StftStretcher(StftStretcher&&) noexcept = default;
StftStretcher& StftStretcher::operator=(StftStretcher&&) noexcept = default;

void StftStretcher::prepare(double sampleRate)
{
    sampleRate_ = std::max(8000.0, sampleRate);
    if (!impl_)
        impl_ = std::make_unique<Impl>(sampleRate_);
    else
        impl_->stretch.presetDefault(2, static_cast<float>(sampleRate_));
    reset();
}

void StftStretcher::reset() noexcept
{
    if (impl_)
        impl_->stretch.reset();
    outRingL_.fill(0.0f);
    outRingR_.fill(0.0f);
    analysisPos_ = 0.0;
    ringWritePos_ = 0;
    ringReadPos_ = 0;
    primed_ = false;
}

void StftStretcher::synthesizeOneChunk(const SampleData& sample, double playbackRate) noexcept
{
    const double nextAnalysisPos = analysisPos_ + static_cast<double>(kInternalOutChunk) * playbackRate;
    const int64_t startIdx = static_cast<int64_t>(std::floor(analysisPos_));
    const int64_t endIdx = static_cast<int64_t>(std::floor(nextAnalysisPos));
    const int inFrames = std::clamp(static_cast<int>(endIdx - startIdx), 0, kMaxInputChunk);

    const auto& srcL = sample.left;
    const auto& srcR = sample.right.empty() ? sample.left : sample.right;

    for (int i = 0; i < inFrames; ++i)
    {
        const double p = static_cast<double>(startIdx + i);
        inBufL_[static_cast<std::size_t>(i)] = sampleAtLinear(srcL, p);
        inBufR_[static_cast<std::size_t>(i)] = sampleAtLinear(srcR, p);
    }

    float* inPtrs[2] = {inBufL_.data(), inBufR_.data()};
    float* outPtrs[2] = {outChunkL_.data(), outChunkR_.data()};
    impl_->stretch.process(inPtrs, inFrames, outPtrs, kInternalOutChunk);

    for (int i = 0; i < kInternalOutChunk; ++i)
    {
        const auto rIdx = static_cast<std::size_t>((ringWritePos_ + static_cast<uint64_t>(i)) & (kOutputRingSize - 1));
        outRingL_[rIdx] = outChunkL_[static_cast<std::size_t>(i)];
        outRingR_[rIdx] = outChunkR_[static_cast<std::size_t>(i)];
    }

    analysisPos_ = nextAnalysisPos;
    ringWritePos_ += static_cast<uint64_t>(kInternalOutChunk);
}

void StftStretcher::primeFromSample(const SampleData& sample,
                                    double startFrame,
                                    double stretchRatio,
                                    float pitchSemitones) noexcept
{
    reset();
    if (!impl_)
        return;

    const double clampedStretch = std::clamp(stretchRatio, 0.25, 4.0);
    const double srRatio = (sample.sampleRate > 0.0 && sampleRate_ > 0.0)
        ? (sample.sampleRate / sampleRate_)
        : 1.0;
    const double playbackRate = srRatio / clampedStretch;
    const float clampedPitch = std::clamp(pitchSemitones, -24.0f, 24.0f);
    impl_->stretch.setTransposeSemitones(clampedPitch);

    // Pre-roll from RAM starting (inputLatency + outputLatency * playbackRate) before startFrame
    // so the very first emitted sample aligns with startFrame (0 ms effective clip latency).
    const int outLat = std::max(0, impl_->stretch.outputLatency());
    const int inLat = std::max(0, impl_->stretch.inputLatency());
    analysisPos_ = startFrame - static_cast<double>(inLat) - static_cast<double>(outLat) * playbackRate;

    // Synthesize and discard exactly the pipeline latency output samples so output frame 0
    // corresponds to startFrame without skipping into the sample or truncating the tail.
    int remainingDiscard = outLat + static_cast<int>(std::ceil(static_cast<double>(inLat) / playbackRate));
    while (remainingDiscard > 0)
    {
        synthesizeOneChunk(sample, playbackRate);
        const int skip = std::min(remainingDiscard, kInternalOutChunk);
        ringReadPos_ += static_cast<uint64_t>(skip);
        remainingDiscard -= skip;
    }

    primed_ = true;
}

bool StftStretcher::renderAdd(const SampleData& sample,
                              double stretchRatio,
                              float pitchSemitones,
                              float gainLinear,
                              float panL,
                              float panR,
                              float* outL,
                              float* outR,
                              int numSamples) noexcept
{
    if (!impl_ || sample.numFrames <= 0 || outL == nullptr || outR == nullptr || numSamples <= 0)
        return false;

    const double clampedStretch = std::clamp(stretchRatio, 0.25, 4.0);
    const double srRatio = (sample.sampleRate > 0.0 && sampleRate_ > 0.0)
        ? (sample.sampleRate / sampleRate_)
        : 1.0;
    const double playbackRate = srRatio / clampedStretch;
    const float clampedPitch = std::clamp(pitchSemitones, -24.0f, 24.0f);
    impl_->stretch.setTransposeSemitones(clampedPitch);

    if (!primed_)
        primeFromSample(sample, 0.0, clampedStretch, clampedPitch);

    for (int i = 0; i < numSamples; ++i)
    {
        if (ringReadPos_ >= ringWritePos_)
        {
            synthesizeOneChunk(sample, playbackRate);
        }

        const auto rIdx = static_cast<std::size_t>(ringReadPos_ & (kOutputRingSize - 1));
        outL[i] += outRingL_[rIdx] * gainLinear * panL;
        outR[i] += outRingR_[rIdx] * gainLinear * panR;
        ++ringReadPos_;
    }

    const double tailFrames = static_cast<double>(impl_->stretch.inputLatency())
        + static_cast<double>(impl_->stretch.outputLatency()) * playbackRate;
    return analysisPos_ < static_cast<double>(sample.numFrames) + tailFrames;
}

} // namespace leeos
