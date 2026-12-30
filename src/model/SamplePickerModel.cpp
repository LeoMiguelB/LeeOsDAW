#include "model/SamplePickerModel.h"
#include "engine/EngineConstants.h"
#include "model/FuzzyPalette.h"
#include "model/ModalInputRouter.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>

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

std::string defaultStartDir(const std::vector<std::string>& roots)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    for (const auto& r : roots)
    {
        if (!r.empty() && fs::is_directory(fs::path(r), ec))
            return r;
        ec.clear();
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
    {
        if (fs::is_directory(fs::path(home), ec))
            return std::string(home);
    }
    return fs::current_path(ec).string();
}

} // namespace

void SamplePickerModel::open(int targetChannel,
                             const std::vector<std::string>& roots,
                             const std::vector<IndexedSample>& indexed,
                             const std::string& initialTreeDir)
{
    targetKind_ = SamplePickerTargetKind::Channel;
    targetChannel_ = targetChannel;
    roots_ = roots;
    indexedSamples_ = indexed;
    fuzzyQuery_.clear();
    treeFilter_.clear();
    treeFilterActive_ = false;
    activeRootScope_ = 0;
    selectedIndex_ = 0;
    scrollOffset_ = 0;
    previewInfo_.reset();
    mode_ = (roots_.empty() && indexedSamples_.empty())
        ? SamplePickerMode::Tree
        : SamplePickerMode::Fuzzy;

    if (!initialTreeDir.empty())
    {
        std::error_code ec;
        if (std::filesystem::is_directory(initialTreeDir, ec))
            treeDir_ = initialTreeDir;
    }
    if (treeDir_.empty())
        treeDir_ = defaultStartDir(roots_);

    rebuildRows();
}

void SamplePickerModel::openForPlaylist(int trackIndex,
                                        int64_t startTick,
                                        const std::vector<std::string>& roots,
                                        const std::vector<IndexedSample>& indexed,
                                        const std::string& initialTreeDir)
{
    open(targetChannel_, roots, indexed, initialTreeDir);
    targetKind_ = SamplePickerTargetKind::Playlist;
    targetPlaylistTrack_ = std::clamp(trackIndex, 0, kMaxPlaylistTracks - 1);
    targetPlaylistTick_ = std::max<int64_t>(0, startTick);
}

void SamplePickerModel::openForDirectory(DirectoryPickPurpose purpose,
                                         const std::vector<std::string>& roots,
                                         const std::string& initialTreeDir)
{
    targetKind_ = SamplePickerTargetKind::DirectorySelect;
    directoryPurpose_ = purpose;
    roots_ = roots;
    indexedSamples_.clear();
    fuzzyQuery_.clear();
    treeFilter_.clear();
    treeFilterActive_ = false;
    activeRootScope_ = 0;
    selectedIndex_ = 0;
    scrollOffset_ = 0;
    previewInfo_.reset();
    mode_ = SamplePickerMode::Tree;
    treeDir_.clear();

    if (!initialTreeDir.empty())
    {
        std::error_code ec;
        if (std::filesystem::is_directory(initialTreeDir, ec))
            treeDir_ = initialTreeDir;
    }
    if (treeDir_.empty())
        treeDir_ = defaultStartDir(roots_);

    rebuildRows();
}

SamplePickerKeyResult SamplePickerModel::confirmCurrentDirectory()
{
    SamplePickerKeyResult res;
    res.handled = true;
    res.confirmedDirectory = treeDir_;
    res.closeModal = true;
    res.stopAudition = true;
    return res;
}

void SamplePickerModel::setRootsAndIndex(const std::vector<std::string>& roots,
                                         const std::vector<IndexedSample>& indexed)
{
    const std::string prevPath = selectedAudioPath();
    roots_ = roots;
    indexedSamples_ = indexed;
    if (activeRootScope_ > static_cast<int>(roots_.size()))
        activeRootScope_ = 0;
    if (treeDir_.empty())
        treeDir_ = defaultStartDir(roots_);
    rebuildRows();

    if (!prevPath.empty())
    {
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
        {
            if (rows_[static_cast<std::size_t>(i)].fullPath == prevPath)
            {
                selectedIndex_ = i;
                break;
            }
        }
    }
}

