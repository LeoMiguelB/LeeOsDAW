#include "model/AutoSaveController.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>

namespace leeos
{
namespace
{

int64_t defaultMonotonicSeconds() noexcept
{
    using namespace std::chrono;
    return duration_cast<seconds>(steady_clock::now().time_since_epoch()).count();
}

int64_t fileTimeToEpochSeconds(const std::filesystem::file_time_type& ft)
{
    using namespace std::chrono;
    const auto sysNow = system_clock::now();
    const auto fileNow = std::filesystem::file_time_type::clock::now();
    const auto sysTime = time_point_cast<system_clock::duration>(ft - fileNow + sysNow);
    return duration_cast<seconds>(sysTime.time_since_epoch()).count();
}

bool isAutosaveExtension(const std::filesystem::path& p)
{
    return p.extension() == ".leeos";
}

} // namespace

AutoSaveController::AutoSaveController(std::filesystem::path configJsonPath,
                                       std::filesystem::path autosavesDir,
                                       ClockNowFn clockNow)
    : configJsonPath_(std::move(configJsonPath))
    , autosavesDir_(std::move(autosavesDir))
    , clockNow_(std::move(clockNow))
{
    if (!configJsonPath_.empty())
        loadConfigFromDisk();
}

void AutoSaveController::configure(std::filesystem::path configJsonPath,
                                   std::filesystem::path autosavesDir)
{
    configJsonPath_ = std::move(configJsonPath);
    autosavesDir_ = std::move(autosavesDir);
    config_ = AutoSaveConfig{};
    if (!configJsonPath_.empty())
        loadConfigFromDisk();
    resetTimer();
}

void AutoSaveController::setClockForTest(ClockNowFn clockNow)
{
    clockNow_ = std::move(clockNow);
    resetTimer();
}

int64_t AutoSaveController::nowSeconds() const noexcept
{
    if (clockNow_)
        return clockNow_();
    return defaultMonotonicSeconds();
}

bool AutoSaveController::loadConfigFromDisk()
{
    config_ = AutoSaveConfig{};
    if (configJsonPath_.empty())
        return false;

    std::error_code ec;
    if (!std::filesystem::exists(configJsonPath_, ec) || ec)
        return false;

    std::ifstream ifs(configJsonPath_);
    if (!ifs.is_open())
        return false;

    const std::string content((std::istreambuf_iterator<char>(ifs)),
                              std::istreambuf_iterator<char>());
    const juce::var parsed = juce::JSON::parse(juce::String(content));
    auto* obj = parsed.getDynamicObject();
    if (obj == nullptr)
        return false;

    if (obj->hasProperty("enabled"))
        config_.enabled = static_cast<bool>(obj->getProperty("enabled"));

    if (obj->hasProperty("intervalSeconds"))
    {
        const int sec = static_cast<int>(obj->getProperty("intervalSeconds"));
        config_.intervalSeconds = std::clamp(sec, kMinIntervalSeconds, kMaxIntervalSeconds);
    }

    if (obj->hasProperty("maxSnapshots"))
    {
        const int maxSnaps = static_cast<int>(obj->getProperty("maxSnapshots"));
        config_.maxSnapshots = std::clamp(maxSnaps, kMinMaxSnapshots, kMaxMaxSnapshots);
    }

    return true;
}

bool AutoSaveController::saveConfigToDisk() const
{
    if (configJsonPath_.empty())
        return false;

    std::error_code ec;
    if (configJsonPath_.has_parent_path())
        std::filesystem::create_directories(configJsonPath_.parent_path(), ec);

    auto* root = new juce::DynamicObject();
    root->setProperty("version", 1);
    root->setProperty("enabled", config_.enabled);
    root->setProperty("intervalSeconds", config_.intervalSeconds);
    root->setProperty("maxSnapshots", config_.maxSnapshots);

    const juce::String json = juce::JSON::toString(juce::var(root), /*allOnOneLine=*/false);
    juce::File file(configJsonPath_.string());
    return file.replaceWithText(json);
}

bool AutoSaveController::setEnabled(bool enabled, bool persist)
{
    config_.enabled = enabled;
    resetTimer();
    return persist ? saveConfigToDisk() : true;
}

bool AutoSaveController::setIntervalSeconds(int seconds, bool persist)
{
    config_.intervalSeconds = std::clamp(seconds, kMinIntervalSeconds, kMaxIntervalSeconds);
    resetTimer();
    return persist ? saveConfigToDisk() : true;
}

bool AutoSaveController::setMaxSnapshots(int maxSnapshots, bool persist)
{
    config_.maxSnapshots = std::clamp(maxSnapshots, kMinMaxSnapshots, kMaxMaxSnapshots);
    return persist ? saveConfigToDisk() : true;
}

AutoSaveTickResult AutoSaveController::evaluateTick(bool isDirty, bool isBusy) noexcept
{
    if (!config_.enabled)
        return AutoSaveTickResult::Disabled;

    if (isBusy)
        return AutoSaveTickResult::DeferredBusy;

    const int64_t now = nowSeconds();
    if (!isDirty)
    {
        lastCheckBaselineSeconds_ = now;
        timerInitialized_ = true;
        return AutoSaveTickResult::Clean;
    }

    if (!timerInitialized_)
    {
        lastCheckBaselineSeconds_ = now;
        timerInitialized_ = true;
        return AutoSaveTickResult::NotDue;
    }

    if (now - lastCheckBaselineSeconds_ >= static_cast<int64_t>(config_.intervalSeconds))
        return AutoSaveTickResult::Due;

    return AutoSaveTickResult::NotDue;
}

void AutoSaveController::markSnapshotWritten() noexcept
{
    lastCheckBaselineSeconds_ = nowSeconds();
    timerInitialized_ = true;
}

void AutoSaveController::resetTimer() noexcept
{
    lastCheckBaselineSeconds_ = nowSeconds();
    timerInitialized_ = true;
}

std::string AutoSaveController::sanitizeProjectStem(const std::string& currentProjectPath)
{
    if (currentProjectPath.empty())
        return "untitled";

    const std::filesystem::path p(currentProjectPath);
    std::string raw = p.stem().string();
    // Schema v3 stores saved projects as "<projectFolder>/project.leeos";
    // use the parent folder name so rolling snapshots stay distinguishable.
    if ((raw.empty() || raw == "project") && p.has_parent_path())
    {
        const std::string parentName = p.parent_path().filename().string();
        if (!parentName.empty())
            raw = parentName;
    }

    if (raw.empty())
        return "untitled";

    std::string out;
    out.reserve(raw.size());
    for (unsigned char ch : raw)
    {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
            || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')
        {
            out.push_back(static_cast<char>(ch));
        }
        else if (ch == ' ' || ch == '.')
        {
            out.push_back('_');
        }
    }

    return out.empty() ? "untitled" : out;
}

std::string AutoSaveController::formatUtcTimestamp(int64_t wallEpochSeconds)
{
    std::time_t tt = static_cast<std::time_t>(wallEpochSeconds);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &tt);
#else
    gmtime_r(&tt, &utc);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d%02d%02d-%02d%02d%02d",
                  utc.tm_year + 1900,
                  utc.tm_mon + 1,
                  utc.tm_mday,
                  utc.tm_hour,
                  utc.tm_min,
                  utc.tm_sec);
    return std::string(buf);
}

