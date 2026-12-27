#pragma once

#include "engine/AudioTypes.h"
#include "engine/EngineConstants.h"
#include "engine/SpscQueue.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace leeos
{

struct DeviceStatus
{
    bool connected = false;
    std::string deviceName;
    double sampleRate = 48000.0;
    int bufferSize = 128;
    std::vector<std::string> activeMidiInputs;
    std::string lastError;
};

using AudioPrepareCallback = std::function<void(double sampleRate, int maxBlockSize)>;
using AudioRenderCallback = std::function<void(float* outL, float* outR, int numSamples)>;
using MidiForwardCallback = std::function<void(const MidiNoteEvent& event)>;

class IAudioDeviceBackend
{
public:
    virtual ~IAudioDeviceBackend() = default;

    virtual void setCallbacks(AudioPrepareCallback onPrepare,
                              AudioRenderCallback onRender,
                              MidiForwardCallback onMidi,
                              std::function<void(const std::string&)> onDisconnect) = 0;

    virtual bool open(double sampleRate, int bufferSize) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    virtual DeviceStatus status() const = 0;
};

class JuceAudioDeviceBackend final : public IAudioDeviceBackend
{
public:
    JuceAudioDeviceBackend();
    ~JuceAudioDeviceBackend() override;

    JuceAudioDeviceBackend(const JuceAudioDeviceBackend&) = delete;
    JuceAudioDeviceBackend& operator=(const JuceAudioDeviceBackend&) = delete;

    void setCallbacks(AudioPrepareCallback onPrepare,
                      AudioRenderCallback onRender,
                      MidiForwardCallback onMidi,
                      std::function<void(const std::string&)> onDisconnect) override;

    bool open(double sampleRate, int bufferSize) override;
    void close() override;
    bool isOpen() const override;
    DeviceStatus status() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class DeviceController
{
public:
    explicit DeviceController(SpscQueue<MidiNoteEvent, kMidiQueueCapacity>* midiQueue = nullptr,
                              std::unique_ptr<IAudioDeviceBackend> backend = nullptr);
    ~DeviceController();

    DeviceController(const DeviceController&) = delete;
    DeviceController& operator=(const DeviceController&) = delete;

    void setAudioCallbacks(AudioPrepareCallback onPrepare, AudioRenderCallback onRender);
    void setMidiQueue(SpscQueue<MidiNoteEvent, kMidiQueueCapacity>* midiQueue) noexcept;

    bool start(double sampleRate = 48000.0, int bufferSize = 128);
    void stop();
    bool isRunning() const;
    DeviceStatus status() const;

private:
    void handleDisconnect(const std::string& reason);

    std::unique_ptr<IAudioDeviceBackend> backend_;
    std::atomic<SpscQueue<MidiNoteEvent, kMidiQueueCapacity>*> midiQueue_{nullptr};

    AudioPrepareCallback onPrepare_;
    AudioRenderCallback onRender_;

    std::atomic<bool> running_{false};
    mutable std::mutex statusMutex_;
    DeviceStatus status_{};
};

} // namespace leeos
