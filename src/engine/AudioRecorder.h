#pragma once

#include "engine/EngineConstants.h"
#include "engine/SpscQueue.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>
#include <thread>
#include <type_traits>

namespace leeos
{

struct StereoSampleFrame
{
    float left = 0.0f;
    float right = 0.0f;
};

static_assert(std::is_trivially_copyable_v<StereoSampleFrame>, "StereoSampleFrame must be trivially copyable");

struct CompletedRecording
{
    std::string path;
    int armedInsert = 1;
    int64_t startTick = 0;
    uint64_t framesWritten = 0;
    uint64_t overruns = 0;
};

class AudioRecorder
{
public:
    static constexpr size_t kRingCapacity = 65536; // ~1.36s @ 48 kHz

    AudioRecorder() = default;
    ~AudioRecorder();

    AudioRecorder(const AudioRecorder&) = delete;
    AudioRecorder& operator=(const AudioRecorder&) = delete;

    // UI thread controls
    void armInsert(int insertNodeId) noexcept; // 1..16, or <=0 to disarm
    int armedInsert() const noexcept { return armedInsert_.load(std::memory_order_relaxed); }

    // Starts recording to outputWavPath. If spawnWriterThread == false, caller drives
    // disk draining deterministically via drainToDiskOnce() (ideal for unit/soak tests).
    bool startRecording(const std::string& outputWavPath,
                        double sampleRate,
                        int64_t startSongTick,
                        bool spawnWriterThread = true);

    // Stops recording, joins writer thread if active, finalizes WAV header, and returns summary.
    CompletedRecording stopRecording();

    // Deterministic drain seam (called by background writer thread OR directly in unit tests)
    size_t drainToDiskOnce();

    // Real-time audio thread capture (wait-free, zero allocations)
    void pushAudioInput(const float* inL, const float* inR, int numSamples) noexcept LEEOS_NONBLOCKING;

    bool isRecording() const noexcept { return recording_.load(std::memory_order_acquire); }
    uint64_t overrunCount() const noexcept { return overrunCount_.load(std::memory_order_relaxed); }
    uint64_t framesCaptured() const noexcept { return framesCaptured_.load(std::memory_order_relaxed); }

private:
    void writerLoop();
    void finalizeWavHeader();

    SpscQueue<StereoSampleFrame, kRingCapacity> ring_;
    std::atomic<bool> recording_{false};
    std::atomic<bool> stopThread_{false};
    std::atomic<int> armedInsert_{0};
    std::atomic<uint64_t> overrunCount_{0};
    std::atomic<uint64_t> framesCaptured_{0};

    std::string outputPath_;
    double sampleRate_ = 48000.0;
    int64_t startSongTick_ = 0;
    uint64_t framesWritten_ = 0;
    std::ofstream wavStream_;
    std::thread writerThread_;
};

} // namespace leeos
