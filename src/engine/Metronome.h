#pragma once

#include <cmath>
#include <cstddef>

namespace leeos
{

// RT-safe synthesized metronome click (no heap, no locks).
// Writes an accented (downbeat) or regular click into outL/outR (additive).
inline void synthesizeMetronomeClick(float* outL,
                                    float* outR,
                                    int numSamples,
                                    double sampleRate,
                                    bool accented,
                                    float gain) noexcept
{
    if (outL == nullptr || outR == nullptr || numSamples <= 0 || sampleRate <= 0.0)
        return;
    const double freq = accented ? 1760.0 : 880.0;
    const float g = gain * (accented ? 1.0f : 0.6f);
    const int dur = std::min(numSamples, static_cast<int>(sampleRate * 0.03));
    for (int i = 0; i < dur; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        const float env = std::exp(-t * 60.0f);
        const float s = g * env * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * freq * t));
        outL[i] += s;
        outR[i] += s;
    }
}

inline void renderMetronomeClick(float* outL, float* outR, int numSamples, double sampleRate, bool accented, float gain) noexcept
{
    synthesizeMetronomeClick(outL, outR, numSamples, sampleRate, accented, gain);
}

class Metronome
{
public:
    static void renderClick(float* outL, float* outR, int numSamples, double sampleRate, bool accented, float gain) noexcept
    {
        synthesizeMetronomeClick(outL, outR, numSamples, sampleRate, accented, gain);
    }
};

} // namespace leeos
