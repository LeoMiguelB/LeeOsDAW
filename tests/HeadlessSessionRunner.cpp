#include "HeadlessSessionRunner.h"
#include "TestHelpers.h"
#include "engine/TestPluginNode.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>

namespace leeos::test
{

HeadlessSessionRunner::HeadlessSessionRunner(double sampleRate, int maxBlockSize)
    : engine_()
    , executor_(nullptr)
    , loader_([this]() {
        auto exec = std::make_unique<ManualSampleExecutor>();
        executor_ = exec.get();
        return exec;
    }())
    , state_(engine_, loader_, true)
    , router_()
{
    prepare(sampleRate, maxBlockSize);
}

void HeadlessSessionRunner::prepare(double sampleRate, int maxBlockSize)
{
    engine_.prepareToPlay(sampleRate, maxBlockSize);
}

void HeadlessSessionRunner::sendKey(const KeyInput& key)
{
    GridContext ctx;
    ctx.numChannels = state_.channelCount();
    ctx.patternLength = state_.patternLength();
    ctx.readStep = [this](int ch, int step) { return state_.stepAt(ch, step); };
    ctx.pianoRollVisible = state_.pianoRollVisible();
    ctx.browserVisible = state_.browserVisible();
    ctx.gridSnapTicks = kTicksPerSixteenth;
    ctx.yankPianoRollNotes = [this](int ch, int64_t minT, int64_t maxT, int minN, int maxN) -> PianoRollYankBuffer {
        if (ch < 0 || ch >= state_.channelCount())
            return {};
        return state_.channels()[static_cast<std::size_t>(ch)].pianoRoll.yankRange(minT, maxT, minN, maxN);
    };

    const auto cmds = router_.handleKey(key, ctx);
    for (const auto& cmd : cmds)
    {
        state_.applyCommand(cmd);
    }
}

void HeadlessSessionRunner::sendKeys(std::string_view seq)
{
    for (const char c : seq)
    {
        KeyInput key{};
        if (c == '\n')
        {
            key.isEnter = true;
        }
        else if (c == '\x1b')
        {
            key.isEscape = true;
        }
        else if (c == ' ')
        {
            key.isSpace = true;
            key.ch = ' ';
        }
        else
        {
            key.ch = c;
            if (c >= 'A' && c <= 'Z')
            {
                key.shift = true;
            }
        }
        sendKey(key);
    }
}

void HeadlessSessionRunner::sendExCommand(std::string_view cmd)
{
    if (!cmd.empty() && cmd.front() == ':')
    {
        cmd.remove_prefix(1);
    }

    if (router_.mode() != InputMode::CommandBar)
    {
        KeyInput colon{};
        colon.ch = ':';
        sendKey(colon);
    }

    sendKeys(cmd);

    KeyInput enter{};
    enter.isEnter = true;
    sendKey(enter);
}

ParseResult HeadlessSessionRunner::parseAndApply(std::string_view cmd)
{
    ParseResult result = CommandParser::parse(cmd);
    if (result.ok())
    {
        state_.applyCommand(*result.command);
    }
    return result;
}

void HeadlessSessionRunner::applyCommand(const ProjectCommand& cmd)
{
    state_.applyCommand(cmd);
}

void HeadlessSessionRunner::sendMidiNote(int midiNote,
                                         float velocity,
                                         bool isNoteOn,
                                         int channelIndex,
                                         int sampleOffset)
{
    MidiNoteEvent ev{};
    ev.midiNote = midiNote;
    ev.velocity = velocity;
    ev.isNoteOn = isNoteOn;
    ev.channelIndex = channelIndex;
    ev.sampleOffset = sampleOffset;
    engine_.midiQueue().tryPush(ev);
}

void HeadlessSessionRunner::pumpLoader()
{
    loader_.pumpExecutor();
    state_.pollSampleLoader();
}

size_t HeadlessSessionRunner::reapTrash()
{
    return state_.reapTrashQueue();
}

void HeadlessSessionRunner::installDefaultTestPluginFactory()
{
    state_.setPluginFactory([](const std::string& query, bool isInstrument, std::string& outError) -> std::shared_ptr<IPluginNode> {
        if (query.find("missing") != std::string::npos)
        {
            outError = "Plugin not found: " + query;
            return nullptr;
        }
        if (isInstrument || query.find("Synth") != std::string::npos || query.find("synth") != std::string::npos)
            return std::make_shared<TestPluginNode>(TestPluginMode::Synth, "LeadSynth", 0);
        if (query.find("512") != std::string::npos || query.find("Delay") != std::string::npos)
            return std::make_shared<TestPluginNode>(TestPluginMode::Effect, "DelayFX512", 512);
        return std::make_shared<TestPluginNode>(TestPluginMode::Effect, "CleanFX", 0);
    });
}

SerializeResult HeadlessSessionRunner::saveProject(const std::filesystem::path& path)
{
    return state_.saveToFile(path.string());
}

DeserializeResult HeadlessSessionRunner::loadProject(const std::filesystem::path& path)
{
    auto res = state_.loadFromFile(path.string());
    pumpLoader();
    return res;
}

void HeadlessSessionRunner::togglePianoRollNote(int channel, int64_t tick, int midiNote, int64_t durationTicks, float velocity)
{
    state_.applyCommand(cmd::TogglePianoRollNote{channel, tick, midiNote, durationTicks, velocity});
}

void HeadlessSessionRunner::toggleNoteSlide(int channel, int64_t tick, int midiNote)
{
    state_.applyCommand(cmd::ToggleNoteSlide{channel, tick, midiNote});
}

RenderedAudio HeadlessSessionRunner::renderFrames(int totalFrames,
                                                  const std::vector<int>& blockSizeSchedule,
                                                  bool enforceRtGuard)
{
    RenderedAudio out;
    if (totalFrames <= 0)
    {
        return out;
    }

    out.left.resize(static_cast<size_t>(totalFrames), 0.0f);
    out.right.resize(static_cast<size_t>(totalFrames), 0.0f);

    const std::vector<int> defaultSchedule{128};
    const auto& schedule = blockSizeSchedule.empty() ? defaultSchedule : blockSizeSchedule;

    int offset = 0;
    size_t schedIdx = 0;

    while (offset < totalFrames)
    {
        const int scheduled = std::max(1, schedule[schedIdx % schedule.size()]);
        const int n = std::min(scheduled, totalFrames - offset);
        schedIdx++;

        float* chunkL = out.left.data() + offset;
        float* chunkR = out.right.data() + offset;

        if (enforceRtGuard)
        {
            std::size_t allocs = 0;
            {
                RtAllocGuard guard;
                engine_.processBlock(chunkL, chunkR, n);
                allocs = guard.allocations();
            }
            REQUIRE(allocs == 0);
        }
        else
        {
            engine_.processBlock(chunkL, chunkR, n);
        }

        assertBufferFinite(chunkL, chunkR, n);
        offset += n;
    }

    return out;
}

bool HeadlessSessionRunner::verifyCountInDownbeatAlignment(int countInBars,
                                                           int blockSize,
                                                           int64_t expectedTick,
                                                           int64_t tickTolerance)
{
    if (countInBars < 0 || blockSize <= 0)
        return false;

    const double sampleRate = engine_.sampleRate();
    const double bpm = engine_.transport().bpm();
    const int64_t ticksPerBeat = kTicksPerQuarter;
    const int64_t ticksPerBar = ticksPerBeat * 4;
    const double framesPerTick = (60.0 / std::max(1.0, bpm)) * sampleRate / static_cast<double>(ticksPerBeat);

    const int countInFrames = static_cast<int>(std::llround(static_cast<double>(countInBars * ticksPerBar) * framesPerTick));
    const int postFrames = blockSize * 4;

    engine_.setMetronomeEnabled(true);
    engine_.setRecording(true);
    engine_.setPlaying(true);

    if (countInFrames > 0)
    {
        renderFrames(countInFrames, {blockSize}, true);
    }

    const int64_t observedTick = engine_.transport().playheadTick();
    renderFrames(postFrames, {blockSize}, true);

    engine_.setRecording(false);
    engine_.setPlaying(false);

    const int64_t delta = std::llabs(observedTick - (expectedTick + static_cast<int64_t>(countInBars) * ticksPerBar));
    return delta <= tickTolerance;
}

void HeadlessSessionRunner::writeWavFile(const std::filesystem::path& path,
                                         double sampleRate,
                                         const std::vector<float>& monoSamples)
{
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path());
    }

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    REQUIRE(file.is_open());

    const uint32_t numSamples = static_cast<uint32_t>(monoSamples.size());
    const uint16_t numChannels = 1;
    const uint32_t sr = static_cast<uint32_t>(std::lround(sampleRate));
    const uint16_t bitsPerSample = 16;
    const uint16_t blockAlign = static_cast<uint16_t>(numChannels * (bitsPerSample / 8));
    const uint32_t byteRate = sr * blockAlign;
    const uint32_t dataBytes = numSamples * blockAlign;
    const uint32_t fmtSize = 16;
    const uint16_t audioFormat = 1; // PCM
    const uint32_t riffSize = 4 + (8 + fmtSize) + (8 + dataBytes);

    file.write("RIFF", 4);
    file.write(reinterpret_cast<const char*>(&riffSize), sizeof(riffSize));
    file.write("WAVE", 4);

    file.write("fmt ", 4);
    file.write(reinterpret_cast<const char*>(&fmtSize), sizeof(fmtSize));
    file.write(reinterpret_cast<const char*>(&audioFormat), sizeof(audioFormat));
    file.write(reinterpret_cast<const char*>(&numChannels), sizeof(numChannels));
    file.write(reinterpret_cast<const char*>(&sr), sizeof(sr));
    file.write(reinterpret_cast<const char*>(&byteRate), sizeof(byteRate));
    file.write(reinterpret_cast<const char*>(&blockAlign), sizeof(blockAlign));
    file.write(reinterpret_cast<const char*>(&bitsPerSample), sizeof(bitsPerSample));

    file.write("data", 4);
    file.write(reinterpret_cast<const char*>(&dataBytes), sizeof(dataBytes));

    for (const float s : monoSamples)
    {
        const float clamped = std::clamp(s, -1.0f, 1.0f);
        const int16_t pcm = static_cast<int16_t>(std::lround(clamped * 32767.0f));
        file.write(reinterpret_cast<const char*>(&pcm), sizeof(pcm));
    }

    REQUIRE(file.good());
}

} // namespace leeos::test
