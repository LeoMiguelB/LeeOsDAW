#pragma once

#include <vector>

namespace leeos
{

struct SampleData
{
    double sampleRate = 48000.0;
    int bitsPerSample = 0;
    int numChannels = 0;
    int numFrames = 0;
    std::vector<float> left;
    std::vector<float> right;
};

} // namespace leeos
