#pragma once

#include "engine/PluginNode.h"
#include "engine/PluginSandboxManager.h"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace leeos
{

struct ScanProbeResult
{
    bool ok = false;
    bool crashed = false;
    std::vector<PluginDescriptor> plugins;
    std::string error;
};

class IPluginScannerProcess
{
public:
    virtual ~IPluginScannerProcess() = default;
    virtual ScanProbeResult probe(const std::string& pluginPath,
                                  PluginFormat format,
                                  int timeoutMs = 10000) = 0;
};

class SubprocessPluginScanner final : public IPluginScannerProcess
{
public:
    explicit SubprocessPluginScanner(std::string scannerExecutablePath = {});

    ScanProbeResult probe(const std::string& pluginPath,
                          PluginFormat format,
                          int timeoutMs = 10000) override;

private:
    std::string scannerExecutablePath_;
};

class MockPluginScanner final : public IPluginScannerProcess
{
public:
    void setProbeResult(std::string path, ScanProbeResult result);
    int probeCallCount() const noexcept { return probeCalls_; }
    void resetCallCount() noexcept { probeCalls_ = 0; }

    ScanProbeResult probe(const std::string& pluginPath,
                          PluginFormat format,
                          int timeoutMs = 10000) override;

private:
    std::map<std::string, ScanProbeResult> scripted_;
    int probeCalls_ = 0;
};

class PluginCatalog
{
public:
    PluginCatalog(std::filesystem::path cachePath = {},
                  std::filesystem::path blacklistPath = {},
                  std::unique_ptr<IPluginScannerProcess> scanner = nullptr);

    void registerBuiltIn(PluginDescriptor desc, int testLatencySamples = 0);

    int scanDirectory(const std::filesystem::path& dir);
    ScanProbeResult probeSingle(const std::string& path, PluginFormat format);

    bool isBlacklisted(const std::string& path) const;
    const std::set<std::string>& blacklist() const noexcept { return blacklist_; }
    void clearBlacklist();
    bool removeFromBlacklist(const std::string& path);
    const std::vector<PluginDescriptor>& plugins() const noexcept { return plugins_; }

    std::optional<PluginDescriptor> findByQuery(
        std::string_view query,
        std::optional<bool> requireInstrument = std::nullopt) const;

    void setSandboxManager(PluginSandboxManager* mgr) noexcept { sandboxManager_ = mgr; }
    PluginSandboxManager* sandboxManager() const noexcept { return sandboxManager_; }

    PluginLoadResult instantiate(const PluginDescriptor& desc,
                                 double sampleRate,
                                 int maxBlockSize) const;
    PluginLoadResult instantiateInProcess(const PluginDescriptor& desc,
                                          double sampleRate,
                                          int maxBlockSize) const;

    bool loadCacheFromDisk();
    bool saveCacheToDisk() const;

    static std::vector<std::filesystem::path> defaultLinuxSearchPaths();

private:
    static PluginFormat parseFormatString(std::string_view s) noexcept;

    std::filesystem::path cachePath_;
    std::filesystem::path blacklistPath_;
    std::unique_ptr<IPluginScannerProcess> scanner_;

    std::vector<PluginDescriptor> plugins_;
    std::set<std::string> blacklist_;
    std::map<std::string, int> testLatencies_;
    PluginSandboxManager* sandboxManager_ = nullptr;
};

} // namespace leeos
