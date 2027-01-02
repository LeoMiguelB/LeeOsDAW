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
        const char* kindStr = (ch.kind == ChannelKind::AudioClip) ? "audio_clip"
                            : (ch.kind == ChannelKind::InstrumentPlugin) ? "instrument"
                            : "sampler";
        chObj->setProperty("kind", juce::String(kindStr));
        chObj->setProperty("linkedAudioSamplePath", juce::String(ch.linkedAudioSamplePath));
        chObj->setProperty("linkedAudioClipId", static_cast<int>(ch.linkedAudioClipId));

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
            nObj->setProperty("isStepOneShot", n.isStepOneShot);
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
        eObj->setProperty("sendGainLinear", static_cast<double>(e.sendGainLinear));
        eObj->setProperty("tapPoint", static_cast<int>(e.tapPoint));
        edgesArr.add(juce::var(eObj));
    }
    root->setProperty("mixerEdges", edgesArr);

    // Phase 3: transportMode, patterns, playlistClips
    root->setProperty("transportMode", static_cast<int>(snapshot.transportMode));
    root->setProperty("activePatternIndex", snapshot.activePatternIndex);

    juce::Array<juce::var> patternsArr;
    for (const auto& pat : snapshot.patterns)
    {
        auto* pObj = new juce::DynamicObject();
        pObj->setProperty("name", juce::String(pat.name));
        pObj->setProperty("tombstone", pat.tombstone);
        pObj->setProperty("lengthSteps", pat.lengthSteps);

        juce::Array<juce::var> chArr;
        for (int c = 0; c < static_cast<int>(snapshot.channels.size()) && c < kMaxChannels; ++c)
        {
            auto* pcObj = new juce::DynamicObject();
            pcObj->setProperty("stepMask", juce::String(static_cast<juce::uint64>(pat.channelSteps[static_cast<std::size_t>(c)])));
            juce::Array<juce::var> prArr;
            for (const auto& n : pat.channelPianoRolls[static_cast<std::size_t>(c)].notes())
            {
                auto* nObj = new juce::DynamicObject();
                nObj->setProperty("id", static_cast<int>(n.id));
                nObj->setProperty("startTick", static_cast<juce::int64>(n.startTick));
                nObj->setProperty("durationTicks", static_cast<juce::int64>(n.durationTicks));
                nObj->setProperty("midiNote", n.midiNote);
                nObj->setProperty("velocity", static_cast<double>(n.velocity));
                nObj->setProperty("isSlide", n.isSlide);
                nObj->setProperty("isStepOneShot", n.isStepOneShot);
                prArr.add(juce::var(nObj));
            }
            pcObj->setProperty("notes", prArr);
            chArr.add(juce::var(pcObj));
        }
        pObj->setProperty("channels", chArr);
        patternsArr.add(juce::var(pObj));
    }
    root->setProperty("patterns", patternsArr);

    juce::Array<juce::var> clipsArr;
    for (const auto& cl : snapshot.playlistClips)
    {
        auto* cObj = new juce::DynamicObject();
        cObj->setProperty("id", static_cast<int>(cl.id));
        cObj->setProperty("kind", static_cast<int>(cl.kind));
        cObj->setProperty("trackIndex", cl.trackIndex);
        cObj->setProperty("startTick", static_cast<juce::int64>(cl.startTick));
        cObj->setProperty("durationTicks", static_cast<juce::int64>(cl.durationTicks));
        cObj->setProperty("muted", cl.muted);
        cObj->setProperty("label", juce::String(cl.label));
        cObj->setProperty("patternIndex", cl.patternIndex);
        cObj->setProperty("patternOffsetTicks", static_cast<juce::int64>(cl.patternOffsetTicks));
        cObj->setProperty("samplePath", juce::String(cl.samplePath));
        cObj->setProperty("sourceOffsetSamples", static_cast<juce::int64>(cl.sourceOffsetSamples));
        cObj->setProperty("gainDb", static_cast<double>(cl.gainDb));
        cObj->setProperty("pan", static_cast<double>(cl.pan));
        cObj->setProperty("targetInsert", cl.targetInsert);
        cObj->setProperty("stretchEnabled", cl.stretchEnabled);
        cObj->setProperty("stretchRatio", static_cast<double>(cl.stretchRatio));
        cObj->setProperty("pitchSemitones", static_cast<double>(cl.pitchSemitones));
        cObj->setProperty("originalBpm", cl.originalBpm);
        cObj->setProperty("autoTargetKind", static_cast<int>(cl.autoTargetKind));
        cObj->setProperty("autoTargetNodeId", cl.autoTargetNodeId);
        cObj->setProperty("autoParamId", static_cast<int>(cl.autoParamId));
        juce::Array<juce::var> ptsArr;
        for (const auto& pt : cl.autoPoints)
        {
            auto* ptObj = new juce::DynamicObject();
            ptObj->setProperty("tickOffset", static_cast<juce::int64>(pt.tickOffset));
            ptObj->setProperty("value", static_cast<double>(pt.value));
            ptsArr.add(juce::var(ptObj));
        }
        cObj->setProperty("autoPoints", ptsArr);
        clipsArr.add(juce::var(cObj));
    }
    root->setProperty("playlistClips", clipsArr);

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
    snap.patternLength = std::max(1, patLen > 0 ? patLen : kDefaultPatternSteps);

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
                    n.isStepOneShot = nObj->hasProperty("isStepOneShot")
                        ? static_cast<bool>(nObj->getProperty("isStepOneShot"))
                        : false;
                    ch.notes.push_back(n);
                }
            }
            if (ch.stepMask != 0ULL)
            {
                PianoRollClip tmpClip;
                tmpClip.setNotes(std::move(ch.notes));
                tmpClip.migrateLegacyStepMask(ch.stepMask, snap.patternLength);
                ch.notes = tmpClip.notes();
                ch.stepMask = tmpClip.deriveStepMask(snap.patternLength);
            }

            if (chObj->hasProperty("instrumentPlugin"))
                ch.instrumentPlugin = varToPlugin(chObj->getProperty("instrumentPlugin"));

            if (chObj->hasProperty("kind"))
            {
                const juce::String k = chObj->getProperty("kind").toString();
                if (k == "audio_clip")
                    ch.kind = ChannelKind::AudioClip;
                else if (k == "instrument")
                    ch.kind = ChannelKind::InstrumentPlugin;
                else
                    ch.kind = ChannelKind::Sampler;
            }
            else
            {
                ch.kind = ch.instrumentPlugin.has_value() ? ChannelKind::InstrumentPlugin : ChannelKind::Sampler;
            }
            if (chObj->hasProperty("linkedAudioSamplePath"))
                ch.linkedAudioSamplePath = chObj->getProperty("linkedAudioSamplePath").toString().toStdString();
            if (chObj->hasProperty("linkedAudioClipId"))
                ch.linkedAudioClipId = static_cast<uint32_t>(std::max(0, static_cast<int>(chObj->getProperty("linkedAudioClipId"))));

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
            float gainLin = 1.0f;
            if (eObj->hasProperty("sendGainLinear"))
                gainLin = std::clamp(static_cast<float>(static_cast<double>(eObj->getProperty("sendGainLinear"))), 0.0f, 4.0f);
            SendTapPoint tap = SendTapPoint::PostFader;
            if (eObj->hasProperty("tapPoint"))
            {
                const int tp = static_cast<int>(eObj->getProperty("tapPoint"));
                if (tp == 1) tap = SendTapPoint::PreFader;
                else if (tp == 2) tap = SendTapPoint::Sidechain;
            }
            if (from >= 1 && from <= kNumMixerInserts && to >= 0 && to <= kNumMixerInserts)
                snap.mixerEdges.push_back(MixerEdgeSpec{from, to, gainLin, tap});
        }
    }

    if (snap.mixerEdges.empty())
    {
        for (int ins = 1; ins <= kNumMixerInserts; ++ins)
            snap.mixerEdges.push_back(MixerEdgeSpec{ins, kMasterNodeId, 1.0f, SendTapPoint::PostFader});
    }

    // Phase 3 fields (with automatic schemaVersion 1 migration)
    if (root->hasProperty("transportMode"))
        snap.transportMode = (static_cast<int>(root->getProperty("transportMode")) != 0) ? TransportMode::Song : TransportMode::Pattern;
    if (root->hasProperty("activePatternIndex"))
        snap.activePatternIndex = std::max(0, static_cast<int>(root->getProperty("activePatternIndex")));

    const juce::var patternsVar = root->getProperty("patterns");
    if (auto* pArr = patternsVar.getArray(); pArr != nullptr && !pArr->isEmpty())
    {
        for (int pIdx = 0; pIdx < pArr->size() && pIdx < kMaxPatterns; ++pIdx)
        {
            auto* pObj = (*pArr)[pIdx].getDynamicObject();
            if (pObj == nullptr)
                continue;
            PatternData pd;
            pd.name = pObj->getProperty("name").toString().toStdString();
            if (pd.name.empty())
                pd.name = "Pattern " + std::to_string(pIdx + 1);
            pd.tombstone = pObj->hasProperty("tombstone")
                && static_cast<bool>(pObj->getProperty("tombstone"));
            pd.lengthSteps = std::max(1, static_cast<int>(pObj->getProperty("lengthSteps")));
            if (auto* chArr = pObj->getProperty("channels").getArray())
            {
                for (int c = 0; c < chArr->size() && c < kMaxChannels; ++c)
                {
                    auto* pcObj = (*chArr)[c].getDynamicObject();
                    if (pcObj == nullptr)
                        continue;
                    const juce::var mVar = pcObj->getProperty("stepMask");
                    pd.channelSteps[static_cast<std::size_t>(c)] = mVar.isString()
                        ? static_cast<uint64_t>(mVar.toString().getLargeIntValue())
                        : static_cast<uint64_t>(static_cast<juce::int64>(mVar));
                    std::vector<PianoRollNote> notes;
                    if (auto* nArr = pcObj->getProperty("notes").getArray())
                    {
                        for (const auto& nv : *nArr)
                        {
                            auto* nObj = nv.getDynamicObject();
                            if (nObj == nullptr) continue;
                            PianoRollNote n;
                            n.id = static_cast<uint32_t>(static_cast<int>(nObj->getProperty("id")));
                            n.startTick = std::max<int64_t>(0, static_cast<int64_t>(static_cast<juce::int64>(nObj->getProperty("startTick"))));
                            n.durationTicks = std::max<int64_t>(1, static_cast<int64_t>(static_cast<juce::int64>(nObj->getProperty("durationTicks"))));
                            n.midiNote = std::clamp(static_cast<int>(nObj->getProperty("midiNote")), 0, 127);
                            n.velocity = std::clamp(static_cast<float>(static_cast<double>(nObj->getProperty("velocity"))), 0.0f, 1.0f);
                            n.isSlide = static_cast<bool>(nObj->getProperty("isSlide"));
                            n.isStepOneShot = nObj->hasProperty("isStepOneShot")
                                ? static_cast<bool>(nObj->getProperty("isStepOneShot"))
                                : false;
                            notes.push_back(n);
                        }
                    }
                    auto& patPr = pd.channelPianoRolls[static_cast<std::size_t>(c)];
                    patPr.setNotes(std::move(notes));
                    const uint64_t legacyMask = pd.channelSteps[static_cast<std::size_t>(c)];
                    if (legacyMask != 0ULL)
                        patPr.migrateLegacyStepMask(legacyMask, pd.lengthSteps);
                    pd.channelSteps[static_cast<std::size_t>(c)] = patPr.deriveStepMask(pd.lengthSteps);
                }
            }
            snap.patterns.push_back(std::move(pd));
        }
    }
    else
    {
        // Migrate schemaVersion 1 single pattern into Pattern 1
        PatternData p1;
        p1.name = "Pattern 1";
        p1.lengthSteps = snap.patternLength;
        for (std::size_t c = 0; c < snap.channels.size() && c < kMaxChannels; ++c)
        {
            p1.channelSteps[c] = snap.channels[c].stepMask;
            p1.channelPianoRolls[c].setNotes(snap.channels[c].notes);
        }
        snap.patterns.push_back(std::move(p1));
        snap.activePatternIndex = 0;
    }

    const juce::var clipsVar = root->getProperty("playlistClips");
    if (auto* cArr = clipsVar.getArray())
    {
        for (const auto& cv : *cArr)
        {
            auto* cObj = cv.getDynamicObject();
            if (cObj == nullptr) continue;
            PlaylistClip cl;
            cl.id = static_cast<uint32_t>(static_cast<int>(cObj->getProperty("id")));
            const int kindInt = static_cast<int>(cObj->getProperty("kind"));
            cl.kind = (kindInt == 1) ? PlaylistClipKind::Audio
                    : (kindInt == 2) ? PlaylistClipKind::Automation
                                     : PlaylistClipKind::Pattern;
            cl.trackIndex = std::clamp(static_cast<int>(cObj->getProperty("trackIndex")), 0, kMaxPlaylistTracks - 1);
            cl.startTick = std::max<int64_t>(0, static_cast<int64_t>(static_cast<juce::int64>(cObj->getProperty("startTick"))));
            cl.durationTicks = std::max<int64_t>(240, static_cast<int64_t>(static_cast<juce::int64>(cObj->getProperty("durationTicks"))));
            cl.muted = static_cast<bool>(cObj->getProperty("muted"));
            cl.label = cObj->getProperty("label").toString().toStdString();
            cl.patternIndex = std::max(0, static_cast<int>(cObj->getProperty("patternIndex")));
            cl.patternOffsetTicks = std::max<int64_t>(0, static_cast<int64_t>(static_cast<juce::int64>(cObj->getProperty("patternOffsetTicks"))));
            cl.samplePath = cObj->getProperty("samplePath").toString().toStdString();
            cl.sourceOffsetSamples = std::max<int64_t>(0, static_cast<int64_t>(static_cast<juce::int64>(cObj->getProperty("sourceOffsetSamples"))));
            cl.gainDb = std::clamp(static_cast<float>(static_cast<double>(cObj->getProperty("gainDb"))), -60.0f, 6.0f);
            cl.pan = cObj->hasProperty("pan")
                ? std::clamp(static_cast<float>(static_cast<double>(cObj->getProperty("pan"))), -1.0f, 1.0f)
                : 0.0f;
            cl.targetInsert = std::clamp(static_cast<int>(cObj->getProperty("targetInsert")), 0, kNumMixerInserts);
            cl.stretchEnabled = static_cast<bool>(cObj->getProperty("stretchEnabled"));
            cl.stretchRatio = std::clamp(static_cast<float>(static_cast<double>(cObj->getProperty("stretchRatio"))), 0.25f, 4.0f);
            cl.pitchSemitones = std::clamp(static_cast<float>(static_cast<double>(cObj->getProperty("pitchSemitones"))), -24.0f, 24.0f);
            cl.originalBpm = std::max(0.0, static_cast<double>(cObj->getProperty("originalBpm")));
            const int atk = static_cast<int>(cObj->getProperty("autoTargetKind"));
            cl.autoTargetKind = (atk == 1) ? AutomationTargetKind::MixerPan
                              : (atk == 2) ? AutomationTargetKind::PluginParam
                                           : AutomationTargetKind::MixerGainDb;
            cl.autoTargetNodeId = std::clamp(static_cast<int>(cObj->getProperty("autoTargetNodeId")), 0, kNumMixerInserts);
            cl.autoParamId = static_cast<uint32_t>(static_cast<int>(cObj->getProperty("autoParamId")));
            if (auto* ptsArr = cObj->getProperty("autoPoints").getArray())
            {
                for (const auto& pv : *ptsArr)
                {
                    auto* ptObj = pv.getDynamicObject();
                    if (ptObj == nullptr) continue;
                    AutomationPoint pt;
                    pt.tickOffset = std::max<int64_t>(0, static_cast<int64_t>(static_cast<juce::int64>(ptObj->getProperty("tickOffset"))));
                    pt.value = std::clamp(static_cast<float>(static_cast<double>(ptObj->getProperty("value"))), 0.0f, 1.0f);
                    cl.autoPoints.push_back(pt);
                }
            }
            snap.playlistClips.push_back(std::move(cl));
        }
    }

    res.snapshot = std::move(snap);
    return res;
}

