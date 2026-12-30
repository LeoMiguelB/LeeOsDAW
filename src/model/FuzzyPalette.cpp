#include "FuzzyPalette.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace leeos
{

namespace
{

constexpr char asciiLower(char c) noexcept
{
    const auto uc = static_cast<unsigned char>(c);
    if (uc >= 'A' && uc <= 'Z')
        return static_cast<char>(uc + ('a' - 'A'));
    return c;
}

constexpr bool asciiIsLower(char c) noexcept
{
    const auto uc = static_cast<unsigned char>(c);
    return uc >= 'a' && uc <= 'z';
}

constexpr bool asciiIsUpper(char c) noexcept
{
    const auto uc = static_cast<unsigned char>(c);
    return uc >= 'A' && uc <= 'Z';
}

constexpr bool isWordSeparator(char c) noexcept
{
    return c == ' ' || c == '_' || c == '-' || c == '/' || c == ':' || c == '.';
}

constexpr int kBaseMatchScore     = 10;
constexpr int kStartOfStringBonus = 30;
constexpr int kWordBoundaryBonus  = 20;
constexpr int kCamelCaseBonus     = 12;
constexpr int kConsecutiveBonus   = 15;
constexpr int kExactCaseBonus     = 2;
constexpr int kExactMatchBonus    = 50;
constexpr int kMaxLeadingPenalty  = 10;
constexpr int kMaxGapPenalty      = 12;
constexpr int kDetailScorePenalty = 20;

int positionBonus(std::string_view candidate, size_t idx, char queryChar) noexcept
{
    int bonus = kBaseMatchScore;
    if (idx == 0)
    {
        bonus += kStartOfStringBonus;
    }
    else
    {
        const char prev = candidate[idx - 1];
        if (isWordSeparator(prev))
            bonus += kWordBoundaryBonus;
        else if (asciiIsLower(prev) && asciiIsUpper(candidate[idx]))
            bonus += kCamelCaseBonus;
    }

    if (candidate[idx] == queryChar)
        bonus += kExactCaseBonus;

    return bonus;
}

int scoreGreedy(std::string_view query, std::string_view candidate) noexcept
{
    int total = 0;
    size_t prevMatchIdx = 0;
    bool hasPrev = false;
    size_t cIdx = 0;

    for (size_t qIdx = 0; qIdx < query.size(); ++qIdx)
    {
        const char qLow = asciiLower(query[qIdx]);
        while (cIdx < candidate.size() && asciiLower(candidate[cIdx]) != qLow)
            ++cIdx;

        total += positionBonus(candidate, cIdx, query[qIdx]);
        if (!hasPrev)
        {
            total -= std::min(static_cast<int>(cIdx), kMaxLeadingPenalty);
            hasPrev = true;
        }
        else if (cIdx == prevMatchIdx + 1)
        {
            total += kConsecutiveBonus;
        }
        else
        {
            const int gap = static_cast<int>(cIdx - prevMatchIdx - 1);
            total -= std::min(gap, kMaxGapPenalty);
        }

        prevMatchIdx = cIdx;
        ++cIdx;
    }

    total -= static_cast<int>(candidate.size() - query.size());
    if (query.size() == candidate.size())
        total += kExactMatchBonus;

    return total;
}

} // namespace

std::optional<int> FuzzyMatcher::score(std::string_view query, std::string_view candidate) noexcept
{
    if (query.empty())
        return 0;

    if (query.size() > candidate.size())
        return std::nullopt;

    // Fast subsequence verification pass.
    {
        size_t qIdx = 0;
        for (size_t cIdx = 0; cIdx < candidate.size() && qIdx < query.size(); ++cIdx)
        {
            if (asciiLower(candidate[cIdx]) == asciiLower(query[qIdx]))
                ++qIdx;
        }
        if (qIdx != query.size())
            return std::nullopt;
    }

    constexpr size_t kMaxDpCandidateLen = 256;
    if (candidate.size() > kMaxDpCandidateLen)
        return scoreGreedy(query, candidate);

    // Zero-allocation optimal subsequence alignment DP over candidate positions.
    constexpr int kNegInf = std::numeric_limits<int>::min() / 4;
    std::array<int, kMaxDpCandidateLen> prevRow{};
    std::array<int, kMaxDpCandidateLen> currRow{};
    prevRow.fill(kNegInf);

    const size_t qLen = query.size();
    const size_t cLen = candidate.size();

    // First query character.
    const char firstLow = asciiLower(query[0]);
    for (size_t j = 0; j < cLen; ++j)
    {
        if (asciiLower(candidate[j]) == firstLow)
        {
            prevRow[j] = positionBonus(candidate, j, query[0])
                       - std::min(static_cast<int>(j), kMaxLeadingPenalty);
        }
    }

    // Remaining query characters.
    for (size_t i = 1; i < qLen; ++i)
    {
        currRow.fill(kNegInf);
        const char qLow = asciiLower(query[i]);

        for (size_t j = i; j < cLen; ++j)
        {
            if (asciiLower(candidate[j]) != qLow)
                continue;

            int bestPrev = kNegInf;
            for (size_t p = i - 1; p < j; ++p)
            {
                if (prevRow[p] <= kNegInf / 2)
                    continue;

                int transition = prevRow[p];
                if (p + 1 == j)
                {
                    transition += kConsecutiveBonus;
                }
                else
                {
                    const int gap = static_cast<int>(j - p - 1);
                    transition -= std::min(gap, kMaxGapPenalty);
                }

                if (transition > bestPrev)
                    bestPrev = transition;
            }

            if (bestPrev > kNegInf / 2)
                currRow[j] = bestPrev + positionBonus(candidate, j, query[i]);
        }

        prevRow = currRow;
    }

    int bestScore = kNegInf;
    for (size_t j = qLen - 1; j < cLen; ++j)
    {
        if (prevRow[j] > bestScore)
            bestScore = prevRow[j];
    }

    bestScore -= static_cast<int>(cLen - qLen);
    if (qLen == cLen)
        bestScore += kExactMatchBonus;

    return bestScore;
}

std::optional<FuzzyMatchDetail> FuzzyMatcher::scoreWithPositions(std::string_view query, std::string_view candidate)
{
    if (query.empty())
        return FuzzyMatchDetail{0, {}};
    if (query.size() > candidate.size())
        return std::nullopt;

    // Fast subsequence verification pass.
    {
        size_t qIdx = 0;
        for (size_t cIdx = 0; cIdx < candidate.size() && qIdx < query.size(); ++cIdx)
        {
            if (asciiLower(candidate[cIdx]) == asciiLower(query[qIdx]))
                ++qIdx;
        }
        if (qIdx != query.size())
            return std::nullopt;
    }

    constexpr size_t kMaxDpCandidateLen = 256;
    if (candidate.size() > kMaxDpCandidateLen)
    {
        FuzzyMatchDetail detail;
        detail.positions.reserve(query.size());
        int total = 0;
        size_t prevMatchIdx = 0;
        bool hasPrev = false;
        size_t cIdx = 0;

        for (size_t qIdx = 0; qIdx < query.size(); ++qIdx)
        {
            const char qLow = asciiLower(query[qIdx]);
            while (cIdx < candidate.size() && asciiLower(candidate[cIdx]) != qLow)
                ++cIdx;

            total += positionBonus(candidate, cIdx, query[qIdx]);
            if (!hasPrev)
            {
                total -= std::min(static_cast<int>(cIdx), kMaxLeadingPenalty);
                hasPrev = true;
            }
            else if (cIdx == prevMatchIdx + 1)
            {
                total += kConsecutiveBonus;
            }
            else
            {
                const int gap = static_cast<int>(cIdx - prevMatchIdx - 1);
                total -= std::min(gap, kMaxGapPenalty);
            }

            if (cIdx <= std::numeric_limits<uint16_t>::max())
                detail.positions.push_back(static_cast<uint16_t>(cIdx));
            prevMatchIdx = cIdx;
            ++cIdx;
        }

        total -= static_cast<int>(candidate.size() - query.size());
        if (query.size() == candidate.size())
            total += kExactMatchBonus;
        detail.score = total;
        return detail;
    }

    constexpr int kNegInf = std::numeric_limits<int>::min() / 4;
    const size_t qLen = query.size();
    const size_t cLen = candidate.size();

    std::vector<int> prevRow(cLen, kNegInf);
    std::vector<int> currRow(cLen, kNegInf);
    std::vector<int16_t> parent(qLen * cLen, -1);

    const char firstLow = asciiLower(query[0]);
    for (size_t j = 0; j < cLen; ++j)
    {
        if (asciiLower(candidate[j]) == firstLow)
        {
            prevRow[j] = positionBonus(candidate, j, query[0])
                       - std::min(static_cast<int>(j), kMaxLeadingPenalty);
        }
    }

    for (size_t i = 1; i < qLen; ++i)
    {
        std::fill(currRow.begin(), currRow.end(), kNegInf);
        const char qLow = asciiLower(query[i]);
        for (size_t j = i; j < cLen; ++j)
        {
            if (asciiLower(candidate[j]) != qLow)
                continue;

            int bestPrev = kNegInf;
            int16_t bestP = -1;
            for (size_t p = i - 1; p < j; ++p)
            {
                if (prevRow[p] <= kNegInf / 2)
                    continue;
                int transition = prevRow[p];
                if (p + 1 == j)
                    transition += kConsecutiveBonus;
                else
                    transition -= std::min(static_cast<int>(j - p - 1), kMaxGapPenalty);

                if (transition > bestPrev)
                {
                    bestPrev = transition;
                    bestP = static_cast<int16_t>(p);
                }
            }

            if (bestPrev > kNegInf / 2)
            {
                currRow[j] = bestPrev + positionBonus(candidate, j, query[i]);
                parent[i * cLen + j] = bestP;
            }
        }
        prevRow.swap(currRow);
    }

    int bestScore = kNegInf;
    size_t bestEnd = qLen - 1;
    for (size_t j = qLen - 1; j < cLen; ++j)
    {
        if (prevRow[j] > bestScore)
        {
            bestScore = prevRow[j];
            bestEnd = j;
        }
    }

    FuzzyMatchDetail detail;
    detail.positions.resize(qLen);
    size_t col = bestEnd;
    for (size_t i = qLen; i-- > 0;)
    {
        detail.positions[i] = static_cast<uint16_t>(col);
        if (i > 0)
            col = static_cast<size_t>(parent[i * cLen + col]);
    }

    bestScore -= static_cast<int>(cLen - qLen);
    if (qLen == cLen)
        bestScore += kExactMatchBonus;
    detail.score = bestScore;
    return detail;
}

std::optional<FuzzyMatchDetail> FuzzyMatcher::scoreMultiToken(std::string_view query, std::string_view candidate)
{
    FuzzyMatchDetail total;
    size_t pos = 0;
    bool anyToken = false;

    while (pos < query.size())
    {
        while (pos < query.size() && (query[pos] == ' ' || query[pos] == '\t'))
            ++pos;
        if (pos >= query.size())
            break;

        const size_t start = pos;
        while (pos < query.size() && query[pos] != ' ' && query[pos] != '\t')
            ++pos;

        const std::string_view token = query.substr(start, pos - start);
        anyToken = true;
        auto match = scoreWithPositions(token, candidate);
        if (!match.has_value())
            return std::nullopt;

        total.score += match->score;
        total.positions.insert(total.positions.end(), match->positions.begin(), match->positions.end());
    }

    if (!anyToken)
        return FuzzyMatchDetail{0, {}};

    std::sort(total.positions.begin(), total.positions.end());
    total.positions.erase(std::unique(total.positions.begin(), total.positions.end()), total.positions.end());
    return total;
}

void FuzzyPaletteModel::setEntries(std::vector<FuzzyEntry> entries)
{
    entries_ = std::move(entries);
    recomputeMatches();
}

void FuzzyPaletteModel::setQuery(std::string query)
{
    query_ = std::move(query);
    recomputeMatches();
}

void FuzzyPaletteModel::appendChar(char ch)
{
    query_.push_back(ch);
    recomputeMatches();
}

void FuzzyPaletteModel::backspace()
{
    if (query_.empty())
        return;

    query_.pop_back();
    recomputeMatches();
}

void FuzzyPaletteModel::clear()
{
    query_.clear();
    recomputeMatches();
}

void FuzzyPaletteModel::moveSelection(int delta) noexcept
{
    const int count = static_cast<int>(matches_.size());
    if (count <= 0)
    {
        selectedIndex_ = 0;
        scrollOffset_ = 0;
        return;
    }

    int next = (selectedIndex_ + delta) % count;
    if (next < 0)
        next += count;
    selectedIndex_ = next;
    ensureSelectionVisible();
}

void FuzzyPaletteModel::pageSelection(int direction) noexcept
{
    const int count = static_cast<int>(matches_.size());
    if (count <= 0)
    {
        selectedIndex_ = 0;
        scrollOffset_ = 0;
        return;
    }
    const int step = std::max(1, visibleRows_ / 2);
    const int delta = (direction >= 0) ? step : -step;
    selectedIndex_ = std::clamp(selectedIndex_ + delta, 0, count - 1);
    ensureSelectionVisible();
}

void FuzzyPaletteModel::scrollBy(int delta) noexcept
{
    const int count = static_cast<int>(matches_.size());
    const int maxOffset = std::max(0, count - std::max(1, visibleRows_));
    scrollOffset_ = std::clamp(scrollOffset_ + delta, 0, maxOffset);
}

void FuzzyPaletteModel::setVisibleRows(int rows) noexcept
{
    visibleRows_ = std::max(1, rows);
    ensureSelectionVisible();
}

void FuzzyPaletteModel::setTabFilterEnabled(bool enabled) noexcept
{
    if (tabFilterEnabled_ != enabled)
    {
        tabFilterEnabled_ = enabled;
        if (!enabled)
            activeTab_ = SelectorTab::All;
        recomputeMatches();
    }
}

void FuzzyPaletteModel::setActiveTab(SelectorTab tab)
{
    if (activeTab_ != tab)
    {
        activeTab_ = tab;
        recomputeMatches();
    }
}

void FuzzyPaletteModel::cycleTab(int delta)
{
    if (!tabFilterEnabled_)
        return;
    constexpr int kNumTabs = 4;
    int idx = static_cast<int>(activeTab_);
    idx = (idx + delta) % kNumTabs;
    if (idx < 0)
        idx += kNumTabs;
    setActiveTab(static_cast<SelectorTab>(idx));
}

void FuzzyPaletteModel::setContextTitle(std::string title)
{
    contextTitle_ = std::move(title);
}

void FuzzyPaletteModel::setEmptyHint(std::string hint)
{
    emptyHint_ = std::move(hint);
}

void FuzzyPaletteModel::ensureSelectionVisible() noexcept
{
    const int count = static_cast<int>(matches_.size());
    const int vis = std::max(1, visibleRows_);
    const int maxOffset = std::max(0, count - vis);
    if (selectedIndex_ < scrollOffset_)
        scrollOffset_ = selectedIndex_;
    else if (selectedIndex_ >= scrollOffset_ + vis)
        scrollOffset_ = selectedIndex_ - vis + 1;
    scrollOffset_ = std::clamp(scrollOffset_, 0, maxOffset);
}

bool FuzzyPaletteModel::matchesActiveTab(const FuzzyEntry& entry) const noexcept
{
    if (!tabFilterEnabled_ || activeTab_ == SelectorTab::All)
        return true;
    switch (activeTab_)
    {
        case SelectorTab::Effects:
            return entry.kind == FuzzyEntryKind::Plugin && !entry.isInstrument;
        case SelectorTab::Instruments:
            return entry.kind == FuzzyEntryKind::Plugin && entry.isInstrument;
        case SelectorTab::Actions:
            return entry.kind == FuzzyEntryKind::Action || entry.kind == FuzzyEntryKind::Parameter;
        case SelectorTab::All:
            return true;
    }
    return true;
}

const FuzzyEntry* FuzzyPaletteModel::selectedEntry() const noexcept
{
    if (matches_.empty())
        return nullptr;

    if (selectedIndex_ < 0 || static_cast<size_t>(selectedIndex_) >= matches_.size())
        return nullptr;

    return &entries_[matches_[static_cast<size_t>(selectedIndex_)].entryIndex];
}

void FuzzyPaletteModel::recomputeMatches()
{
    matches_.clear();
    matches_.reserve(entries_.size());

    if (query_.empty())
    {
        for (size_t i = 0; i < entries_.size(); ++i)
        {
            if (matchesActiveTab(entries_[i]))
                matches_.push_back(FuzzyMatch{i, 0});
        }
        selectedIndex_ = 0;
        scrollOffset_ = 0;
        return;
    }

    for (size_t i = 0; i < entries_.size(); ++i)
    {
        const auto& entry = entries_[i];
        if (!matchesActiveTab(entry))
            continue;
        if (auto labelScore = FuzzyMatcher::score(query_, entry.label))
        {
            matches_.push_back(FuzzyMatch{i, *labelScore});
        }
        else if (!entry.detail.empty())
        {
            if (auto detailScore = FuzzyMatcher::score(query_, entry.detail))
                matches_.push_back(FuzzyMatch{i, *detailScore - kDetailScorePenalty});
        }
        else if (!entry.shortcutHint.empty())
        {
            if (auto hintScore = FuzzyMatcher::score(query_, entry.shortcutHint))
                matches_.push_back(FuzzyMatch{i, *hintScore - kDetailScorePenalty});
        }
    }

    std::stable_sort(matches_.begin(), matches_.end(),
        [](const FuzzyMatch& a, const FuzzyMatch& b) noexcept
        {
            if (a.score != b.score)
                return a.score > b.score;
            return a.entryIndex < b.entryIndex;
        });

    selectedIndex_ = 0;
    scrollOffset_ = 0;
}

} // namespace leeos
