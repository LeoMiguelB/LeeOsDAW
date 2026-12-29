#include "model/SampleLibraryIndex.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <unordered_set>

namespace leeos
{
namespace
{

std::string toLowerAscii(std::string_view sv)
{
    std::string out(sv);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string extBadgeUpper(std::string_view ext)
{
    if (!ext.empty() && ext.front() == '.')
        ext.remove_prefix(1);
    std::string out(ext);
    for (char& c : out)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

bool isHiddenName(std::string_view name) noexcept
{
    return !name.empty() && name.front() == '.';
}

} // namespace

bool isSupportedAudioExtension(std::string_view ext) noexcept
{
    if (ext.empty() || ext.size() > 8)
        return false;
    char buf[8]{};
    for (std::size_t i = 0; i < ext.size(); ++i)
        buf[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(ext[i])));
    const std::string_view lower(buf, ext.size());
    return lower == ".wav" || lower == ".flac" || lower == ".aiff" || lower == ".aif" || lower == ".ogg";
}

ThreadSampleIndexExecutor::ThreadSampleIndexExecutor()
    : worker_(&ThreadSampleIndexExecutor::workerLoop, this)
{
}

ThreadSampleIndexExecutor::~ThreadSampleIndexExecutor()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable())
        worker_.join();
}

void ThreadSampleIndexExecutor::submit(std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.push(std::move(job));
    }
    cv_.notify_one();
}

void ThreadSampleIndexExecutor::workerLoop()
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

void ManualSampleIndexExecutor::submit(std::function<void()> job)
{
    pendingJobs_.push_back(std::move(job));
}

void ManualSampleIndexExecutor::pump()
{
    auto jobs = std::move(pendingJobs_);
    pendingJobs_.clear();
    for (auto& job : jobs)
    {
        if (job)
            job();
    }
}

SampleLibraryIndex::SampleLibraryIndex(std::unique_ptr<ISampleIndexExecutor> executor)
    : executor_(executor ? std::move(executor) : std::make_unique<ThreadSampleIndexExecutor>())
{
}

std::vector<IndexedSample> SampleLibraryIndex::scanRootsSync(const std::vector<std::string>& roots,
                                                             std::size_t maxSamples)
{
    namespace fs = std::filesystem;

    std::vector<IndexedSample> out;
    std::unordered_set<std::string> visitedDirs;
    std::unordered_set<std::string> seenFiles;

    for (std::size_t rIdx = 0; rIdx < roots.size() && out.size() < maxSamples; ++rIdx)
    {
        const fs::path rootPath(roots[rIdx]);
        std::error_code ec;
        if (roots[rIdx].empty() || !fs::is_directory(rootPath, ec))
            continue;

        const fs::path canonicalRoot = fs::canonical(rootPath, ec);
        if (ec)
            continue;

        std::vector<fs::path> stack;
        stack.push_back(canonicalRoot);
        visitedDirs.insert(canonicalRoot.string());

        while (!stack.empty() && out.size() < maxSamples)
        {
            const fs::path current = std::move(stack.back());
            stack.pop_back();

            fs::directory_iterator it(current, fs::directory_options::skip_permission_denied, ec);
            if (ec)
            {
                ec.clear();
                continue;
            }

            const fs::directory_iterator end;
            for (; it != end && out.size() < maxSamples; it.increment(ec))
            {
                if (ec)
                {
                    ec.clear();
                    break;
                }

                const fs::path entryPath = it->path();
                const std::string fname = entryPath.filename().string();
                if (isHiddenName(fname))
                    continue;

                std::error_code statusEc;
                const fs::file_status st = fs::status(entryPath, statusEc);
                if (statusEc)
                    continue;

                if (fs::is_directory(st))
                {
                    const fs::path canonChild = fs::canonical(entryPath, statusEc);
                    if (statusEc)
                        continue;
                    if (visitedDirs.insert(canonChild.string()).second)
                        stack.push_back(canonChild);
                }
                else if (fs::is_regular_file(st))
                {
                    const std::string ext = entryPath.extension().string();
                    if (!isSupportedAudioExtension(ext))
                        continue;

                    const fs::path canonFile = fs::canonical(entryPath, statusEc);
                    const std::string fullStr = statusEc ? entryPath.string() : canonFile.string();
                    if (!seenFiles.insert(fullStr).second)
                        continue;

                    std::error_code relEc;
                    const fs::path rel = fs::relative(entryPath, canonicalRoot, relEc);
                    const std::string relStr = relEc ? fname : rel.generic_string();

                    out.push_back(IndexedSample{
                        fullStr,
                        fname,
                        relStr,
                        extBadgeUpper(ext),
                        static_cast<int>(rIdx + 1)});
                }
            }
        }
    }

    std::sort(out.begin(), out.end(), [](const IndexedSample& a, const IndexedSample& b) {
        const std::string aName = toLowerAscii(a.fileName);
        const std::string bName = toLowerAscii(b.fileName);
        if (aName != bName)
            return aName < bName;
        return a.relativePath < b.relativePath;
    });

    return out;
}

void SampleLibraryIndex::rebuildAsync(const std::vector<std::string>& roots)
{
    const uint64_t gen = latestGen_.fetch_add(1, std::memory_order_acq_rel) + 1;
    scanning_.store(true, std::memory_order_release);

    executor_->submit([this, gen, roots]() {
        if (gen != latestGen_.load(std::memory_order_acquire))
            return;
        auto results = scanRootsSync(roots, kMaxIndexedSamples);
        if (gen != latestGen_.load(std::memory_order_acquire))
            return;
        std::lock_guard<std::mutex> lock(pendingMutex_);
        pendingGen_ = gen;
        pendingResults_ = std::move(results);
        hasPending_ = true;
    });
}

bool SampleLibraryIndex::pollCompleted()
{
    std::vector<IndexedSample> next;
    uint64_t gen = 0;
    {
        std::lock_guard<std::mutex> lock(pendingMutex_);
        if (!hasPending_)
            return false;
        gen = pendingGen_;
        next = std::move(pendingResults_);
        pendingResults_.clear();
        hasPending_ = false;
    }

    if (gen == latestGen_.load(std::memory_order_acquire))
    {
        {
            std::lock_guard<std::mutex> lock(snapshotMutex_);
            indexedCount_.store(next.size(), std::memory_order_release);
            snapshot_ = std::move(next);
        }
        scanning_.store(false, std::memory_order_release);
        return true;
    }
    return false;
}

void SampleLibraryIndex::pumpExecutor()
{
    executor_->pump();
}

std::vector<IndexedSample> SampleLibraryIndex::snapshot() const
{
    std::lock_guard<std::mutex> lock(snapshotMutex_);
    return snapshot_;
}

} // namespace leeos
