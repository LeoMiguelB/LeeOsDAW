#include "model/BrowserModel.h"
#include "model/SampleLibraryIndex.h"

#include <algorithm>
#include <filesystem>

namespace leeos
{
namespace
{

std::string rootDisplayName(const std::string& path)
{
    std::filesystem::path p(path);
    const std::string name = p.filename().string();
    return name.empty() ? path : name;
}

} // namespace

void BrowserModel::setDirectory(const std::string& dir)
{
    if (dir == currentDir_)
        return;

    currentDir_ = dir;
    dirItems_.clear();
    sampleItems_.clear();
    scrollOffset_ = 0;

    if (!currentDir_.empty())
    {
        std::error_code ec;
        const std::filesystem::path curPath(currentDir_);
        if (std::filesystem::is_directory(curPath, ec))
        {
            const auto parent = curPath.parent_path();
            if (!parent.empty() && parent != curPath)
            {
                dirItems_.push_back(BrowserItem{
                    true, true, false, false, false, "../", parent.string()});
            }

            std::vector<BrowserItem> subdirs;
            for (const auto& entry : std::filesystem::directory_iterator(curPath, ec))
            {
                if (ec)
                    break;
                const auto name = entry.path().filename().string();
                if (!name.empty() && name.front() == '.')
                    continue;

                std::error_code entryEc;
                if (entry.is_directory(entryEc) && !entryEc)
                {
                    subdirs.push_back(BrowserItem{
                        true, false, false, false, false, name + "/", entry.path().string()});
                }
                else if (entry.is_regular_file(entryEc) && !entryEc)
                {
                    if (isSupportedAudioExtension(entry.path().extension().string()))
                    {
                        sampleItems_.push_back(BrowserItem{
                            false, false, false, false, false, name, entry.path().string()});
                    }
                }
                if (subdirs.size() + sampleItems_.size() >= 1024)
                    break;
            }

            std::sort(subdirs.begin(), subdirs.end(),
                      [](const BrowserItem& a, const BrowserItem& b) { return a.label < b.label; });
            std::sort(sampleItems_.begin(), sampleItems_.end(),
                      [](const BrowserItem& a, const BrowserItem& b) { return a.label < b.label; });
            dirItems_.insert(dirItems_.end(), subdirs.begin(), subdirs.end());
        }
    }

    rebuildItems();
}

void BrowserModel::setLibraryRoots(const std::vector<std::string>& roots)
{
    if (roots == libraryRoots_)
        return;
    libraryRoots_ = roots;
    rebuildItems();
}

void BrowserModel::setPluginItems(std::vector<BrowserItem> plugins)
{
    pluginItems_ = std::move(plugins);
    rebuildItems();
}

void BrowserModel::rebuildItems()
{
    items_.clear();
    items_.reserve(libraryRoots_.size() + dirItems_.size() + sampleItems_.size() + pluginItems_.size());

    // Quick-jump saved library roots (shown when not already inside a single flat list or always at top)
    for (const auto& root : libraryRoots_)
    {
        if (root.empty())
            continue;
        items_.push_back(BrowserItem{
            true, false, true, false, false, "[ROOT] " + rootDisplayName(root), root});
    }

    items_.insert(items_.end(), dirItems_.begin(), dirItems_.end());
    items_.insert(items_.end(), sampleItems_.begin(), sampleItems_.end());
    items_.insert(items_.end(), pluginItems_.begin(), pluginItems_.end());

    const int maxScroll = std::max(0, static_cast<int>(items_.size()) - 1);
    scrollOffset_ = std::clamp(scrollOffset_, 0, maxScroll);
}

bool BrowserModel::ascendToParent()
{
    if (currentDir_.empty())
        return false;
    const std::filesystem::path curPath(currentDir_);
    const auto parent = curPath.parent_path();
    if (parent.empty() || parent == curPath)
        return false;
    setDirectory(parent.string());
    return true;
}

const BrowserItem* BrowserModel::itemAt(int index) const noexcept
{
    if (index < 0 || index >= static_cast<int>(items_.size()))
        return nullptr;
    return &items_[static_cast<std::size_t>(index)];
}

BrowserAction BrowserModel::auditionIndex(int index) const
{
    const auto* item = itemAt(index);
    if (item == nullptr || item->isDirectory || item->isPlugin || item->pathOrId.empty())
        return {};
    return BrowserAction{BrowserActionKind::AuditionAudio, item->pathOrId};
}

BrowserAction BrowserModel::activateIndex(int index)
{
    const auto* item = itemAt(index);
    if (item == nullptr)
        return {};

    if (item->isDirectory || item->isLibraryRoot)
    {
        const std::string nextDir = item->pathOrId;
        setDirectory(nextDir);
        return BrowserAction{BrowserActionKind::ChangedDirectory, nextDir};
    }

    if (!item->isPlugin)
        return BrowserAction{BrowserActionKind::LoadAudio, item->pathOrId};

    if (item->isInstrument)
        return BrowserAction{BrowserActionKind::LoadInstrument, item->pathOrId};

    return BrowserAction{BrowserActionKind::AppendFx, item->pathOrId};
}

void BrowserModel::ensureVisible(int index, int visibleRows) noexcept
{
    const int vis = std::max(1, visibleRows);
    const int count = static_cast<int>(items_.size());
    if (count <= vis)
    {
        scrollOffset_ = 0;
        return;
    }
    if (index < scrollOffset_)
        scrollOffset_ = std::max(0, index);
    else if (index >= scrollOffset_ + vis)
        scrollOffset_ = index - vis + 1;

    const int maxScroll = std::max(0, count - vis);
    scrollOffset_ = std::clamp(scrollOffset_, 0, maxScroll);
}

void BrowserModel::scrollBy(int deltaRows, int visibleRows) noexcept
{
    const int vis = std::max(1, visibleRows);
    const int maxScroll = std::max(0, static_cast<int>(items_.size()) - vis);
    scrollOffset_ = std::clamp(scrollOffset_ + deltaRows, 0, maxScroll);
}

} // namespace leeos
