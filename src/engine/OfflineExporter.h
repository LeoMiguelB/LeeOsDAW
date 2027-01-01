#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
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

enum class ExportPhase : uint8_t
{
    Rendering = 0,
    WritingWav = 1
};

struct ExportProgress
{
    int framesDone = 0;
    int totalFrames = 0;
    ExportPhase phase = ExportPhase::Rendering;

    float fraction() const noexcept
    {
        if (totalFrames <= 0)
            return 0.0f;
        const float f = static_cast<float>(framesDone) / static_cast<float>(totalFrames);
        if (f < 0.0f) return 0.0f;
        if (f > 1.0f) return 1.0f;
        return f;
    }
};

using ExportProgressCallback = std::function<void(const ExportProgress&)>;

struct ExportOptions
{
    std::string outputPath;
    ExportFormat format = ExportFormat::Wav32Float;
    double sampleRate = 48000.0;
    int blockSize = 512;
    int totalFrames = 0;
    int tailFrames = 0; // e.g., totalMasterLatencySamples PDC tail flush
    uint64_t ditherSeed = 0x9E3779B97F4A7C15ULL;
};

struct ExportResult
{
    bool ok = false;
    std::string error;
    int framesWritten = 0;
    bool cancelled = false;
};

class OfflineExporter
{
public:
    // Writes already-rendered stereo float buffers to WAV (32f or 16b TPDF dither)
    static ExportResult writeStereoWav(const std::vector<float>& left,
                                       const std::vector<float>& right,
                                       const ExportOptions& options,
                                       const std::atomic<bool>* cancelFlag = nullptr);

    // Deterministically steps an AudioEngine for options.totalFrames + options.tailFrames
    // and writes the resulting stereo mix to WAV.
    static ExportResult bounceEngine(AudioEngine& engine,
                                     const ExportOptions& options,
                                     const ExportProgressCallback& onProgress = {},
                                     const std::atomic<bool>* cancelFlag = nullptr);
};

} // namespace leeos
