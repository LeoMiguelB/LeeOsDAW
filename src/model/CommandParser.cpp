#include "CommandParser.h"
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
        return {cmd::Quit{}, {}};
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
            return {std::nullopt, "Usage: :steps <1..64>"};
        }
        int steps = 0;
        if (!parseInt(tokens[1], steps) || steps < 1 || steps > kMaxSteps)
        {
            return {std::nullopt, "Steps must be an integer in [1, 64]"};
        }
        return {cmd::SetPatternLength{steps}, {}};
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

    if (cmdName == "load")
    {
        if (tokens.size() != 3)
        {
            return {std::nullopt, "Usage: :load <ch> <path>"};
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

    if (cmdName == "w" || cmdName == "save")
    {
        if (tokens.size() > 2)
        {
            return {std::nullopt, "Usage: :w [path]"};
        }
        std::string path = (tokens.size() == 2) ? tokens[1] : std::string{};
        return {cmd::SaveProject{std::move(path)}, {}};
    }

    if (cmdName == "e" || cmdName == "open")
    {
        if (tokens.size() != 2 || tokens[1].empty())
        {
            return {std::nullopt, "Usage: :e <path>"};
        }
        return {cmd::LoadProject{tokens[1]}, {}};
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

    if (cmdName == "browser")
    {
        if (tokens.size() > 2)
        {
            return {std::nullopt, "Usage: :browser [dir]"};
        }
        std::string dir = (tokens.size() == 2) ? tokens[1] : std::string{};
        return {cmd::ToggleBrowser{std::move(dir)}, {}};
    }

    return {std::nullopt, "Unknown command: " + tokens[0]};
}

} // namespace leeos
