#include "engine/SampleLoader.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <utility>

namespace leeos
{

ThreadPoolSampleExecutor::ThreadPoolSampleExecutor()
    : worker_(&ThreadPoolSampleExecutor::workerLoop, this)
{
}

ThreadPoolSampleExecutor::~ThreadPoolSampleExecutor()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable())
        worker_.join();
}

void ThreadPoolSampleExecutor::submit(std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push(std::move(job));
    }
    cv_.notify_one();
}

void ThreadPoolSampleExecutor::workerLoop()
{
    while (true)
    {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return stopping_ || !jobs_.empty(); });
            if (stopping_ && jobs_.empty())
                return;
            job = std::move(jobs_.front());
            jobs_.pop();
        }
        if (job)
            job();
    }
}

void ManualSampleExecutor::submit(std::function<void()> job)
{
    pendingJobs_.push_back(std::move(job));
}

void ManualSampleExecutor::pump()
{
    auto jobs = std::move(pendingJobs_);
    pendingJobs_.clear();
    for (auto& job : jobs)
    {
        if (job)
            job();
    }
}

SampleLoader::SampleLoader(std::unique_ptr<ISampleDecodeExecutor> executor)
    : executor_(executor ? std::move(executor) : std::make_unique<ThreadPoolSampleExecutor>())
{
}

SampleLoadResult SampleLoader::decodeFileSync(const std::string& path)
{
    SampleLoadResult result;
    result.path = path;

    if (path.empty())
    {
        result.error = "Sample path is empty.";
        return result;
    }

    const juce::File file(path);
    if (!file.existsAsFile())
    {
        result.error = "Sample file not found: " + path;
        return result;
    }

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr)
    {
        result.error = "Unsupported or unreadable audio file: " + path;
        return result;
    }

    if (reader->lengthInSamples <= 0 || reader->numChannels == 0)
    {
        result.error = "Audio file contains no audio frames: " + path;
        return result;
    }

    const int numFrames = static_cast<int>(reader->lengthInSamples);
    const int numChannels = static_cast<int>(reader->numChannels);

    juce::AudioBuffer<float> tempBuffer(numChannels, numFrames);
    if (!reader->read(&tempBuffer, 0, numFrames, 0, true, numChannels > 1))
    {
        result.error = "Failed to decode audio frames from: " + path;
        return result;
    }

    auto sample = std::make_shared<SampleData>();
    sample->sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 48000.0;
    sample->bitsPerSample = static_cast<int>(reader->bitsPerSample);
    sample->numChannels = numChannels;
    sample->numFrames = numFrames;
    sample->left.resize(static_cast<size_t>(numFrames));
    sample->right.resize(static_cast<size_t>(numFrames));

    const float* srcL = tempBuffer.getReadPointer(0);
    const float* srcR = (numChannels > 1) ? tempBuffer.getReadPointer(1) : srcL;

    std::copy_n(srcL, numFrames, sample->left.data());
    std::copy_n(srcR, numFrames, sample->right.data());

    result.data = std::move(sample);
    return result;
}

void SampleLoader::loadAsync(int channelIndex, const std::string& path)
{
    executor_->submit([this, channelIndex, path]() {
        SampleLoadResult res = decodeFileSync(path);
        res.channelIndex = channelIndex;

        std::lock_guard<std::mutex> lock(completedMutex_);
        completed_.push_back(std::move(res));
    });
}

std::vector<SampleLoadResult> SampleLoader::drainCompleted()
{
    std::lock_guard<std::mutex> lock(completedMutex_);
    auto out = std::move(completed_);
    completed_.clear();
    return out;
}

