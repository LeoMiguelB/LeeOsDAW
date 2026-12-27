#include "engine/SampleLoader.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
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

void SampleLoader::pumpExecutor()
{
    executor_->pump();
}

} // namespace leeos