void SamplePickerModel::setPreviewInfo(std::optional<SamplePreviewInfo> info)
{
    previewInfo_ = std::move(info);
}

void SamplePickerModel::setMode(SamplePickerMode mode)
{
    if (mode_ == mode)
        return;
    mode_ = mode;
    treeFilterActive_ = false;
    selectedIndex_ = 0;
    scrollOffset_ = 0;
    if (treeDir_.empty())
        treeDir_ = defaultStartDir(roots_);
    rebuildRows();
}

void SamplePickerModel::setRootScope(int scope0To9)
{
    if (scope0To9 < 0)
        return;
    if (scope0To9 > 0 && scope0To9 > static_cast<int>(roots_.size()))
        return;
    activeRootScope_ = scope0To9;
    selectedIndex_ = 0;
    scrollOffset_ = 0;
    if (scope0To9 > 0 && mode_ == SamplePickerMode::Tree)
        treeDir_ = roots_[static_cast<std::size_t>(scope0To9 - 1)];
    rebuildRows();
}

void SamplePickerModel::setTreeDirectory(const std::string& dir, const std::string& selectFilePath)
{
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec))
        return;
    treeDir_ = dir;
    treeFilter_.clear();
    treeFilterActive_ = false;
    selectedIndex_ = 0;
    scrollOffset_ = 0;
    rebuildRows();

    if (!selectFilePath.empty())
    {
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
        {
            if (rows_[static_cast<std::size_t>(i)].fullPath == selectFilePath)
            {
                selectedIndex_ = i;
                break;
            }
        }
    }
}

const PickerRow* SamplePickerModel::selectedRow() const noexcept
{
    if (rows_.empty() || selectedIndex_ < 0 || selectedIndex_ >= static_cast<int>(rows_.size()))
        return nullptr;
    return &rows_[static_cast<std::size_t>(selectedIndex_)];
}

std::string SamplePickerModel::selectedAudioPath() const
{
    const PickerRow* row = selectedRow();
    if (row == nullptr || row->isDirectory)
        return {};
    return row->fullPath;
}

void SamplePickerModel::selectRow(int index)
{
    if (rows_.empty())
    {
        selectedIndex_ = 0;
        scrollOffset_ = 0;
        return;
    }
    selectedIndex_ = std::clamp(index, 0, static_cast<int>(rows_.size()) - 1);
}

void SamplePickerModel::ensureVisible(int visibleRows) noexcept
{
    if (visibleRows > 0)
        lastVisibleRows_ = visibleRows;
    if (visibleRows <= 0 || rows_.empty())
    {
        scrollOffset_ = 0;
        return;
    }
    if (selectedIndex_ < scrollOffset_)
        scrollOffset_ = selectedIndex_;
    else if (selectedIndex_ >= scrollOffset_ + visibleRows)
        scrollOffset_ = selectedIndex_ - visibleRows + 1;
    const int maxOffset = std::max(0, static_cast<int>(rows_.size()) - visibleRows);
    scrollOffset_ = std::clamp(scrollOffset_, 0, maxOffset);
}

void SamplePickerModel::scrollBy(int deltaRows, int visibleRows) noexcept
{
    if (visibleRows > 0)
        lastVisibleRows_ = visibleRows;
    if (visibleRows <= 0 || rows_.empty())
    {
        scrollOffset_ = 0;
        return;
    }
    const int maxOffset = std::max(0, static_cast<int>(rows_.size()) - visibleRows);
    scrollOffset_ = std::clamp(scrollOffset_ + deltaRows, 0, maxOffset);
}

void SamplePickerModel::deletePreviousWord(std::string& s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.pop_back();
    while (!s.empty() && !std::isspace(static_cast<unsigned char>(s.back())) && s.back() != '/')
        s.pop_back();
}

bool SamplePickerModel::isAlreadyRoot(const std::string& dir) const
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path target = fs::canonical(fs::path(dir), ec);
    const std::string targetStr = ec ? dir : target.string();
    for (const auto& r : roots_)
    {
        std::error_code rec;
        const fs::path rp = fs::canonical(fs::path(r), rec);
        if ((rec ? r : rp.string()) == targetStr)
            return true;
    }
    return false;
}

