#pragma once

#include "engine/SampleData.h"

#include <array>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace leeos
{

struct SampleLoadResult
{
    int channelIndex = 0;
    std::string path;
    std::shared_ptr<const SampleData> data;
    std::string error;

    bool ok() const noexcept
    {
        return data != nullptr && error.empty();
    }
};

struct SamplePreviewInfo
{
    static constexpr int kWaveformBins = 64;

    std::string path;
    std::string fileName;
    std::string folderPath;
    double sampleRate = 0.0;
    int bitsPerSample = 0;
    int numChannels = 0;
    int numFrames = 0;
    double durationSeconds = 0.0;
    float peakDbFs = -120.0f;
    std::array<float, kWaveformBins> waveformPeaks{};
};

struct SamplePreviewResult
{
    uint64_t requestId = 0;
    std::string path;
    SamplePreviewInfo info;
    std::shared_ptr<const SampleData> data;
    std::string error;

    bool ok() const noexcept
    {
        return data != nullptr && error.empty();
    }
};

struct AudioClipLoadResult
{
    uint32_t clipId = 0;
    std::string path;
    std::shared_ptr<const SampleData> data;
    std::array<float, SamplePreviewInfo::kWaveformBins> waveformPeaks{};
    double durationSeconds = 0.0;
    std::string error;

    bool ok() const noexcept
    {
        return data != nullptr && error.empty();
    }
};

class ISampleDecodeExecutor
{
public:
    virtual ~ISampleDecodeExecutor() = default;
    virtual void submit(std::function<void()> job) = 0;
    virtual void pump() {}
};

class ThreadPoolSampleExecutor final : public ISampleDecodeExecutor
{
public:
    ThreadPoolSampleExecutor();
    ~ThreadPoolSampleExecutor() override;

    ThreadPoolSampleExecutor(const ThreadPoolSampleExecutor&) = delete;
    ThreadPoolSampleExecutor& operator=(const ThreadPoolSampleExecutor&) = delete;

    void submit(std::function<void()> job) override;

private:
    void workerLoop();

    std::mutex mutex_;
    std::condition_variable cv_;
    std::queue<std::function<void()>> jobs_;
    bool stopping_ = false;
    std::thread worker_;
};

class ManualSampleExecutor final : public ISampleDecodeExecutor
{
public:
    void submit(std::function<void()> job) override;
    void pump() override;

private:
    std::vector<std::function<void()>> pendingJobs_;
};

class SampleLoader
{
public:
    explicit SampleLoader(std::unique_ptr<ISampleDecodeExecutor> executor = nullptr);
    ~SampleLoader() = default;

    SampleLoader(const SampleLoader&) = delete;
    SampleLoader& operator=(const SampleLoader&) = delete;

    static SampleLoadResult decodeFileSync(const std::string& path);
    static SamplePreviewInfo buildPreviewInfo(const std::string& path, const SampleData& sample);
    static SamplePreviewResult decodePreviewSync(uint64_t requestId, const std::string& path);
    static AudioClipLoadResult decodeAudioClipSync(uint32_t clipId, const std::string& path);

    void loadAsync(int channelIndex, const std::string& path);
    std::vector<SampleLoadResult> drainCompleted();
    void loadPreviewAsync(uint64_t requestId, const std::string& path);
    std::vector<SamplePreviewResult> drainCompletedPreviews();
    void loadAudioClipAsync(uint32_t clipId, const std::string& path);
    std::vector<AudioClipLoadResult> drainCompletedAudioClips();
    void pumpExecutor();

private:
    std::unique_ptr<ISampleDecodeExecutor> executor_;
    std::mutex completedMutex_;
    std::vector<SampleLoadResult> completed_;
    std::mutex previewMutex_;
    std::vector<SamplePreviewResult> completedPreviews_;
    std::mutex audioClipMutex_;
    std::vector<AudioClipLoadResult> completedAudioClips_;
};

} // namespace leeos