SamplePreviewInfo SampleLoader::buildPreviewInfo(const std::string& path, const SampleData& sample)
{
    SamplePreviewInfo info;
    info.path = path;
    const std::filesystem::path fsPath(path);
    info.fileName = fsPath.filename().string();
    info.folderPath = fsPath.parent_path().string();
    info.sampleRate = sample.sampleRate;
    info.bitsPerSample = sample.bitsPerSample;
    info.numChannels = sample.numChannels;
    info.numFrames = sample.numFrames;
    info.durationSeconds = (sample.sampleRate > 0.0)
        ? (static_cast<double>(sample.numFrames) / sample.sampleRate)
        : 0.0;

    float maxAbs = 0.0f;
    const int frames = sample.numFrames;
    const bool hasRight = !sample.right.empty() && static_cast<int>(sample.right.size()) >= frames;
    if (frames > 0 && static_cast<int>(sample.left.size()) >= frames)
    {
        for (int b = 0; b < SamplePreviewInfo::kWaveformBins; ++b)
        {
            const int start = static_cast<int>((static_cast<int64_t>(b) * frames) / SamplePreviewInfo::kWaveformBins);
            const int end = std::max(
                start + 1,
                static_cast<int>((static_cast<int64_t>(b + 1) * frames) / SamplePreviewInfo::kWaveformBins));
            const int clampedEnd = std::min(end, frames);
            float binPeak = 0.0f;
            for (int f = start; f < clampedEnd; ++f)
            {
                const float l = std::fabs(sample.left[static_cast<std::size_t>(f)]);
                const float r = hasRight ? std::fabs(sample.right[static_cast<std::size_t>(f)]) : l;
                binPeak = std::max(binPeak, std::max(l, r));
            }
            info.waveformPeaks[static_cast<std::size_t>(b)] = binPeak;
            maxAbs = std::max(maxAbs, binPeak);
        }
    }

    info.peakDbFs = (maxAbs > 1e-6f) ? (20.0f * std::log10(maxAbs)) : -120.0f;
    if (maxAbs > 1e-6f)
    {
        const float inv = 1.0f / maxAbs;
        for (float& bin : info.waveformPeaks)
            bin = std::clamp(bin * inv, 0.0f, 1.0f);
    }
    return info;
}

SamplePreviewResult SampleLoader::decodePreviewSync(uint64_t requestId, const std::string& path)
{
    SamplePreviewResult out;
    out.requestId = requestId;
    out.path = path;

    SampleLoadResult loaded = decodeFileSync(path);
    if (!loaded.ok())
    {
        out.error = std::move(loaded.error);
        return out;
    }

    out.info = buildPreviewInfo(path, *loaded.data);
    out.data = std::move(loaded.data);
    return out;
}

void SampleLoader::loadPreviewAsync(uint64_t requestId, const std::string& path)
{
    executor_->submit([this, requestId, path]() {
        SamplePreviewResult res = decodePreviewSync(requestId, path);
        std::lock_guard<std::mutex> lock(previewMutex_);
        completedPreviews_.push_back(std::move(res));
    });
}

std::vector<SamplePreviewResult> SampleLoader::drainCompletedPreviews()
{
    std::lock_guard<std::mutex> lock(previewMutex_);
    auto out = std::move(completedPreviews_);
    completedPreviews_.clear();
    return out;
}

AudioClipLoadResult SampleLoader::decodeAudioClipSync(uint32_t clipId, const std::string& path)
{
    AudioClipLoadResult out;
    out.clipId = clipId;
    out.path = path;

    SampleLoadResult loaded = decodeFileSync(path);
    if (!loaded.ok())
    {
        out.error = std::move(loaded.error);
        return out;
    }

    const SamplePreviewInfo info = buildPreviewInfo(path, *loaded.data);
    out.waveformPeaks = info.waveformPeaks;
    out.durationSeconds = info.durationSeconds;
    out.data = std::move(loaded.data);
    return out;
}

void SampleLoader::loadAudioClipAsync(uint32_t clipId, const std::string& path)
{
    executor_->submit([this, clipId, path]() {
        AudioClipLoadResult res = decodeAudioClipSync(clipId, path);
        std::lock_guard<std::mutex> lock(audioClipMutex_);
        completedAudioClips_.push_back(std::move(res));
    });
}

std::vector<AudioClipLoadResult> SampleLoader::drainCompletedAudioClips()
{
    std::lock_guard<std::mutex> lock(audioClipMutex_);
    auto out = std::move(completedAudioClips_);
    completedAudioClips_.clear();
    return out;
}

void SampleLoader::pumpExecutor()
{
    executor_->pump();
}

} // namespace leeos
