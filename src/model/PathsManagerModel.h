#pragma once

#include "model/ProjectCommand.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace leeos
{

struct PluginPathEntry
{
    std::string path;
    bool isDefault = false;
    bool enabled = true;
};

enum class PathsManagerTab : uint8_t
{
    PluginPaths = 0,
    SampleRoots = 1,
    RecordingsExport = 2
};

enum class DirectoryPickPurpose : uint8_t
{
    AddSampleRoot,
    AddPluginPath,
    ScanPluginDir,
    OpenBrowserDir,
    SetRecordingsDir,
    SetExportDir
};

inline const char* directoryPickPurposeLabel(DirectoryPickPurpose p) noexcept
{
    switch (p)
    {
    case DirectoryPickPurpose::AddSampleRoot:    return "Add Sample Root";
    case DirectoryPickPurpose::AddPluginPath:    return "Add Plugin Path";
    case DirectoryPickPurpose::ScanPluginDir:    return "Scan Plugin Dir";
    case DirectoryPickPurpose::OpenBrowserDir:   return "Open in Browser";
    case DirectoryPickPurpose::SetRecordingsDir: return "Set Recordings Dir";
    case DirectoryPickPurpose::SetExportDir:     return "Set Export Dir";
    }
    return "Select Directory";
}

struct PathsActionResult
{
    bool ok = false;
    std::string message;
};

struct PathsManagerKeyResult
{
    bool handled = false;
    bool closeModal = false;
    bool stateChanged = false;
    std::optional<DirectoryPickPurpose> openDirectoryPicker;
    bool scanAllEnabled = false;
    std::string scanSinglePath;
    bool openBrowserAtRoot = false;
    std::string browserRootPath;
    bool reindexSamples = false;
    bool clearBlacklist = false;
    std::string statusMessage;
    bool isError = false;
};

class PathsManagerModel
{
public:
    PathsManagerModel(std::filesystem::path pathsJsonPath = {},
                      std::filesystem::path legacyBrowserRootsPath = {},
                      std::vector<std::string> defaultPluginPaths = {});

    void configure(std::filesystem::path pathsJsonPath,
                   std::filesystem::path legacyBrowserRootsPath = {},
                   std::vector<std::string> defaultPluginPaths = {});

    void setPathsFilePath(std::filesystem::path pathsJsonPath,
                          std::filesystem::path legacyBrowserRootsPath = {});

    void setDefaultPluginPaths(std::vector<std::string> defaultPluginPaths);

    bool loadFromDisk();
    bool saveToDisk() const;

    // Plugin paths
    const std::vector<PluginPathEntry>& pluginPaths() const noexcept { return pluginPaths_; }
    std::vector<std::string> enabledPluginPaths() const;
    PathsActionResult addPluginPath(std::string_view rawPath);
    PathsActionResult removePluginPath(int index);
    PathsActionResult togglePluginPath(int index);

    // Sample roots
    const std::vector<std::string>& sampleRoots() const noexcept { return sampleRoots_; }
    PathsActionResult addSampleRoot(std::string_view rawPath);
    PathsActionResult removeSampleRoot(int index);
    void setSampleRoots(std::vector<std::string> roots, bool persist = true);

    // Recordings & Export directories
    const std::string& recordingsDir() const noexcept { return recordingsDir_; }
    const std::string& exportDir() const noexcept { return exportDir_; }
    PathsActionResult setRecordingsDir(std::string_view rawPath);
    PathsActionResult setExportDir(std::string_view rawPath);

    std::filesystem::path resolvedRecordingsDir(const std::string& currentProjectPath) const;
    std::filesystem::path resolvedExportDir(const std::string& currentProjectPath,
                                            const std::string& browserDir) const;

    // Paths JSON location
    const std::filesystem::path& pathsJsonPath() const noexcept { return pathsJsonPath_; }
    const std::filesystem::path& legacyBrowserRootsPath() const noexcept { return legacyBrowserRootsPath_; }

    // 3-tab modal navigation state
    PathsManagerTab activeTab() const noexcept { return activeTab_; }
    void setActiveTab(PathsManagerTab tab) noexcept;
    int selectedRow() const noexcept { return selectedRow_; }
    void setSelectedRow(int row) noexcept;
    int scrollOffset() const noexcept { return scrollOffset_; }
    void setScrollOffset(int offset) noexcept { scrollOffset_ = offset < 0 ? 0 : offset; }
    bool showingBlacklist() const noexcept { return showingBlacklist_; }
    void setShowingBlacklist(bool show) noexcept;
    int rowCountForTab(PathsManagerTab tab, int blacklistCount = 0) const noexcept;
    void ensureVisible(int visibleRows, int blacklistCount = 0) noexcept;
    void scrollBy(int deltaRows, int visibleRows, int blacklistCount = 0) noexcept;

    PathsManagerKeyResult handleKey(const KeyInput& key, int blacklistCount = 0);

    static std::string normalizePath(std::string_view rawPath);

private:
    void rebuildMergedDefaults(const std::vector<PluginPathEntry>& loadedEntries);
    bool importLegacyBrowserRoots(const std::filesystem::path& legacyPath);

    std::filesystem::path pathsJsonPath_;
    std::filesystem::path legacyBrowserRootsPath_;
    std::vector<std::string> defaultPluginPaths_;

    std::vector<PluginPathEntry> pluginPaths_;
    std::vector<std::string> sampleRoots_;
    std::string recordingsDir_;
    std::string exportDir_;

    PathsManagerTab activeTab_ = PathsManagerTab::PluginPaths;
    int selectedRow_ = 0;
    int scrollOffset_ = 0;
    bool showingBlacklist_ = false;
};

} // namespace leeos
