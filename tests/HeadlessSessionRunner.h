#pragma once

#include "engine/AudioEngine.h"
#include "engine/SampleLoader.h"
#include "model/CommandParser.h"
#include "model/ModalInputRouter.h"
#include "model/ProjectCommand.h"
#include "model/ProjectState.h"

#include <cstddef>
#include <filesystem>
#include <string_view>
#include <vector>

namespace leeos::test
{

struct RenderedAudio
{
    std::vector<float> left;
    std::vector<float> right;
};

class HeadlessSessionRunner
{
public:
    explicit HeadlessSessionRunner(double sampleRate = 48000.0, int maxBlockSize = 2048);

    void prepare(double sampleRate, int maxBlockSize);

    void sendKey(const KeyInput& key);
    void sendKeys(std::string_view seq);
    void sendExCommand(std::string_view cmd);
    ParseResult parseAndApply(std::string_view cmd);
    void applyCommand(const ProjectCommand& cmd);

    void sendMidiNote(int midiNote,
                      float velocity = 1.0f,
                      bool isNoteOn = true,
                      int channelIndex = -1,
                      int sampleOffset = 0);

    void pumpLoader();
    size_t reapTrash();

    // Phase 2 helpers
    void installDefaultTestPluginFactory();
    SerializeResult saveProject(const std::filesystem::path& path);
    DeserializeResult loadProject(const std::filesystem::path& path);
    void togglePianoRollNote(int channel, int64_t tick, int midiNote, int64_t durationTicks = 240, float velocity = 0.85f);
    void toggleNoteSlide(int channel, int64_t tick, int midiNote);

    RenderedAudio renderFrames(int totalFrames,
                               const std::vector<int>& blockSizeSchedule = {128},
                               bool enforceRtGuard = true);

    bool verifyCountInDownbeatAlignment(int countInBars = 1,
                                        int blockSize = 128,
                                        int64_t expectedTick = 0,
                                        int64_t tickTolerance = 1);

    AudioEngine& engine() noexcept { return engine_; }
    const AudioEngine& engine() const noexcept { return engine_; }

    ProjectState& state() noexcept { return state_; }
    const ProjectState& state() const noexcept { return state_; }

    ModalInputRouter& router() noexcept { return router_; }
    const ModalInputRouter& router() const noexcept { return router_; }

    SampleLoader& loader() noexcept { return loader_; }
    const SampleLoader& loader() const noexcept { return loader_; }

    static void writeWavFile(const std::filesystem::path& path,
                             double sampleRate,
                             const std::vector<float>& monoSamples);

private:
    AudioEngine engine_;
    ManualSampleExecutor* executor_ = nullptr;
    SampleLoader loader_;
    ProjectState state_;
    ModalInputRouter router_;
};

} // namespace leeos::test
