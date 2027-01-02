#include "model/PathsManagerModel.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

namespace leeos
{
namespace
{

std::string trimWhitespace(std::string_view sv)
{
    std::size_t start = 0;
    while (start < sv.size() && (sv[start] == ' ' || sv[start] == '\t' || sv[start] == '\r' || sv[start] == '\n'))
        ++start;
    std::size_t end = sv.size();
    while (end > start && (sv[end - 1] == ' ' || sv[end - 1] == '\t' || sv[end - 1] == '\r' || sv[end - 1] == '\n'))
        --end;
    return std::string(sv.substr(start, end - start));
}

} // namespace

std::string PathsManagerModel::normalizePath(std::string_view rawPath)
{
    std::string s = trimWhitespace(rawPath);
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')))
    {
        s = s.substr(1, s.size() - 2);
    }
    if (s.empty())
        return {};

    std::filesystem::path p(s);
    p = p.lexically_normal();
    std::string out = p.string();
    while (out.size() > 1 && (out.back() == '/' || out.back() == '\\'))
        out.pop_back();
    return out;
}

PathsManagerModel::PathsManagerModel(std::filesystem::path pathsJsonPath,
                                     std::filesystem::path legacyBrowserRootsPath,
                                     std::vector<std::string> defaultPluginPaths)
    : pathsJsonPath_(std::move(pathsJsonPath))
    , legacyBrowserRootsPath_(std::move(legacyBrowserRootsPath))
    , defaultPluginPaths_(std::move(defaultPluginPaths))
{
    rebuildMergedDefaults({});
    if (!pathsJsonPath_.empty() || !legacyBrowserRootsPath_.empty())
        loadFromDisk();
}

void PathsManagerModel::configure(std::filesystem::path pathsJsonPath,
                                  std::filesystem::path legacyBrowserRootsPath,
                                  std::vector<std::string> defaultPluginPaths)
{
    pathsJsonPath_ = std::move(pathsJsonPath);
    legacyBrowserRootsPath_ = std::move(legacyBrowserRootsPath);
    defaultPluginPaths_ = std::move(defaultPluginPaths);
    pluginPaths_.clear();
    sampleRoots_.clear();
    recordingsDir_.clear();
    exportDir_.clear();
    rebuildMergedDefaults({});
    loadFromDisk();
}

void PathsManagerModel::setPathsFilePath(std::filesystem::path pathsJsonPath,
                                         std::filesystem::path legacyBrowserRootsPath)
{
    pathsJsonPath_ = std::move(pathsJsonPath);
    legacyBrowserRootsPath_ = std::move(legacyBrowserRootsPath);
}

void PathsManagerModel::setDefaultPluginPaths(std::vector<std::string> defaultPluginPaths)
{
    defaultPluginPaths_ = std::move(defaultPluginPaths);
    const auto existing = pluginPaths_;
    rebuildMergedDefaults(existing);
}

void PathsManagerModel::rebuildMergedDefaults(const std::vector<PluginPathEntry>& loadedEntries)
{
    std::unordered_map<std::string, bool> savedEnabled;
    for (const auto& entry : loadedEntries)
    {
        const std::string norm = normalizePath(entry.path);
        if (!norm.empty())
            savedEnabled[norm] = entry.enabled;
    }

    std::vector<PluginPathEntry> merged;
    std::unordered_set<std::string> seen;

    for (const auto& defRaw : defaultPluginPaths_)
    {
        const std::string norm = normalizePath(defRaw);
        if (norm.empty() || !seen.insert(norm).second)
            continue;
        bool en = true;
        if (auto it = savedEnabled.find(norm); it != savedEnabled.end())
            en = it->second;
        merged.push_back(PluginPathEntry{ norm, true, en });
    }

    for (const auto& entry : loadedEntries)
    {
        if (entry.isDefault)
            continue;
        const std::string norm = normalizePath(entry.path);
        if (norm.empty() || !seen.insert(norm).second)
            continue;
        merged.push_back(PluginPathEntry{ norm, false, entry.enabled });
    }

    pluginPaths_ = std::move(merged);
}

bool PathsManagerModel::importLegacyBrowserRoots(const std::filesystem::path& legacyPath)
{
    std::error_code ec;
    if (legacyPath.empty() || !std::filesystem::exists(legacyPath, ec))
        return false;

    std::ifstream ifs(legacyPath);
    if (!ifs.is_open())
        return false;
    const std::string content((std::istreambuf_iterator<char>(ifs)),
                              std::istreambuf_iterator<char>());
    const juce::var parsed = juce::JSON::parse(juce::String(content));
    auto* obj = parsed.getDynamicObject();
    if (obj == nullptr)
        return false;

    const auto* arr = obj->getProperty("roots").getArray();
    if (arr == nullptr)
        return false;

    std::vector<std::string> imported;
    std::unordered_set<std::string> seen;
    for (const auto& item : *arr)
    {
        const std::string norm = normalizePath(item.toString().toStdString());
        if (!norm.empty() && seen.insert(norm).second)
            imported.push_back(norm);
    }
    sampleRoots_ = std::move(imported);
    return true;
}

bool PathsManagerModel::loadFromDisk()
{
    std::error_code ec;
    if (!pathsJsonPath_.empty() && std::filesystem::exists(pathsJsonPath_, ec))
    {
        std::ifstream ifs(pathsJsonPath_);
        if (ifs.is_open())
        {
            const std::string content((std::istreambuf_iterator<char>(ifs)),
                                      std::istreambuf_iterator<char>());
            const juce::var parsed = juce::JSON::parse(juce::String(content));
            if (auto* obj = parsed.getDynamicObject())
            {
                std::vector<PluginPathEntry> loadedPluginPaths;
                if (const auto* arr = obj->getProperty("pluginPaths").getArray())
                {
                    for (const auto& item : *arr)
                    {
                        if (auto* pObj = item.getDynamicObject())
                        {
                            PluginPathEntry entry;
                            entry.path = normalizePath(pObj->getProperty("path").toString().toStdString());
                            entry.isDefault = static_cast<bool>(pObj->getProperty("isDefault"));
                            entry.enabled = pObj->hasProperty("enabled")
                                                ? static_cast<bool>(pObj->getProperty("enabled"))
                                                : true;
                            if (!entry.path.empty())
                                loadedPluginPaths.push_back(std::move(entry));
                        }
                    }
                }
                rebuildMergedDefaults(loadedPluginPaths);

                if (const auto* rootsArr = obj->getProperty("sampleRoots").getArray())
                {
                    sampleRoots_.clear();
                    std::unordered_set<std::string> seen;
                    for (const auto& item : *rootsArr)
                    {
                        const std::string norm = normalizePath(item.toString().toStdString());
                        if (!norm.empty() && seen.insert(norm).second)
                            sampleRoots_.push_back(norm);
                    }
                }

                recordingsDir_ = normalizePath(obj->getProperty("recordingsDir").toString().toStdString());
                exportDir_ = normalizePath(obj->getProperty("exportDir").toString().toStdString());
                return true;
            }
        }
    }

    // Migration path: if paths.json doesn't exist, check legacy browser_roots.json
    if (!legacyBrowserRootsPath_.empty() && importLegacyBrowserRoots(legacyBrowserRootsPath_))
    {
        rebuildMergedDefaults({});
        if (!pathsJsonPath_.empty())
            saveToDisk();
        return true;
    }

    rebuildMergedDefaults({});
    return false;
}

bool PathsManagerModel::saveToDisk() const
{
    if (pathsJsonPath_.empty())
        return false;

    if (pathsJsonPath_.has_parent_path())
    {
        std::error_code ec;
        std::filesystem::create_directories(pathsJsonPath_.parent_path(), ec);
    }

    auto* root = new juce::DynamicObject();
    root->setProperty("version", 1);

    juce::Array<juce::var> ppArr;
    for (const auto& entry : pluginPaths_)
    {
        auto* pObj = new juce::DynamicObject();
        pObj->setProperty("path", juce::String(entry.path));
        pObj->setProperty("isDefault", entry.isDefault);
        pObj->setProperty("enabled", entry.enabled);
        ppArr.add(juce::var(pObj));
    }
    root->setProperty("pluginPaths", ppArr);

    juce::Array<juce::var> srArr;
    for (const auto& r : sampleRoots_)
        srArr.add(juce::String(r));
    root->setProperty("sampleRoots", srArr);

    root->setProperty("recordingsDir", juce::String(recordingsDir_));
    root->setProperty("exportDir", juce::String(exportDir_));

    std::ofstream ofs(pathsJsonPath_, std::ios::trunc);
    if (!ofs.is_open())
        return false;
    ofs << juce::JSON::toString(juce::var(root), false).toStdString();
    return ofs.good();
}

std::vector<std::string> PathsManagerModel::enabledPluginPaths() const
{
    std::vector<std::string> out;
    for (const auto& entry : pluginPaths_)
    {
        if (entry.enabled)
            out.push_back(entry.path);
    }
    return out;
}

PathsActionResult PathsManagerModel::addPluginPath(std::string_view rawPath)
{
    const std::string norm = normalizePath(rawPath);
    if (norm.empty())
        return { false, "Plugin path cannot be empty" };

    for (auto& entry : pluginPaths_)
    {
        if (entry.path == norm)
        {
            const bool wasDisabled = !entry.enabled;
            entry.enabled = true;
            if (wasDisabled)
                saveToDisk();
            return { true, wasDisabled ? ("Enabled existing plugin path: " + norm)
                                       : ("Plugin path already listed: " + norm) };
        }
    }

    pluginPaths_.push_back(PluginPathEntry{ norm, false, true });
    saveToDisk();
    return { true, "Added plugin path: " + norm };
}

PathsActionResult PathsManagerModel::removePluginPath(int index)
{
    if (index < 0 || index >= static_cast<int>(pluginPaths_.size()))
        return { false, "Invalid plugin path index: " + std::to_string(index) };

    if (pluginPaths_[static_cast<std::size_t>(index)].isDefault)
        return { false, "Default OS paths cannot be removed; press Space to disable" };

    const std::string removed = pluginPaths_[static_cast<std::size_t>(index)].path;
    pluginPaths_.erase(pluginPaths_.begin() + index);
    if (selectedRow_ >= static_cast<int>(pluginPaths_.size()))
        selectedRow_ = std::max(0, static_cast<int>(pluginPaths_.size()) - 1);
    saveToDisk();
    return { true, "Removed plugin path: " + removed };
}

PathsActionResult PathsManagerModel::togglePluginPath(int index)
{
    if (index < 0 || index >= static_cast<int>(pluginPaths_.size()))
        return { false, "Invalid plugin path index: " + std::to_string(index) };

    auto& entry = pluginPaths_[static_cast<std::size_t>(index)];
    entry.enabled = !entry.enabled;
    saveToDisk();
    return { true, (entry.enabled ? "Enabled: " : "Disabled: ") + entry.path };
}

PathsActionResult PathsManagerModel::addSampleRoot(std::string_view rawPath)
{
    const std::string norm = normalizePath(rawPath);
    if (norm.empty())
        return { false, "Sample root cannot be empty" };

    for (const auto& existing : sampleRoots_)
    {
        if (existing == norm)
            return { true, "Sample root already exists: " + norm };
    }

    sampleRoots_.push_back(norm);
    saveToDisk();
    return { true, "Added sample root: " + norm };
}

PathsActionResult PathsManagerModel::removeSampleRoot(int index)
{
    if (index < 0 || index >= static_cast<int>(sampleRoots_.size()))
        return { false, "Invalid sample root index: " + std::to_string(index) };

    const std::string removed = sampleRoots_[static_cast<std::size_t>(index)];
    sampleRoots_.erase(sampleRoots_.begin() + index);
    if (selectedRow_ >= static_cast<int>(sampleRoots_.size()))
        selectedRow_ = std::max(0, static_cast<int>(sampleRoots_.size()) - 1);
    saveToDisk();
    return { true, "Removed sample root: " + removed };
}

void PathsManagerModel::setSampleRoots(std::vector<std::string> roots, bool persist)
{
    sampleRoots_.clear();
    std::unordered_set<std::string> seen;
    for (const auto& r : roots)
    {
        const std::string norm = normalizePath(r);
        if (!norm.empty() && seen.insert(norm).second)
            sampleRoots_.push_back(norm);
    }
    if (persist)
        saveToDisk();
}

PathsActionResult PathsManagerModel::setRecordingsDir(std::string_view rawPath)
{
    const std::string norm = normalizePath(rawPath);
    recordingsDir_ = norm;
    saveToDisk();
    return { true, norm.empty() ? "Reset Recordings dir to default"
                                : ("Set Recordings dir: " + norm) };
}

PathsActionResult PathsManagerModel::setExportDir(std::string_view rawPath)
{
    const std::string norm = normalizePath(rawPath);
    exportDir_ = norm;
    saveToDisk();
    return { true, norm.empty() ? "Reset Export dir to default"
                                : ("Set Export dir: " + norm) };
}

std::filesystem::path PathsManagerModel::resolvedRecordingsDir(const std::string& currentProjectPath) const
{
    if (!recordingsDir_.empty())
        return std::filesystem::path(recordingsDir_);
    if (!currentProjectPath.empty())
        return std::filesystem::path(currentProjectPath).parent_path() / "recordings";
    return std::filesystem::temp_directory_path() / "leeos_recordings";
}

std::filesystem::path PathsManagerModel::resolvedExportDir(const std::string& currentProjectPath,
                                                         const std::string& browserDir) const
{
    if (!exportDir_.empty())
        return std::filesystem::path(exportDir_);
    if (!currentProjectPath.empty())
    {
        const auto parent = std::filesystem::path(currentProjectPath).parent_path();
        if (!parent.empty())
            return parent / "exports";
    }
    if (!browserDir.empty())
        return std::filesystem::path(browserDir);
    return {};
}

void PathsManagerModel::setActiveTab(PathsManagerTab tab) noexcept
{
    if (activeTab_ != tab)
    {
        activeTab_ = tab;
        selectedRow_ = 0;
        scrollOffset_ = 0;
        showingBlacklist_ = false;
    }
}

void PathsManagerModel::setSelectedRow(int row) noexcept
{
    selectedRow_ = row < 0 ? 0 : row;
}

void PathsManagerModel::setShowingBlacklist(bool show) noexcept
{
    showingBlacklist_ = show;
    selectedRow_ = 0;
    scrollOffset_ = 0;
}

int PathsManagerModel::rowCountForTab(PathsManagerTab tab, int blacklistCount) const noexcept
{
    switch (tab)
    {
    case PathsManagerTab::PluginPaths:
        return showingBlacklist_ ? blacklistCount : static_cast<int>(pluginPaths_.size());
    case PathsManagerTab::SampleRoots:
        return static_cast<int>(sampleRoots_.size());
    case PathsManagerTab::RecordingsExport:
        return 2; // 0 = Recordings, 1 = Export
    }
    return 0;
}

void PathsManagerModel::ensureVisible(int visibleRows, int blacklistCount) noexcept
{
    if (visibleRows <= 0)
        return;
    const int count = rowCountForTab(activeTab_, blacklistCount);
    if (count <= 0)
    {
        selectedRow_ = 0;
        scrollOffset_ = 0;
        return;
    }
    selectedRow_ = std::clamp(selectedRow_, 0, count - 1);
    if (selectedRow_ < scrollOffset_)
        scrollOffset_ = selectedRow_;
    else if (selectedRow_ >= scrollOffset_ + visibleRows)
        scrollOffset_ = selectedRow_ - visibleRows + 1;
    const int maxScroll = std::max(0, count - visibleRows);
    scrollOffset_ = std::clamp(scrollOffset_, 0, maxScroll);
}

void PathsManagerModel::scrollBy(int deltaRows, int visibleRows, int blacklistCount) noexcept
{
    const int count = rowCountForTab(activeTab_, blacklistCount);
    const int maxScroll = std::max(0, count - std::max(1, visibleRows));
    scrollOffset_ = std::clamp(scrollOffset_ + deltaRows, 0, maxScroll);
}

PathsManagerKeyResult PathsManagerModel::handleKey(const KeyInput& key, int blacklistCount)
{
    PathsManagerKeyResult res;
    res.handled = true;

    if (key.isEscape)
    {
        if (showingBlacklist_)
        {
            showingBlacklist_ = false;
            selectedRow_ = 0;
            scrollOffset_ = 0;
            return res;
        }
        res.closeModal = true;
        return res;
    }

    // Tab switching (except while inside Blacklist sub-view where B/Esc exits)
    if (!showingBlacklist_)
    {
        if (key.isTab)
        {
            const int cur = static_cast<int>(activeTab_);
            const int next = key.shift ? (cur + 2) % 3 : (cur + 1) % 3;
            setActiveTab(static_cast<PathsManagerTab>(next));
            return res;
        }
        if (key.ch == '1' && !key.ctrl)
        {
            setActiveTab(PathsManagerTab::PluginPaths);
            return res;
        }
        if (key.ch == '2' && !key.ctrl)
        {
            setActiveTab(PathsManagerTab::SampleRoots);
            return res;
        }
        if (key.ch == '3' && !key.ctrl)
        {
            setActiveTab(PathsManagerTab::RecordingsExport);
            return res;
        }
    }

    const int count = rowCountForTab(activeTab_, blacklistCount);
    const auto moveDown = [&]() {
        if (count > 0)
            selectedRow_ = std::min(count - 1, selectedRow_ + 1);
    };
    const auto moveUp = [&]() {
        if (count > 0)
            selectedRow_ = std::max(0, selectedRow_ - 1);
    };

    if (key.isDown || (!key.ctrl && key.ch == 'j') || (key.ctrl && key.ch == 'j'))
    {
        moveDown();
        return res;
    }
    if (key.isUp || (!key.ctrl && key.ch == 'k') || (key.ctrl && key.ch == 'k'))
    {
        moveUp();
        return res;
    }
    if (!key.ctrl && key.ch == '0')
    {
        selectedRow_ = 0;
        scrollOffset_ = 0;
        return res;
    }
    if (!key.ctrl && key.ch == '$')
    {
        if (count > 0)
            selectedRow_ = count - 1;
        return res;
    }

    // Blacklist sub-view
    if (showingBlacklist_)
    {
        if (key.ch == 'B' || key.ch == 'q')
        {
            showingBlacklist_ = false;
            selectedRow_ = 0;
            scrollOffset_ = 0;
            return res;
        }
        if (key.ch == 'c' || key.isEnter)
        {
            res.clearBlacklist = true;
            res.stateChanged = true;
            res.statusMessage = "Cleared plugin blacklist";
            showingBlacklist_ = false;
            selectedRow_ = 0;
            scrollOffset_ = 0;
            return res;
        }
        return res;
    }

    switch (activeTab_)
    {
    case PathsManagerTab::PluginPaths:
        if (key.isSpace && count > 0)
        {
            const auto act = togglePluginPath(selectedRow_);
            res.stateChanged = act.ok;
            res.statusMessage = act.message;
            res.isError = !act.ok;
            return res;
        }
        if (key.ch == 'a' && !key.ctrl)
        {
            res.openDirectoryPicker = DirectoryPickPurpose::AddPluginPath;
            return res;
        }
        if ((key.ch == 'd' || key.ch == 'x') && !key.ctrl && count > 0)
        {
            const auto act = removePluginPath(selectedRow_);
            res.stateChanged = act.ok;
            res.statusMessage = act.message;
            res.isError = !act.ok;
            return res;
        }
        if ((key.ch == 's' && !key.ctrl) || key.isEnter)
        {
            res.scanAllEnabled = true;
            return res;
        }
        if (key.ch == 'S' && !key.ctrl && count > 0)
        {
            res.scanSinglePath = pluginPaths_[static_cast<std::size_t>(selectedRow_)].path;
            return res;
        }
        if (key.ch == 'B' && !key.ctrl)
        {
            showingBlacklist_ = true;
            selectedRow_ = 0;
            scrollOffset_ = 0;
            return res;
        }
        break;

    case PathsManagerTab::SampleRoots:
        if (key.ch == 'a' && !key.ctrl)
        {
            res.openDirectoryPicker = DirectoryPickPurpose::AddSampleRoot;
            return res;
        }
        if ((key.ch == 'd' || key.ch == 'x') && !key.ctrl && count > 0)
        {
            const auto act = removeSampleRoot(selectedRow_);
            res.stateChanged = act.ok;
            res.statusMessage = act.message;
            res.isError = !act.ok;
            return res;
        }
        if (key.ch == 'r' && !key.ctrl)
        {
            res.reindexSamples = true;
            return res;
        }
        if (key.isEnter && count > 0)
        {
            res.openBrowserAtRoot = true;
            res.browserRootPath = sampleRoots_[static_cast<std::size_t>(selectedRow_)];
            res.closeModal = true;
            return res;
        }
        break;

    case PathsManagerTab::RecordingsExport:
        if ((key.ch == 'a' && !key.ctrl) || key.isEnter)
        {
            res.openDirectoryPicker = (selectedRow_ == 0)
                                          ? DirectoryPickPurpose::SetRecordingsDir
                                          : DirectoryPickPurpose::SetExportDir;
            return res;
        }
        if (((key.ch == 'd' || key.ch == 'x') && !key.ctrl) || key.isBackspace)
        {
            const auto act = (selectedRow_ == 0) ? setRecordingsDir({}) : setExportDir({});
            res.stateChanged = act.ok;
            res.statusMessage = act.message;
            res.isError = !act.ok;
            return res;
        }
        break;
    }

    return res;
}

} // namespace leeos
