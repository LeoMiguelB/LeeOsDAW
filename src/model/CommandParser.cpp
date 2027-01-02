#include "CommandParser.h"
#include "PathsManagerModel.h"
#include "../engine/EngineConstants.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace leeos
{
namespace
{

std::string toLowerAscii(std::string_view sv)
{
    std::string out(sv);
    for (char& c : out)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string_view trimWhitespace(std::string_view sv)
{
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())))
    {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())))
    {
        sv.remove_suffix(1);
    }
    return sv;
}

bool tokenize(std::string_view input, std::vector<std::string>& tokens, std::string& error)
{
    tokens.clear();
    size_t i = 0;
    const size_t n = input.size();

    while (i < n)
    {
        while (i < n && std::isspace(static_cast<unsigned char>(input[i])))
        {
            ++i;
        }
        if (i >= n)
        {
            break;
        }

        const char quote = input[i];
        if (quote == '"' || quote == '\'')
        {
            ++i;
            std::string tok;
            bool closed = false;
            while (i < n)
            {
                if (input[i] == quote)
                {
                    closed = true;
                    ++i;
                    break;
                }
                tok.push_back(input[i]);
                ++i;
            }
            if (!closed)
            {
                error = "Unterminated quote in command";
                return false;
            }
            tokens.push_back(std::move(tok));
        }
        else
        {
            const size_t start = i;
            while (i < n && !std::isspace(static_cast<unsigned char>(input[i])))
            {
                ++i;
            }
            tokens.emplace_back(input.substr(start, i - start));
        }
    }

    return true;
}

bool parseInt(std::string_view sv, int& out)
{
    if (sv.empty())
    {
        return false;
    }
    const char* begin = sv.data();
    const char* end = sv.data() + sv.size();
    auto [ptr, ec] = std::from_chars(begin, end, out);
    return ec == std::errc{} && ptr == end;
}

bool parseDouble(std::string_view sv, double& out)
{
    if (sv.empty())
    {
        return false;
    }
    std::string tmp(sv);
    char* endPtr = nullptr;
    const double val = std::strtod(tmp.c_str(), &endPtr);
    if (endPtr != tmp.c_str() + tmp.size() || !std::isfinite(val))
    {
        return false;
    }
    out = val;
    return true;
}

bool parseChannelIndex(std::string_view sv, int& zeroBasedChannel)
{
    int ch = 0;
    if (!parseInt(sv, ch) || ch < 1 || ch > kMaxChannels)
    {
        return false;
    }
    zeroBasedChannel = ch - 1;
    return true;
}

bool parseInsertOrMaster(std::string_view sv, int& nodeId, bool allowMaster)
{
    const std::string lower = toLowerAscii(sv);
    if (allowMaster && (lower == "master" || lower == "0"))
    {
        nodeId = kMasterNodeId;
        return true;
    }
    if (lower.rfind("ins", 0) == 0 && lower.size() > 3)
    {
        int ins = 0;
        if (parseInt(std::string_view(lower).substr(3), ins) && ins >= 1 && ins <= kNumMixerInserts)
        {
            nodeId = ins;
            return true;
        }
        return false;
    }
    int ins = 0;
    if (parseInt(lower, ins) && ins >= 1 && ins <= kNumMixerInserts)
    {
        nodeId = ins;
        return true;
    }
    return false;
}

bool parseCommandTarget(std::string_view sv, CommandTarget& target)
{
    const std::string lower = toLowerAscii(sv);
    if (lower == "master")
    {
        target = CommandTarget{TargetKind::Master, 0};
        return true;
    }
    if (lower.rfind("ins", 0) == 0 && lower.size() > 3)
    {
        int ins = 0;
        if (parseInt(std::string_view(lower).substr(3), ins) && ins >= 1 && ins <= kNumMixerInserts)
        {
            target = CommandTarget{TargetKind::MixerInsert, ins};
            return true;
        }
        return false;
    }
    int ch = 0;
    if (parseChannelIndex(sv, ch))
    {
        target = CommandTarget{TargetKind::Channel, ch};
        return true;
    }
    return false;
}

} // namespace

