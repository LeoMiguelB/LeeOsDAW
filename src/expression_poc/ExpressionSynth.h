#pragma once

#include <algorithm>
#include <cmath>

namespace leeos::poc
{

// Minimal, allocation-free, lock-free RT-safe synth voice for the standalone POC.
// Produces a rich tone whose response clearly distinguishes:
//   - Volume (Y): overall output gain
//   - Axis B (X): one-pole low-pass filter cutoff
//   - Diagonal C (X+Y outside deadzone): soft-clip harmonic drive
class ExpressionSynth
{
public:
    static constexpr double kTwoPi = 6.28318530717958647692;
    static constexpr double kBaseFreqHz = 110.0; // A2

    void prepare(double sampleRate) noexcept
    {
        sampleRate_ = std::max(1000.0, sampleRate);
        // ~10 ms smoothing time constant for click-free, zipper-free control.
        smoothCoeff_ = 1.0f - static_cast<float>(std::exp(-1.0 / (0.010 * sampleRate_)));
        phase_ = 0.0;
        subPhase_ = 0.0;
        lpState_ = 0.0f;
        smoothedGate_ = 0.0f;
        smoothedVolume_ = 1.0f;
        smoothedAxisB_ = 0.5f;
        smoothedDiagonalC_ = 0.0f;
    }

    float processSample(bool soundOn, float targetVolume, float targetAxisB, float targetDiagonalC) noexcept
    {
        const float targetGate = soundOn ? 1.0f : 0.0f;
        smoothedGate_ += smoothCoeff_ * (targetGate - smoothedGate_);
        smoothedVolume_ += smoothCoeff_ * (std::clamp(targetVolume, 0.0f, 1.5f) - smoothedVolume_);
        smoothedAxisB_ += smoothCoeff_ * (std::clamp(targetAxisB, 0.0f, 1.0f) - smoothedAxisB_);
        smoothedDiagonalC_ += smoothCoeff_ * (std::clamp(targetDiagonalC, 0.0f, 1.0f) - smoothedDiagonalC_);

        if (smoothedGate_ < 1.0e-5f)
            return 0.0f;

        // Sawtooth fundamental + subtle octave-below sine sub.
        const float saw = static_cast<float>(2.0 * phase_ - 1.0);
        const float sub = static_cast<float>(std::sin(kTwoPi * subPhase_));
        float raw = 0.65f * saw + 0.35f * sub;

        phase_ += kBaseFreqHz / sampleRate_;
        if (phase_ >= 1.0)
            phase_ -= 1.0;

        subPhase_ += (0.5 * kBaseFreqHz) / sampleRate_;
        if (subPhase_ >= 1.0)
            subPhase_ -= 1.0;

        // Low-pass filter driven by Axis B (180 Hz .. 8000 Hz exponential sweep).
        const float cutoffHz = 180.0f * std::pow(8000.0f / 180.0f, smoothedAxisB_);
        const float lpCoeff = std::clamp(
            static_cast<float>(1.0 - std::exp(-kTwoPi * static_cast<double>(cutoffHz) / sampleRate_)),
            0.001f, 0.99f);
        lpState_ += lpCoeff * (raw - lpState_);
        float filtered = lpState_;

        // Emergent harmonic drive blended by Diagonal C.
        const float driveGain = 1.0f + 5.0f * smoothedDiagonalC_;
        const float driven = std::tanh(filtered * driveGain);
        const float mixed = filtered + smoothedDiagonalC_ * (driven - filtered);

        return mixed * smoothedVolume_ * smoothedGate_ * 0.25f;
    }

private:
    double sampleRate_ { 48000.0 };
    double phase_ { 0.0 };
    double subPhase_ { 0.0 };
    float smoothCoeff_ { 0.002f };
    float lpState_ { 0.0f };
    float smoothedGate_ { 0.0f };
    float smoothedVolume_ { 1.0f };
    float smoothedAxisB_ { 0.5f };
    float smoothedDiagonalC_ { 0.0f };
};

} // namespace leeos::poc
