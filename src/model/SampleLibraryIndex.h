#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace leeos
{

bool isSupportedAudioExtension(std::string_view ext) noexcept;

struct IndexedSample
{
    std::string fullPath;
    std::string fileName;
    std::string relativePath;
    std::string extUpper;
    int rootIndex = 0; // 1-based matching [1..9] root scope chips
};

class ISampleIndexExecutor
{
public:
    virtual ~ISampleIndexExecutor() = default;
    virtual void submit(std::function<void()> job) = 0;
    virtual void pump() {}
};

class ThreadSampleIndexExecutor final : public ISampleIndexExecutor
{
public:
    ThreadSampleIndexExecutor();
    ~ThreadSampleIndexExecutor() override;

    ThreadSampleIndexExecutor(const ThreadSampleIndexExecutor&) = delete;
    ThreadSampleIndexExecutor& operator=(const ThreadSampleIndexExecutor&) = delete;

    void submit(std::function<void()> job) override;

private:
    void workerLoop();

    std::mutex mutex_;
    std::condition_variable cv_;
    std::queue<std::function<void()>> jobs_;
    bool stopping_ = false;
    std::thread worker_;
};

class ManualSampleIndexExecutor final : public ISampleIndexExecutor
{
public:
    void submit(std::function<void()> job) override;
    void pump() override;

private:
    std::vector<std::function<void()>> pendingJobs_;
};

class SampleLibraryIndex
{
public:
    static constexpr std::size_t kMaxIndexedSamples = 20000;

    explicit SampleLibraryIndex(std::unique_ptr<ISampleIndexExecutor> executor = nullptr);
    ~SampleLibraryIndex() = default;

    SampleLibraryIndex(const SampleLibraryIndex&) = delete;
    SampleLibraryIndex& operator=(const SampleLibraryIndex&) = delete;

    static std::vector<IndexedSample> scanRootsSync(const std::vector<std::string>& roots,
                                                    std::size_t maxSamples = kMaxIndexedSamples);

    void rebuildAsync(const std::vector<std::string>& roots);
    bool pollCompleted();
    void pumpExecutor();

    std::vector<IndexedSample> snapshot() const;
    std::size_t indexedCount() const noexcept { return indexedCount_.load(std::memory_order_acquire); }
    bool isScanning() const noexcept { return scanning_.load(std::memory_order_acquire); }

private:
    std::unique_ptr<ISampleIndexExecutor> executor_;
    std::atomic<uint64_t> latestGen_{0};
    std::atomic<std::size_t> indexedCount_{0};
    std::atomic<bool> scanning_{false};

    mutable std::mutex snapshotMutex_;
    std::vector<IndexedSample> snapshot_;

    std::mutex pendingMutex_;
    bool hasPending_ = false;
    uint64_t pendingGen_ = 0;
    std::vector<IndexedSample> pendingResults_;
};

} // namespace leeos
