#include "model/ProjectSerializer.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace leeos
{

namespace
{

juce::var pluginToVar(const PluginSnapshot& p)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("pluginId", juce::String(p.pluginId));
    obj->setProperty("pluginName", juce::String(p.pluginName));
    obj->setProperty("pluginPath", juce::String(p.pluginPath));
    obj->setProperty("format", juce::String(p.format));
    obj->setProperty("bypassed", p.bypassed);
    if (!p.stateBytes.empty())
    {
        juce::MemoryBlock mb(p.stateBytes.data(), p.stateBytes.size());
        obj->setProperty("stateBase64", mb.toBase64Encoding());
    }
    else
    {
        obj->setProperty("stateBase64", juce::String());
    }
    return juce::var(obj);
}

std::optional<PluginSnapshot> varToPlugin(const juce::var& v)
{
    auto* obj = v.getDynamicObject();
    if (obj == nullptr)
        return std::nullopt;

    PluginSnapshot p;
    p.pluginId = obj->getProperty("pluginId").toString().toStdString();
    p.pluginName = obj->getProperty("pluginName").toString().toStdString();
    p.pluginPath = obj->getProperty("pluginPath").toString().toStdString();
    p.format = obj->getProperty("format").toString().toStdString();
    p.bypassed = static_cast<bool>(obj->getProperty("bypassed"));

    const juce::String b64 = obj->getProperty("stateBase64").toString();
    if (b64.isNotEmpty())
    {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(b64) && mb.getSize() > 0)
        {
            const auto* bytes = static_cast<const uint8_t*>(mb.getData());
            p.stateBytes.assign(bytes, bytes + mb.getSize());
        }
    }
    if (p.pluginId.empty() && p.pluginName.empty() && p.pluginPath.empty())
        return std::nullopt;
    return p;
}

} // namespace

std::string ProjectSerializer::toJsonString(const ProjectSnapshot& snapshot)
{
    auto* root = new juce::DynamicObject();
    root->setProperty("schemaVersion", kCurrentSchemaVersion);
    root->setProperty("bpm", snapshot.bpm);
    root->setProperty("patternLength", snapshot.patternLength);

    juce::Array<juce::var> channelsArr;
    for (const auto& ch : snapshot.channels)
    {
        auto* chObj = new juce::DynamicObject();
        chObj->setProperty("name", juce::String(ch.name));
        chObj->setProperty("samplePath", juce::String(ch.samplePath));
        chObj->setProperty("stepMask", juce::String(static_cast<juce::uint64>(ch.stepMask)));
        chObj->setProperty("gainDb", static_cast<double>(ch.gainDb));
        chObj->setProperty("pan", static_cast<double>(ch.pan));
        chObj->setProperty("pitchSemitones", ch.pitchSemitones);
        chObj->setProperty("mute", ch.mute);
        chObj->setProperty("solo", ch.solo);
        chObj->setProperty("cutSelf", ch.cutSelf);
        chObj->setProperty("targetInsert", ch.targetInsert);

        juce::Array<juce::var> notesArr;
        for (const auto& n : ch.notes)
        {
            auto* nObj = new juce::DynamicObject();
            nObj->setProperty("id", static_cast<int>(n.id));
            nObj->setProperty("startTick", static_cast<juce::int64>(n.startTick));
            nObj->setProperty("durationTicks", static_cast<juce::int64>(n.durationTicks));
            nObj->setProperty("midiNote", n.midiNote);
            nObj->setProperty("velocity", static_cast<double>(n.velocity));
            nObj->setProperty("isSlide", n.isSlide);
            notesArr.add(juce::var(nObj));
        }
        chObj->setProperty("notes", notesArr);

        if (ch.instrumentPlugin.has_value())
            chObj->setProperty("instrumentPlugin", pluginToVar(*ch.instrumentPlugin));

        channelsArr.add(juce::var(chObj));
    }
    root->setProperty("channels", channelsArr);

    juce::Array<juce::var> nodesArr;
    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        const auto& node = snapshot.mixerNodes[static_cast<std::size_t>(i)];
        auto* nObj = new juce::DynamicObject();
        nObj->setProperty("nodeId", i);
        nObj->setProperty("ownLatencySamples", node.ownLatencySamples);
        nObj->setProperty("gainLinear", static_cast<double>(node.gainLinear));
        nObj->setProperty("pan", static_cast<double>(node.pan));
        nObj->setProperty("mute", node.mute);
        nObj->setProperty("solo", node.solo);

        juce::Array<juce::var> fxArr;
        for (const auto& fx : node.fxSlots)
            fxArr.add(pluginToVar(fx));
        nObj->setProperty("fxSlots", fxArr);

        nodesArr.add(juce::var(nObj));
    }
    root->setProperty("mixerNodes", nodesArr);

    juce::Array<juce::var> edgesArr;
    for (const auto& e : snapshot.mixerEdges)
    {
        auto* eObj = new juce::DynamicObject();
        eObj->setProperty("fromNode", e.fromNode);
        eObj->setProperty("toNode", e.toNode);
        edgesArr.add(juce::var(eObj));
    }
    root->setProperty("mixerEdges", edgesArr);

    return juce::JSON::toString(juce::var(root), false).toStdString();
}

