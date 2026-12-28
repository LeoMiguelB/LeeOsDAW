#include "engine/StftStretcher.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace leeos
{

namespace
{

constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr float kTwoPiF = static_cast<float>(kTwoPi);
constexpr float kPiF = static_cast<float>(std::numbers::pi);

inline float wrapPhase(float phase) noexcept
{
    phase = std::fmod(phase + kPiF, kTwoPiF);
    if (phase < 0.0f)
        phase += kTwoPiF;
    return phase - kPiF;
}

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

StftStretcher::StftStretcher()
{
    // Precompute Hann window
    for (int i = 0; i < kFftSize; ++i)
    {
        window_[static_cast<std::size_t>(i)] =
            0.5f * (1.0f - std::cos(kTwoPiF * static_cast<float>(i) / static_cast<float>(kFftSize)));
    }

    // Precompute bit-reversal table and twiddle factors
    constexpr int log2N = 10; // log2(1024)
    for (int i = 0; i < kFftSize; ++i)
    {
        int rev = 0;
        int x = i;
        for (int b = 0; b < log2N; ++b)
        {
            rev = (rev << 1) | (x & 1);
            x >>= 1;
        }
        bitRev_[static_cast<std::size_t>(i)] = static_cast<uint16_t>(rev);
    }

    for (int k = 0; k < kFftSize / 2; ++k)
    {
        const double angle = -kTwoPi * static_cast<double>(k) / static_cast<double>(kFftSize);
        twiddleCos_[static_cast<std::size_t>(k)] = static_cast<float>(std::cos(angle));
        twiddleSin_[static_cast<std::size_t>(k)] = static_cast<float>(std::sin(angle));
    }

    reset();
}

void StftStretcher::reset() noexcept
{
    chL_ = ChannelVocoder{};
    chR_ = ChannelVocoder{};
    analysisPos_ = 0.0;
    ringWritePos_ = 0;
    ringReadPos_ = 0.0;
    primed_ = false;
    firstHop_ = true;
}

void StftStretcher::fftInPlace(float* real, float* imag, bool inverse) const noexcept
{
    for (int i = 0; i < kFftSize; ++i)
    {
        const int j = static_cast<int>(bitRev_[static_cast<std::size_t>(i)]);
        if (i < j)
        {
            std::swap(real[i], real[j]);
            std::swap(imag[i], imag[j]);
        }
    }

    const float sign = inverse ? -1.0f : 1.0f;
    for (int len = 2; len <= kFftSize; len <<= 1)
    {
        const int half = len >> 1;
        const int step = kFftSize / len;
        for (int i = 0; i < kFftSize; i += len)
        {
            int twIdx = 0;
            for (int j = 0; j < half; ++j)
            {
                const float wr = twiddleCos_[static_cast<std::size_t>(twIdx)];
                const float wi = sign * twiddleSin_[static_cast<std::size_t>(twIdx)];
                twIdx += step;

                const int u = i + j;
                const int v = u + half;
                const float tr = real[v] * wr - imag[v] * wi;
                const float ti = real[v] * wi + imag[v] * wr;

                real[v] = real[u] - tr;
                imag[v] = imag[u] - ti;
                real[u] += tr;
                imag[u] += ti;
            }
        }
    }

    if (inverse)
    {
        constexpr float invN = 1.0f / static_cast<float>(kFftSize);
        for (int i = 0; i < kFftSize; ++i)
        {
            real[i] *= invN;
            imag[i] *= invN;
        }
    }
}

void StftStretcher::synthesizeOneHop(const SampleData& sample, double analysisHop) noexcept
{
    const auto processChannel = [&](ChannelVocoder& cv, const std::vector<float>& srcBuf) noexcept
    {
        // Center analysis window around analysisPos_ (reads ahead in RAM for 0 ms clip latency)
        const double frameStart = analysisPos_ - static_cast<double>(kFftSize / 2);
        for (int i = 0; i < kFftSize; ++i)
        {
            const float s = sampleAtLinear(srcBuf, frameStart + static_cast<double>(i));
            cv.fftReal[static_cast<std::size_t>(i)] = s * window_[static_cast<std::size_t>(i)];
            cv.fftImag[static_cast<std::size_t>(i)] = 0.0f;
        }

        fftInPlace(cv.fftReal.data(), cv.fftImag.data(), false);

        const float expectedDeltaFactor = kTwoPiF * static_cast<float>(analysisHop) / static_cast<float>(kFftSize);
        const float hopScale = static_cast<float>(kHopSize) / std::max(1e-4f, static_cast<float>(analysisHop));

        for (int k = 0; k < kHalfBins; ++k)
        {
            const auto kIdx = static_cast<std::size_t>(k);
            const float re = cv.fftReal[kIdx];
            const float im = cv.fftImag[kIdx];
            const float mag = std::hypot(re, im);
            const float phase = std::atan2(im, re);

            if (firstHop_)
            {
                cv.prevAnalysisPhase[kIdx] = phase;
                cv.sumSynthesisPhase[kIdx] = phase;
            }
            else
            {
                const float expected = expectedDeltaFactor * static_cast<float>(k);
                const float delta = wrapPhase(phase - cv.prevAnalysisPhase[kIdx] - expected);
                const float trueFreqPerSample = (expected + delta) / std::max(1e-4f, static_cast<float>(analysisHop));
                cv.prevAnalysisPhase[kIdx] = phase;
                cv.sumSynthesisPhase[kIdx] = wrapPhase(cv.sumSynthesisPhase[kIdx] + trueFreqPerSample * static_cast<float>(kHopSize));
                (void)hopScale;
            }

            const float synPhase = cv.sumSynthesisPhase[kIdx];
            cv.fftReal[kIdx] = mag * std::cos(synPhase);
            cv.fftImag[kIdx] = mag * std::sin(synPhase);
        }

        // Mirror conjugate symmetry for real-valued IFFT
        for (int k = 1; k < kFftSize / 2; ++k)
        {
            const auto srcIdx = static_cast<std::size_t>(k);
            const auto dstIdx = static_cast<std::size_t>(kFftSize - k);
            cv.fftReal[dstIdx] = cv.fftReal[srcIdx];
            cv.fftImag[dstIdx] = -cv.fftImag[srcIdx];
        }

        fftInPlace(cv.fftReal.data(), cv.fftImag.data(), true);

        // Hann^2 4x overlap-add normalization: sum of w^2 every 256 samples = 1.5
        constexpr float kOlaNorm = 1.0f / 1.5f;
        for (int i = 0; i < kFftSize; ++i)
        {
            const auto idx = static_cast<std::size_t>(i);
            cv.overlapAdd[idx] += cv.fftReal[idx] * window_[idx] * kOlaNorm;
        }

        // Emit kHopSize completed samples into circular output ring
        for (int i = 0; i < kHopSize; ++i)
        {
            const auto rIdx = static_cast<std::size_t>((ringWritePos_ + static_cast<uint64_t>(i)) & (kOutputRingSize - 1));
            cv.outRing[rIdx] = cv.overlapAdd[static_cast<std::size_t>(i)];
        }

        // Shift overlap-add buffer left by kHopSize
        for (int i = 0; i < kFftSize - kHopSize; ++i)
            cv.overlapAdd[static_cast<std::size_t>(i)] = cv.overlapAdd[static_cast<std::size_t>(i + kHopSize)];
        for (int i = kFftSize - kHopSize; i < kFftSize; ++i)
            cv.overlapAdd[static_cast<std::size_t>(i)] = 0.0f;
    };

    const auto& srcL = sample.left;
    const auto& srcR = sample.right.empty() ? sample.left : sample.right;
    processChannel(chL_, srcL);
    processChannel(chR_, srcR);

    firstHop_ = false;
    analysisPos_ += analysisHop;
    ringWritePos_ += static_cast<uint64_t>(kHopSize);
}

void StftStretcher::primeFromSample(const SampleData& sample,
                                    double startFrame,
                                    double stretchRatio,
                                    float pitchSemitones) noexcept
{
    reset();
    const double clampedStretch = std::clamp(stretchRatio, 0.25, 4.0);
    const double pitchFactor = std::exp2(static_cast<double>(std::clamp(pitchSemitones, -24.0f, 24.0f)) / 12.0);
    const double analysisHop = static_cast<double>(kHopSize) / (clampedStretch * pitchFactor);

    // Pre-prime 5 hops starting 2 hops before startFrame so the center (index kFftSize/2)
    // of hop 2 (analysisPos == startFrame) lands at ring index 2*kHopSize + kFftSize/2 (0 ms lag)
    analysisPos_ = startFrame - 2.0 * analysisHop;
    for (int h = 0; h < 5; ++h)
        synthesizeOneHop(sample, analysisHop);

    ringReadPos_ = static_cast<double>(2 * kHopSize + kFftSize / 2);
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
    if (sample.numFrames <= 0 || outL == nullptr || outR == nullptr || numSamples <= 0)
        return false;

    const double clampedStretch = std::clamp(stretchRatio, 0.25, 4.0);
    const double pitchFactor = std::exp2(static_cast<double>(std::clamp(pitchSemitones, -24.0f, 24.0f)) / 12.0);
    const double analysisHop = static_cast<double>(kHopSize) / (clampedStretch * pitchFactor);

    if (!primed_)
        primeFromSample(sample, 0.0, clampedStretch, pitchSemitones);

    for (int i = 0; i < numSamples; ++i)
    {
        while (ringReadPos_ + 2.0 >= static_cast<double>(ringWritePos_))
        {
            synthesizeOneHop(sample, analysisHop);
        }

        const uint64_t idx0 = static_cast<uint64_t>(ringReadPos_);
        const float frac = static_cast<float>(ringReadPos_ - static_cast<double>(idx0));
        const auto m0 = static_cast<std::size_t>(idx0 & (kOutputRingSize - 1));
        const auto m1 = static_cast<std::size_t>((idx0 + 1) & (kOutputRingSize - 1));

        const float sL = chL_.outRing[m0] + frac * (chL_.outRing[m1] - chL_.outRing[m0]);
        const float sR = chR_.outRing[m0] + frac * (chR_.outRing[m1] - chR_.outRing[m0]);

        outL[i] += sL * gainLinear * panL;
        outR[i] += sR * gainLinear * panR;

        ringReadPos_ += pitchFactor;
    }

    return analysisPos_ < static_cast<double>(sample.numFrames + kFftSize);
}

} // namespace leeos
