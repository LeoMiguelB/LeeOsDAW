#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace leeos
{

enum class FuzzyEntryKind : uint8_t
{
    Action,
    Plugin,
    Parameter,
    Sample
};

inline const char* fuzzyEntryKindLabel(FuzzyEntryKind kind) noexcept
{
    switch (kind)
    {
        case FuzzyEntryKind::Action:    return "ACTION";
        case FuzzyEntryKind::Plugin:    return "PLUGIN";
        case FuzzyEntryKind::Parameter: return "PARAM";
        case FuzzyEntryKind::Sample:    return "SAMPLE";
    }
    return "ACTION";
}

enum class SelectorTab : uint8_t
{
    All,
    Effects,
    Instruments,
    Actions
};

inline const char* selectorTabLabel(SelectorTab tab) noexcept
{
    switch (tab)
    {
        case SelectorTab::All:         return "All";
        case SelectorTab::Effects:     return "Effects";
        case SelectorTab::Instruments: return "Instruments";
        case SelectorTab::Actions:     return "Actions";
    }
    return "All";
}

struct FuzzyEntry
{
    FuzzyEntryKind kind = FuzzyEntryKind::Action;
    std::string id;
    std::string label;
    std::string detail;
    std::string payload;
    std::string shortcutHint;
    uint32_t paramId = 0;
    int slotIndex = -1;
    bool isInstrument = false;
};

struct FuzzyMatch
{
    size_t entryIndex = 0;
    int score = 0;
};

struct FuzzyMatchDetail
{
    int score = 0;
    std::vector<uint16_t> positions;
};

class FuzzyMatcher
{
public:
    static std::optional<int> score(std::string_view query, std::string_view candidate) noexcept;
    static std::optional<FuzzyMatchDetail> scoreWithPositions(std::string_view query, std::string_view candidate);
    static std::optional<FuzzyMatchDetail> scoreMultiToken(std::string_view query, std::string_view candidate);
};

class FuzzyPaletteModel
{
public:
    void setEntries(std::vector<FuzzyEntry> entries);
    void setQuery(std::string query);
    void appendChar(char ch);
    void backspace();
    void clear();
    void moveSelection(int delta) noexcept;
    void pageSelection(int direction) noexcept;
    void scrollBy(int delta) noexcept;
    void setVisibleRows(int rows) noexcept;
    void setTabFilterEnabled(bool enabled) noexcept;
    void setActiveTab(SelectorTab tab);
    void cycleTab(int delta = 1);
    void setContextTitle(std::string title);
    void setEmptyHint(std::string hint);

    const std::string& query() const noexcept { return query_; }
    int selectedIndex() const noexcept { return selectedIndex_; }
    int scrollOffset() const noexcept { return scrollOffset_; }
    int visibleRows() const noexcept { return visibleRows_; }
    bool tabFilterEnabled() const noexcept { return tabFilterEnabled_; }
    SelectorTab activeTab() const noexcept { return activeTab_; }
    const std::string& contextTitle() const noexcept { return contextTitle_; }
    const std::string& emptyHint() const noexcept { return emptyHint_; }
    const std::vector<FuzzyMatch>& matches() const noexcept { return matches_; }
    const FuzzyEntry* selectedEntry() const noexcept;
    const FuzzyEntry& entryAt(size_t index) const noexcept { return entries_[index]; }
    size_t entryCount() const noexcept { return entries_.size(); }

private:
    void recomputeMatches();
    void ensureSelectionVisible() noexcept;
    bool matchesActiveTab(const FuzzyEntry& entry) const noexcept;

    std::vector<FuzzyEntry> entries_;
    std::string query_;
    std::vector<FuzzyMatch> matches_;
    int selectedIndex_ = 0;
    int scrollOffset_ = 0;
    int visibleRows_ = 10;
    bool tabFilterEnabled_ = false;
    SelectorTab activeTab_ = SelectorTab::All;
    std::string contextTitle_;
    std::string emptyHint_;
};

} // namespace leeos