namespace
{

constexpr const char* kDefaultProjectFileName = "project.leeos";

void ensureProjectSubfolders(const std::filesystem::path& folder)
{
    if (folder.empty())
        return;
    std::filesystem::create_directories(folder / "samples");
    std::filesystem::create_directories(folder / "recordings");
    std::filesystem::create_directories(folder / "exports");
    std::filesystem::create_directories(folder / "backups");
}

bool isInsideDirectory(const std::filesystem::path& child, const std::filesystem::path& dir)
{
    std::error_code ec;
    const auto rel = std::filesystem::relative(child, dir, ec);
    if (ec || rel.empty())
        return false;
    const auto it = rel.begin();
    return it != rel.end() && *it != "..";
}

std::string copyMediaIntoSamples(const std::string& rawPath,
                                 const std::filesystem::path& projectFolder,
                                 std::vector<std::string>& warnings)
{
    if (rawPath.empty())
        return rawPath;

    std::error_code ec;
    std::filesystem::path src(rawPath);
    if (src.is_relative())
        src = projectFolder / src;

    if (!std::filesystem::exists(src, ec) || ec)
    {
        warnings.push_back("Missing sample: " + rawPath);
        return rawPath;
    }

    if (isInsideDirectory(src, projectFolder))
    {
        const auto rel = std::filesystem::relative(src, projectFolder, ec);
        if (!ec && !rel.empty())
            return rel.generic_string();
        return rawPath;
    }

    const std::filesystem::path samplesDir = projectFolder / "samples";
    std::filesystem::create_directories(samplesDir, ec);

    const std::string stem = src.stem().string();
    const std::string ext = src.extension().string();
    const auto srcSize = std::filesystem::file_size(src, ec);

    std::filesystem::path dest = samplesDir / src.filename();
    int suffix = 1;
    while (std::filesystem::exists(dest, ec) && !ec)
    {
        std::error_code sizeEc;
        if (std::filesystem::file_size(dest, sizeEc) == srcSize && !sizeEc)
        {
            const auto rel = std::filesystem::relative(dest, projectFolder, ec);
            return (!ec && !rel.empty()) ? rel.generic_string() : dest.string();
        }
        dest = samplesDir / (stem + "_" + std::to_string(suffix++) + ext);
    }

    std::filesystem::copy_file(src, dest, std::filesystem::copy_options::none, ec);
    if (ec)
    {
        warnings.push_back("Failed to copy sample into project: " + rawPath);
        return rawPath;
    }

    const auto rel = std::filesystem::relative(dest, projectFolder, ec);
    return (!ec && !rel.empty()) ? rel.generic_string() : dest.string();
}

} // namespace

