#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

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
    const int dur = std::min(numSamples, std::max(1, static_cast<int>(sampleRate * 0.03)));
    const int tailSamples = std::min(dur, std::max(1, static_cast<int>(sampleRate * 0.004)));
    const int tailStart = dur - tailSamples;
    const float noiseFilter = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265358979323846 * std::min(9000.0, sampleRate * 0.4) / sampleRate));
    float filteredNoise = 0.0f;
    for (int i = 0; i < dur; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        uint32_t noiseBits = static_cast<uint32_t>(i) + (accented ? 0x9e3779b9u : 0x243f6a88u);
        noiseBits ^= noiseBits >> 16;
        noiseBits *= 0x7feb352du;
        noiseBits ^= noiseBits >> 15;
        noiseBits *= 0x846ca68bu;
        noiseBits ^= noiseBits >> 16;
        const float whiteNoise = static_cast<float>(noiseBits & 0xffffu) * (2.0f / 65535.0f) - 1.0f;
        filteredNoise += noiseFilter * (whiteNoise - filteredNoise);

        const float attack = std::min(1.0f, static_cast<float>(t * 3000.0));
        const float envelope = std::exp(static_cast<float>(-t * 100.0));
        const float body = static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * freq * t)
            + 0.24 * std::sin(2.0 * 3.14159265358979323846 * freq * 2.37 * t));
        const float transient = filteredNoise * std::exp(static_cast<float>(-t * 420.0));
        const float tail = (i >= tailStart)
            ? static_cast<float>(0.5 - 0.5 * std::cos(3.14159265358979323846 * (dur - 1 - i) / std::max(1, tailSamples - 1)))
            : 1.0f;
        const float s = g * attack * envelope * tail * (0.72f * body + 0.48f * transient);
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
