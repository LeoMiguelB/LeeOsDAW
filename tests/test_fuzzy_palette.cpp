#include <catch2/catch_test_macros.hpp>

#include "model/FuzzyPalette.h"

#include <string>
#include <vector>

using namespace leeos;

namespace
{

std::vector<FuzzyEntry> makeSampleEntries()
{
    std::vector<FuzzyEntry> entries;

    FuzzyEntry e0;
    e0.kind = FuzzyEntryKind::Action;
    e0.id = ":cut";
    e0.label = "Cut Self";
    e0.detail = "Channel Action";
    e0.payload = ":cut";
    entries.push_back(std::move(e0));

    FuzzyEntry e1;
    e1.kind = FuzzyEntryKind::Action;
    e1.id = ":exec";
    e1.label = "Execute Custom Task";
    e1.detail = "Utility";
    e1.payload = ":exec";
    entries.push_back(std::move(e1));

    FuzzyEntry e2;
    e2.kind = FuzzyEntryKind::Plugin;
    e2.id = "plugin.saturator";
    e2.label = "Saturator";
    e2.detail = "AnalogLab / CLAP";
    e2.isInstrument = false;
    entries.push_back(std::move(e2));

    FuzzyEntry e3;
    e3.kind = FuzzyEntryKind::Plugin;
    e3.id = "plugin.bass_auto_tune";
    e3.label = "Bass Auto Tune";
    e3.detail = "PitchWorks / VST3";
    e3.isInstrument = false;
    entries.push_back(std::move(e3));

    FuzzyEntry e4;
    e4.kind = FuzzyEntryKind::Parameter;
    e4.id = "param:0:42";
    e4.label = "Filter Cutoff";
    e4.detail = "Synth Slot 1";
    e4.paramId = 42;
    e4.slotIndex = 0;
    entries.push_back(std::move(e4));

    FuzzyEntry e5;
    e5.kind = FuzzyEntryKind::Sample;
    e5.id = "/samples/drums/808_kick.wav";
    e5.label = "808_kick.wav";
    e5.detail = "/samples/drums";
    e5.payload = "/samples/drums/808_kick.wav";
    entries.push_back(std::move(e5));

    return entries;
}

} // namespace

TEST_CASE("FuzzyEntryKind labels", "[fuzzy]")
{
    REQUIRE(std::string(fuzzyEntryKindLabel(FuzzyEntryKind::Action)) == "ACTION");
    REQUIRE(std::string(fuzzyEntryKindLabel(FuzzyEntryKind::Plugin)) == "PLUGIN");
    REQUIRE(std::string(fuzzyEntryKindLabel(FuzzyEntryKind::Parameter)) == "PARAM");
    REQUIRE(std::string(fuzzyEntryKindLabel(FuzzyEntryKind::Sample)) == "SAMPLE");
}

TEST_CASE("FuzzyMatcher subsequence matching and rejection", "[fuzzy]")
{
    SECTION("Empty query matches anything with score 0")
    {
        auto s1 = FuzzyMatcher::score("", "Saturator");
        auto s2 = FuzzyMatcher::score("", "");
        REQUIRE(s1.has_value());
        REQUIRE(*s1 == 0);
        REQUIRE(s2.has_value());
        REQUIRE(*s2 == 0);
    }

    SECTION("Case-insensitive subsequence matching")
    {
        REQUIRE(FuzzyMatcher::score("sat", "Saturator").has_value());
        REQUIRE(FuzzyMatcher::score("SAT", "saturator").has_value());
        REQUIRE(FuzzyMatcher::score("sTr", "Saturator").has_value());
        REQUIRE(FuzzyMatcher::score("808kw", "808_kick.wav").has_value());
    }

    SECTION("Non-subsequence queries return std::nullopt")
    {
        REQUIRE_FALSE(FuzzyMatcher::score("xyz", "Saturator").has_value());
        REQUIRE_FALSE(FuzzyMatcher::score("tas", "Saturator").has_value());
        REQUIRE_FALSE(FuzzyMatcher::score("Saturators", "Saturator").has_value());
        REQUIRE_FALSE(FuzzyMatcher::score("a", "").has_value());
    }
}

