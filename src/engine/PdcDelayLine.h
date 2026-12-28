#pragma once

#include <algorithm>
#include <vector>

namespace leeos
{

/**
 * @brief Stereo circular delay line for Plugin Delay Compensation (PDC) and node latency.
 *
 * Pre-allocated on the UI thread during MixerDag::compile().
 * All RT processing methods are noexcept and perform zero heap allocations.
 */
class PdcDelayLine
{
public:
    void allocate(int delaySamples)
    {
        if (delaySamples <= 0)
        {
            delaySamples_ = 0;
            writePos_ = 0;
            std::vector<float>{}.swap(left_);
            std::vector<float>{}.swap(right_);
            return;
        }

        delaySamples_ = delaySamples;
        writePos_ = 0;
        left_.assign(static_cast<std::size_t>(delaySamples), 0.0f);
        right_.assign(static_cast<std::size_t>(delaySamples), 0.0f);
    }

    int delaySamples() const noexcept
    {
        return delaySamples_;
    }

    void reset() noexcept
    {
        std::fill(left_.begin(), left_.end(), 0.0f);
        std::fill(right_.begin(), right_.end(), 0.0f);
        writePos_ = 0;
    }

    void processSample(float& l, float& r) noexcept
    {
        if (delaySamples_ == 0)
            return;

        const auto idx = static_cast<std::size_t>(writePos_);
        const float delayedL = left_[idx];
        const float delayedR = right_[idx];
        left_[idx] = l;
        right_[idx] = r;
        l = delayedL;
        r = delayedR;

        ++writePos_;
        if (writePos_ >= delaySamples_)
            writePos_ = 0;
    }

    void processBlockAdd(const float* inL, const float* inR, float* dstL, float* dstR, int numSamples) noexcept
    {
        processBlockAddScaled(inL, inR, dstL, dstR, numSamples, 1.0f);
    }

    void processBlockAddScaled(const float* inL,
                               const float* inR,
                               float* dstL,
                               float* dstR,
                               int numSamples,
                               float gainLinear) noexcept
    {
        if (numSamples <= 0 || inL == nullptr || inR == nullptr || dstL == nullptr || dstR == nullptr)
            return;

        if (delaySamples_ == 0)
        {
            if (gainLinear == 1.0f)
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    dstL[i] += inL[i];
                    dstR[i] += inR[i];
                }
            }
            else
            {
                for (int i = 0; i < numSamples; ++i)
                {
                    dstL[i] += inL[i] * gainLinear;
                    dstR[i] += inR[i] * gainLinear;
                }
            }
            return;
        }

        for (int i = 0; i < numSamples; ++i)
        {
            float l = inL[i];
            float r = inR[i];
            processSample(l, r);
            dstL[i] += l * gainLinear;
            dstR[i] += r * gainLinear;
        }
    }

    void processBlockInPlace(float* bufL, float* bufR, int numSamples) noexcept
    {
        if (delaySamples_ == 0 || numSamples <= 0 || bufL == nullptr || bufR == nullptr)
            return;

        for (int i = 0; i < numSamples; ++i)
            processSample(bufL[i], bufR[i]);
    }

private:
    int delaySamples_ = 0;
    int writePos_ = 0;
    std::vector<float> left_;
    std::vector<float> right_;
};

} // namespace leeos