void SamplePickerModel::navigateToParentDir()
{
    namespace fs = std::filesystem;
    if (treeDir_.empty())
        return;
    const fs::path cur(treeDir_);
    const fs::path parent = cur.parent_path();
    if (!parent.empty() && parent != cur)
        setTreeDirectory(parent.string());
}

SamplePickerKeyResult SamplePickerModel::activateRow(int index, bool stayOpen, bool asNewChannel)
{
    SamplePickerKeyResult res;
    if (index < 0 || index >= static_cast<int>(rows_.size()))
        return res;
    selectedIndex_ = index;
    const PickerRow& row = rows_[static_cast<std::size_t>(index)];
    res.handled = true;

    if (row.isDirectory)
    {
        if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
        {
            if (row.isCurrentDir)
            {
                res.confirmedDirectory = treeDir_;
                res.closeModal = true;
                res.stopAudition = true;
                return res;
            }
            if (row.isParentDir)
                navigateToParentDir();
            else
                setTreeDirectory(row.fullPath);
            res.selectionChanged = true;
            return res;
        }
        if (row.isParentDir)
            navigateToParentDir();
        else
            setTreeDirectory(row.fullPath);
        res.selectionChanged = true;
        return res;
    }

    if (targetKind_ == SamplePickerTargetKind::Playlist)
    {
        if (asNewChannel)
        {
            const int nextTrk = std::min(kMaxPlaylistTracks - 1, targetPlaylistTrack_ + 1);
            res.command = cmd::AddAudioClip{nextTrk, targetPlaylistTick_, row.fullPath, kMasterNodeId};
            res.closeModal = true;
            res.stopAudition = true;
        }
        else if (stayOpen)
        {
            res.command = cmd::AddAudioClip{targetPlaylistTrack_, targetPlaylistTick_, row.fullPath, kMasterNodeId};
            targetPlaylistTrack_ = std::min(kMaxPlaylistTracks - 1, targetPlaylistTrack_ + 1);
            res.closeModal = false;
            res.stopAudition = false;
        }
        else
        {
            res.command = cmd::AddAudioClip{targetPlaylistTrack_, targetPlaylistTick_, row.fullPath, kMasterNodeId};
            res.closeModal = true;
            res.stopAudition = true;
        }
        return res;
    }

    if (asNewChannel)
    {
        res.command = cmd::LoadSampleNewChannel{row.fullPath};
        res.closeModal = true;
        res.stopAudition = true;
    }
    else
    {
        res.command = cmd::LoadSample{targetChannel_, row.fullPath};
        res.closeModal = !stayOpen;
        res.stopAudition = !stayOpen;
    }
    return res;
}

SamplePickerKeyResult SamplePickerModel::applyPaste(std::string_view rawClipboard)
{
    SamplePickerKeyResult res;
    res.handled = true;
    const std::string cleaned = sanitizeClipboardText(rawClipboard, false);
    if (cleaned.empty())
        return res;

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p(cleaned);
    if (fs::is_directory(p, ec))
    {
        mode_ = SamplePickerMode::Tree;
        setTreeDirectory(p.string());
        res.selectionChanged = true;
        return res;
    }
    ec.clear();
    if (fs::is_regular_file(p, ec) && isSupportedAudioExtension(p.extension().string()))
    {
        const fs::path canon = fs::canonical(p, ec);
        const fs::path resolved = ec ? p : canon;
        mode_ = SamplePickerMode::Tree;
        setTreeDirectory(resolved.parent_path().string(), resolved.string());
        res.selectionChanged = true;
        return res;
    }

    if (mode_ == SamplePickerMode::Fuzzy)
    {
        fuzzyQuery_ += cleaned;
        selectedIndex_ = 0;
        scrollOffset_ = 0;
        rebuildRows();
        res.selectionChanged = true;
    }
    else
    {
        treeFilterActive_ = true;
        treeFilter_ += cleaned;
        selectedIndex_ = 0;
        scrollOffset_ = 0;
        rebuildRows();
        res.selectionChanged = true;
    }
    return res;
}