DeserializeResult ProjectSerializer::fromJsonString(const std::string& jsonText)
{
    DeserializeResult res;
    if (jsonText.empty())
    {
        res.error = "Empty project JSON";
        return res;
    }

    juce::var parsed;
    const juce::Result parseRes = juce::JSON::parse(juce::String(jsonText), parsed);
    if (parseRes.failed() || !parsed.isObject())
    {
        res.error = "Invalid project JSON: " + parseRes.getErrorMessage().toStdString();
        return res;
    }

    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
    {
        res.error = "Root JSON element is not an object";
        return res;
    }

    if (!root->hasProperty("schemaVersion"))
    {
        res.error = "Missing schemaVersion in project file";
        return res;
    }

    const int schema = static_cast<int>(root->getProperty("schemaVersion"));
    if (schema < 1 || schema > kCurrentSchemaVersion)
    {
        res.error = "Unsupported schemaVersion: " + std::to_string(schema);
        return res;
    }

    ProjectSnapshot snap;
    snap.schemaVersion = schema;

    const double bpm = static_cast<double>(root->getProperty("bpm"));
    if (std::isfinite(bpm) && bpm >= 20.0 && bpm <= 999.0)
        snap.bpm = bpm;
    else
        snap.bpm = 120.0;

    const int patLen = static_cast<int>(root->getProperty("patternLength"));
    snap.patternLength = std::clamp(patLen > 0 ? patLen : kDefaultPatternSteps, 1, kMaxSteps);

    for (int i = 0; i < kNumMixerNodes; ++i)
    {
        snap.mixerNodes[static_cast<std::size_t>(i)].nodeId = i;
    }

    const juce::var channelsVar = root->getProperty("channels");
    if (!channelsVar.isArray())
    {
        res.error = "Missing or invalid channels array";
        return res;
    }

    if (auto* chArr = channelsVar.getArray())
    {
        for (int i = 0; i < chArr->size() && i < kMaxChannels; ++i)
        {
            auto* chObj = (*chArr)[i].getDynamicObject();
            if (chObj == nullptr)
                continue;

            ChannelSnapshot ch;
            ch.name = chObj->getProperty("name").toString().toStdString();
            if (ch.name.empty())
                ch.name = "Ch " + std::to_string(i + 1);
            ch.samplePath = chObj->getProperty("samplePath").toString().toStdString();

            const juce::var maskVar = chObj->getProperty("stepMask");
            if (maskVar.isString())
                ch.stepMask = static_cast<uint64_t>(maskVar.toString().getLargeIntValue());
            else
                ch.stepMask = static_cast<uint64_t>(static_cast<juce::int64>(maskVar));

            ch.gainDb = std::clamp(static_cast<float>(static_cast<double>(chObj->getProperty("gainDb"))), -60.0f, 6.0f);
            ch.pan = std::clamp(static_cast<float>(static_cast<double>(chObj->getProperty("pan"))), -1.0f, 1.0f);
            ch.pitchSemitones = std::clamp(static_cast<int>(chObj->getProperty("pitchSemitones")), -48, 48);
            ch.mute = static_cast<bool>(chObj->getProperty("mute"));
            ch.solo = static_cast<bool>(chObj->getProperty("solo"));
            ch.cutSelf = static_cast<bool>(chObj->getProperty("cutSelf"));
            ch.targetInsert = std::clamp(static_cast<int>(chObj->getProperty("targetInsert")), 0, kNumMixerInserts);

            const juce::var notesVar = chObj->getProperty("notes");
            if (auto* nArr = notesVar.getArray())
            {
                for (const auto& nv : *nArr)
                {
                    auto* nObj = nv.getDynamicObject();
                    if (nObj == nullptr)
                        continue;
                    PianoRollNote n;
                    n.id = static_cast<uint32_t>(static_cast<int>(nObj->getProperty("id")));
                    n.startTick = std::max<int64_t>(0, static_cast<int64_t>(static_cast<juce::int64>(nObj->getProperty("startTick"))));
                    n.durationTicks = std::max<int64_t>(1, static_cast<int64_t>(static_cast<juce::int64>(nObj->getProperty("durationTicks"))));
                    n.midiNote = std::clamp(static_cast<int>(nObj->getProperty("midiNote")), 0, 127);
                    n.velocity = std::clamp(static_cast<float>(static_cast<double>(nObj->getProperty("velocity"))), 0.0f, 1.0f);
                    n.isSlide = static_cast<bool>(nObj->getProperty("isSlide"));
                    ch.notes.push_back(n);
                }
            }

            if (chObj->hasProperty("instrumentPlugin"))
                ch.instrumentPlugin = varToPlugin(chObj->getProperty("instrumentPlugin"));

            snap.channels.push_back(std::move(ch));
        }
    }

    const juce::var nodesVar = root->getProperty("mixerNodes");
    if (auto* nArr = nodesVar.getArray())
    {
        for (const auto& nv : *nArr)
        {
            auto* nObj = nv.getDynamicObject();
            if (nObj == nullptr)
                continue;
            const int id = static_cast<int>(nObj->getProperty("nodeId"));
            if (id < 0 || id >= kNumMixerNodes)
                continue;
            auto& node = snap.mixerNodes[static_cast<std::size_t>(id)];
            node.nodeId = id;
            node.ownLatencySamples = std::max(0, static_cast<int>(nObj->getProperty("ownLatencySamples")));
            const float g = static_cast<float>(static_cast<double>(nObj->getProperty("gainLinear")));
            node.gainLinear = std::isfinite(g) ? std::clamp(g, 0.0f, 4.0f) : 1.0f;
            const float p = static_cast<float>(static_cast<double>(nObj->getProperty("pan")));
            node.pan = std::isfinite(p) ? std::clamp(p, -1.0f, 1.0f) : 0.0f;
            node.mute = static_cast<bool>(nObj->getProperty("mute"));
            node.solo = static_cast<bool>(nObj->getProperty("solo"));

            node.fxSlots.clear();
            const juce::var fxVar = nObj->getProperty("fxSlots");
            if (auto* fxArr = fxVar.getArray())
            {
                for (int s = 0; s < fxArr->size() && s < kMaxFxSlotsPerInsert; ++s)
                {
                    if (auto fx = varToPlugin((*fxArr)[s]))
                        node.fxSlots.push_back(std::move(*fx));
                }
            }
        }
    }

    const juce::var edgesVar = root->getProperty("mixerEdges");
    if (auto* eArr = edgesVar.getArray())
    {
        for (const auto& ev : *eArr)
        {
            auto* eObj = ev.getDynamicObject();
            if (eObj == nullptr)
                continue;
            const int from = static_cast<int>(eObj->getProperty("fromNode"));
            const int to = static_cast<int>(eObj->getProperty("toNode"));
            if (from >= 1 && from <= kNumMixerInserts && to >= 0 && to <= kNumMixerInserts)
                snap.mixerEdges.push_back(MixerEdgeSpec{from, to});
        }
    }

    if (snap.mixerEdges.empty())
    {
        for (int ins = 1; ins <= kNumMixerInserts; ++ins)
            snap.mixerEdges.push_back(MixerEdgeSpec{ins, kMasterNodeId});
    }

    res.snapshot = std::move(snap);
    return res;
}

SerializeResult ProjectSerializer::saveToFile(const ProjectSnapshot& snapshot, const std::string& path)
{
    SerializeResult res;
    if (path.empty())
    {
        res.error = "Project path must not be empty";
        return res;
    }

    try
    {
        const std::filesystem::path fsPath(path);
        if (fsPath.has_parent_path())
            std::filesystem::create_directories(fsPath.parent_path());

        const std::string json = toJsonString(snapshot);
        juce::File file(path);
        if (!file.replaceWithText(juce::String(json)))
        {
            res.error = "Failed to write project file: " + path;
            return res;
        }
        res.ok = true;
    }
    catch (const std::exception& ex)
    {
        res.error = std::string("Save failed: ") + ex.what();
    }
    return res;
}

DeserializeResult ProjectSerializer::loadFromFile(const std::string& path)
{
    DeserializeResult res;
    if (path.empty())
    {
        res.error = "Project path must not be empty";
        return res;
    }

    juce::File file(path);
    if (!file.existsAsFile())
    {
        res.error = "Project file not found: " + path;
        return res;
    }

    return fromJsonString(file.loadFileAsString().toStdString());
}

} // namespace leeos
