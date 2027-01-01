#include <catch2/catch_test_macros.hpp>

#include "model/BrowserModel.h"
#include "model/FuzzyPalette.h"
#include "model/SampleLibraryIndex.h"
#include "model/SamplePickerModel.h"
#include "ui/Utf8Text.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace leeos;

namespace
{

struct TempDirGuard
{
    std::filesystem::path path;
    explicit TempDirGuard(const std::string& label)
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("leeos_picker_test_" + label + "_" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~TempDirGuard()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void touchFile(const std::filesystem::path& p)
{
    std::filesystem::create_directories(p.parent_path());
    std::ofstream ofs(p, std::ios::binary);
    ofs << "dummy";
}

KeyInput keyChar(char ch, bool ctrl = false, bool shift = false)
{
    KeyInput k;
    k.ch = ch;
    k.ctrl = ctrl;
    k.shift = shift;
    return k;
}

KeyInput keySpace(bool ctrl = false)
{
    KeyInput k;
    k.isSpace = true;
    k.ch = ' ';
    k.ctrl = ctrl;
    return k;
}

KeyInput keyTab()
{
    KeyInput k;
    k.isTab = true;
    return k;
}

KeyInput keyEnter(bool ctrl = false, bool shift = false)
{
    KeyInput k;
    k.isEnter = true;
    k.ctrl = ctrl;
    k.shift = shift;
    return k;
}

KeyInput keyEsc()
{
    KeyInput k;
    k.isEscape = true;
    return k;
}

} // namespace

TEST_CASE("Sample picker UI text preserves UTF-8 and maps fuzzy byte spans to code points", "[sample_picker][utf8]")
{
    CHECK(ui_text::fromUtf8("·").toStdString() == "·");
    CHECK(ui_text::fromUtf8("—").toStdString() == "—");
    const std::string playlistTarget = "Playlist Trk 1 · Bar 1";
    CHECK(ui_text::fromUtf8(playlistTarget).toStdString() == playlistTarget);
    const std::string helpLine = "Unicode help: café";
    CHECK(ui_text::fromUtf8(helpLine).toStdString() == helpLine);
    CHECK(ui_text::fromUtf8("ASCII footer").toStdString() == "ASCII footer");

    const std::string filename = "café.wav";
    const auto points = ui_text::codePoints(filename);
    REQUIRE(points.size() == 8);
    CHECK(points[3].value == U'é');
    CHECK(points[3].byteOffset == 3);
    CHECK(points[3].byteLength == 2);
    CHECK(points[4].value == U'.');
    CHECK(points[4].byteOffset == 5);
    CHECK(points[5].value == U'w');
    CHECK(points[5].byteOffset == 6);

    std::string rendered;
    for (const auto& point : points)
        rendered += juce::String::charToString(point.value).toStdString();
    CHECK(rendered == filename);

    const auto match = FuzzyMatcher::scoreWithPositions("wav", filename);
    REQUIRE(match.has_value());
    CHECK_FALSE(ui_text::isCodePointHighlighted(match->positions, points[4].byteOffset, points[4].byteLength));
    CHECK(ui_text::isCodePointHighlighted(match->positions, points[5].byteOffset, points[5].byteLength));
    CHECK(ui_text::isCodePointHighlighted(match->positions, points[6].byteOffset, points[6].byteLength));
    CHECK(ui_text::isCodePointHighlighted(match->positions, points[7].byteOffset, points[7].byteLength));
}

TEST_CASE("SampleLibraryIndex scans recursively, filters extensions, deduplicates, and guards symlink cycles", "[sample_picker]")
{
    TempDirGuard tmp("index");
    const auto rootA = tmp.path / "RootA";
    const auto rootB = tmp.path / "RootB";
    touchFile(rootA / "Drums" / "Snare_Tight_03.wav");
    touchFile(rootA / "Drums" / "LoFi_Snare_Dry_Tight.FLAC");
    touchFile(rootA / "Drums" / "readme.txt");
    touchFile(rootA / ".hidden" / "secret.wav");
    touchFile(rootA / "Kits" / "909_Kick.ogg");
    touchFile(rootB / "Synths" / "Pad_Warm.aiff");

#if defined(__linux__) || defined(__APPLE__)
    std::error_code ec;
    std::filesystem::create_directory_symlink(rootA, rootA / "Drums" / "loop_back", ec);
#endif

    SampleLibraryIndex index(std::make_unique<ManualSampleIndexExecutor>());
    index.rebuildAsync({rootA.string(), rootB.string(), rootA.string()});
    REQUIRE(index.isScanning());
    index.pumpExecutor();
    REQUIRE(index.pollCompleted());
    REQUIRE_FALSE(index.isScanning());
    REQUIRE(index.indexedCount() == 4);

    const auto snap = index.snapshot();
    REQUIRE(snap.size() == 4);
    for (const auto& s : snap)
    {
        REQUIRE(s.fileName != "readme.txt");
        REQUIRE(s.fileName != "secret.wav");
    }
}

TEST_CASE("SamplePickerModel Fuzzy/Tree modes, multi-token space vs Ctrl+Space audition, roots, paste, and load actions", "[sample_picker]")
{
    TempDirGuard tmp("model");
    const auto root1 = tmp.path / "Samples";
    const auto root2 = tmp.path / "Drums";
    touchFile(root1 / "Drums" / "Acoustic" / "Snare_Tight_03.wav");
    touchFile(root1 / "Kits" / "BoomBap" / "LoFi_Snare_Dry_Tight.flac");
    touchFile(root1 / "Kits" / "Kick_Punch.wav");
    touchFile(root2 / "909_Snare_Rim.wav");

    const std::vector<std::string> roots{root1.string(), root2.string()};
    const auto indexed = SampleLibraryIndex::scanRootsSync(roots);
    REQUIRE(indexed.size() == 4);

    SamplePickerModel model;
    model.open(1, roots, indexed, root1.string());
    REQUIRE(model.mode() == SamplePickerMode::Fuzzy);
    REQUIRE(model.targetChannel() == 1);
    REQUIRE(model.rows().size() == 4);

    // Multi-token Fuzzy query: Space appends a literal space rather than triggering audition
    for (char c : std::string("snare"))
        REQUIRE_FALSE(model.handleKey(keyChar(c)).triggerAudition);
    const auto spFuzzy = model.handleKey(keySpace(false));
    REQUIRE_FALSE(spFuzzy.triggerAudition);
    REQUIRE(model.fuzzyQuery() == "snare ");
    for (char c : std::string("tight"))
        model.handleKey(keyChar(c));
    REQUIRE(model.fuzzyQuery() == "snare tight");
    REQUIRE(model.rows().size() == 2);
    REQUIRE_FALSE(model.rows().front().matchPositions.empty());

    // Ctrl+Space triggers audition inside Fuzzy mode
    const auto audFuzzy = model.handleKey(keySpace(true));
    REQUIRE(audFuzzy.triggerAudition);

    // Root scope Ctrl+2 filters to root 2 only
    model.handleKey(keyChar('x', true)); // clear query (Ctrl-x; Ctrl-u is half-page up)
    model.handleKey(keyChar('2', true));
    REQUIRE(model.activeRootScope() == 2);
    REQUIRE(model.rows().size() == 1);
    REQUIRE(model.rows().front().displayName == "909_Snare_Rim.wav");
    model.handleKey(keyChar('0', true));
    REQUIRE(model.rows().size() == 4);

    // Ctrl+Enter loads and stays open; Shift+Enter creates new channel and closes; Enter loads and closes
    const auto stayRes = model.handleKey(keyEnter(true, false));
    REQUIRE(stayRes.command.has_value());
    REQUIRE(std::holds_alternative<cmd::LoadSample>(*stayRes.command));
    REQUIRE_FALSE(stayRes.closeModal);

    const auto newChRes = model.handleKey(keyEnter(false, true));
    REQUIRE(newChRes.command.has_value());
    REQUIRE(std::holds_alternative<cmd::LoadSampleNewChannel>(*newChRes.command));
    REQUIRE(newChRes.closeModal);
    REQUIRE(newChRes.stopAudition);

    const auto loadCloseRes = model.handleKey(keyEnter(false, false));
    REQUIRE(loadCloseRes.command.has_value());
    REQUIRE(std::holds_alternative<cmd::LoadSample>(*loadCloseRes.command));
    REQUIRE(loadCloseRes.closeModal);

    // Switch to Tree mode via Tab
    model.handleKey(keyTab());
    REQUIRE(model.mode() == SamplePickerMode::Tree);
    REQUIRE(model.rows().size() >= 3); // ../, Drums/, Kits/

    // Navigate with j/k, 0/$, descend with l, ascend with h
    model.handleKey(keyChar('$'));
    REQUIRE(model.selectedIndex() == static_cast<int>(model.rows().size()) - 1);
    model.handleKey(keyChar('0'));
    REQUIRE(model.selectedIndex() == 0);

    // Paste direct file path jumps into parent folder and selects file
    const auto targetFile = root1 / "Drums" / "Acoustic" / "Snare_Tight_03.wav";
    const auto pasteRes = model.applyPaste("file://" + targetFile.string() + "\n");
    REQUIRE(pasteRes.selectionChanged);
    REQUIRE(model.mode() == SamplePickerMode::Tree);
    REQUIRE(model.selectedRow() != nullptr);
    REQUIRE(model.selectedRow()->displayName == "Snare_Tight_03.wav");

    // Plain Space auditions in Tree non-filter mode
    REQUIRE(model.handleKey(keySpace(false)).triggerAudition);

    // Inline / filter: Esc clears filter first before closing modal
    model.handleKey(keyChar('/'));
    REQUIRE(model.isTreeFilterActive());
    model.handleKey(keyChar('t'));
    REQUIRE(model.treeFilter() == "t");
    const auto esc1 = model.handleKey(keyEsc());
    REQUIRE_FALSE(esc1.closeModal);
    REQUIRE_FALSE(model.isTreeFilterActive());
    REQUIRE(model.treeFilter().empty());

    const auto esc2 = model.handleKey(keyEsc());
    REQUIRE(esc2.closeModal);
    REQUIRE(esc2.stopAudition);

    // Ctrl+a toggles auto-audition
    REQUIRE(model.autoAudition());
    model.handleKey(keyChar('a', true));
    REQUIRE_FALSE(model.autoAudition());
}

TEST_CASE("SamplePickerModel openForPlaylist emits Master-routed AddAudioClip for Enter, Ctrl+Enter, and Shift+Enter", "[sample_picker][playlist]")
{
    TempDirGuard tmp("playlist_picker");
    const auto root = tmp.path / "Loops";
    touchFile(root / "Break_128.wav");
    const std::vector<std::string> roots{root.string()};
    const auto indexed = SampleLibraryIndex::scanRootsSync(roots);
    REQUIRE(indexed.size() == 1);

    SamplePickerModel model;
    model.openForPlaylist(2, 3840, roots, indexed, root.string());
    REQUIRE(model.targetKind() == SamplePickerTargetKind::Playlist);
    REQUIRE(model.targetPlaylistTrack() == 2);
    REQUIRE(model.targetPlaylistTick() == 3840);

    // Ctrl+Enter drops clip on track 2, advances to track 3, stays open
    const auto stayRes = model.handleKey(keyEnter(true, false));
    REQUIRE(stayRes.command.has_value());
    REQUIRE(std::holds_alternative<cmd::AddAudioClip>(*stayRes.command));
    const auto& stayClip = std::get<cmd::AddAudioClip>(*stayRes.command);
    REQUIRE(stayClip.trackIndex == 2);
    REQUIRE(stayClip.startTick == 3840);
    REQUIRE(stayClip.targetInsert == 0);
    REQUIRE(stayClip.samplePath == (root / "Break_128.wav").string());
    REQUIRE_FALSE(stayRes.closeModal);
    REQUIRE_FALSE(stayRes.stopAudition);
    REQUIRE(model.targetPlaylistTrack() == 3);

    // Shift+Enter drops clip on next track (track 4) and closes
    const auto nextRes = model.handleKey(keyEnter(false, true));
    REQUIRE(nextRes.command.has_value());
    REQUIRE(std::holds_alternative<cmd::AddAudioClip>(*nextRes.command));
    const auto& nextClip = std::get<cmd::AddAudioClip>(*nextRes.command);
    REQUIRE(nextClip.trackIndex == 4);
    REQUIRE(nextClip.startTick == 3840);
    REQUIRE(nextClip.targetInsert == 0);
    REQUIRE(nextRes.closeModal);
    REQUIRE(nextRes.stopAudition);

    // Plain Enter drops clip on current target track and closes
    model.openForPlaylist(1, 7680, roots, indexed, root.string());
    const auto enterRes = model.handleKey(keyEnter(false, false));
    REQUIRE(enterRes.command.has_value());
    REQUIRE(std::holds_alternative<cmd::AddAudioClip>(*enterRes.command));
    const auto& enterClip = std::get<cmd::AddAudioClip>(*enterRes.command);
    REQUIRE(enterClip.trackIndex == 1);
    REQUIRE(enterClip.startTick == 7680);
    REQUIRE(enterClip.targetInsert == 0);
    REQUIRE(enterRes.closeModal);
    REQUIRE(enterRes.stopAudition);
}

TEST_CASE("SamplePickerModel zero-root Tree default, Tree l audition on files, and scrollBy clamping", "[sample_picker][pass2]")
{
    TempDirGuard tmp("picker_pass2");
    const auto root = tmp.path / "Lib";
    const auto sub = root / "Hats";
    touchFile(root / "Kick_01.wav");
    touchFile(sub / "CH_01.wav");
    for (int i = 0; i < 20; ++i)
        touchFile(root / ("Extra_" + std::to_string(i) + ".wav"));

    SamplePickerModel model;
    // Zero roots and empty index => opens directly in Tree mode
    model.open(0, {}, {}, root.string());
    REQUIRE(model.mode() == SamplePickerMode::Tree);
    REQUIRE(model.rows().size() >= 22);

    // Move selection to Hats/ directory and press l => descends into directory
    int hatsIdx = -1;
    for (int i = 0; i < static_cast<int>(model.rows().size()); ++i)
    {
        if (model.rows()[static_cast<std::size_t>(i)].isDirectory
            && !model.rows()[static_cast<std::size_t>(i)].isParentDir)
        {
            hatsIdx = i;
            break;
        }
    }
    REQUIRE(hatsIdx >= 0);
    model.selectRow(hatsIdx);
    const auto dirRes = model.handleKey(keyChar('l'));
    REQUIRE(dirRes.handled);
    REQUIRE_FALSE(dirRes.closeModal);
    REQUIRE(model.treeDirectory() == sub.string());

    // Inside Hats/, select CH_01.wav and press l => auditions without loading or closing
    int wavIdx = -1;
    for (int i = 0; i < static_cast<int>(model.rows().size()); ++i)
    {
        if (!model.rows()[static_cast<std::size_t>(i)].isDirectory)
        {
            wavIdx = i;
            break;
        }
    }
    REQUIRE(wavIdx >= 0);
    model.selectRow(wavIdx);
    const auto audRes = model.handleKey(keyChar('l'));
    REQUIRE(audRes.handled);
    REQUIRE(audRes.triggerAudition);
    REQUIRE_FALSE(audRes.closeModal);
    REQUIRE_FALSE(audRes.command.has_value());

    // Scroll clamping
    model.setTreeDirectory(root.string());
    model.scrollBy(5, 8);
    REQUIRE(model.scrollOffset() == 5);
    model.scrollBy(1000, 8);
    REQUIRE(model.scrollOffset() == static_cast<int>(model.rows().size()) - 8);
    model.scrollBy(-1000, 8);
    REQUIRE(model.scrollOffset() == 0);
}

TEST_CASE("BrowserModel pure C++20 directory navigation, library roots, audition vs activate, and scrolling", "[browser][pass2]")
{
    TempDirGuard tmp("browser_model");
    const auto root = tmp.path / "Samples";
    const auto sub = root / "Perc";
    touchFile(root / "Kick.wav");
    touchFile(sub / "Clap.wav");
    for (int i = 0; i < 15; ++i)
        touchFile(root / ("Loop_" + std::to_string(i) + ".wav"));

    BrowserModel model;
    model.setLibraryRoots({root.string()});
    model.setDirectory(root.string());
    model.setPluginItems({BrowserItem{false, false, false, true, true, "Synth", "synth.id"}});

    // First entry is saved [ROOT], then ../, then Perc/, then audio files, then plugin
    REQUIRE(model.itemCount() >= 19);
    REQUIRE(model.itemAt(0)->isLibraryRoot);
    REQUIRE(model.itemAt(1)->isParentDir);

    // Find Kick.wav
    int kickIdx = -1;
    int percIdx = -1;
    int pluginIdx = -1;
    for (int i = 0; i < model.itemCount(); ++i)
    {
        const auto* item = model.itemAt(i);
        if (item->label == "Kick.wav") kickIdx = i;
        else if (item->label == "Perc/") percIdx = i;
        else if (item->isPlugin) pluginIdx = i;
    }
    REQUIRE(kickIdx >= 0);
    REQUIRE(percIdx >= 0);
    REQUIRE(pluginIdx >= 0);

    // Single-click audition only returns AuditionAudio for audio files
    REQUIRE(model.auditionIndex(kickIdx).kind == BrowserActionKind::AuditionAudio);
    REQUIRE(model.auditionIndex(percIdx).kind == BrowserActionKind::None);
    REQUIRE(model.auditionIndex(pluginIdx).kind == BrowserActionKind::None);

    // Activate audio loads audio; activate plugin loads instrument
    REQUIRE(model.activateIndex(kickIdx).kind == BrowserActionKind::LoadAudio);
    REQUIRE(model.activateIndex(pluginIdx).kind == BrowserActionKind::LoadInstrument);

    // Scroll clamping & ensureVisible
    model.scrollBy(4, 6);
    REQUIRE(model.scrollOffset() == 4);
    model.ensureVisible(1, 6);
    REQUIRE(model.scrollOffset() == 1);
    model.scrollBy(1000, 6);
    REQUIRE(model.scrollOffset() == model.itemCount() - 6);

    // Descend into Perc/ then ascend back to root
    const auto desc = model.activateIndex(percIdx);
    REQUIRE(desc.kind == BrowserActionKind::ChangedDirectory);
    REQUIRE(model.currentDirectory() == sub.string());
    REQUIRE(model.ascendToParent());
    REQUIRE(model.currentDirectory() == root.string());
}
