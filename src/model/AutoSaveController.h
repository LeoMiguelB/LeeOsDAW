#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace leeos
{

struct AutoSaveConfig
{
    bool enabled = true;
    int intervalSeconds = 60;
    int maxSnapshots = 10;
};

struct AutoSaveEntry
{
    std::filesystem::path path;
    std::string filename;
    int64_t mtimeEpochSeconds = 0;
    uintmax_t sizeBytes = 0;
};

enum class AutoSaveTickResult : uint8_t
{
    Disabled,
    Clean,
    DeferredBusy,
    NotDue,
    Due
};

class AutoSaveController
{
public:
    using ClockNowFn = std::function<int64_t()>; // monotonic seconds

    static constexpr int kDefaultIntervalSeconds = 60;
    static constexpr int kMinIntervalSeconds = 5;
    static constexpr int kMaxIntervalSeconds = 3600;
    static constexpr int kDefaultMaxSnapshots = 10;
    static constexpr int kMinMaxSnapshots = 1;
    static constexpr int kMaxMaxSnapshots = 100;

    explicit AutoSaveController(std::filesystem::path configJsonPath = {},
                                std::filesystem::path autosavesDir = {},
                                ClockNowFn clockNow = {});

    void configure(std::filesystem::path configJsonPath,
                   std::filesystem::path autosavesDir);
    void setClockForTest(ClockNowFn clockNow);

    bool loadConfigFromDisk();
    bool saveConfigToDisk() const;

    const AutoSaveConfig& config() const noexcept { return config_; }
    const std::filesystem::path& configJsonPath() const noexcept { return configJsonPath_; }
    const std::filesystem::path& autosavesDir() const noexcept { return autosavesDir_; }

    bool setEnabled(bool enabled, bool persist = true);
    bool setIntervalSeconds(int seconds, bool persist = true);
    bool setMaxSnapshots(int maxSnapshots, bool persist = true);

    AutoSaveTickResult evaluateTick(bool isDirty, bool isBusy) noexcept;
    void markSnapshotWritten() noexcept;
    void resetTimer() noexcept;

    std::filesystem::path makeSnapshotPath(const std::string& currentProjectPath,
                                           int64_t wallEpochSeconds) const;
    int pruneOldSnapshots() const;
    std::vector<AutoSaveEntry> listSnapshots() const;

    static std::string sanitizeProjectStem(const std::string& currentProjectPath);
    static std::string formatUtcTimestamp(int64_t wallEpochSeconds);

private:
    int64_t nowSeconds() const noexcept;

    std::filesystem::path configJsonPath_;
    std::filesystem::path autosavesDir_;
    ClockNowFn clockNow_;
    AutoSaveConfig config_{};
    int64_t lastCheckBaselineSeconds_ = 0;
    bool timerInitialized_ = false;
};

} // namespace leeos