SamplePickerKeyResult SamplePickerModel::handleKey(const KeyInput& key)
{
    SamplePickerKeyResult res;
    res.handled = true;

    if (key.isKeyUp)
        return res;

    const int prevIndex = selectedIndex_;
    const std::string prevAudio = selectedAudioPath();

    if (key.isEscape)
    {
        if (mode_ == SamplePickerMode::Tree && (treeFilterActive_ || !treeFilter_.empty()))
        {
            treeFilter_.clear();
            treeFilterActive_ = false;
            rebuildRows();
            res.selectionChanged = (selectedAudioPath() != prevAudio);
            return res;
        }
        res.closeModal = true;
        res.stopAudition = true;
        return res;
    }

    if (key.isTab)
    {
        if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
            return res;
        setMode(mode_ == SamplePickerMode::Fuzzy ? SamplePickerMode::Tree : SamplePickerMode::Fuzzy);
        res.selectionChanged = true;
        return res;
    }

    if (key.ctrl && key.isSpace)
    {
        if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
            return confirmCurrentDirectory();
        res.triggerAudition = !selectedAudioPath().empty();
        return res;
    }

    if (key.isEnter)
    {
        if (targetKind_ == SamplePickerTargetKind::DirectorySelect && key.ctrl)
        {
            if (const auto* row = selectedRow())
            {
                res.confirmedDirectory = (row->isParentDir || row->isCurrentDir) ? treeDir_ : row->fullPath;
            }
            else
            {
                res.confirmedDirectory = treeDir_;
            }
            res.closeModal = true;
            res.stopAudition = true;
            return res;
        }
        return activateRow(selectedIndex_, key.ctrl, key.shift);
    }

    if (key.ctrl)
    {
        const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(key.ch)));
        if (lower == 'o')
        {
            if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
                res.openOsFolderDialog = true;
            else
                res.openOsFileDialog = true;
            return res;
        }
        if (lower == 'b')
        {
            if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
                return res;
            if (mode_ == SamplePickerMode::Tree && !treeDir_.empty() && !isAlreadyRoot(treeDir_))
                res.addRootDir = treeDir_;
            else
                res.openOsFolderDialog = true;
            return res;
        }
        if (lower == 'a')
        {
            autoAudition_ = !autoAudition_;
            return res;
        }
        if (lower == 'j' || lower == 'n')
        {
            selectRow(selectedIndex_ + 1);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (lower == 'k' || lower == 'p')
        {
            selectRow(selectedIndex_ - 1);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (lower == 'd')
        {
            const int half = std::max(1, lastVisibleRows_ / 2);
            selectRow(selectedIndex_ + half);
            ensureVisible(lastVisibleRows_);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (lower == 'u')
        {
            const int half = std::max(1, lastVisibleRows_ / 2);
            selectRow(selectedIndex_ - half);
            ensureVisible(lastVisibleRows_);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (lower == 'x')
        {
            if (mode_ == SamplePickerMode::Fuzzy)
                fuzzyQuery_.clear();
            else
                treeFilter_.clear();
            selectedIndex_ = 0;
            scrollOffset_ = 0;
            rebuildRows();
            res.selectionChanged = (selectedAudioPath() != prevAudio);
            return res;
        }
        if (lower == 'w')
        {
            if (mode_ == SamplePickerMode::Fuzzy)
                deletePreviousWord(fuzzyQuery_);
            else
                deletePreviousWord(treeFilter_);
            selectedIndex_ = 0;
            scrollOffset_ = 0;
            rebuildRows();
            res.selectionChanged = (selectedAudioPath() != prevAudio);
            return res;
        }
        if (key.ch >= '0' && key.ch <= '9')
        {
            setRootScope(key.ch - '0');
            res.selectionChanged = (selectedAudioPath() != prevAudio);
            return res;
        }
        return res;
    }

    if (key.isDown)
    {
        selectRow(selectedIndex_ + 1);
        res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
        return res;
    }
    if (key.isUp)
    {
        selectRow(selectedIndex_ - 1);
        res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
        return res;
    }

    if (mode_ == SamplePickerMode::Tree && !treeFilterActive_)
    {
        if (key.isSpace)
        {
            if (targetKind_ == SamplePickerTargetKind::DirectorySelect)
            {
                if (const auto* row = selectedRow())
                    res.confirmedDirectory = (row->isParentDir || row->isCurrentDir) ? treeDir_ : row->fullPath;
                else
                    res.confirmedDirectory = treeDir_;
                res.closeModal = true;
                res.stopAudition = true;
                return res;
            }
            res.triggerAudition = !selectedAudioPath().empty();
            return res;
        }
        if (key.isBackspace || key.ch == 'h' || key.ch == '-')
        {
            navigateToParentDir();
            res.selectionChanged = true;
            return res;
        }
        if (key.ch == 'j')
        {
            selectRow(selectedIndex_ + 1);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (key.ch == 'k')
        {
            selectRow(selectedIndex_ - 1);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (key.ch == 'l')
        {
            if (const auto* row = selectedRow())
            {
                if (row->isDirectory)
                    return activateRow(selectedIndex_, false, false);
                res.handled = true;
                res.triggerAudition = !selectedAudioPath().empty();
                return res;
            }
            return res;
        }
        if (key.ch == '0')
        {
            selectRow(0);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (key.ch == '$')
        {
            selectRow(static_cast<int>(rows_.size()) - 1);
            res.selectionChanged = (selectedIndex_ != prevIndex || selectedAudioPath() != prevAudio);
            return res;
        }
        if (key.ch == '/')
        {
            treeFilterActive_ = true;
            return res;
        }
        return res;
    }

    // Fuzzy query or Tree inline filter prompt editing.
    std::string& activeQuery = (mode_ == SamplePickerMode::Fuzzy) ? fuzzyQuery_ : treeFilter_;
    if (key.isBackspace)
    {
        if (!activeQuery.empty())
        {
            activeQuery.pop_back();
            selectedIndex_ = 0;
            scrollOffset_ = 0;
            rebuildRows();
            res.selectionChanged = (selectedAudioPath() != prevAudio);
        }
        return res;
    }
    if (key.isSpace || (key.ch >= 32 && key.ch < 127))
    {
        activeQuery.push_back(key.isSpace ? ' ' : key.ch);
        selectedIndex_ = 0;
        scrollOffset_ = 0;
        rebuildRows();
        res.selectionChanged = (selectedAudioPath() != prevAudio);
        return res;
    }
    return res;
}

void SamplePickerModel::rebuildRows()
{
    if (mode_ == SamplePickerMode::Fuzzy)
        rebuildFuzzyRows();
    else
        rebuildTreeRows();

    if (rows_.empty())
    {
        selectedIndex_ = 0;
        scrollOffset_ = 0;
    }
    else
    {
        selectedIndex_ = std::clamp(selectedIndex_, 0, static_cast<int>(rows_.size()) - 1);
    }
}

void SamplePickerModel::rebuildFuzzyRows()
{
    rows_.clear();

    struct ScoredRow
    {
        int score = 0;
        std::size_t idx = 0;
        std::vector<uint16_t> positions;
    };

    std::vector<ScoredRow> scored;
    scored.reserve(std::min<std::size_t>(indexedSamples_.size(), 256));

    for (std::size_t i = 0; i < indexedSamples_.size(); ++i)
    {
        const auto& sample = indexedSamples_[i];
        if (activeRootScope_ > 0 && sample.rootIndex != activeRootScope_)
            continue;

        if (fuzzyQuery_.empty())
        {
            scored.push_back(ScoredRow{0, i, {}});
            continue;
        }

        if (auto fileMatch = FuzzyMatcher::scoreMultiToken(fuzzyQuery_, sample.fileName))
        {
            scored.push_back(ScoredRow{fileMatch->score + 10, i, std::move(fileMatch->positions)});
        }
        else if (auto relMatch = FuzzyMatcher::scoreMultiToken(fuzzyQuery_, sample.relativePath))
        {
            // Keep highlight spans strictly within displayName (fileName) bounds.
            std::vector<uint16_t> namePos;
            const std::size_t offset = (sample.relativePath.size() >= sample.fileName.size())
                ? (sample.relativePath.size() - sample.fileName.size())
                : 0;
            for (uint16_t p : relMatch->positions)
            {
                if (p >= offset && (p - offset) < sample.fileName.size())
                    namePos.push_back(static_cast<uint16_t>(p - offset));
            }
            scored.push_back(ScoredRow{relMatch->score - 15, i, std::move(namePos)});
        }
    }

    if (!fuzzyQuery_.empty())
    {
        std::stable_sort(scored.begin(), scored.end(), [](const ScoredRow& a, const ScoredRow& b) {
            if (a.score != b.score)
                return a.score > b.score;
            return a.idx < b.idx;
        });
    }

    const std::size_t limit = std::min<std::size_t>(scored.size(), 500);
    rows_.reserve(limit);
    for (std::size_t i = 0; i < limit; ++i)
    {
        const auto& sample = indexedSamples_[scored[i].idx];
        const std::filesystem::path rel(sample.relativePath);
        std::string folderSub = rel.parent_path().generic_string();
        if (folderSub == ".")
            folderSub.clear();
        rows_.push_back(PickerRow{
            false,
            false,
            false,
            sample.fileName,
            folderSub,
            sample.extUpper,
            sample.fullPath,
            std::move(scored[i].positions)});
    }
}

void SamplePickerModel::rebuildTreeRows()
{
    namespace fs = std::filesystem;
    rows_.clear();
    directoryInfo_ = {};
    if (treeDir_.empty())
        return;

    const bool dirOnly = (targetKind_ == SamplePickerTargetKind::DirectorySelect);
    const fs::path cur(treeDir_);
    const fs::path parent = cur.parent_path();
    if (!parent.empty() && parent != cur && treeFilter_.empty())
    {
        rows_.push_back(PickerRow{true, true, false, "../", "parent (h)", "DIR", parent.string(), {}});
    }
    if (dirOnly && treeFilter_.empty())
    {
        rows_.push_back(PickerRow{true, false, true, "./", "[SELECT CURRENT DIR]", "USE", treeDir_, {}});
    }

    std::error_code ec;
    if (!fs::is_directory(cur, ec))
        return;

    std::vector<PickerRow> dirs;
    std::vector<PickerRow> files;

    fs::directory_iterator it(cur, fs::directory_options::skip_permission_denied, ec);
    const fs::directory_iterator end;
    for (; !ec && it != end; it.increment(ec))
    {
        const fs::path p = it->path();
        const std::string name = p.filename().string();
        if (name.empty() || name.front() == '.')
            continue;

        std::error_code statusEc;
        const fs::file_status st = fs::status(p, statusEc);
        if (statusEc)
            continue;

        if (fs::is_directory(st))
        {
            ++directoryInfo_.subdirCount;
            const std::string extLower = toLowerAscii(p.extension().string());
            if (extLower == ".vst3" || extLower == ".lv2" || extLower == ".clap")
                ++directoryInfo_.pluginEntryCount;
        }
        else if (fs::is_regular_file(st))
        {
            const std::string extLower = toLowerAscii(p.extension().string());
            if (isSupportedAudioExtension(extLower))
                ++directoryInfo_.audioFileCount;
            if (extLower == ".clap" || extLower == ".vst3" || extLower == ".lv2")
                ++directoryInfo_.pluginEntryCount;
        }

        std::vector<uint16_t> matchPos;
        if (!treeFilter_.empty())
        {
            auto match = FuzzyMatcher::scoreMultiToken(treeFilter_, name);
            if (!match.has_value())
                continue;
            matchPos = std::move(match->positions);
        }

        if (fs::is_directory(st))
        {
            dirs.push_back(PickerRow{true, false, false, name + "/", "(l)", "DIR", p.string(), std::move(matchPos)});
        }
        else if (!dirOnly && fs::is_regular_file(st))
        {
            const std::string ext = p.extension().string();
            if (!isSupportedAudioExtension(ext))
                continue;
            files.push_back(PickerRow{false, false, false, name, "", extBadgeUpper(ext), p.string(), std::move(matchPos)});
        }
    }

    auto byName = [](const PickerRow& a, const PickerRow& b) {
        return toLowerAscii(a.displayName) < toLowerAscii(b.displayName);
    };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);

    rows_.insert(rows_.end(), std::make_move_iterator(dirs.begin()), std::make_move_iterator(dirs.end()));
    if (!dirOnly)
        rows_.insert(rows_.end(), std::make_move_iterator(files.begin()), std::make_move_iterator(files.end()));
}

} // namespace leeos
