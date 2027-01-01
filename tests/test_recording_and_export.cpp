#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/AudioEngine.h"
#include "engine/AudioRecorder.h"
#include "engine/OfflineExporter.h"
#include "engine/PluginNode.h"
#include "engine/SampleLoader.h"
#include "model/ProjectState.h"
#include "TestHelpers.h"

#include <cmath>
#include <filesystem>
#include <numbers>
#include <vector>

using namespace leeos;

TEST_CASE("AudioRecorder captures live input lock-free with zero RT allocs, tracks overruns, and writes valid WAV", "[phase3][recording][rt]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase3_rec_test";
    std::filesystem::create_directories(tempDir);
    const auto wavPath = (tempDir / "take1.wav").string();

    AudioRecorder recorder;
    recorder.armInsert(1);
    REQUIRE(recorder.armedInsert() == 1);

    // Deterministic manual pump mode (no thread timing jitter)
    REQUIRE(recorder.startRecording(wavPath, 48000.0, 0, false));
    REQUIRE(recorder.isRecording());

    constexpr int blockN = 256;
    std::vector<float> inL(blockN), inR(blockN);
    for (int i = 0; i < blockN; ++i)
    {
        inL[static_cast<std::size_t>(i)] = 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * static_cast<float>(i) / 48000.0f);
        inR[static_cast<std::size_t>(i)] = -inL[static_cast<std::size_t>(i)];
    }

    std::size_t allocs = 0;
    {
        leeos::test::RtAllocGuard guard;
        for (int b = 0; b < 10; ++b)
            recorder.pushAudioInput(inL.data(), inR.data(), blockN);
        allocs = guard.allocations();
    }
    REQUIRE(allocs == 0);
    REQUIRE(recorder.framesCaptured() == 2560);
    REQUIRE(recorder.overrunCount() == 0);

    const size_t drained = recorder.drainToDiskOnce();
    REQUIRE(drained == 2560);

    const auto completed = recorder.stopRecording();
    REQUIRE_FALSE(recorder.isRecording());
    REQUIRE(completed.framesWritten == 2560);
    REQUIRE(completed.overruns == 0);
    REQUIRE(std::filesystem::exists(wavPath));

    // Verify JUCE SampleLoader decodes the recorded 32-bit float WAV cleanly
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    auto decoded = loader.decodeFileSync(wavPath);
    REQUIRE(decoded.ok());
    REQUIRE(decoded.data->numFrames == 2560);
    REQUIRE(decoded.data->left[10] == Catch::Approx(inL[10]).margin(1e-5f));
    REQUIRE(decoded.data->right[10] == Catch::Approx(inR[10]).margin(1e-5f));

    // Verify overrun accounting when ring fills without draining
    const auto overrunPath = (tempDir / "overrun.wav").string();
    REQUIRE(recorder.startRecording(overrunPath, 48000.0, 0, false));
    std::vector<float> bigBlock(1024, 0.25f);
    for (int b = 0; b < 70; ++b) // 71680 > 65535 ring capacity
        recorder.pushAudioInput(bigBlock.data(), bigBlock.data(), 1024);
    REQUIRE(recorder.overrunCount() > 0);
    (void)recorder.stopRecording();

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("OfflineExporter writes bit-exact 32-bit float WAV and TPDF-dithered 16-bit PCM WAV", "[phase3][export]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_phase3_export_test";
    std::filesystem::create_directories(tempDir);
    const auto path32 = (tempDir / "mix32f.wav").string();
    const auto path16 = (tempDir / "master16b.wav").string();

    constexpr int frames = 4096;
    std::vector<float> srcL(frames), srcR(frames);
    for (int i = 0; i < frames; ++i)
    {
        srcL[static_cast<std::size_t>(i)] = 0.6f * std::sin(2.0f * std::numbers::pi_v<float> * 330.0f * static_cast<float>(i) / 48000.0f);
        srcR[static_cast<std::size_t>(i)] = 0.4f * std::cos(2.0f * std::numbers::pi_v<float> * 550.0f * static_cast<float>(i) / 48000.0f);
    }

    // 32-bit float WAV export -> decode -> < -120 dBFS residual
    ExportOptions opt32;
    opt32.outputPath = path32;
    opt32.format = ExportFormat::Wav32Float;
    opt32.sampleRate = 48000.0;
    const auto res32 = OfflineExporter::writeStereoWav(srcL, srcR, opt32);
    REQUIRE(res32.ok);
    REQUIRE(res32.framesWritten == frames);

    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    auto dec32 = loader.decodeFileSync(path32);
    REQUIRE(dec32.ok());
    REQUIRE(dec32.data->numFrames == frames);
    float maxDiff32 = 0.0f;
    for (int i = 0; i < frames; ++i)
    {
        maxDiff32 = std::max(maxDiff32, std::abs(dec32.data->left[static_cast<std::size_t>(i)] - srcL[static_cast<std::size_t>(i)]));
        maxDiff32 = std::max(maxDiff32, std::abs(dec32.data->right[static_cast<std::size_t>(i)] - srcR[static_cast<std::size_t>(i)]));
    }
    REQUIRE(maxDiff32 < 1e-6f);

    // 16-bit PCM TPDF dither export -> decode -> finite, accurate within ~2 LSB
    ExportOptions opt16;
    opt16.outputPath = path16;
    opt16.format = ExportFormat::Wav16PcmTpdf;
    opt16.sampleRate = 48000.0;
    const auto res16 = OfflineExporter::writeStereoWav(srcL, srcR, opt16);
    REQUIRE(res16.ok);
    REQUIRE(res16.framesWritten == frames);

    auto dec16 = loader.decodeFileSync(path16);
    REQUIRE(dec16.ok());
    REQUIRE(dec16.data->numFrames == frames);
    float maxDiff16 = 0.0f;
    for (int i = 0; i < frames; ++i)
        maxDiff16 = std::max(maxDiff16, std::abs(dec16.data->left[static_cast<std::size_t>(i)] - srcL[static_cast<std::size_t>(i)]));
    REQUIRE(maxDiff16 < 1.5e-4f);

    std::filesystem::remove_all(tempDir);
}

