#pragma once

#include "engine/PluginNode.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace leeos
{

/**
 * @brief JUCE-backed VST3/LV2 plugin node implementing IPluginNode.
 *
 * Pre-allocates audio and MIDI buffers in prepare() so processBlock() runs
 * without heap allocations on the audio thread.
 */
class JucePluginNode final : public IPluginNode
{
public:
    JucePluginNode(PluginDescriptor desc,
                   std::shared_ptr<juce::AudioPluginFormatManager> formatManager,
                   std::unique_ptr<juce::AudioPluginInstance> instance);
    ~JucePluginNode() override;

    JucePluginNode(const JucePluginNode&) = delete;
    JucePluginNode& operator=(const JucePluginNode&) = delete;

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

    bool hasEditor() const noexcept override;
    void* createJuceEditorComponent() override;

private:
    PluginDescriptor descriptor_;
    // Declared BEFORE instance_ so formatManager_ always outlives instance_
    std::shared_ptr<juce::AudioPluginFormatManager> formatManager_;
    std::unique_ptr<juce::AudioPluginInstance> instance_;
    std::atomic<bool> bypassed_{false};
    bool prepared_ = false;
    double preparedSampleRate_ = 0.0;
    int maxBlockSize_ = 512;

    juce::AudioBuffer<float> audioBuffer_;
    juce::MidiBuffer midiBuffer_;
};

class JucePluginHost
{
public:
    static std::vector<PluginDescriptor> probeBinary(const std::string& path,
                                                     PluginFormat format,
                                                     std::string& outError);

    static PluginLoadResult loadPlugin(const PluginDescriptor& desc,
                                       double sampleRate,
                                       int maxBlockSize);
};

} // namespace leeos