ParseResult CommandParser::parse(std::string_view input)
{
    std::string_view trimmed = trimWhitespace(input);
    while (!trimmed.empty() && trimmed.front() == ':')
    {
        trimmed.remove_prefix(1);
    }
    trimmed = trimWhitespace(trimmed);

    if (trimmed.empty())
    {
        return {std::nullopt, "Empty command"};
    }

    std::vector<std::string> tokens;
    std::string tokError;
    if (!tokenize(trimmed, tokens, tokError))
    {
        return {std::nullopt, tokError};
    }

    if (tokens.empty())
    {
        return {std::nullopt, "Empty command"};
    }

    const std::string cmdName = toLowerAscii(tokens[0]);

    if (cmdName == "q" || cmdName == "quit")
    {
        if (tokens.size() != 1)
        {
            return {std::nullopt, "Usage: :quit"};
        }
        return {cmd::Quit{false}, {}};
    }

    if (cmdName == "q!" || cmdName == "quit!")
    {
        if (tokens.size() != 1)
        {
            return {std::nullopt, "Usage: :q!"};
        }
        return {cmd::Quit{true}, {}};
    }

    if (cmdName == "wq")
    {
        if (tokens.size() != 1)
        {
            return {std::nullopt, "Usage: :wq"};
        }
        return {cmd::WriteAndQuit{}, {}};
    }

    if (cmdName == "bpm")
    {
        if (tokens.size() != 2)
        {
            return {std::nullopt, "Usage: :bpm <20..999>"};
        }
        double bpm = 0.0;
        if (!parseDouble(tokens[1], bpm) || bpm < 20.0 || bpm > 999.0)
        {
            return {std::nullopt, "BPM must be a finite number in [20, 999]"};
        }
        return {cmd::SetBpm{bpm}, {}};
    }

    if (cmdName == "steps")
    {
        if (tokens.size() != 2)
        {
            return {std::nullopt, "Usage: :steps <n>"};
        }
        int steps = 0;
        if (!parseInt(tokens[1], steps) || steps < 1)
        {
            return {std::nullopt, "Steps must be an integer >= 1"};
        }
        return {cmd::SetPatternLength{steps}, {}};
    }

    if (cmdName == "fill")
    {
        // :fill [<ch>] <every|clear> [<offset>] [replace|add|toggle]
        // FL-style preset: :fill 2 -> focused channel every 2 steps (hats),
        // :fill 3 4 -> channel 3 every 4 steps, :fill 2 4 1 add -> ch2, offbeat.
        const std::string usage = "Usage: :fill [<ch>] <every|clear> [<offset>] [replace|add|toggle]";
        if (tokens.size() < 2)
            return {std::nullopt, usage};

        size_t argCount = tokens.size() - 1;
        StepFillMode mode = StepFillMode::Replace;
        {
            const std::string last = toLowerAscii(tokens.back());
            if (last == "replace" || last == "add" || last == "toggle")
            {
                if (argCount < 2)
                    return {std::nullopt, usage};
                mode = (last == "add") ? StepFillMode::Add
                    : (last == "toggle") ? StepFillMode::Toggle
                                         : StepFillMode::Replace;
                --argCount;
            }
        }

        const auto focusedFill = [mode](int every, int offset) {
            return ParseResult{cmd::FillChannelSteps{0, 0, true, every, offset, mode, 0, -1}, {}};
        };
        const auto channelFill = [mode](int chZeroBased, int every, int offset) {
            return ParseResult{cmd::FillChannelSteps{chZeroBased, chZeroBased, false, every, offset, mode, 0, -1}, {}};
        };

        const std::string firstLower = toLowerAscii(tokens[1]);
        if (firstLower == "clear")
        {
            if (argCount != 1)
                return {std::nullopt, usage};
            return focusedFill(0, 0);
        }
        if (argCount == 2 && toLowerAscii(tokens[2]) == "clear")
        {
            int ch = 0;
            if (!parseChannelIndex(tokens[1], ch))
                return {std::nullopt, "Channel index must be in [1, 32]"};
            return channelFill(ch, 0, 0);
        }

        int values[3] = {0, 0, 0};
        if (argCount > 3)
            return {std::nullopt, usage};
        for (size_t i = 0; i < argCount; ++i)
        {
            if (!parseInt(tokens[1 + i], values[i]))
                return {std::nullopt, usage};
        }

        int every = 0;
        int offset = 0;
        int ch = 0;
        bool useFocused = true;
        if (argCount == 1)
        {
            every = values[0];
        }
        else
        {
            if (!parseChannelIndex(tokens[1], ch))
                return {std::nullopt, "Channel index must be in [1, 32]"};
            useFocused = false;
            every = values[1];
            offset = (argCount == 3) ? values[2] : 0;
        }

        if (every < 0)
            return {std::nullopt, "Fill interval (every) must be >= 0 (0 = clear)"};
        if (offset < 0 || (every > 0 && offset >= every) || (every == 0 && offset != 0))
            return {std::nullopt, "Fill offset must satisfy 0 <= offset < every"};

        return useFocused ? focusedFill(every, offset) : channelFill(ch, every, offset);
    }

    if (cmdName == "add")
    {
        std::string name;
        for (size_t i = 1; i < tokens.size(); ++i)
        {
            if (i > 1)
            {
                name.push_back(' ');
            }
            name += tokens[i];
        }
        return {cmd::AddChannel{std::move(name)}, {}};
    }

    if (cmdName == "delch")
    {
        if (tokens.size() == 1)
            return {cmd::DeleteChannel{0, true}, {}};
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :delch [ch]"};
        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
            return {std::nullopt, "Channel index must be in [1, 32]"};
        return {cmd::DeleteChannel{ch, false}, {}};
    }

    if (cmdName == "clonech")
    {
        if (tokens.size() == 1)
            return {cmd::CloneChannel{0, true}, {}};
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :clonech [ch]"};
        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
            return {std::nullopt, "Channel index must be in [1, 32]"};
        return {cmd::CloneChannel{ch, false}, {}};
    }

    if (cmdName == "movech")
    {
        if (tokens.size() != 3)
            return {std::nullopt, "Usage: :movech <from> <to>"};
        int fromCh = 0;
        int toCh = 0;
        if (!parseChannelIndex(tokens[1], fromCh) || !parseChannelIndex(tokens[2], toCh))
            return {std::nullopt, "Channel indices must be in [1, 32]"};
        return {cmd::MoveChannel{fromCh, toCh}, {}};
    }

    if (cmdName == "load")
    {
        if (tokens.size() == 1)
        {
            return {cmd::OpenSamplePicker{0, true, false}, {}};
        }
        if (tokens.size() == 2)
        {
            std::string_view arg = tokens[1];
            bool openOs = false;
            if (!arg.empty() && arg.back() == '!')
            {
                openOs = true;
                arg.remove_suffix(1);
            }
            int ch = 0;
            if (!parseChannelIndex(arg, ch))
            {
                return {std::nullopt, "Channel index must be in [1, 32]"};
            }
            return {cmd::OpenSamplePicker{ch, false, openOs}, {}};
        }
        if (tokens.size() != 3)
        {
            return {std::nullopt, "Usage: :load [ch] [path]"};
        }
        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
        {
            return {std::nullopt, "Channel index must be in [1, 32]"};
        }
        if (tokens[2].empty())
        {
            return {std::nullopt, "Sample path must not be empty"};
        }
        return {cmd::LoadSample{ch, tokens[2]}, {}};
    }

    if (cmdName == "load!")
    {
        if (tokens.size() == 1)
        {
            return {cmd::OpenSamplePicker{0, true, true}, {}};
        }
        if (tokens.size() == 2)
        {
            int ch = 0;
            if (!parseChannelIndex(tokens[1], ch))
            {
                return {std::nullopt, "Channel index must be in [1, 32]"};
            }
            return {cmd::OpenSamplePicker{ch, false, true}, {}};
        }
        return {std::nullopt, "Usage: :load! [ch]"};
    }

    if (cmdName == "pick" || cmdName == "samples")
    {
        if (tokens.size() == 1)
        {
            return {cmd::OpenSamplePicker{0, true, false}, {}};
        }
        if (tokens.size() == 2)
        {
            if (toLowerAscii(tokens[1]) == "os")
                return {cmd::OpenSamplePicker{0, true, true}, {}};
            int ch = 0;
            if (!parseChannelIndex(tokens[1], ch))
                return {std::nullopt, "Usage: :pick [ch|os]"};
            return {cmd::OpenSamplePicker{ch, false, false}, {}};
        }
        return {std::nullopt, "Usage: :pick [ch|os]"};
    }

    if (cmdName == "roots")
    {
        if (tokens.size() == 1 || (tokens.size() == 2 && toLowerAscii(tokens[1]) == "list"))
            return {cmd::ListLibraryRoots{}, {}};
        const std::string sub = toLowerAscii(tokens[1]);
        if (sub == "add")
        {
            if (tokens.size() == 2)
                return {cmd::OpenDirectoryPicker{static_cast<int>(DirectoryPickPurpose::AddSampleRoot), {}}, {}};
            std::string dir;
            for (size_t i = 2; i < tokens.size(); ++i)
            {
                if (i > 2) dir.push_back(' ');
                dir += tokens[i];
            }
            if (trimWhitespace(dir).empty())
                return {std::nullopt, "Root directory must not be empty"};
            return {cmd::AddLibraryRoot{std::move(dir)}, {}};
        }
        if (sub == "rm" || sub == "remove")
        {
            if (tokens.size() != 3)
                return {std::nullopt, "Usage: :roots rm <index>"};
            int idx = 0;
            if (!parseInt(tokens[2], idx) || idx < 1)
                return {std::nullopt, "Root index must be >= 1"};
            return {cmd::RemoveLibraryRoot{idx - 1}, {}};
        }
        return {std::nullopt, "Usage: :roots [list|add [dir]|rm <index>]"};
    }

    if (cmdName == "route")
    {
        if (tokens.size() != 3)
        {
            return {std::nullopt, "Usage: :route <ch|insU> <insV|master>"};
        }
        const std::string srcLower = toLowerAscii(tokens[1]);
        if (srcLower.rfind("ins", 0) == 0)
        {
            int fromNode = 0;
            int toNode = 0;
            if (!parseInsertOrMaster(srcLower, fromNode, false))
            {
                return {std::nullopt, "Source insert must be ins1..ins16"};
            }
            if (!parseInsertOrMaster(tokens[2], toNode, true))
            {
                return {std::nullopt, "Target must be ins1..ins16 or master"};
            }
            return {cmd::RouteMixerNode{fromNode, toNode}, {}};
        }

        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
        {
            return {std::nullopt, "Channel index must be in [1, 32]"};
        }
        int targetInsert = 0;
        if (!parseInsertOrMaster(tokens[2], targetInsert, true))
        {
            return {std::nullopt, "Target insert must be master, 0, or 1..16 / ins1..ins16"};
        }
        return {cmd::SetChannelInsert{ch, targetInsert}, {}};
    }

    if (cmdName == "vol")
    {
        if (tokens.size() != 3)
        {
            return {std::nullopt, "Usage: :vol <ch|insN|master> <dB>"};
        }
        CommandTarget target;
        if (!parseCommandTarget(tokens[1], target))
        {
            return {std::nullopt, "Invalid target (expected <ch>, ins<1..16>, or master)"};
        }
        double db = 0.0;
        if (!parseDouble(tokens[2], db) || db < -60.0 || db > 6.0)
        {
            return {std::nullopt, "Volume dB must be in [-60.0, +6.0]"};
        }
        return {cmd::SetFaderDb{target, static_cast<float>(db)}, {}};
    }

    if (cmdName == "pan")
    {
        if (tokens.size() != 3)
        {
            return {std::nullopt, "Usage: :pan <ch|insN|master> <-1..1>"};
        }
        CommandTarget target;
        if (!parseCommandTarget(tokens[1], target))
        {
            return {std::nullopt, "Invalid target (expected <ch>, ins<1..16>, or master)"};
        }
        double pan = 0.0;
        if (!parseDouble(tokens[2], pan) || pan < -1.0 || pan > 1.0)
        {
            return {std::nullopt, "Pan must be in [-1.0, +1.0]"};
        }
        return {cmd::SetPan{target, static_cast<float>(pan)}, {}};
    }

    if (cmdName == "cutself")
    {
        if (tokens.size() < 2 || tokens.size() > 3)
        {
            return {std::nullopt, "Usage: :cutself <ch> [on|off|toggle]"};
        }
        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
        {
            return {std::nullopt, "Channel index must be in [1, 32]"};
        }
        CutSelfAction action = CutSelfAction::Toggle;
        if (tokens.size() == 3)
        {
            const std::string arg = toLowerAscii(tokens[2]);
            if (arg == "on")
            {
                action = CutSelfAction::On;
            }
            else if (arg == "off")
            {
                action = CutSelfAction::Off;
            }
            else if (arg == "toggle")
            {
                action = CutSelfAction::Toggle;
            }
            else
            {
                return {std::nullopt, "cutself action must be on, off, or toggle"};
            }
        }
        return {cmd::SetCutSelf{ch, action}, {}};
    }

    if (cmdName == "clearpr")
    {
        if (tokens.size() == 1)
            return {cmd::ClearPianoRollChannel{0, true}, {}};
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :clearpr [ch]"};
        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
            return {std::nullopt, "Channel index must be in [1, 32]"};
        return {cmd::ClearPianoRollChannel{ch, false}, {}};
    }

    if (cmdName == "pitch")
    {
        if (tokens.size() == 2)
        {
            int semis = 0;
            if (!parseInt(tokens[1], semis) || semis < -48 || semis > 48)
                return {std::nullopt, "Pitch semitones must be an integer in [-48, 48]"};
            return {cmd::SetChannelPitch{0, true, semis}, {}};
        }
        if (tokens.size() != 3)
            return {std::nullopt, "Usage: :pitch [<ch>] <semitones -48..48>"};
        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
            return {std::nullopt, "Channel index must be in [1, 32]"};
        int semis = 0;
        if (!parseInt(tokens[2], semis) || semis < -48 || semis > 48)
            return {std::nullopt, "Pitch semitones must be an integer in [-48, 48]"};
        return {cmd::SetChannelPitch{ch, false, semis}, {}};
    }

    if (cmdName == "w" || cmdName == "save")
    {
        if (tokens.size() > 2)
        {
            return {std::nullopt, "Usage: :w [path]"};
        }
        std::string path = (tokens.size() == 2) ? tokens[1] : std::string{};
        return {cmd::SaveProject{std::move(path), false}, {}};
    }

    if (cmdName == "w!" || cmdName == "save!")
    {
        if (tokens.size() != 1)
        {
            return {std::nullopt, "Usage: :w!"};
        }
        return {cmd::SaveProject{{}, true}, {}};
    }

    if (cmdName == "e" || cmdName == "open")
    {
        if (tokens.size() == 1)
        {
            return {cmd::LoadProject{{}, true}, {}};
        }
        if (tokens.size() != 2 || tokens[1].empty())
        {
            return {std::nullopt, "Usage: :e [path]"};
        }
        return {cmd::LoadProject{tokens[1], false}, {}};
    }

    if (cmdName == "e!" || cmdName == "open!")
    {
        if (tokens.size() != 1)
        {
            return {std::nullopt, "Usage: :e!"};
        }
        return {cmd::LoadProject{{}, true}, {}};
    }

    if (cmdName == "help")
    {
        if (tokens.size() > 2)
            return {std::nullopt, "Usage: :help [page]"};
        int page = 0;
        if (tokens.size() == 2)
        {
            if (!parseInt(tokens[1], page) || page < 1)
                return {std::nullopt, "Page number must be a positive integer"};
            page -= 1;
        }
        return {cmd::OpenHelp{page}, {}};
    }

    if (cmdName == "paths")
    {
        if (tokens.size() > 2)
            return {std::nullopt, "Usage: :paths [1|2|3]"};
        int tab = 0;
        if (tokens.size() == 2)
        {
            if (!parseInt(tokens[1], tab) || tab < 1 || tab > 3)
                return {std::nullopt, "Tab index must be 1, 2, or 3"};
            tab -= 1;
        }
        return {cmd::OpenPathsManager{tab}, {}};
    }

    if (cmdName == "pluginpaths")
    {
        if (tokens.size() == 1 || (tokens.size() == 2 && toLowerAscii(tokens[1]) == "list"))
            return {cmd::ListPluginPaths{}, {}};
        const std::string sub = toLowerAscii(tokens[1]);
        if (sub == "add")
        {
            if (tokens.size() == 2)
                return {cmd::OpenDirectoryPicker{static_cast<int>(DirectoryPickPurpose::AddPluginPath), {}}, {}};
            std::string dir;
            for (size_t i = 2; i < tokens.size(); ++i)
            {
                if (i > 2) dir.push_back(' ');
                dir += tokens[i];
            }
            if (trimWhitespace(dir).empty())
                return {std::nullopt, "Plugin path directory must not be empty"};
            return {cmd::AddPluginPath{std::move(dir)}, {}};
        }
        if (sub == "rm" || sub == "remove")
        {
            if (tokens.size() != 3)
                return {std::nullopt, "Usage: :pluginpaths rm <index>"};
            int idx = 0;
            if (!parseInt(tokens[2], idx) || idx < 1)
                return {std::nullopt, "Plugin path index must be >= 1"};
            return {cmd::RemovePluginPath{idx - 1}, {}};
        }
        if (sub == "toggle")
        {
            if (tokens.size() != 3)
                return {std::nullopt, "Usage: :pluginpaths toggle <index>"};
            int idx = 0;
            if (!parseInt(tokens[2], idx) || idx < 1)
                return {std::nullopt, "Plugin path index must be >= 1"};
            return {cmd::TogglePluginPath{idx - 1}, {}};
        }
        return {std::nullopt, "Usage: :pluginpaths [list|add [dir]|rm <idx>|toggle <idx>]"};
    }

    if (cmdName == "scan!")
    {
        if (tokens.size() != 1)
            return {std::nullopt, "Usage: :scan!"};
        return {cmd::OpenDirectoryPicker{static_cast<int>(DirectoryPickPurpose::ScanPluginDir), {}}, {}};
    }

    if (cmdName == "scan")
    {
        if (tokens.size() > 2)
        {
            return {std::nullopt, "Usage: :scan [dir]"};
        }
        std::string dir = (tokens.size() == 2) ? tokens[1] : std::string{};
        return {cmd::ScanPlugins{std::move(dir)}, {}};
    }

    if (cmdName == "plugin")
    {
        if (tokens.size() < 3)
        {
            return {std::nullopt, "Usage: :plugin <ch> <query>"};
        }
        int ch = 0;
        if (!parseChannelIndex(tokens[1], ch))
        {
            return {std::nullopt, "Channel index must be in [1, 32]"};
        }
        std::string query;
        for (size_t i = 2; i < tokens.size(); ++i)
        {
            if (i > 2) query.push_back(' ');
            query += tokens[i];
        }
        return {cmd::LoadInstrumentPlugin{ch, std::move(query)}, {}};
    }

    if (cmdName == "fx")
    {
        if (tokens.size() < 3)
        {
            return {std::nullopt, "Usage: :fx <insN|master> <query>"};
        }
        int nodeId = 0;
        if (!parseInsertOrMaster(tokens[1], nodeId, true))
        {
            return {std::nullopt, "Target must be ins1..ins16 or master"};
        }
        CommandTarget target = (nodeId == kMasterNodeId)
            ? CommandTarget{TargetKind::Master, 0}
            : CommandTarget{TargetKind::MixerInsert, nodeId};
        std::string query;
        for (size_t i = 2; i < tokens.size(); ++i)
        {
            if (i > 2) query.push_back(' ');
            query += tokens[i];
        }
        return {cmd::AppendFxPlugin{target, std::move(query)}, {}};
    }

    if (cmdName == "bypass" || cmdName == "rmfx")
    {
        if (tokens.size() != 3)
        {
            return {std::nullopt, std::string("Usage: :") + cmdName + " <insN|master> <slot>"};
        }
        int nodeId = 0;
        if (!parseInsertOrMaster(tokens[1], nodeId, true))
        {
            return {std::nullopt, "Target must be ins1..ins16 or master"};
        }
        int slot1Based = 0;
        if (!parseInt(tokens[2], slot1Based) || slot1Based < 1 || slot1Based > kMaxFxSlotsPerInsert)
        {
            return {std::nullopt, "FX slot must be in [1, 8]"};
        }
        CommandTarget target = (nodeId == kMasterNodeId)
            ? CommandTarget{TargetKind::Master, 0}
            : CommandTarget{TargetKind::MixerInsert, nodeId};
        if (cmdName == "bypass")
            return {cmd::ToggleFxBypass{target, slot1Based - 1}, {}};
        return {cmd::RemoveFxPlugin{target, slot1Based - 1}, {}};
    }

    if (cmdName == "param")
    {
        if (tokens.size() != 5)
        {
            return {std::nullopt, "Usage: :param <ch|insN|master> <slot> <paramNameOrIdx> <0.0..1.0>"};
        }
        CommandTarget target;
        if (!parseCommandTarget(tokens[1], target))
        {
            return {std::nullopt, "Invalid target (expected <ch>, ins<1..16>, or master)"};
        }
        int slot1Based = 0;
        if (!parseInt(tokens[2], slot1Based) || slot1Based < 0 || slot1Based > kMaxFxSlotsPerInsert)
        {
            return {std::nullopt, "Slot must be 0 (instrument) or 1..8 (FX slot)"};
        }
        double val = 0.0;
        if (!parseDouble(tokens[4], val) || val < 0.0 || val > 1.0)
        {
            return {std::nullopt, "Parameter value must be in [0.0, 1.0]"};
        }
        const int zeroBasedSlot = (slot1Based > 0) ? (slot1Based - 1) : 0;
        return {cmd::SetPluginParam{target, zeroBasedSlot, tokens[3], static_cast<float>(val)}, {}};
    }

    if (cmdName == "pr")
    {
        if (tokens.size() != 1)
        {
            return {std::nullopt, "Usage: :pr"};
        }
        return {cmd::TogglePianoRoll{}, {}};
    }

    if (cmdName == "browser!")
    {
        if (tokens.size() != 1)
            return {std::nullopt, "Usage: :browser!"};
        return {cmd::OpenDirectoryPicker{static_cast<int>(DirectoryPickPurpose::OpenBrowserDir), {}}, {}};
    }

    if (cmdName == "browser")
    {
        if (tokens.size() > 2)
        {
            return {std::nullopt, "Usage: :browser [dir]"};
        }
        std::string dir = (tokens.size() == 2) ? tokens[1] : std::string{};
        return {cmd::ToggleBrowser{std::move(dir)}, {}};
    }

    // Phase 3 Ex-commands
    if (cmdName == "pat")
    {
        if (tokens.size() < 2)
            return {std::nullopt, "Usage: :pat <1..64> [name]"};
        int pat1Based = 0;
        if (!parseInt(tokens[1], pat1Based) || pat1Based < 1 || pat1Based > kMaxPatterns)
            return {std::nullopt, "Pattern index must be in [1, 64]"};
        std::string name;
        for (size_t i = 2; i < tokens.size(); ++i)
        {
            if (i > 2) name.push_back(' ');
            name += tokens[i];
        }
        return {cmd::SelectPattern{pat1Based - 1, std::move(name)}, {}};
    }

    if (cmdName == "patclone")
    {
        // :patclone [<idx> [name]] — clones active pattern when idx omitted
        if (tokens.size() == 1)
            return {cmd::ClonePattern{0, true, {}}, {}};
        int src1Based = 0;
        if (!parseInt(tokens[1], src1Based) || src1Based < 1 || src1Based > kMaxPatterns)
            return {std::nullopt, "Pattern index must be in [1, 64]"};
        std::string name;
        for (size_t i = 2; i < tokens.size(); ++i)
        {
            if (i > 2) name.push_back(' ');
            name += tokens[i];
        }
        return {cmd::ClonePattern{src1Based - 1, false, std::move(name)}, {}};
    }

    if (cmdName == "patdel")
    {
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :patdel <idx>"};
        int idx1Based = 0;
        if (!parseInt(tokens[1], idx1Based) || idx1Based < 1 || idx1Based > kMaxPatterns)
            return {std::nullopt, "Pattern index must be in [1, 64]"};
        return {cmd::DeletePattern{idx1Based - 1}, {}};
    }

    if (cmdName == "patrename")
    {
        // :patrename [<idx>] <name> — renames active pattern when idx omitted
        if (tokens.size() < 2)
            return {std::nullopt, "Usage: :patrename [<idx>] <name>"};
        int idx1Based = 0;
        if (tokens.size() >= 3 && parseInt(tokens[1], idx1Based))
        {
            if (idx1Based < 1 || idx1Based > kMaxPatterns)
                return {std::nullopt, "Pattern index must be in [1, 64]"};
            std::string name;
            for (size_t i = 2; i < tokens.size(); ++i)
            {
                if (i > 2) name.push_back(' ');
                name += tokens[i];
            }
            return {cmd::RenamePattern{idx1Based - 1, false, std::move(name)}, {}};
        }
        std::string name;
        for (size_t i = 1; i < tokens.size(); ++i)
        {
            if (i > 1) name.push_back(' ');
            name += tokens[i];
        }
        return {cmd::RenamePattern{0, true, std::move(name)}, {}};
    }

    if (cmdName == "mode")
    {
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :mode <pat|song>"};
        const std::string arg = toLowerAscii(tokens[1]);
        if (arg == "pat" || arg == "pattern")
            return {cmd::SetTransportMode{TransportMode::Pattern, false}, {}};
        if (arg == "song" || arg == "playlist")
            return {cmd::SetTransportMode{TransportMode::Song, false}, {}};
        return {std::nullopt, "Mode must be pat or song"};
    }

    if (cmdName == "playlist")
    {
        if (tokens.size() != 1)
            return {std::nullopt, "Usage: :playlist"};
        return {cmd::TogglePlaylist{}, {}};
    }

    if (cmdName == "metronome" || cmdName == "metro" || cmdName == "click")
    {
        if (tokens.size() == 1)
            return {cmd::ToggleMetronome{}, {}};
        if (tokens.size() == 2)
        {
            const std::string arg = toLowerAscii(tokens[1]);
            if (arg == "on" || arg == "enable")
                return {cmd::SetMetronomeEnabled{true}, {}};
            if (arg == "off" || arg == "disable")
                return {cmd::SetMetronomeEnabled{false}, {}};
            if (arg == "toggle")
                return {cmd::ToggleMetronome{}, {}};
            return {std::nullopt, "Usage: :metronome [on|off|toggle]"};
        }
        return {std::nullopt, "Usage: :metronome [on|off|toggle]"};
    }

    if (cmdName == "countin")
    {
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :countin <bars>"};
        int bars = 0;
        if (!parseInt(tokens[1], bars) || bars < 0 || bars > 8)
            return {std::nullopt, "Count-in bars must be in [0, 8]"};
        return {cmd::SetMetronomeCountIn{bars}, {}};
    }

    if (cmdName == "autosave")
    {
        if (tokens.size() == 1)
            return {cmd::ShowAutoSaveStatus{}, {}};
        const std::string sub = toLowerAscii(tokens[1]);
        if (sub == "status" && tokens.size() == 2)
            return {cmd::ShowAutoSaveStatus{}, {}};
        if ((sub == "on" || sub == "enable") && tokens.size() == 2)
            return {cmd::SetAutoSaveEnabled{true}, {}};
        if ((sub == "off" || sub == "disable") && tokens.size() == 2)
            return {cmd::SetAutoSaveEnabled{false}, {}};
        if (sub == "list" && tokens.size() == 2)
            return {cmd::ListAutoSaves{}, {}};
        if (sub == "interval")
        {
            if (tokens.size() != 3)
                return {std::nullopt, "Usage: :autosave interval <seconds>"};
            int seconds = 0;
            if (!parseInt(tokens[2], seconds) || seconds < 5 || seconds > 3600)
                return {std::nullopt, "Interval must be in [5, 3600] seconds"};
            return {cmd::SetAutoSaveInterval{seconds}, {}};
        }
        if (sub == "recover")
        {
            if (tokens.size() == 2)
                return {cmd::RecoverAutoSave{1}, {}};
            if (tokens.size() == 3)
            {
                int index = 0;
                if (!parseInt(tokens[2], index) || index < 1)
                    return {std::nullopt, "Snapshot index must be >= 1"};
                return {cmd::RecoverAutoSave{index}, {}};
            }
            return {std::nullopt, "Usage: :autosave recover [index]"};
        }
        return {std::nullopt, "Usage: :autosave [on|off|interval <sec>|status|list|recover [index]]"};
    }

    if (cmdName == "clip")
    {
        if (tokens.size() < 5)
            return {std::nullopt, "Usage: :clip pat <track> <bar> <patIdx> [bars] | :clip audio <track> <bar> <path> [ins]"};
        const std::string kind = toLowerAscii(tokens[1]);
        int track1 = 0, bar1 = 0;
        if (!parseInt(tokens[2], track1) || track1 < 1 || track1 > kMaxPlaylistTracks)
            return {std::nullopt, "Track must be in [1, 16]"};
        if (!parseInt(tokens[3], bar1) || bar1 < 1 || bar1 > 999)
            return {std::nullopt, "Bar must be >= 1"};
        const int64_t startTick = static_cast<int64_t>(bar1 - 1) * kTicksPerBar;

        if (kind == "pat")
        {
            int pat1 = 0;
            if (!parseInt(tokens[4], pat1) || pat1 < 1 || pat1 > kMaxPatterns)
                return {std::nullopt, "Pattern index must be in [1, 64]"};
            int bars = 1;
            if (tokens.size() >= 6 && (!parseInt(tokens[5], bars) || bars < 1 || bars > 256))
                return {std::nullopt, "Bars must be in [1, 256]"};
            return {cmd::TogglePlaylistClip{track1 - 1, startTick, static_cast<int64_t>(bars) * kTicksPerBar, pat1 - 1}, {}};
        }
        if (kind == "audio")
        {
            int ins = kMasterNodeId;
            if (tokens.size() >= 6 && !parseInsertOrMaster(tokens[5], ins, true))
                return {std::nullopt, "Target insert must be master or ins1..ins16"};
            return {cmd::AddAudioClip{track1 - 1, startTick, tokens[4], ins}, {}};
        }
        return {std::nullopt, "Clip kind must be pat or audio"};
    }

    if (cmdName == "auto")
    {
        const bool isPan = tokens.size() >= 2 && toLowerAscii(tokens[1]) == "pan";
        const size_t base = isPan ? 2 : 1; // index of <track>
        if (tokens.size() != base + 6)
            return {std::nullopt, isPan
                ? "Usage: :auto pan <track> <bar> <bars> <insN|master> <startVal> <endVal>"
                : "Usage: :auto <track> <bar> <bars> <insN|master> <startVal> <endVal>"};
        int track1 = 0, bar1 = 0, bars = 0, nodeId = 0;
        double v0 = 0.0, v1 = 0.0;
        if (!parseInt(tokens[base], track1) || track1 < 1 || track1 > kMaxPlaylistTracks)
            return {std::nullopt, "Track must be in [1, 16]"};
        if (!parseInt(tokens[base + 1], bar1) || bar1 < 1)
            return {std::nullopt, "Bar must be >= 1"};
        if (!parseInt(tokens[base + 2], bars) || bars < 1 || bars > 256)
            return {std::nullopt, "Bars must be in [1, 256]"};
        if (!parseInsertOrMaster(tokens[base + 3], nodeId, true))
            return {std::nullopt, "Target must be ins1..ins16 or master"};
        if (!parseDouble(tokens[base + 4], v0) || !parseDouble(tokens[base + 5], v1) || v0 < 0.0 || v0 > 1.0 || v1 < 0.0 || v1 > 1.0)
            return {std::nullopt, "Automation values must be in [0.0, 1.0]"};
        return {cmd::AddAutomationClip{
            track1 - 1,
            static_cast<int64_t>(bar1 - 1) * kTicksPerBar,
            static_cast<int64_t>(bars) * kTicksPerBar,
            isPan ? AutomationTargetKind::MixerPan : AutomationTargetKind::MixerGainDb,
            nodeId,
            static_cast<float>(v0),
            static_cast<float>(v1)}, {}};
    }

    if (cmdName == "fit")
    {
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :fit <bars> (0.125..256.0)"};
        double bars = 0.0;
        if (!parseDouble(tokens[1], bars) || bars < 0.125 || bars > 256.0)
            return {std::nullopt, "Bars must be in [0.125, 256.0]"};
        return {cmd::FitAudioClipBars{bars}, {}};
    }

    if (cmdName == "stretch")
    {
        if (tokens.size() < 2 || tokens.size() > 6)
            return {std::nullopt, "Usage: :stretch [clipId] <on|off> [ratio] [semitones] [origBpm]"};
        const std::string firstArg = toLowerAscii(tokens[1]);
        const bool cursorMode = (firstArg == "on" || firstArg == "off");
        int clipId = 0;
        size_t modeIdx = 1;
        if (!cursorMode)
        {
            if (tokens.size() < 3)
                return {std::nullopt, "Usage: :stretch [clipId] <on|off> [ratio] [semitones] [origBpm]"};
            if (!parseInt(tokens[1], clipId) || clipId < 1)
                return {std::nullopt, "Clip ID must be >= 1"};
            modeIdx = 2;
        }
        const std::string enStr = toLowerAscii(tokens[modeIdx]);
        if (enStr != "on" && enStr != "off")
            return {std::nullopt, "Stretch mode must be on or off"};
        if (tokens.size() > modeIdx + 4)
            return {std::nullopt, "Usage: :stretch [clipId] <on|off> [ratio] [semitones] [origBpm]"};
        double ratio = 1.0, semi = 0.0, origBpm = 0.0;
        if (tokens.size() >= modeIdx + 2 && (!parseDouble(tokens[modeIdx + 1], ratio) || ratio < 0.25 || ratio > 4.0))
            return {std::nullopt, "Stretch ratio must be in [0.25, 4.0]"};
        if (tokens.size() >= modeIdx + 3 && (!parseDouble(tokens[modeIdx + 2], semi) || semi < -24.0 || semi > 24.0))
            return {std::nullopt, "Pitch semitones must be in [-24, +24]"};
        if (tokens.size() >= modeIdx + 4 && (!parseDouble(tokens[modeIdx + 3], origBpm) || origBpm < 0.0 || origBpm > 999.0))
            return {std::nullopt, "Original BPM must be in [0, 999]"};
        return {cmd::SetClipStretch{
            static_cast<uint32_t>(cursorMode ? 0 : clipId),
            enStr == "on",
            static_cast<float>(ratio),
            static_cast<float>(semi),
            origBpm,
            cursorMode}, {}};
    }

    if (cmdName == "cliproute")
    {
        if (tokens.size() == 2)
        {
            int targetIns = kMasterNodeId;
            if (!parseInsertOrMaster(tokens[1], targetIns, true))
                return {std::nullopt, "Target insert must be master or ins1..ins16"};
            return {cmd::SetClipRoute{0, targetIns, true}, {}};
        }
        if (tokens.size() == 3)
        {
            int clipId = 0;
            if (!parseInt(tokens[1], clipId) || clipId < 1)
                return {std::nullopt, "Clip ID must be >= 1"};
            int targetIns = kMasterNodeId;
            if (!parseInsertOrMaster(tokens[2], targetIns, true))
                return {std::nullopt, "Target insert must be master or ins1..ins16"};
            return {cmd::SetClipRoute{static_cast<uint32_t>(clipId), targetIns, false}, {}};
        }
        return {std::nullopt, "Usage: :cliproute [clipId] <master|ins1..ins16>"};
    }

    if (cmdName == "clipgain")
    {
        if (tokens.size() == 2)
        {
            double gainDb = 0.0;
            if (!parseDouble(tokens[1], gainDb) || gainDb < -60.0 || gainDb > 12.0)
                return {std::nullopt, "Clip gain must be in [-60.0, +12.0] dB"};
            return {cmd::SetClipGain{0, static_cast<float>(gainDb), true}, {}};
        }
        if (tokens.size() == 3)
        {
            int clipId = 0;
            if (!parseInt(tokens[1], clipId) || clipId < 1)
                return {std::nullopt, "Clip ID must be >= 1"};
            double gainDb = 0.0;
            if (!parseDouble(tokens[2], gainDb) || gainDb < -60.0 || gainDb > 12.0)
                return {std::nullopt, "Clip gain must be in [-60.0, +12.0] dB"};
            return {cmd::SetClipGain{static_cast<uint32_t>(clipId), static_cast<float>(gainDb), false}, {}};
        }
        return {std::nullopt, "Usage: :clipgain [clipId] <-60..+12>"};
    }

    if (cmdName == "send")
    {
        if (tokens.size() < 4 || tokens.size() > 5)
            return {std::nullopt, "Usage: :send <insU> <insV|master> <gainDb> [pre|post]"};
        int fromNode = 0, toNode = 0;
        double gainDb = 0.0;
        if (!parseInsertOrMaster(tokens[1], fromNode, false))
            return {std::nullopt, "Source must be ins1..ins16"};
        if (!parseInsertOrMaster(tokens[2], toNode, true))
            return {std::nullopt, "Destination must be ins1..ins16 or master"};
        if (!parseDouble(tokens[3], gainDb) || gainDb < -60.0 || gainDb > 6.0)
            return {std::nullopt, "Send gain must be in [-60.0, +6.0] dB"};
        SendTapPoint tap = SendTapPoint::PostFader;
        if (tokens.size() == 5)
        {
            const std::string t = toLowerAscii(tokens[4]);
            if (t == "pre") tap = SendTapPoint::PreFader;
            else if (t == "post") tap = SendTapPoint::PostFader;
            else return {std::nullopt, "Send tap must be pre or post"};
        }
        return {cmd::AddMixerSend{fromNode, toNode, static_cast<float>(gainDb), tap}, {}};
    }

    if (cmdName == "sidechain")
    {
        if (tokens.size() != 3)
            return {std::nullopt, "Usage: :sidechain <insU> <insV>"};
        int fromNode = 0, toNode = 0;
        if (!parseInsertOrMaster(tokens[1], fromNode, false) || !parseInsertOrMaster(tokens[2], toNode, false))
            return {std::nullopt, "Sidechain source and destination must be ins1..ins16"};
        return {cmd::AddMixerSend{fromNode, toNode, 0.0f, SendTapPoint::Sidechain}, {}};
    }

    if (cmdName == "rmsend")
    {
        if (tokens.size() != 3)
            return {std::nullopt, "Usage: :rmsend <insU> <insV|master>"};
        int fromNode = 0, toNode = 0;
        if (!parseInsertOrMaster(tokens[1], fromNode, false))
            return {std::nullopt, "Source must be ins1..ins16"};
        if (!parseInsertOrMaster(tokens[2], toNode, true))
            return {std::nullopt, "Destination must be ins1..ins16 or master"};
        return {cmd::RemoveMixerSend{fromNode, toNode}, {}};
    }

    if (cmdName == "ghost")
    {
        if (tokens.size() > 2)
            return {std::nullopt, "Usage: :ghost [on|off|toggle]"};
        CutSelfAction action = CutSelfAction::Toggle;
        if (tokens.size() == 2)
        {
            const std::string arg = toLowerAscii(tokens[1]);
            if (arg == "on") action = CutSelfAction::On;
            else if (arg == "off") action = CutSelfAction::Off;
            else if (arg == "toggle") action = CutSelfAction::Toggle;
            else return {std::nullopt, "ghost action must be on, off, or toggle"};
        }
        return {cmd::SetGhostNotes{action}, {}};
    }

    if (cmdName == "arm")
    {
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :arm <ins1..ins16|off>"};
        const std::string arg = toLowerAscii(tokens[1]);
        if (arg == "off" || arg == "0")
            return {cmd::ArmMixerInsert{0}, {}};
        int ins = 0;
        if (!parseInsertOrMaster(arg, ins, false))
            return {std::nullopt, "Arm target must be ins1..ins16 or off"};
        return {cmd::ArmMixerInsert{ins}, {}};
    }

    if (cmdName == "rec")
    {
        if (tokens.size() > 2)
            return {std::nullopt, "Usage: :rec [path]"};
        return {cmd::ToggleRecording{tokens.size() == 2 ? tokens[1] : std::string{}}, {}};
    }

    if (cmdName == "export")
    {
        if (tokens.size() == 1)
            return {cmd::ExportAudio{{}, ExportFormat::Wav32Float, true}, {}};
        if (tokens.size() > 3)
            return {std::nullopt, "Usage: :export [path] [32f|16b]"};
        ExportFormat fmt = ExportFormat::Wav32Float;
        if (tokens.size() == 3)
        {
            const std::string f = toLowerAscii(tokens[2]);
            if (f == "32f") fmt = ExportFormat::Wav32Float;
            else if (f == "16b") fmt = ExportFormat::Wav16PcmTpdf;
            else return {std::nullopt, "Export format must be 32f or 16b"};
        }
        return {cmd::ExportAudio{tokens[1], fmt, false}, {}};
    }

    if (cmdName == "export!")
    {
        if (tokens.size() > 2)
            return {std::nullopt, "Usage: :export! [32f|16b]"};
        ExportFormat fmt = ExportFormat::Wav32Float;
        if (tokens.size() == 2)
        {
            const std::string f = toLowerAscii(tokens[1]);
            if (f == "32f") fmt = ExportFormat::Wav32Float;
            else if (f == "16b") fmt = ExportFormat::Wav16PcmTpdf;
            else return {std::nullopt, "Export format must be 32f or 16b"};
        }
        return {cmd::ExportAudio{{}, fmt, true}, {}};
    }

    if (cmdName == "sandbox")
    {
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :sandbox <per-plugin|shared|off>"};
        const std::string modeStr = toLowerAscii(tokens[1]);
        if (modeStr == "per-plugin" || modeStr == "per_plugin")
            return {cmd::SetSandboxMode{SandboxMode::PerPlugin}, {}};
        if (modeStr == "shared")
            return {cmd::SetSandboxMode{SandboxMode::Shared}, {}};
        if (modeStr == "off")
            return {cmd::SetSandboxMode{SandboxMode::Off}, {}};
        return {std::nullopt, "Sandbox mode must be per-plugin, shared, or off"};
    }

    if (cmdName == "editor")
    {
        if (tokens.size() != 2)
            return {std::nullopt, "Usage: :editor <attach|detach|toggle>"};
        const std::string arg = toLowerAscii(tokens[1]);
        if (arg == "attach")
            return {cmd::SetPluginEditorAttached{cmd::EditorAttachAction::Attach}, {}};
        if (arg == "detach")
            return {cmd::SetPluginEditorAttached{cmd::EditorAttachAction::Detach}, {}};
        if (arg == "toggle")
            return {cmd::SetPluginEditorAttached{cmd::EditorAttachAction::Toggle}, {}};
        return {std::nullopt, "Editor mode must be attach, detach, or toggle"};
    }

    if (cmdName == "reload")
    {
        if (tokens.size() == 1)
            return {cmd::ReloadPlugin{{}, 0, true}, {}};
        if (tokens.size() > 3)
            return {std::nullopt, "Usage: :reload [ch|insN|master [slot]]"};
        CommandTarget target;
        if (!parseCommandTarget(tokens[1], target))
            return {std::nullopt, "Invalid target (expected <ch>, ins<1..16>, or master)"};
        int zeroBasedSlot = 0;
        if (tokens.size() == 3)
        {
            int slot1Based = 0;
            if (!parseInt(tokens[2], slot1Based) || slot1Based < 0 || slot1Based > kMaxFxSlotsPerInsert)
                return {std::nullopt, "Slot must be 0 (instrument) or 1..8 (FX slot)"};
            zeroBasedSlot = (slot1Based > 0) ? (slot1Based - 1) : 0;
        }
        return {cmd::ReloadPlugin{target, zeroBasedSlot, false}, {}};
    }

    if (cmdName == "snap")
    {
        if (tokens.size() == 2)
        {
            const auto snap = parseGridSnap(tokens[1]);
            if (!snap.has_value())
                return {std::nullopt, "Snap must be bar, 1/2, 1/4, 1/8, 1/16, 1/32, 1/3, 1/6, or none"};
            return {cmd::SetGridSnap{*snap, false, 0}, {}};
        }
        if (tokens.size() == 3)
        {
            const std::string target = toLowerAscii(tokens[1]);
            int targetPane = 0;
            if (target == "pr" || target == "pianoroll") targetPane = 1;
            else if (target == "pl" || target == "playlist") targetPane = 2;
            else return {std::nullopt, "Usage: :snap [pr|pl] <bar|1/2|1/4|1/8|1/16|1/32|1/3|1/6|none>"};
            const auto snap = parseGridSnap(tokens[2]);
            if (!snap.has_value())
                return {std::nullopt, "Snap must be bar, 1/2, 1/4, 1/8, 1/16, 1/32, 1/3, 1/6, or none"};
            return {cmd::SetGridSnap{*snap, false, targetPane}, {}};
        }
        return {std::nullopt, "Usage: :snap [pr|pl] <bar|1/2|1/4|1/8|1/16|1/32|1/3|1/6|none>"};
    }

    if (cmdName == "rename")
    {
        if (tokens.size() < 2)
            return {std::nullopt, "Usage: :rename [ch] <name>"};

        int ch1Based = 0;
        if (tokens.size() >= 3 && parseInt(tokens[1], ch1Based))
        {
            if (ch1Based < 1 || ch1Based > kMaxChannels)
                return {std::nullopt, "Channel index must be in [1, 32]"};
            std::string name;
            for (size_t i = 2; i < tokens.size(); ++i)
            {
                if (i > 2) name.push_back(' ');
                name += tokens[i];
            }
            if (trimWhitespace(name).empty())
                return {std::nullopt, "Channel name must not be empty"};
            return {cmd::RenameChannel{ch1Based - 1, std::move(name), false}, {}};
        }

        std::string name;
        for (size_t i = 1; i < tokens.size(); ++i)
        {
            if (i > 1) name.push_back(' ');
            name += tokens[i];
        }
        if (trimWhitespace(name).empty())
            return {std::nullopt, "Channel name must not be empty"};
        return {cmd::RenameChannel{0, std::move(name), true}, {}};
    }

    if (cmdName == "stepview")
    {
        if (tokens.size() != 1)
            return {std::nullopt, "Usage: :stepview"};
        return {cmd::ToggleStepView{}, {}};
    }

    if (cmdName == "qwerty")
    {
        if (tokens.size() == 1)
            return {cmd::TogglePlayQwerty{}, {}};

        const std::string sub = toLowerAscii(tokens[1]);
        if (sub == "scale")
        {
            if (tokens.size() < 3)
                return {std::nullopt, "Usage: :qwerty scale <chromatic|major|minor|harmonic_minor|pentatonic_major|pentatonic_minor|blues|dorian|mixolydian>"};
            std::string scaleName;
            for (std::size_t i = 2; i < tokens.size(); ++i)
            {
                if (i > 2) scaleName.push_back(' ');
                scaleName += tokens[i];
            }
            auto parsed = parseQwertyScale(scaleName);
            if (!parsed.has_value())
                return {std::nullopt, "Unknown QWERTY scale: " + scaleName};
            cmd::ConfigureQwertyPiano cfg;
            cfg.scale = *parsed;
            return {cfg, {}};
        }
        if (sub == "root")
        {
            if (tokens.size() != 3)
                return {std::nullopt, "Usage: :qwerty root <C|C#|...|B>"};
            auto parsed = parsePitchClass(tokens[2]);
            if (!parsed.has_value())
                return {std::nullopt, "Invalid root note (expected C..B, e.g. C, F#, Bb): " + tokens[2]};
            cmd::ConfigureQwertyPiano cfg;
            cfg.rootNote = *parsed;
            return {cfg, {}};
        }
        if (sub == "oct" || sub == "octave")
        {
            if (tokens.size() != 3)
                return {std::nullopt, "Usage: :qwerty oct <0-8>"};
            int oct = 0;
            if (!parseInt(tokens[2], oct) || oct < 0 || oct > 8)
                return {std::nullopt, "QWERTY octave must be in [0, 8]"};
            cmd::ConfigureQwertyPiano cfg;
            cfg.baseOctave = oct;
            return {cfg, {}};
        }
        if (sub == "vel" || sub == "velocity")
        {
            if (tokens.size() != 3)
                return {std::nullopt, "Usage: :qwerty vel <1-127>"};
            int vel = 0;
            if (!parseInt(tokens[2], vel) || vel < 1 || vel > 127)
                return {std::nullopt, "QWERTY velocity must be in [1, 127]"};
            cmd::ConfigureQwertyPiano cfg;
            cfg.velocity = std::clamp(vel, 10, 127);
            return {cfg, {}};
        }
        return {std::nullopt, "Usage: :qwerty [scale <name>|root <C..B>|oct <0-8>|vel <1-127>]"};
    }

    if (cmdName == "midirec")
    {
        if (tokens.size() > 2)
            return {std::nullopt, "Usage: :midirec [on|off|toggle]"};
        cmd::ToggleMidiRecording cmdRec;
        if (tokens.size() == 2)
        {
            const std::string arg = toLowerAscii(tokens[1]);
            if (arg == "on" || arg == "1")
                cmdRec.setState = true;
            else if (arg == "off" || arg == "0")
                cmdRec.setState = false;
            else if (arg == "toggle")
                cmdRec.setState = std::nullopt;
            else
                return {std::nullopt, "midirec argument must be on, off, or toggle"};
        }
        return {cmdRec, {}};
    }

    return {std::nullopt, "Unknown command: " + tokens[0]};
}

} // namespace leeos
