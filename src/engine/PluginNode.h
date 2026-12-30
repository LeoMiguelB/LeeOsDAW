#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace leeos
{

enum class PluginFormat : uint8_t
{
    Test,
    Clap,
    Vst3,
    Lv2
};

inline const char* pluginFormatName(PluginFormat fmt) noexcept
{
    switch (fmt)
    {
        case PluginFormat::Test: return "Test";
        case PluginFormat::Clap: return "CLAP";
        case PluginFormat::Vst3: return "VST3";
        case PluginFormat::Lv2:  return "LV2";
    }
    return "Unknown";
}

struct PluginDescriptor
{
    std::string id;
    std::string name;
    std::string vendor;
    std::string path;
    PluginFormat format = PluginFormat::Test;
    bool isInstrument = false;
    int numInputs = 2;
    int numOutputs = 2;
    int64_t fileMtime = 0;
};

struct PluginParamInfo
{
    uint32_t id = 0;
    std::string name;
    float defaultNormalized = 0.0f;
    float currentNormalized = 0.0f;
    std::string formattedValue;
};

enum class PluginEventKind : uint8_t
{
    NoteOn,
    NoteOff,
    PitchSlide,
    ParamChange
};

struct PluginEvent
{
    PluginEventKind kind = PluginEventKind::NoteOn;
    int sampleOffset = 0;
    int midiNote = 60;
    float velocity = 1.0f;
    uint32_t paramId = 0;
    float paramValue = 0.0f;
    int slideDurationSamples = 0;
};

struct PluginEventSlice
{
    const PluginEvent* events = nullptr;
    int count = 0;
    const float* sidechainL = nullptr;
    const float* sidechainR = nullptr;
};

enum class PluginHealthState : uint8_t
{
    Healthy,
    Crashed,
    Reloading
};

inline const char* pluginHealthStateName(PluginHealthState state) noexcept
{
    switch (state)
    {
        case PluginHealthState::Healthy:   return "Healthy";
        case PluginHealthState::Crashed:   return "CRASHED";
        case PluginHealthState::Reloading: return "Reloading";
    }
    return "Unknown";
}

enum class SandboxMode : uint8_t
{
    PerPlugin,
    Shared,
    Off
};

inline const char* sandboxModeName(SandboxMode mode) noexcept
{
    switch (mode)
    {
        case SandboxMode::PerPlugin: return "per-plugin";
        case SandboxMode::Shared:    return "shared";
        case SandboxMode::Off:       return "off";
    }
    return "per-plugin";
}

struct EditorHostBounds
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;

    bool valid() const noexcept { return width > 0 && height > 0; }
};

class IPluginNode
{
public:
    virtual ~IPluginNode() = default;

    virtual const PluginDescriptor& descriptor() const noexcept = 0;
    virtual void prepare(double sampleRate, int maxBlockSize) = 0;
    virtual void reset() noexcept = 0;
    virtual void processBlock(float* left,
                              float* right,
                              int numSamples,
                              const PluginEventSlice& events) noexcept = 0;

    virtual int ownLatencySamples() const noexcept = 0;
    virtual bool isBypassed() const noexcept = 0;
    virtual void setBypassed(bool bypassed) noexcept = 0;

    virtual int paramCount() const noexcept = 0;
    virtual PluginParamInfo paramInfo(int index) const = 0;
    virtual void setParamNormalized(uint32_t paramId, float normalizedValue) noexcept = 0;
    virtual float getParamNormalized(uint32_t paramId) const noexcept = 0;

    virtual std::vector<uint8_t> saveStateBytes() const = 0;
    virtual bool loadStateBytes(const std::vector<uint8_t>& bytes) = 0;

    virtual bool hasEditor() const noexcept { return false; }
    virtual void* createJuceEditorComponent() { return nullptr; }
    virtual std::string lastEditorError() const { return {}; }

    virtual PluginHealthState healthState() const noexcept { return PluginHealthState::Healthy; }
    virtual bool usesExternalEditorWindow() const noexcept { return false; }
    virtual bool openExternalEditor(const std::string& /*title*/,
                                    const EditorHostBounds& /*hostBounds*/ = {},
                                    bool /*attached*/ = true,
                                    uint64_t /*parentWindowHandle*/ = 0) { return false; }
    virtual void closeExternalEditor() {}
    virtual bool setExternalEditorBounds(const EditorHostBounds& /*hostBounds*/) { return false; }
    virtual bool setExternalEditorAttached(bool /*attached*/,
                                           const EditorHostBounds& /*hostBounds*/ = {},
                                           uint64_t /*parentWindowHandle*/ = 0) { return false; }
    virtual bool pollExternalEditorClosed() { return false; }
    virtual bool pollExternalEditorAttachedChanged(bool& /*outAttached*/) { return false; }
    virtual void setOfflineBounceMode(bool /*offline*/) noexcept {}
    virtual std::string lastCrashReason() const { return {}; }
};

struct PluginLoadResult
{
    std::shared_ptr<IPluginNode> plugin;
    std::string error;

    bool ok() const noexcept
    {
        return plugin != nullptr && error.empty();
    }
};

} // namespace leeos
