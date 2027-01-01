#include "ExpressionPadModel.h"
#include "ExpressionSynth.h"

#include <atomic>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace
{

const char* zoneLabel(leeos::poc::PadZone zone) noexcept
{
    switch (zone)
    {
        case leeos::poc::PadZone::Center: return "CENTER (NEUTRAL)";
        case leeos::poc::PadZone::Vertical: return "VERTICAL (VOLUME)";
        case leeos::poc::PadZone::Horizontal: return "HORIZONTAL (AXIS B)";
        case leeos::poc::PadZone::Diagonal: return "DIAGONAL (C ACTIVE)";
    }
    return "CENTER";
}

class ExpressionPocComponent final : public juce::Component,
                                     private juce::AudioIODeviceCallback,
                                     private juce::Timer
{
public:
    ExpressionPocComponent()
    {
        setWantsKeyboardFocus(true);

        soundButton_.setButtonText("Sound: OFF (Space)");
        soundButton_.onClick = [this] { toggleSound(); };
        addAndMakeVisible(soundButton_);

        captureButton_.setButtonText("Capture: IDLE (C / Esc)");
        captureButton_.onClick = [this] { toggleCapture(); };
        addAndMakeVisible(captureButton_);

        releaseModeButton_.setButtonText("Release: SPRING (S)");
        releaseModeButton_.onClick = [this] { toggleReleaseMode(); };
        addAndMakeVisible(releaseModeButton_);

        audioDeviceManager_.initialiseWithDefaultDevices(0, 2);
        audioDeviceManager_.addAudioCallback(this);

        syncTargets();
        startTimerHz(60);
    }

    ~ExpressionPocComponent() override
    {
        stopTimer();
        audioDeviceManager_.removeAudioCallback(this);
        audioDeviceManager_.closeAudioDevice();
        if (auto* source = juce::Desktop::getInstance().getMainMouseSource().getCurrentModifiers().isAnyMouseButtonDown()
                ? nullptr : &juce::Desktop::getInstance().getMainMouseSource())
        {
            source->enableUnboundedMouseMovement(false);
        }
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(16);
        auto topBar = area.removeFromTop(34);
        soundButton_.setBounds(topBar.removeFromLeft(180));
        topBar.removeFromLeft(8);
        captureButton_.setBounds(topBar.removeFromLeft(200));
        topBar.removeFromLeft(8);
        releaseModeButton_.setBounds(topBar.removeFromLeft(190));

        area.removeFromTop(10);
        noticeArea_ = area.removeFromBottom(44);
        area.removeFromBottom(8);
        readoutArea_ = area.removeFromBottom(68);
        area.removeFromBottom(10);
        padArea_ = area;
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff14161a));

        // 2D Pad background
        g.setColour(juce::Colour(0xff1e2229));
        g.fillRoundedRectangle(padArea_.toFloat(), 8.0f);

        const auto padF = padArea_.toFloat();
        const float dz = model_.getDeadzone();
        const float cx = padF.getCentreX();
        const float cy = padF.getCentreY();
        const float halfW = padF.getWidth() * 0.5f;
        const float halfH = padF.getHeight() * 0.5f;

        // Shade cardinal deadzone bands
        g.setColour(juce::Colour(0x1affffff));
        g.fillRect(cx - dz * halfW, padF.getY(), 2.0f * dz * halfW, padF.getHeight());
        g.fillRect(padF.getX(), cy - dz * halfH, padF.getWidth(), 2.0f * dz * halfH);

        // Shade diagonal corner zones
        const auto out = model_.computeOutputs();
        const juce::Colour diagColour = (out.zone == leeos::poc::PadZone::Diagonal)
            ? juce::Colour(0x33ff9f43)
            : juce::Colour(0x12ff9f43);
        g.setColour(diagColour);
        const float leftW = (1.0f - dz) * halfW;
        const float topH = (1.0f - dz) * halfH;
        g.fillRect(padF.getX(), padF.getY(), leftW, topH);
        g.fillRect(cx + dz * halfW, padF.getY(), leftW, topH);
        g.fillRect(padF.getX(), cy + dz * halfH, leftW, topH);
        g.fillRect(cx + dz * halfW, cy + dz * halfH, leftW, topH);

        // Neutral center crosshair
        g.setColour(juce::Colour(0x55cbd5e1));
        g.drawHorizontalLine(static_cast<int>(cy), padF.getX(), padF.getRight());
        g.drawVerticalLine(static_cast<int>(cx), padF.getY(), padF.getBottom());

        // Border reflects capture state
        const bool captured = (model_.getCaptureState() == leeos::poc::CaptureState::Captured);
        g.setColour(captured ? juce::Colour(0xff38bdf8) : juce::Colour(0xff3a414d));
        g.drawRoundedRectangle(padF, 8.0f, captured ? 2.5f : 1.0f);

        // Axis labels
        g.setColour(juce::Colour(0xff94a3b8));
        g.setFont(12.0f);
        g.drawText("Y+ Volume Boost", padArea_.reduced(8), juce::Justification::centredTop);
        g.drawText("Y- Attenuate / Mute", padArea_.reduced(8), juce::Justification::centredBottom);
        g.drawText("X- Dark", padArea_.reduced(8), juce::Justification::centredLeft);
        g.drawText("X+ Bright", padArea_.reduced(8), juce::Justification::centredRight);

        // Live pointer dot
        const float dotX = cx + model_.getX() * (halfW - 10.0f);
        const float dotY = cy - model_.getY() * (halfH - 10.0f);
        const juce::Colour dotColour = (out.zone == leeos::poc::PadZone::Diagonal)
            ? juce::Colour(0xffff9f43)
            : (captured ? juce::Colour(0xff38bdf8) : juce::Colour(0xffe2e8f0));
        g.setColour(dotColour);
        g.fillEllipse(dotX - 8.0f, dotY - 8.0f, 16.0f, 16.0f);
        g.setColour(juce::Colours::white);
        g.drawEllipse(dotX - 8.0f, dotY - 8.0f, 16.0f, 16.0f, 1.5f);

        // Readout panel
        g.setColour(juce::Colour(0xff1e2229));
        g.fillRoundedRectangle(readoutArea_.toFloat(), 6.0f);
        g.setColour(juce::Colour(0xffe2e8f0));
        g.setFont(14.0f);

        const juce::String line1 = juce::String::formatted(
            "POS: (X=%+.2f, Y=%+.2f)   ZONE: %s   CAPTURE: %s   RELEASE: %s   SOUND: %s",
            model_.getX(),
            model_.getY(),
            zoneLabel(out.zone),
            captured ? "CAPTURED" : "IDLE",
            model_.getReleaseMode() == leeos::poc::ReleaseMode::Spring ? "SPRING" : "LATCH",
            model_.isSoundOn() ? "ON" : "OFF");

        const juce::String line2 = juce::String::formatted(
            "Volume (Y): %.2fx    Axis B / Cutoff (X): %.2f    Diagonal C / Drive (X+Y): %.2f",
            out.volume,
            out.axisB,
            out.diagonalC);

        auto rTop = readoutArea_.reduced(10, 8);
        g.drawText(line1, rTop.removeFromTop(24), juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff38bdf8));
        g.drawText(line2, rTop, juce::Justification::centredLeft);

        // OS palm-rejection limitation notice
        g.setColour(juce::Colour(0xff252932));
        g.fillRoundedRectangle(noticeArea_.toFloat(), 6.0f);
        g.setColour(juce::Colour(0xffcbd5e1));
        g.setFont(12.0f);
        g.drawFittedText(
            "Note: Laptop OS palm rejection ('Disable touchpad while typing') may suppress trackpad input for "
            "~200-500 ms after letter keypresses. Latch/start sound first, then sculpt. External mice are unaffected.",
            noticeArea_.reduced(10, 6),
            juce::Justification::centredLeft,
            2);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            model_.releaseEscape();
            applyCursorState();
            syncTargets();
            updateButtonLabels();
            repaint();
            return true;
        }
        if (key == juce::KeyPress::spaceKey)
        {
            toggleSound();
            return true;
        }
        const auto ch = juce::CharacterFunctions::toLowerCase(key.getTextCharacter());
        if (ch == 'c')
        {
            toggleCapture();
            return true;
        }
        if (ch == 's')
        {
            toggleReleaseMode();
            return true;
        }
        return false;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (padArea_.contains(e.getPosition()))
        {
            lastMousePos_ = e.getScreenPosition();
            hasLastMousePos_ = true;
            toggleCapture();
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        handlePointerEvent(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        handlePointerEvent(e);
    }

private:
    void handlePointerEvent(const juce::MouseEvent& e)
    {
        if (model_.getCaptureState() != leeos::poc::CaptureState::Captured)
        {
            hasLastMousePos_ = false;
            return;
        }

        const auto screenPos = e.getScreenPosition();
        if (!hasLastMousePos_)
        {
            lastMousePos_ = screenPos;
            hasLastMousePos_ = true;
            return;
        }

        const auto dx = static_cast<float>(screenPos.x - lastMousePos_.x);
        const auto dy = static_cast<float>(screenPos.y - lastMousePos_.y);
        lastMousePos_ = screenPos;

        if (dx != 0.0f || dy != 0.0f)
        {
            model_.applyPointerDelta(dx, dy);
            syncTargets();
            repaint();
        }
    }

    void toggleSound()
    {
        model_.toggleSound();
        syncTargets();
        updateButtonLabels();
        repaint();
    }

    void toggleCapture()
    {
        model_.toggleCapture();
        hasLastMousePos_ = false;
        applyCursorState();
        syncTargets();
        updateButtonLabels();
        repaint();
    }

    void toggleReleaseMode()
    {
        model_.toggleReleaseMode();
        updateButtonLabels();
        repaint();
    }

    void applyCursorState()
    {
        const bool captured = (model_.getCaptureState() == leeos::poc::CaptureState::Captured);
        setMouseCursor(captured ? juce::MouseCursor::NoCursor : juce::MouseCursor::NormalCursor);
        auto& source = juce::Desktop::getInstance().getMainMouseSource();
        source.enableUnboundedMouseMovement(captured, false);
    }

    void updateButtonLabels()
    {
        soundButton_.setButtonText(model_.isSoundOn() ? "Sound: ON (Space)" : "Sound: OFF (Space)");
        captureButton_.setButtonText(
            model_.getCaptureState() == leeos::poc::CaptureState::Captured
                ? "Capture: CAPTURED (Esc)"
                : "Capture: IDLE (C / Esc)");
        releaseModeButton_.setButtonText(
            model_.getReleaseMode() == leeos::poc::ReleaseMode::Spring
                ? "Release: SPRING (S)"
                : "Release: LATCH (S)");
    }

    void syncTargets() noexcept
    {
        const auto out = model_.computeOutputs();
        targetSoundOn_.store(model_.isSoundOn(), std::memory_order_relaxed);
        targetVolume_.store(out.volume, std::memory_order_relaxed);
        targetAxisB_.store(out.axisB, std::memory_order_relaxed);
        targetDiagonalC_.store(out.diagonalC, std::memory_order_relaxed);
    }

    void timerCallback() override
    {
        repaint();
    }

    // AudioIODeviceCallback (RT thread: no allocations, no locks)
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override
    {
        synth_.prepare(device != nullptr ? device->getCurrentSampleRate() : 48000.0);
    }

    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext(const float* const* /*inputChannelData*/,
                                          int /*numInputChannels*/,
                                          float* const* outputChannelData,
                                          int numOutputChannels,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext& /*context*/) override
    {
        const bool soundOn = targetSoundOn_.load(std::memory_order_relaxed);
        const float volume = targetVolume_.load(std::memory_order_relaxed);
        const float axisB = targetAxisB_.load(std::memory_order_relaxed);
        const float diagonalC = targetDiagonalC_.load(std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
        {
            const float sample = synth_.processSample(soundOn, volume, axisB, diagonalC);
            for (int ch = 0; ch < numOutputChannels; ++ch)
            {
                if (outputChannelData[ch] != nullptr)
                    outputChannelData[ch][i] = sample;
            }
        }
    }

    leeos::poc::ExpressionPadModel model_;
    leeos::poc::ExpressionSynth synth_;
    juce::AudioDeviceManager audioDeviceManager_;

    std::atomic<bool> targetSoundOn_ { false };
    std::atomic<float> targetVolume_ { 1.0f };
    std::atomic<float> targetAxisB_ { 0.5f };
    std::atomic<float> targetDiagonalC_ { 0.0f };

    juce::TextButton soundButton_;
    juce::TextButton captureButton_;
    juce::TextButton releaseModeButton_;

    juce::Rectangle<int> padArea_;
    juce::Rectangle<int> readoutArea_;
    juce::Rectangle<int> noticeArea_;
    juce::Point<int> lastMousePos_;
    bool hasLastMousePos_ { false };
};

class ExpressionPocWindow final : public juce::DocumentWindow
{
public:
    ExpressionPocWindow()
        : DocumentWindow("LeeOsDAW — 2D Pointer Expression POC",
                         juce::Colour(0xff14161a),
                         DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(new ExpressionPocComponent(), true);
        setResizable(true, true);
        centreWithSize(760, 560);
        setVisible(true);
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }
};

class ExpressionPocApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "LeeOsDAW-ExpressionPOC"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& /*commandLine*/) override
    {
        mainWindow_ = std::make_unique<ExpressionPocWindow>();
    }

    void shutdown() override
    {
        mainWindow_.reset();
    }

private:
    std::unique_ptr<ExpressionPocWindow> mainWindow_;
};

} // namespace

START_JUCE_APPLICATION(ExpressionPocApplication)
