#include "engine/AudioRecorder.h"

#include <chrono>
#include <cmath>
#include <filesystem>

namespace leeos
{

namespace
{

void writeWav32FloatHeader(std::ofstream& out, uint32_t sampleRate, uint32_t numFrames)
{
    const uint16_t audioFormat = 3; // IEEE float
    const uint16_t numChannels = 2;
    const uint16_t bitsPerSample = 32;
    const uint16_t blockAlign = static_cast<uint16_t>(numChannels * (bitsPerSample / 8));
    const uint32_t byteRate = sampleRate * blockAlign;
    const uint32_t dataBytes = numFrames * blockAlign;
    const uint32_t fmtSize = 16;
    const uint32_t riffSize = 4 + (8 + fmtSize) + (8 + dataBytes);

    out.seekp(0, std::ios::beg);
    out.write("RIFF", 4);
    out.write(reinterpret_cast<const char*>(&riffSize), sizeof(riffSize));
    out.write("WAVE", 4);

    out.write("fmt ", 4);
    out.write(reinterpret_cast<const char*>(&fmtSize), sizeof(fmtSize));
    out.write(reinterpret_cast<const char*>(&audioFormat), sizeof(audioFormat));
    out.write(reinterpret_cast<const char*>(&numChannels), sizeof(numChannels));
    out.write(reinterpret_cast<const char*>(&sampleRate), sizeof(sampleRate));
    out.write(reinterpret_cast<const char*>(&byteRate), sizeof(byteRate));
    out.write(reinterpret_cast<const char*>(&blockAlign), sizeof(blockAlign));
    out.write(reinterpret_cast<const char*>(&bitsPerSample), sizeof(bitsPerSample));

    out.write("data", 4);
    out.write(reinterpret_cast<const char*>(&dataBytes), sizeof(dataBytes));
}

} // namespace

AudioRecorder::~AudioRecorder()
{
    if (recording_.load(std::memory_order_acquire) || writerThread_.joinable())
        (void)stopRecording();
}

void AudioRecorder::armInsert(int insertNodeId) noexcept
{
    if (insertNodeId >= 1 && insertNodeId <= kNumMixerInserts)
        armedInsert_.store(insertNodeId, std::memory_order_relaxed);
    else
        armedInsert_.store(0, std::memory_order_relaxed);
}

bool AudioRecorder::startRecording(const std::string& outputWavPath,
                                   double sampleRate,
                                   int64_t startSongTick,
                                   bool spawnWriterThread)
{
    if (recording_.load(std::memory_order_acquire) || outputWavPath.empty())
        return false;

    const std::filesystem::path fsPath(outputWavPath);
    if (fsPath.has_parent_path())
    {
        std::error_code ec;
        std::filesystem::create_directories(fsPath.parent_path(), ec);
    }

    wavStream_.open(outputWavPath, std::ios::binary | std::ios::trunc);
    if (!wavStream_.is_open())
        return false;

    outputPath_ = outputWavPath;
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : 48000.0;
    startSongTick_ = std::max<int64_t>(0, startSongTick);
    framesWritten_ = 0;

    // Drain any stale frames before opening
    StereoSampleFrame stale;
    while (ring_.tryPop(stale)) {}

    overrunCount_.store(0, std::memory_order_relaxed);
    framesCaptured_.store(0, std::memory_order_relaxed);

    writeWav32FloatHeader(wavStream_, static_cast<uint32_t>(std::lround(sampleRate_)), 0);

    stopThread_.store(false, std::memory_order_release);
    recording_.store(true, std::memory_order_release);

    if (spawnWriterThread)
    {
        writerThread_ = std::thread([this]() { writerLoop(); });
    }
    return true;
}

CompletedRecording AudioRecorder::stopRecording()
{
    recording_.store(false, std::memory_order_release);
    stopThread_.store(true, std::memory_order_release);

    if (writerThread_.joinable())
        writerThread_.join();

    // Final flush of any remaining frames
    (void)drainToDiskOnce();
    finalizeWavHeader();

    CompletedRecording res;
    res.path = outputPath_;
    res.armedInsert = armedInsert_.load(std::memory_order_relaxed);
    res.startTick = startSongTick_;
    res.framesWritten = framesWritten_;
    res.overruns = overrunCount_.load(std::memory_order_relaxed);
    return res;
}

size_t AudioRecorder::drainToDiskOnce()
{
    if (!wavStream_.is_open())
        return 0;

    StereoSampleFrame batch[512];
    size_t totalDrained = 0;

    while (true)
    {
        size_t count = 0;
        while (count < 512 && ring_.tryPop(batch[count]))
            ++count;

        if (count == 0)
            break;

        wavStream_.write(reinterpret_cast<const char*>(batch),
                         static_cast<std::streamsize>(count * sizeof(StereoSampleFrame)));
        framesWritten_ += count;
        totalDrained += count;
    }

    return totalDrained;
}

void AudioRecorder::pushAudioInput(const float* inL, const float* inR, int numSamples) noexcept LEEOS_NONBLOCKING
{
    if (!recording_.load(std::memory_order_acquire) || numSamples <= 0 || inL == nullptr)
        return;

    const float* rPtr = (inR != nullptr) ? inR : inL;
    uint64_t dropped = 0;
    uint64_t pushed = 0;

    for (int i = 0; i < numSamples; ++i)
    {
        if (ring_.tryPush(StereoSampleFrame{inL[i], rPtr[i]}))
            ++pushed;
        else
            ++dropped;
    }

    if (pushed > 0)
        framesCaptured_.fetch_add(pushed, std::memory_order_relaxed);
    if (dropped > 0)
        overrunCount_.fetch_add(dropped, std::memory_order_relaxed);
}

void AudioRecorder::writerLoop()
{
    while (!stopThread_.load(std::memory_order_acquire))
    {
        if (drainToDiskOnce() == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void AudioRecorder::finalizeWavHeader()
{
    if (!wavStream_.is_open())
        return;

    writeWav32FloatHeader(wavStream_,
                          static_cast<uint32_t>(std::lround(sampleRate_)),
                          static_cast<uint32_t>(framesWritten_));
    wavStream_.flush();
    wavStream_.close();
}

} // namespace leeos
