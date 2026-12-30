#pragma once

#include "engine/SampleLoader.h"
#include "model/PathsManagerModel.h"
#include "model/ProjectCommand.h"
#include "model/SampleLibraryIndex.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace leeos
{

enum class SamplePickerMode : uint8_t
{
    Fuzzy,
    Tree
};

enum class SamplePickerTargetKind : uint8_t
{
    Channel,
    Playlist,
    DirectorySelect
};

struct DirectoryInfo
{
    int subdirCount = 0;
    int audioFileCount = 0;
    int pluginEntryCount = 0;
};

struct PickerRow
{
    bool isDirectory = false;
    bool isParentDir = false;
    bool isCurrentDir = false;
    std::string displayName;
    std::string subLabel;
    std::string extBadge;
    std::string fullPath;
    std::vector<uint16_t> matchPositions;
};

struct SamplePickerKeyResult
{
    bool handled = false;
    bool closeModal = false;
    bool stopAudition = false;
    bool selectionChanged = false;
    bool triggerAudition = false;
    bool openOsFileDialog = false;
    bool openOsFolderDialog = false;
    std::string addRootDir;
    std::string confirmedDirectory;
    std::optional<ProjectCommand> command;
};

class SamplePickerModel
{
public:
    void open(int targetChannel,
              const std::vector<std::string>& roots,
              const std::vector<IndexedSample>& indexed,
              const std::string& initialTreeDir = {});

    void openForPlaylist(int trackIndex,
                         int64_t startTick,
                         const std::vector<std::string>& roots,
                         const std::vector<IndexedSample>& indexed,
                         const std::string& initialTreeDir = {});

    void openForDirectory(DirectoryPickPurpose purpose,
                          const std::vector<std::string>& roots,
                          const std::string& initialTreeDir = {});

    void setRootsAndIndex(const std::vector<std::string>& roots,
                          const std::vector<IndexedSample>& indexed);
    void setTargetChannel(int ch) noexcept { targetChannel_ = ch; }
    void setPreviewInfo(std::optional<SamplePreviewInfo> info);
    void setMode(SamplePickerMode mode);
    void setRootScope(int scope0To9);
    void setTreeDirectory(const std::string& dir, const std::string& selectFilePath = {});
    void setAutoAudition(bool enabled) noexcept { autoAudition_ = enabled; }

    SamplePickerKeyResult handleKey(const KeyInput& key);
    SamplePickerKeyResult applyPaste(std::string_view rawClipboard);
    SamplePickerKeyResult activateRow(int index, bool stayOpen = false, bool asNewChannel = false);
    SamplePickerKeyResult confirmCurrentDirectory();
    void selectRow(int index);
    void ensureVisible(int visibleRows) noexcept;
    void scrollBy(int deltaRows, int visibleRows) noexcept;

    SamplePickerMode mode() const noexcept { return mode_; }
    SamplePickerTargetKind targetKind() const noexcept { return targetKind_; }
    DirectoryPickPurpose directoryPurpose() const noexcept { return directoryPurpose_; }
    bool isDirectorySelectMode() const noexcept { return targetKind_ == SamplePickerTargetKind::DirectorySelect; }
    const DirectoryInfo& currentDirectoryInfo() const noexcept { return directoryInfo_; }
    int targetChannel() const noexcept { return targetChannel_; }
    int targetPlaylistTrack() const noexcept { return targetPlaylistTrack_; }
    int64_t targetPlaylistTick() const noexcept { return targetPlaylistTick_; }
    int activeRootScope() const noexcept { return activeRootScope_; }
    const std::vector<std::string>& roots() const noexcept { return roots_; }
    std::size_t totalIndexedCount() const noexcept { return indexedSamples_.size(); }
    const std::string& fuzzyQuery() const noexcept { return fuzzyQuery_; }
    const std::string& treeDirectory() const noexcept { return treeDir_; }
    const std::string& treeFilter() const noexcept { return treeFilter_; }
    bool isTreeFilterActive() const noexcept { return treeFilterActive_; }
    bool autoAudition() const noexcept { return autoAudition_; }
    int selectedIndex() const noexcept { return selectedIndex_; }
    int scrollOffset() const noexcept { return scrollOffset_; }
    const std::vector<PickerRow>& rows() const noexcept { return rows_; }
    const PickerRow* selectedRow() const noexcept;
    std::string selectedAudioPath() const;
    const std::optional<SamplePreviewInfo>& previewInfo() const noexcept { return previewInfo_; }

private:
    void rebuildRows();
    void rebuildFuzzyRows();
    void rebuildTreeRows();
    void deletePreviousWord(std::string& s);
    bool isAlreadyRoot(const std::string& dir) const;
    void navigateToParentDir();

    SamplePickerMode mode_ = SamplePickerMode::Fuzzy;
    SamplePickerTargetKind targetKind_ = SamplePickerTargetKind::Channel;
    DirectoryPickPurpose directoryPurpose_ = DirectoryPickPurpose::AddSampleRoot;
    DirectoryInfo directoryInfo_;
    int targetChannel_ = 0;
    int targetPlaylistTrack_ = 0;
    int64_t targetPlaylistTick_ = 0;
    int activeRootScope_ = 0; // 0 = All roots, 1..9 = specific root index
    std::vector<std::string> roots_;
    std::vector<IndexedSample> indexedSamples_;

    std::string fuzzyQuery_;
    std::string treeDir_;
    std::string treeFilter_;
    bool treeFilterActive_ = false;

    std::vector<PickerRow> rows_;
    int selectedIndex_ = 0;
    int scrollOffset_ = 0;
    int lastVisibleRows_ = 14;
    bool autoAudition_ = true;
    std::optional<SamplePreviewInfo> previewInfo_;
};

} // namespace leeos