std::filesystem::path AutoSaveController::makeSnapshotPath(const std::string& currentProjectPath,
                                                           int64_t wallEpochSeconds) const
{
    const std::string stem = sanitizeProjectStem(currentProjectPath);
    const std::string ts = formatUtcTimestamp(wallEpochSeconds);
    const std::string base = stem + "-" + ts;

    std::filesystem::path candidate = autosavesDir_ / (base + ".leeos");
    std::error_code ec;
    int suffix = 2;
    while (std::filesystem::exists(candidate, ec) && !ec)
    {
        candidate = autosavesDir_ / (base + "-" + std::to_string(suffix++) + ".leeos");
    }
    return candidate;
}

std::vector<AutoSaveEntry> AutoSaveController::listSnapshots() const
{
    struct IndexedEntry
    {
        AutoSaveEntry entry;
        std::filesystem::file_time_type rawTime{};
        bool hasTime = false;
    };

    std::vector<IndexedEntry> entries;
    if (autosavesDir_.empty())
        return {};

    std::error_code ec;
    if (!std::filesystem::exists(autosavesDir_, ec) || ec)
        return {};

    for (const auto& entry : std::filesystem::directory_iterator(autosavesDir_, ec))
    {
        if (ec)
            break;
        std::error_code itemEc;
        if (!entry.is_regular_file(itemEc) || itemEc)
            continue;
        if (!isAutosaveExtension(entry.path()))
            continue;

        IndexedEntry indexed;
        indexed.entry.path = entry.path();
        indexed.entry.filename = entry.path().filename().string();
        std::error_code timeEc;
        const auto ft = entry.last_write_time(timeEc);
        if (!timeEc)
        {
            indexed.rawTime = ft;
            indexed.hasTime = true;
            indexed.entry.mtimeEpochSeconds = fileTimeToEpochSeconds(ft);
        }
        std::error_code sizeEc;
        indexed.entry.sizeBytes = entry.file_size(sizeEc);
        if (sizeEc)
            indexed.entry.sizeBytes = 0;
        entries.push_back(std::move(indexed));
    }

    // Newest first using full filesystem timestamp precision (tie-break by filename descending).
    std::sort(entries.begin(), entries.end(), [](const IndexedEntry& a, const IndexedEntry& b) {
        if (a.hasTime != b.hasTime)
            return a.hasTime;
        if (a.hasTime && a.rawTime != b.rawTime)
            return a.rawTime > b.rawTime;
        return a.entry.filename > b.entry.filename;
    });

    std::vector<AutoSaveEntry> result;
    result.reserve(entries.size());
    for (auto& indexed : entries)
        result.push_back(std::move(indexed.entry));
    return result;
}

int AutoSaveController::pruneOldSnapshots() const
{
    auto entries = listSnapshots();
    const int cap = std::clamp(config_.maxSnapshots, kMinMaxSnapshots, kMaxMaxSnapshots);
    if (static_cast<int>(entries.size()) <= cap)
        return 0;

    // entries is newest-first; remove from the tail (oldest first).
    int removed = 0;
    for (size_t i = static_cast<size_t>(cap); i < entries.size(); ++i)
    {
        std::error_code ec;
        if (std::filesystem::remove(entries[i].path, ec) && !ec)
            ++removed;
    }
    return removed;
}

} // namespace leeos
