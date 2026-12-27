#include "TestHelpers.h"
#include "engine/DeviceController.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace
{

class MockAudioDeviceBackend final : public leeos::IAudioDeviceBackend
{
public:
    bool shouldFailOpen = false;
    std::string failOpenError = "Mock audio device unavailable";
    std::string mockDeviceName = "Mock Stereo Output";
    std::vector<std::string> mockMidiInputs = {"Mock MIDI Keyboard"};

    void setCallbacks(leeos::AudioPrepareCallback onPrepare,
                      leeos::AudioRenderCallback onRender,
                      leeos::MidiForwardCallback onMidi,
                      std::function<void(const std::string&)> onDisconnect) override
    {
        onPrepare_ = std::move(onPrepare);
        onRender_ = std::move(onRender);
        onMidi_ = std::move(onMidi);
        onDisconnect_ = std::move(onDisconnect);
    }

    bool open(double sampleRate, int bufferSize) override
    {
        if (shouldFailOpen)
        {
            open_ = false;
            status_.connected = false;
            status_.lastError = failOpenError;
            return false;
        }

        open_ = true;
        status_.connected = true;
        status_.deviceName = mockDeviceName;
        status_.sampleRate = sampleRate;
        status_.bufferSize = bufferSize;
        status_.activeMidiInputs = mockMidiInputs;
        status_.lastError.clear();

        if (onPrepare_)
            onPrepare_(sampleRate, bufferSize);

        return true;
    }

    void close() override
    {
        open_ = false;
        status_.connected = false;
        status_.activeMidiInputs.clear();
    }

    bool isOpen() const override
    {
        return open_;
    }

    leeos::DeviceStatus status() const override
    {
        return status_;
    }

    void simulateAudioBlock(float* outL, float* outR, int numSamples)
    {
        if (open_ && onRender_)
            onRender_(outL, outR, numSamples);
    }

    void simulateMidiEvent(const leeos::MidiNoteEvent& event)
    {
        if (open_ && onMidi_)
            onMidi_(event);
    }

    void simulateDisconnect(const std::string& reason)
    {
        open_ = false;
        status_.connected = false;
        status_.lastError = reason;
        if (onDisconnect_)
            onDisconnect_(reason);
    }

private:
    leeos::AudioPrepareCallback onPrepare_;
    leeos::AudioRenderCallback onRender_;
    leeos::MidiForwardCallback onMidi_;
    std::function<void(const std::string&)> onDisconnect_;

    bool open_ = false;
    leeos::DeviceStatus status_{};
};

} // namespace

TEST_CASE("DeviceController clean start stop lifecycle and status reporting", "[device]")
{
    auto mock = std::make_unique<MockAudioDeviceBackend>();
    auto* mockPtr = mock.get();

    leeos::SpscQueue<leeos::MidiNoteEvent, leeos::kMidiQueueCapacity> midiQueue;
    leeos::DeviceController controller(&midiQueue, std::move(mock));

    REQUIRE_FALSE(controller.isRunning());
    REQUIRE_FALSE(controller.status().connected);

    REQUIRE(controller.start(44100.0, 256));
    REQUIRE(controller.isRunning());
    REQUIRE(mockPtr->isOpen());

    const auto status = controller.status();
    REQUIRE(status.connected);
    REQUIRE(status.deviceName == "Mock Stereo Output");
    REQUIRE(status.sampleRate == 44100.0);
    REQUIRE(status.bufferSize == 256);
    REQUIRE(status.activeMidiInputs == std::vector<std::string>{"Mock MIDI Keyboard"});
    REQUIRE(status.lastError.empty());

    controller.stop();
    REQUIRE_FALSE(controller.isRunning());
    REQUIRE_FALSE(mockPtr->isOpen());
    REQUIRE_FALSE(controller.status().connected);
}

