#pragma once

#include <algorithm>
#include <cmath>

namespace leeos
{

/**
 * @brief Per-sample one-pole exponential parameter smoother.
 */
class OnePoleSmoother
{
public:
    void prepare(double sampleRate, double timeConstantMs = 7.0) noexcept
    {
        if (sampleRate <= 0.0 || timeConstantMs <= 0.0)
        {
            coeff_ = 1.0f;
            return;
        }

        const double tauSamples = sampleRate * (timeConstantMs * 0.001);
        const double rawCoeff = 1.0 - std::exp(-1.0 / tauSamples);
        coeff_ = static_cast<float>(std::clamp(rawCoeff, 1e-6, 1.0));
    }

    void reset(float value) noexcept
    {
        current_ = value;
        target_ = value;
    }

    void setTarget(float target) noexcept
    {
        target_ = target;
    }

    float next() noexcept
    {
        current_ += coeff_ * (target_ - current_);
        return current_;
    }

    float current() const noexcept
    {
        return current_;
    }

    float target() const noexcept
    {
        return target_;
    }

    bool isSmoothing() const noexcept
    {
        return std::abs(target_ - current_) > 1e-6f;
    }

private:
    float current_ = 0.0f;
    float target_ = 0.0f;
    float coeff_ = 1.0f;
};

} // namespace leeos
