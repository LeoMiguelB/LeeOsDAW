#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace leeos
{

class AudioEngine;

enum class ExportFormat : uint8_t
{
    Wav32Float = 0,
    Wav16PcmTpdf = 1
};

struct ExportOptions
{
    std::string outputPath;
    ExportFormat format = ExportFormat::Wav32Float;
    double sampleRate = 48000.0;
    int blockSize = 512;
    int totalFrames = 0;
    int tailFrames = 0; // e.g., totalMasterLatencySamples PDC tail flush
    int headTrimFrames = 0; // leading PDC latency frames discarded so content aligns with live timing
    uint64_t ditherSeed = 0x9E3779B97F4A7C15ULL;
};

struct ExportResult
{
    bool ok = false;
    std::string error;
    int framesWritten = 0;
};

class OfflineExporter
{
public:
    // Writes already-rendered stereo float buffers to WAV (32f or 16b TPDF dither)
    static ExportResult writeStereoWav(const std::vector<float>& left,
                                       const std::vector<float>& right,
                                       const ExportOptions& options);

    // Deterministically steps an AudioEngine for options.totalFrames + options.tailFrames
    // and writes the resulting stereo mix to WAV.
    static ExportResult bounceEngine(AudioEngine& engine, const ExportOptions& options);
};

} // namespace leeos