TEST_CASE("DeviceController forwards prepare and render callbacks to produce stereo waveform", "[device]")
{
    auto mock = std::make_unique<MockAudioDeviceBackend>();
    auto* mockPtr = mock.get();

    leeos::DeviceController controller(nullptr, std::move(mock));

    double preparedSampleRate = 0.0;
    int preparedBlockSize = 0;

    controller.setAudioCallbacks(
        [&](double sr, int bs)
        {
            preparedSampleRate = sr;
            preparedBlockSize = bs;
        },
        [](float* outL, float* outR, int numSamples)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                outL[i] = 0.25f;
                outR[i] = -0.5f;
            }
        });

    REQUIRE(controller.start(48000.0, 128));
    REQUIRE(preparedSampleRate == 48000.0);
    REQUIRE(preparedBlockSize == 128);

    std::vector<float> left(128, 0.0f);
    std::vector<float> right(128, 0.0f);
    mockPtr->simulateAudioBlock(left.data(), right.data(), 128);

    leeos::test::assertBufferFinite(left.data(), right.data(), 128);
    REQUIRE(std::all_of(left.begin(), left.end(), [](float v) { return v == 0.25f; }));
    REQUIRE(std::all_of(right.begin(), right.end(), [](float v) { return v == -0.5f; }));
}

TEST_CASE("DeviceController forwards MIDI NoteOn and NoteOff lock-free with zero allocations", "[device]")
{
    auto mock = std::make_unique<MockAudioDeviceBackend>();
    auto* mockPtr = mock.get();

    leeos::SpscQueue<leeos::MidiNoteEvent, leeos::kMidiQueueCapacity> midiQueue;
    leeos::DeviceController controller(&midiQueue, std::move(mock));

    REQUIRE(controller.start(48000.0, 128));

    const leeos::MidiNoteEvent noteOn{-1, 60, 0.8f, true, 0};
    const leeos::MidiNoteEvent noteOff{-1, 60, 0.0f, false, 0};

    {
        leeos::test::RtAllocGuard guard;
        mockPtr->simulateMidiEvent(noteOn);
        mockPtr->simulateMidiEvent(noteOff);
        REQUIRE(guard.allocations() == 0);
    }

    leeos::MidiNoteEvent popped{};
    REQUIRE(midiQueue.tryPop(popped));
    REQUIRE(popped.midiNote == 60);
    REQUIRE(popped.isNoteOn);
    REQUIRE(popped.velocity == 0.8f);

    REQUIRE(midiQueue.tryPop(popped));
    REQUIRE(popped.midiNote == 60);
    REQUIRE_FALSE(popped.isNoteOn);
    REQUIRE(popped.velocity == 0.0f);
    REQUIRE(midiQueue.empty());
}

TEST_CASE("DeviceController handles startup failure cleanly", "[device]")
{
    auto mock = std::make_unique<MockAudioDeviceBackend>();
    mock->shouldFailOpen = true;
    mock->failOpenError = "No PipeWire sink found";

    leeos::DeviceController controller(nullptr, std::move(mock));

    REQUIRE_FALSE(controller.start(48000.0, 128));
    REQUIRE_FALSE(controller.isRunning());

    const auto status = controller.status();
    REQUIRE_FALSE(status.connected);
    REQUIRE(status.lastError == "No PipeWire sink found");
}

TEST_CASE("DeviceController handles mid-session disconnect cleanly", "[device]")
{
    auto mock = std::make_unique<MockAudioDeviceBackend>();
    auto* mockPtr = mock.get();

    leeos::DeviceController controller(nullptr, std::move(mock));

    REQUIRE(controller.start(48000.0, 128));
    REQUIRE(controller.isRunning());

    mockPtr->simulateDisconnect("USB audio interface unplugged");

    REQUIRE_FALSE(controller.isRunning());
    const auto status = controller.status();
    REQUIRE_FALSE(status.connected);
    REQUIRE(status.lastError == "USB audio interface unplugged");
}