namespace
{

class OfflineReadinessStubPlugin final : public IPluginNode
{
public:
    explicit OfflineReadinessStubPlugin(PluginDescriptor desc,
                                        bool& sawOfflineBeforeLoadState,
                                        bool& sawLoadState)
        : desc_(std::move(desc))
        , sawOfflineBeforeLoadState_(sawOfflineBeforeLoadState)
        , sawLoadState_(sawLoadState)
    {
    }

    const PluginDescriptor& descriptor() const noexcept override { return desc_; }
    void prepare(double /*sampleRate*/, int /*maxBlockSize*/) override {}
    void reset() noexcept override { active_ = false; }

    void processBlock(float* left,
                      float* right,
                      int numSamples,
                      const PluginEventSlice& events) noexcept override
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (events.events != nullptr)
            {
                for (int e = 0; e < events.count; ++e)
                {
                    if (events.events[e].sampleOffset == i)
                    {
                        if (events.events[e].type == PluginEventType::NoteOn)
                            active_ = true;
                        else if (events.events[e].type == PluginEventType::NoteOff)
                            active_ = false;
                    }
                }
            }
            const float sample = (active_ && ready_) ? 0.5f : 0.0f;
            left[i] = sample;
            right[i] = sample;
        }
    }

    int ownLatencySamples() const noexcept override { return 0; }
    bool isBypassed() const noexcept override { return bypassed_; }
    void setBypassed(bool bypassed) noexcept override { bypassed_ = bypassed; }
    int paramCount() const noexcept override { return 0; }
    PluginParamInfo paramInfo(int /*index*/) const override { return {}; }
    void setParamNormalized(uint32_t /*paramId*/, float /*normalizedValue*/) noexcept override {}
    float getParamNormalized(uint32_t /*paramId*/) const noexcept override { return 0.0f; }

    std::vector<uint8_t> saveStateBytes() const override { return {1, 2, 3, 4}; }

    bool loadStateBytes(const std::vector<uint8_t>& bytes) override
    {
        sawLoadState_ = !bytes.empty();
        // Simulate a plugin that only loads samples synchronously during state
        // restore when non-realtime/offline mode is already enabled.
        ready_ = offlineMode_ && !bytes.empty();
        if (offlineMode_)
            sawOfflineBeforeLoadState_ = true;
        return !bytes.empty();
    }

    void setOfflineBounceMode(bool offline) noexcept override
    {
        offlineMode_ = offline;
    }

private:
    PluginDescriptor desc_;
    bool& sawOfflineBeforeLoadState_;
    bool& sawLoadState_;
    bool bypassed_ = false;
    bool offlineMode_ = false;
    bool ready_ = false;
    bool active_ = false;
};

} // namespace

TEST_CASE("exportToWav enables offline mode before loadStateBytes so plugin note onset is at start (#38)", "[phase3][export][regression]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "leeos_issue38_export_test";
    std::filesystem::create_directories(tempDir);
    const auto wavPath = (tempDir / "issue38.wav").string();

    AudioEngine engine;
    engine.prepareToPlay(48000.0, 512);
    SampleLoader loader(std::make_unique<ManualSampleExecutor>());
    ProjectState state(engine, loader, false);

    PluginDescriptor desc;
    desc.id = "stub.chopper.offline";
    desc.name = "StubChopper";
    desc.format = PluginFormat::Vst3;
    desc.isInstrument = true;

    bool sawOfflineBeforeLoadState = false;
    bool sawLoadState = false;
    int instanceCount = 0;

    state.setPluginFactory([&](const std::string& /*pluginId*/, bool /*isInstrument*/, std::string& /*outError*/) -> std::shared_ptr<IPluginNode> {
        ++instanceCount;
        if (instanceCount == 1)
        {
            static bool liveOffline = false;
            static bool liveLoad = false;
            return std::make_shared<OfflineReadinessStubPlugin>(desc, liveOffline, liveLoad);
        }
        return std::make_shared<OfflineReadinessStubPlugin>(desc, sawOfflineBeforeLoadState, sawLoadState);
    });

    REQUIRE(state.loadChannelInstrumentPlugin(0, desc.id));
    state.setStep(0, 0, true);

    const auto res = state.exportToWav(wavPath, ExportFormat::Wav32Float);
    REQUIRE(res.ok);
    REQUIRE(sawLoadState);
    REQUIRE(sawOfflineBeforeLoadState);

    auto decoded = loader.decodeFileSync(wavPath);
    REQUIRE(decoded.ok());
    REQUIRE(decoded.data->numFrames > 1024);

    // Confirm note onset is audible near the very start of the export (first 512 frames),
    // not delayed to the tail end.
    int firstAudibleFrame = -1;
    for (int i = 0; i < decoded.data->numFrames; ++i)
    {
        if (std::abs(decoded.data->left[static_cast<std::size_t>(i)]) > 0.1f)
        {
            firstAudibleFrame = i;
            break;
        }
    }
    REQUIRE(firstAudibleFrame >= 0);
    REQUIRE(firstAudibleFrame < 512);

    std::filesystem::remove_all(tempDir);
}