std::string ProjectSerializer::resolveProjectFilePath(const std::string& path, bool forSave)
{
    if (path.empty())
        return {};

    const std::filesystem::path fsPath(path);
    std::error_code ec;
    if (std::filesystem::is_directory(fsPath, ec) && !ec)
    {
        const auto defaultFile = fsPath / kDefaultProjectFileName;
        if (forSave || std::filesystem::exists(defaultFile, ec))
            return defaultFile.string();

        for (const auto& entry : std::filesystem::directory_iterator(fsPath, ec))
        {
            if (entry.is_regular_file() && entry.path().extension() == ".leeos")
                return entry.path().string();
        }
        return defaultFile.string();
    }

    if (!fsPath.has_extension())
        return (fsPath / kDefaultProjectFileName).string();

    return path;
}

std::string ProjectSerializer::resolveSamplePath(const std::string& projectFolder, const std::string& storedPath)
{
    if (storedPath.empty() || projectFolder.empty())
        return storedPath;

    const std::filesystem::path p(storedPath);
    if (p.is_absolute())
        return storedPath;

    return (std::filesystem::path(projectFolder) / p).lexically_normal().string();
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
        const std::string resolvedPath = resolveProjectFilePath(path, /*forSave=*/true);
        const std::filesystem::path fsPath(resolvedPath);
        const std::filesystem::path projectFolder = fsPath.parent_path();
        if (!projectFolder.empty())
            ensureProjectSubfolders(projectFolder);

        ProjectSnapshot stored = snapshot;
        if (!projectFolder.empty())
        {
            for (auto& ch : stored.channels)
            {
                if (!ch.samplePath.empty())
                    ch.samplePath = copyMediaIntoSamples(ch.samplePath, projectFolder, res.warnings);
                if (!ch.linkedAudioSamplePath.empty())
                    ch.linkedAudioSamplePath = copyMediaIntoSamples(ch.linkedAudioSamplePath, projectFolder, res.warnings);
            }
            for (auto& cl : stored.playlistClips)
            {
                if (!cl.samplePath.empty())
                    cl.samplePath = copyMediaIntoSamples(cl.samplePath, projectFolder, res.warnings);
            }
        }

        const std::string json = toJsonString(stored);
        juce::File file(resolvedPath);
        if (!file.replaceWithText(juce::String(json)))
        {
            res.error = "Failed to write project file: " + resolvedPath;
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

SerializeResult ProjectSerializer::writeRawSnapshotFile(const ProjectSnapshot& snapshot, const std::string& path)
{
    SerializeResult res;
    if (path.empty())
    {
        res.error = "Snapshot path must not be empty";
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
            res.error = "Failed to write autosave snapshot: " + path;
            return res;
        }
        res.ok = true;
    }
    catch (const std::exception& ex)
    {
        res.error = std::string("Autosave write failed: ") + ex.what();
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

    const std::string resolvedPath = resolveProjectFilePath(path, /*forSave=*/false);
    juce::File file(resolvedPath);
    if (!file.existsAsFile())
    {
        res.error = "Project file not found: " + resolvedPath;
        return res;
    }

    res = fromJsonString(file.loadFileAsString().toStdString());
    if (!res.ok())
        return res;

    const std::string projectFolder = std::filesystem::path(resolvedPath).parent_path().string();
    if (!projectFolder.empty())
    {
        for (auto& ch : res.snapshot->channels)
        {
            if (!ch.samplePath.empty())
                ch.samplePath = resolveSamplePath(projectFolder, ch.samplePath);
            if (!ch.linkedAudioSamplePath.empty())
                ch.linkedAudioSamplePath = resolveSamplePath(projectFolder, ch.linkedAudioSamplePath);
        }
        for (auto& cl : res.snapshot->playlistClips)
        {
            if (!cl.samplePath.empty())
                cl.samplePath = resolveSamplePath(projectFolder, cl.samplePath);
        }
    }
    return res;
}

} // namespace leeos