TEST_CASE("FuzzyMatcher ranking favors prefix, word-boundary, consecutive, and shorter matches", "[fuzzy]")
{
    SECTION("Prefix and consecutive beats scattered word matches")
    {
        auto satScore = FuzzyMatcher::score("sat", "Saturator");
        auto scatteredScore = FuzzyMatcher::score("sat", "Bass Auto Tune");
        REQUIRE(satScore.has_value());
        REQUIRE(scatteredScore.has_value());
        REQUIRE(*satScore > *scatteredScore);
    }

    SECTION("Start-of-string and shorter beats mid-string match")
    {
        auto cutSelf = FuzzyMatcher::score("cut", "Cut Self");
        auto execCustom = FuzzyMatcher::score("cut", "Execute Custom Task");
        REQUIRE(cutSelf.has_value());
        REQUIRE(execCustom.has_value());
        REQUIRE(*cutSelf > *execCustom);
    }

    SECTION("Exact match beats longer prefix match")
    {
        auto exact = FuzzyMatcher::score("bpm", "bpm");
        auto prefix = FuzzyMatcher::score("bpm", "bpm_master");
        REQUIRE(exact.has_value());
        REQUIRE(prefix.has_value());
        REQUIRE(*exact > *prefix);
    }

    SECTION("Word boundary match beats mid-word match of equal length")
    {
        auto boundary = FuzzyMatcher::score("cut", "ax_cut_zz");
        auto midWord = FuzzyMatcher::score("cut", "axxcutzzz");
        REQUIRE(boundary.has_value());
        REQUIRE(midWord.has_value());
        REQUIRE(*boundary > *midWord);
    }

    SECTION("Optimal alignment prefers later consecutive word boundary over earlier scattered match")
    {
        auto aligned = FuzzyMatcher::score("cut", "cat_cut");
        auto scatteredOnly = FuzzyMatcher::score("cut", "cat_xut");
        REQUIRE(aligned.has_value());
        REQUIRE(scatteredOnly.has_value());
        REQUIRE(*aligned > *scatteredOnly);
    }
}

TEST_CASE("FuzzyPaletteModel incremental typing, selection navigation, and empty states", "[fuzzy]")
{
    FuzzyPaletteModel model;

    SECTION("Empty model safety")
    {
        REQUIRE(model.entryCount() == 0);
        REQUIRE(model.matches().empty());
        REQUIRE(model.selectedEntry() == nullptr);
        model.moveSelection(1);
        model.moveSelection(-1);
        REQUIRE(model.selectedEntry() == nullptr);
        model.backspace();
        REQUIRE(model.query().empty());
    }

    model.setEntries(makeSampleEntries());

    SECTION("Empty query lists all entries in original order")
    {
        REQUIRE(model.entryCount() == 6);
        REQUIRE(model.matches().size() == 6);
        REQUIRE(model.selectedIndex() == 0);
        REQUIRE(model.selectedEntry() != nullptr);
        REQUIRE(model.selectedEntry()->label == "Cut Self");
        REQUIRE(model.entryAt(2).label == "Saturator");
    }

    SECTION("Incremental typing ranks best match first and backspace widens results")
    {
        model.appendChar('s');
        model.appendChar('a');
        model.appendChar('t');

        REQUIRE(model.query() == "sat");
        REQUIRE(model.matches().size() >= 2);
        REQUIRE(model.selectedIndex() == 0);
        REQUIRE(model.selectedEntry() != nullptr);
        REQUIRE(model.selectedEntry()->label == "Saturator");

        // Second match should be Bass Auto Tune.
        model.moveSelection(1);
        REQUIRE(model.selectedIndex() == 1);
        REQUIRE(model.selectedEntry() != nullptr);
        REQUIRE(model.selectedEntry()->label == "Bass Auto Tune");

        // Backspacing reduces query and resets selection to 0.
        model.backspace();
        REQUIRE(model.query() == "sa");
        REQUIRE(model.selectedIndex() == 0);

        // Clearing restores all entries.
        model.clear();
        REQUIRE(model.query().empty());
        REQUIRE(model.matches().size() == model.entryCount());
        REQUIRE(model.selectedIndex() == 0);
    }

    SECTION("Selection navigation wraps cleanly in both directions")
    {
        model.setQuery("cut");
        REQUIRE(model.matches().size() >= 2);
        REQUIRE(model.selectedEntry() != nullptr);
        REQUIRE(model.selectedEntry()->label == "Cut Self");

        const int count = static_cast<int>(model.matches().size());
        model.moveSelection(-1);
        REQUIRE(model.selectedIndex() == count - 1);

        model.moveSelection(1);
        REQUIRE(model.selectedIndex() == 0);

        model.moveSelection(count + 1);
        REQUIRE(model.selectedIndex() == 1);
    }

    SECTION("No matches yields empty list and nullptr selectedEntry")
    {
        model.setQuery("zzzz_no_match_999");
        REQUIRE(model.matches().empty());
        REQUIRE(model.selectedEntry() == nullptr);

        model.moveSelection(1);
        model.moveSelection(-3);
        REQUIRE(model.selectedEntry() == nullptr);
        REQUIRE(model.selectedIndex() == 0);
    }
}

