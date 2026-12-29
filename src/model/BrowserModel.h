#pragma once

#include <string>
#include <vector>

namespace leeos
{

struct BrowserItem
{
    bool isDirectory = false;
    bool isParentDir = false;
    bool isLibraryRoot = false;
    bool isPlugin = false;
    bool isInstrument = false;
    std::string label;
    std::string pathOrId;
};

enum class BrowserActionKind
{
    None,
    AuditionAudio,
    LoadAudio,
    LoadInstrument,
    AppendFx,
    ChangedDirectory
};

struct BrowserAction
{
    BrowserActionKind kind = BrowserActionKind::None;
    std::string pathOrId;
};

class BrowserModel
{
public:
    void setDirectory(const std::string& dir);
    void setLibraryRoots(const std::vector<std::string>& roots);
    void setPluginItems(std::vector<BrowserItem> plugins);
    bool ascendToParent();

    BrowserAction auditionIndex(int index) const;
    BrowserAction activateIndex(int index);

    void ensureVisible(int index, int visibleRows) noexcept;
    void scrollBy(int deltaRows, int visibleRows) noexcept;

    const std::string& currentDirectory() const noexcept { return currentDir_; }
    const std::vector<std::string>& libraryRoots() const noexcept { return libraryRoots_; }
    const std::vector<BrowserItem>& items() const noexcept { return items_; }
    int itemCount() const noexcept { return static_cast<int>(items_.size()); }
    int scrollOffset() const noexcept { return scrollOffset_; }

    const BrowserItem* itemAt(int index) const noexcept;

private:
    void rebuildItems();

    std::string currentDir_;
    std::vector<std::string> libraryRoots_;
    std::vector<BrowserItem> dirItems_;
    std::vector<BrowserItem> sampleItems_;
    std::vector<BrowserItem> pluginItems_;
    std::vector<BrowserItem> items_;
    int scrollOffset_ = 0;
};

} // namespace leeos
