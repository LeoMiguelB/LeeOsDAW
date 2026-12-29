#include "engine/DeviceController.h"
#include "engine/Logger.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <algorithm>
#include <utility>

namespace leeos
{

struct JuceAudioDeviceBackend::Impl final : public juce::AudioIODeviceCallback,
                                           public juce::MidiInputCallback
{
    juce::AudioDeviceManager deviceManager;

    AudioPrepareCallback onPrepare;
    AudioRenderCallback onRender;
    MidiForwardCallback onMidi;
    std::function<void(const std::string&)> onDisconnect;

    std::atomic<bool> open{false};
    std::atomic<bool> expectedClose{false};

    mutable std::mutex statusMutex;
    DeviceStatus status;

    std::vector<float> scratchMonoBuffer;

    void audioDeviceIOCallbackWithContext(const float* const* /*inputChannelData*/,
                                          int /*numInputChannels*/,
                                          float* const* outputChannelData,
                                          int numOutputChannels,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext& /*context*/) override
    {
        if (outputChannelData == nullptr || numOutputChannels <= 0 || numSamples <= 0)
            return;

        if (!onRender)
        {
            for (int ch = 0; ch < numOutputChannels; ++ch)
            {
                if (outputChannelData[ch] != nullptr)
                    std::fill_n(outputChannelData[ch], numSamples, 0.0f);
            }
            return;
        }

        if (numOutputChannels == 1)
        {
            const int safeSamples = std::min(numSamples, static_cast<int>(scratchMonoBuffer.size()));
            if (safeSamples > 0 && outputChannelData[0] != nullptr)
                onRender(outputChannelData[0], scratchMonoBuffer.data(), safeSamples);
            return;
        }

        float* outL = outputChannelData[0];
        float* outR = outputChannelData[1];
        if (outL != nullptr && outR != nullptr)
            onRender(outL, outR, numSamples);

        for (int ch = 2; ch < numOutputChannels; ++ch)
        {
            if (outputChannelData[ch] != nullptr)
                std::fill_n(outputChannelData[ch], numSamples, 0.0f);
        }
    }

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override
    {
        double sr = 48000.0;
        int bs = 128;
        std::string devName;

        if (device != nullptr)
        {
            sr = device->getCurrentSampleRate();
            bs = device->getCurrentBufferSizeSamples();
            devName = device->getName().toStdString();
        }

        const size_t requiredScratch = static_cast<size_t>(std::max(bs, kDefaultMaxBlockSize));
        if (scratchMonoBuffer.size() < requiredScratch)
            scratchMonoBuffer.resize(requiredScratch, 0.0f);

        {
            std::lock_guard<std::mutex> lock(statusMutex);
            status.sampleRate = sr;
            status.bufferSize = bs;
            if (!devName.empty())
                status.deviceName = devName;
        }

        if (onPrepare)
            onPrepare(sr, bs);
    }

    void audioDeviceStopped() override
    {
        if (!expectedClose.load(std::memory_order_acquire) &&
            open.exchange(false, std::memory_order_acq_rel))
        {
            const std::string reason = "Audio device disconnected";
            {
                std::lock_guard<std::mutex> lock(statusMutex);
                status.connected = false;
                status.lastError = reason;
            }
            if (onDisconnect)
                onDisconnect(reason);
        }
    }

    void handleIncomingMidiMessage(juce::MidiInput* /*source*/,
                                   const juce::MidiMessage& message) override
    {
        if (!onMidi)
            return;

        if (message.isNoteOn())
        {
            const int vel = message.getVelocity();
            MidiNoteEvent event;
            event.channelIndex = -1;
            event.midiNote = message.getNoteNumber();
            event.isNoteOn = (vel > 0);
            event.velocity = event.isNoteOn ? message.getFloatVelocity() : 0.0f;
            event.sampleOffset = 0;
            onMidi(event);
        }
        else if (message.isNoteOff())
        {
            MidiNoteEvent event;
            event.channelIndex = -1;
            event.midiNote = message.getNoteNumber();
            event.isNoteOn = false;
            event.velocity = 0.0f;
            event.sampleOffset = 0;
            onMidi(event);
        }
    }
};

JuceAudioDeviceBackend::JuceAudioDeviceBackend()
    : impl_(std::make_unique<Impl>())
{
}

JuceAudioDeviceBackend::~JuceAudioDeviceBackend()
{
    close();
}

void JuceAudioDeviceBackend::setCallbacks(AudioPrepareCallback onPrepare,
                                          AudioRenderCallback onRender,
                                          MidiForwardCallback onMidi,
                                          std::function<void(const std::string&)> onDisconnect)
{
    impl_->onPrepare = std::move(onPrepare);
    impl_->onRender = std::move(onRender);
    impl_->onMidi = std::move(onMidi);
    impl_->onDisconnect = std::move(onDisconnect);
}

bool JuceAudioDeviceBackend::open(double sampleRate, int bufferSize)
{
    close();

    impl_->expectedClose.store(false, std::memory_order_release);

    bool usingJack = false;
#if defined(__linux__)
    // Prefer JACK (pipewire-jack on PipeWire systems) before ALSA so LeeOsDAW
    // shares audio cleanly with the desktop mixer without probing/locking raw
    // ALSA hardware nodes exclusively.
    for (auto* deviceType : impl_->deviceManager.getAvailableDeviceTypes())
    {
        if (deviceType != nullptr && deviceType->getTypeName() == "JACK")
        {
            deviceType->scanForDevices();
            if (!deviceType->getDeviceNames(false).isEmpty())
            {
                impl_->deviceManager.setCurrentAudioDeviceType("JACK", true);
                usingJack = true;
            }
            break;
        }
    }
#endif

    juce::String initError = impl_->deviceManager.initialiseWithDefaultDevices(0, 2);
    if (initError.isNotEmpty() && usingJack)
    {
        // Fall back to default system backend (ALSA) if JACK server failed to open.
        usingJack = false;
        impl_->deviceManager.closeAudioDevice();
        impl_->deviceManager.setCurrentAudioDeviceType("ALSA", true);
        initError = impl_->deviceManager.initialiseWithDefaultDevices(0, 2);
    }

    if (initError.isNotEmpty())
    {
        std::lock_guard<std::mutex> lock(impl_->statusMutex);
        impl_->status.connected = false;
        impl_->status.lastError = initError.toStdString();
        return false;
    }

    auto* currentDevice = impl_->deviceManager.getCurrentAudioDevice();
    if (currentDevice == nullptr)
    {
        std::lock_guard<std::mutex> lock(impl_->statusMutex);
        impl_->status.connected = false;
        impl_->status.lastError = "No audio output device available";
        impl_->deviceManager.closeAudioDevice();
        return false;
    }

    if (!usingJack)
    {
        juce::AudioDeviceManager::AudioDeviceSetup setup = impl_->deviceManager.getAudioDeviceSetup();
        setup.sampleRate = sampleRate;
        setup.bufferSize = bufferSize;
        setup.useDefaultOutputChannels = true;

        const juce::String setupError = impl_->deviceManager.setAudioDeviceSetup(setup, true);
        if (setupError.isNotEmpty())
        {
            std::lock_guard<std::mutex> lock(impl_->statusMutex);
            impl_->status.connected = false;
            impl_->status.lastError = setupError.toStdString();
            impl_->deviceManager.closeAudioDevice();
            return false;
        }

        currentDevice = impl_->deviceManager.getCurrentAudioDevice();
        if (currentDevice == nullptr)
        {
            std::lock_guard<std::mutex> lock(impl_->statusMutex);
            impl_->status.connected = false;
            impl_->status.lastError = "Audio device failed to open after setup";
            impl_->deviceManager.closeAudioDevice();
            return false;
        }
    }

    std::vector<std::string> midiNames;
    const auto midiInputs = juce::MidiInput::getAvailableDevices();
    for (const auto& info : midiInputs)
    {
        impl_->deviceManager.setMidiInputDeviceEnabled(info.identifier, true);
        if (impl_->deviceManager.isMidiInputDeviceEnabled(info.identifier))
        {
            impl_->deviceManager.addMidiInputDeviceCallback(info.identifier, impl_.get());
            midiNames.push_back(info.name.toStdString());
        }
    }

    {
        std::lock_guard<std::mutex> lock(impl_->statusMutex);
        impl_->status.connected = true;
        impl_->status.deviceName = currentDevice->getName().toStdString();
        impl_->status.sampleRate = currentDevice->getCurrentSampleRate();
        impl_->status.bufferSize = currentDevice->getCurrentBufferSizeSamples();
        impl_->status.activeMidiInputs = std::move(midiNames);
        impl_->status.lastError.clear();
    }

    impl_->open.store(true, std::memory_order_release);
    impl_->deviceManager.addAudioCallback(impl_.get());
    return true;
}

void JuceAudioDeviceBackend::close()
{
    impl_->expectedClose.store(true, std::memory_order_release);
    impl_->open.store(false, std::memory_order_release);

    impl_->deviceManager.removeAudioCallback(impl_.get());

    const auto midiInputs = juce::MidiInput::getAvailableDevices();
    for (const auto& info : midiInputs)
        impl_->deviceManager.removeMidiInputDeviceCallback(info.identifier, impl_.get());

    impl_->deviceManager.closeAudioDevice();

    std::lock_guard<std::mutex> lock(impl_->statusMutex);
    impl_->status.connected = false;
    impl_->status.activeMidiInputs.clear();
}

bool JuceAudioDeviceBackend::isOpen() const
{
    return impl_->open.load(std::memory_order_acquire);
}

DeviceStatus JuceAudioDeviceBackend::status() const
{
    std::lock_guard<std::mutex> lock(impl_->statusMutex);
    return impl_->status;
}

DeviceController::DeviceController(SpscQueue<MidiNoteEvent, kMidiQueueCapacity>* midiQueue,
                                   std::unique_ptr<IAudioDeviceBackend> backend)
    : backend_(backend ? std::move(backend) : std::make_unique<JuceAudioDeviceBackend>())
    , midiQueue_(midiQueue)
{
}

DeviceController::~DeviceController()
{
    stop();
}

void DeviceController::setAudioCallbacks(AudioPrepareCallback onPrepare, AudioRenderCallback onRender)
{
    onPrepare_ = std::move(onPrepare);
    onRender_ = std::move(onRender);
}

void DeviceController::setMidiQueue(SpscQueue<MidiNoteEvent, kMidiQueueCapacity>* midiQueue) noexcept
{
    midiQueue_.store(midiQueue, std::memory_order_release);
}

bool DeviceController::start(double sampleRate, int bufferSize)
{
    stop();

    backend_->setCallbacks(
        [this](double sr, int bs)
        {
            if (onPrepare_)
                onPrepare_(sr, bs);
        },
        [this](float* outL, float* outR, int numSamples)
        {
            if (onRender_)
                onRender_(outL, outR, numSamples);
        },
        [this](const MidiNoteEvent& event)
        {
            if (auto* q = midiQueue_.load(std::memory_order_acquire))
                (void)q->tryPush(event);
        },
        [this](const std::string& reason)
        {
            handleDisconnect(reason);
        });

    if (!backend_->open(sampleRate, bufferSize))
    {
        running_.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_ = backend_->status();
        status_.connected = false;
        Logger::instance().logError("audio", "Failed to open audio device: " + status_.lastError);
        return false;
    }

    running_.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(statusMutex_);
    status_ = backend_->status();
    Logger::instance().logInfo("audio",
        "Opened audio device '" + status_.deviceName + "' @ "
        + std::to_string(static_cast<int>(status_.sampleRate)) + " Hz, buffer "
        + std::to_string(status_.bufferSize) + ", MIDI inputs: "
        + std::to_string(status_.activeMidiInputs.size()));
    return true;
}

void DeviceController::stop()
{
    if (backend_)
        backend_->close();

    running_.store(false, std::memory_order_release);

    std::lock_guard<std::mutex> lock(statusMutex_);
    status_.connected = false;
    status_.activeMidiInputs.clear();
}

bool DeviceController::isRunning() const
{
    return running_.load(std::memory_order_acquire);
}

DeviceStatus DeviceController::status() const
{
    std::lock_guard<std::mutex> lock(statusMutex_);
    return status_;
}

void DeviceController::handleDisconnect(const std::string& reason)
{
    running_.store(false, std::memory_order_release);
    Logger::instance().logWarn("audio", "Audio device disconnected: " + reason);
    std::lock_guard<std::mutex> lock(statusMutex_);
    status_.connected = false;
    status_.lastError = reason;
}

} // namespace leeos
