#pragma once

#include "engine/PdcDelayLine.h"
#include "engine/PluginNode.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace leeos
{

enum class TestPluginMode : uint8_t
{
    Synth,
    Effect
};

/**
 * @brief Deterministic pure-C++20 synthetic plugin implementing IPluginNode.
 *
 * Supports both Synth mode (8-voice sine/saw with pitch slide) and Effect mode
 * (pre-allocated PdcDelayLine latency + gain/drive) with zero RT allocations.
 */
class TestPluginNode final : public IPluginNode
{
public:
    static constexpr int kNumVoices = 8;
    static constexpr int kMaxObservedEvents = 256;
    static constexpr uint32_t kParamGain = 0;
    static constexpr uint32_t kParamSecondary = 1; // Brightness (Synth) or Drive (Effect)
    struct ObservedEvent
    {
        PluginEventKind kind = PluginEventKind::NoteOn;
        int sampleOffset = 0;
        int midiNote = 60;
        float velocity = 0.0f;
    };

    TestPluginNode(TestPluginMode mode,
                   std::string name = "TestPlugin",
                   int latencySamples = 0);

    const PluginDescriptor& descriptor() const noexcept override;
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void processBlock(float* left,
                      float* right,
                      int numSamples,
                      const PluginEventSlice& events) noexcept override;

    int ownLatencySamples() const noexcept override;
    bool isBypassed() const noexcept override;
    void setBypassed(bool bypassed) noexcept override;

    int paramCount() const noexcept override;
    PluginParamInfo paramInfo(int index) const override;
    void setParamNormalized(uint32_t paramId, float normalizedValue) noexcept override;
    float getParamNormalized(uint32_t paramId) const noexcept override;

    std::vector<uint8_t> saveStateBytes() const override;
    bool loadStateBytes(const std::vector<uint8_t>& bytes) override;
    void setOfflineBounceMode(bool offline) noexcept override;

    TestPluginMode mode() const noexcept { return mode_; }
    void resetObservation() noexcept;
    int observedEventCount() const noexcept;
    ObservedEvent observedEvent(int index) const noexcept;

    void setStrictContractMode(bool enabled) noexcept;
    bool isStrictContractMode() const noexcept;
    void resetContractTracking() noexcept;
    uint32_t contractViolationCount() const noexcept;
    bool sawPrepareBeforeProcess() const noexcept;
    bool sawOfflineModeBeforeLoadState() const noexcept;
    bool sawInvalidEventOffset() const noexcept;
    bool sawNonMonotonicEventOffset() const noexcept;

private:
    struct Voice
    {
        bool active = false;
        bool releasing = false;
        int midiNote = 60;
        float velocity = 1.0f;
        double phase = 0.0;
        double currentSemitones = 60.0;
        double slideStartSemitones = 60.0;
        double slideTargetSemitones = 60.0;
        int slideTotalSamples = 0;
        int slideSamplesRemaining = 0;
        float env = 0.0f;
        uint64_t age = 0;
    };

    void handleEvent(const PluginEvent& ev) noexcept;
    void triggerNoteOn(int midiNote, float velocity) noexcept;
    void triggerNoteOff(int midiNote) noexcept;
    void triggerPitchSlide(int targetMidiNote, int durationSamples) noexcept;

    TestPluginMode mode_ = TestPluginMode::Synth;
    PluginDescriptor descriptor_;
    int latencySamples_ = 0;
    double sampleRate_ = 48000.0;

    std::atomic<bool> bypassed_{false};
    std::atomic<float> param0_{0.7f};
    std::atomic<float> param1_{0.5f};

    std::array<Voice, kNumVoices> voices_{};
    uint64_t voiceAgeCounter_ = 0;
    std::array<ObservedEvent, kMaxObservedEvents> observedEvents_{};
    std::atomic<int> observedEventCount_{0};

    std::atomic<bool> strictContractMode_{false};
    std::atomic<bool> prepared_{false};
    std::atomic<bool> offlineBounceMode_{false};
    std::atomic<bool> loadStateCalled_{false};
    std::atomic<bool> prepareViolation_{false};
    std::atomic<bool> offlineOrderViolation_{false};
    std::atomic<bool> invalidOffsetViolation_{false};
    std::atomic<bool> nonMonotonicOffsetViolation_{false};
    std::atomic<uint32_t> contractViolationCount_{0};

    PdcDelayLine delayLine_;
};

} // namespace leeos