TEST_CASE("FuzzyPaletteModel Selector tabs, shortcutHint, scroll auto-follow, and half-page navigation", "[fuzzy]")
{
    FuzzyPaletteModel model;
    model.setTabFilterEnabled(true);
    model.setContextTitle("Command & Plugin Selector");
    model.setEmptyHint("No plugins found — run :paths or :scan! to add plugin folders");
    model.setVisibleRows(4);

    std::vector<FuzzyEntry> entries;
    for (int i = 0; i < 6; ++i)
        entries.push_back(FuzzyEntry{FuzzyEntryKind::Action, "act" + std::to_string(i), "Action " + std::to_string(i), "Cat", "p", "g" + std::to_string(i)});
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Plugin, "fx1", "MyReverb", "CLAP · Effect", "fx:fx1", "CLAP", 0, -1, false});
    entries.push_back(FuzzyEntry{FuzzyEntryKind::Plugin, "inst1", "MySynth", "VST3 · Instrument", "inst:inst1", "VST3", 0, -1, true});
    model.setEntries(std::move(entries));

    REQUIRE(model.matches().size() == 8);
    REQUIRE(model.scrollOffset() == 0);

    // Move past visibleRows (4) -> scrollOffset follows selectedIndex
    model.moveSelection(5);
    REQUIRE(model.selectedIndex() == 5);
    REQUIRE(model.scrollOffset() == 2);

    // Half-page up/down
    model.pageSelection(-1);
    REQUIRE(model.selectedIndex() == 3);
    model.pageSelection(1);
    REQUIRE(model.selectedIndex() == 5);

    // Tab cycling: All -> Effects -> Instruments -> Actions -> All
    REQUIRE(model.activeTab() == SelectorTab::All);
    model.cycleTab(1);
    REQUIRE(model.activeTab() == SelectorTab::Effects);
    REQUIRE(model.matches().size() == 1);
    REQUIRE(model.selectedEntry()->label == "MyReverb");

    model.cycleTab(1);
    REQUIRE(model.activeTab() == SelectorTab::Instruments);
    REQUIRE(model.matches().size() == 1);
    REQUIRE(model.selectedEntry()->label == "MySynth");

    model.cycleTab(1);
    REQUIRE(model.activeTab() == SelectorTab::Actions);
    REQUIRE(model.matches().size() == 6);

    model.cycleTab(1);
    REQUIRE(model.activeTab() == SelectorTab::All);
    REQUIRE(model.matches().size() == 8);

    // Shortcut hint matching
    model.setQuery("VST3");
    REQUIRE(model.matches().size() == 1);
    REQUIRE(model.selectedEntry()->label == "MySynth");
}

TEST_CASE("FuzzyMatcher scoreWithPositions and scoreMultiToken return accurate highlights", "[fuzzy]")
{
    auto detail = FuzzyMatcher::scoreWithPositions("snr", "Snare_Tight_03.wav");
    REQUIRE(detail.has_value());
    REQUIRE(detail->positions.size() == 3);
    REQUIRE(detail->positions[0] == 0); // 'S'
    REQUIRE(detail->positions[1] == 1); // 'n'
    REQUIRE(detail->positions[2] == 3); // 'r'

    auto multi = FuzzyMatcher::scoreMultiToken("tight snare", "Snare_Tight_03.wav");
    REQUIRE(multi.has_value());
    REQUIRE(multi->positions.size() == 10);
    REQUIRE(multi->positions.front() == 0);

    // Every token must match.
    REQUIRE_FALSE(FuzzyMatcher::scoreMultiToken("snare zzz", "Snare_Tight_03.wav").has_value());

    // Empty / whitespace-only query matches with zero positions.
    auto empty = FuzzyMatcher::scoreMultiToken("   ", "Snare_Tight_03.wav");
    REQUIRE(empty.has_value());
    REQUIRE(empty->score == 0);
    REQUIRE(empty->positions.empty());
}
