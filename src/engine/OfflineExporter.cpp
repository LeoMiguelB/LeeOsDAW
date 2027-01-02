#include "engine/OfflineExporter.h"
#include "engine/AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace leeos
{

namespace
{

uint64_t xorshift64Star(uint64_t& state) noexcept
{
    state ^= state >> 12;
    state ^= state << 25;
    state ^= state >> 27;
    return state * 0x2545F4914F6CDD1DULL;
}

// Uniform float in [0.0, 1.0)
float nextUniformFloat(uint64_t& state) noexcept
{
    return static_cast<float>((xorshift64Star(state) >> 40) * (1.0 / 16777216.0));
}

// TPDF dither in [-1 LSB, +1 LSB] for 16-bit PCM (1 LSB = 1 / 32768)
int16_t quantize16Tpdf(float sample, uint64_t& rngState) noexcept
{
    const float clamped = std::isfinite(sample) ? std::clamp(sample, -1.0f, 1.0f) : 0.0f;
    const float u1 = nextUniformFloat(rngState);
    const float u2 = nextUniformFloat(rngState);
    const float tpdf = (u1 - u2) * (1.0f / 32768.0f);
    const float scaled = std::clamp((clamped + tpdf) * 32767.0f, -32768.0f, 32767.0f);
    return static_cast<int16_t>(std::lround(scaled));
}

} // namespace

ExportResult OfflineExporter::writeStereoWav(const std::vector<float>& left,
                                             const std::vector<float>& right,
                                             const ExportOptions& options,
                                             const std::atomic<bool>* cancelFlag)
{
    ExportResult res;
    if (options.outputPath.empty())
    {
        res.error = "Export path must not be empty";
        return res;
    }
    if (left.size() != right.size() || left.empty())
    {
        res.error = "Audio buffers are empty or mismatched";
        return res;
    }

    const std::filesystem::path fsPath(options.outputPath);
    if (fsPath.has_parent_path())
    {
        std::error_code ec;
        std::filesystem::create_directories(fsPath.parent_path(), ec);
    }

    std::ofstream out(options.outputPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open())
    {
        res.error = "Failed to open export file for writing: " + options.outputPath;
        return res;
    }

    const uint32_t numFrames = static_cast<uint32_t>(left.size());
    const uint32_t sr = static_cast<uint32_t>(std::lround(options.sampleRate > 0.0 ? options.sampleRate : 48000.0));
    const bool isFloat = (options.format == ExportFormat::Wav32Float);
    const uint16_t audioFormat = isFloat ? 3 : 1; // 3 = IEEE float, 1 = PCM
    const uint16_t numChannels = 2;
    const uint16_t bitsPerSample = isFloat ? 32 : 16;
    const uint16_t blockAlign = static_cast<uint16_t>(numChannels * (bitsPerSample / 8));
    const uint32_t byteRate = sr * blockAlign;
    const uint32_t dataBytes = numFrames * blockAlign;
    const uint32_t fmtSize = 16;
    const uint32_t riffSize = 4 + (8 + fmtSize) + (8 + dataBytes);

    out.write("RIFF", 4);
    out.write(reinterpret_cast<const char*>(&riffSize), sizeof(riffSize));
    out.write("WAVE", 4);

    out.write("fmt ", 4);
    out.write(reinterpret_cast<const char*>(&fmtSize), sizeof(fmtSize));
    out.write(reinterpret_cast<const char*>(&audioFormat), sizeof(audioFormat));
    out.write(reinterpret_cast<const char*>(&numChannels), sizeof(numChannels));
    out.write(reinterpret_cast<const char*>(&sr), sizeof(sr));
    out.write(reinterpret_cast<const char*>(&byteRate), sizeof(byteRate));
    out.write(reinterpret_cast<const char*>(&blockAlign), sizeof(blockAlign));
    out.write(reinterpret_cast<const char*>(&bitsPerSample), sizeof(bitsPerSample));

    out.write("data", 4);
    out.write(reinterpret_cast<const char*>(&dataBytes), sizeof(dataBytes));

    const auto abortCancelled = [&]() -> ExportResult {
        out.close();
        std::error_code ec;
        std::filesystem::remove(options.outputPath, ec);
        return {false, "Export cancelled", 0, true};
    };

    if (isFloat)
    {
        for (uint32_t i = 0; i < numFrames; ++i)
        {
            if (cancelFlag != nullptr && (i & 1023u) == 0u && cancelFlag->load(std::memory_order_relaxed))
                return abortCancelled();
            const float l = std::isfinite(left[i]) ? left[i] : 0.0f;
            const float r = std::isfinite(right[i]) ? right[i] : 0.0f;
            out.write(reinterpret_cast<const char*>(&l), sizeof(float));
            out.write(reinterpret_cast<const char*>(&r), sizeof(float));
        }
    }
    else
    {
        uint64_t rng = (options.ditherSeed != 0) ? options.ditherSeed : 0x9E3779B97F4A7C15ULL;
        for (uint32_t i = 0; i < numFrames; ++i)
        {
            if (cancelFlag != nullptr && (i & 1023u) == 0u && cancelFlag->load(std::memory_order_relaxed))
                return abortCancelled();
            const int16_t l = quantize16Tpdf(left[i], rng);
            const int16_t r = quantize16Tpdf(right[i], rng);
            out.write(reinterpret_cast<const char*>(&l), sizeof(int16_t));
            out.write(reinterpret_cast<const char*>(&r), sizeof(int16_t));
        }
    }

    if (!out.good())
    {
        res.error = "I/O error while writing WAV export";
        return res;
    }

    res.ok = true;
    res.framesWritten = static_cast<int>(numFrames);
    return res;
}

ExportResult OfflineExporter::bounceEngine(AudioEngine& engine,
                                           const ExportOptions& options,
                                           const ExportProgressCallback& onProgress,
                                           const std::atomic<bool>* cancelFlag)
{
    const int total = std::max(0, options.totalFrames) + std::max(0, options.tailFrames);
    if (total <= 0)
        return {false, "Total export frames must be positive", 0};

    std::vector<float> outL(static_cast<std::size_t>(total), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(total), 0.0f);

    const int block = std::clamp(options.blockSize, 32, kDefaultMaxBlockSize);
    int offset = 0;
    if (onProgress)
        onProgress(ExportProgress{0, total, ExportPhase::Rendering});

    while (offset < total)
    {
        if (cancelFlag != nullptr && cancelFlag->load(std::memory_order_relaxed))
            return {false, "Export cancelled", 0, true};
        const int n = std::min(block, total - offset);
        engine.processBlock(outL.data() + offset, outR.data() + offset, n);
        offset += n;
        if (onProgress)
            onProgress(ExportProgress{offset, total, ExportPhase::Rendering});
    }

    if (onProgress)
        onProgress(ExportProgress{total, total, ExportPhase::WritingWav});

    return writeStereoWav(outL, outR, options, cancelFlag);
}

} // namespace leeos
