#pragma once

namespace leeos::poc
{

enum class CaptureState
{
    Idle,
    Captured
};

enum class ReleaseMode
{
    Spring,
    Latch
};

enum class PadZone
{
    Center,
    Vertical,
    Horizontal,
    Diagonal
};

struct ExpressionOutputs
{
    float volume { 1.0f };     // 0.0 (mute) .. 1.0 (unity at Y=0) .. 1.5 (boost at Y=+1)
    float axisB { 0.5f };      // 0.0 .. 1.0 (normalized filter cutoff)
    float diagonalC { 0.0f };  // 0.0 .. 1.0 (emergent harmonic drive, 0 on cardinal axes)
    PadZone zone { PadZone::Center };
};

// Pure, deterministic, hardware-independent 2D expression pad model.
// No JUCE dependencies, no heap allocation, no locks.
class ExpressionPadModel
{
public:
    static constexpr float kDefaultSensitivity = 0.004f;
    static constexpr float kDefaultDeadzone = 0.15f;
    static constexpr float kVolumeFloor = 0.15f;
    static constexpr float kMuteThreshold = -0.98f;
    static constexpr float kMaxBoost = 1.5f;

    ExpressionPadModel() = default;

    CaptureState getCaptureState() const noexcept { return captureState_; }
    ReleaseMode getReleaseMode() const noexcept { return releaseMode_; }
    bool isSoundOn() const noexcept { return soundOn_; }
    float getX() const noexcept { return x_; }
    float getY() const noexcept { return y_; }
    float getSensitivity() const noexcept { return sensitivity_; }
    float getDeadzone() const noexcept { return deadzone_; }

    void setSensitivity(float sensitivity) noexcept;
    void setDeadzone(float deadzone) noexcept;

    void setCaptureState(CaptureState state) noexcept;
    void toggleCapture() noexcept;
    void releaseEscape() noexcept;

    void setReleaseMode(ReleaseMode mode) noexcept;
    void toggleReleaseMode() noexcept;

    void setSoundOn(bool on) noexcept;
    void toggleSound() noexcept;

    void resetPosition() noexcept;

    // Applies relative pointer movement in screen pixels (dx right +, dy down +).
    // Ignored when captureState_ != CaptureState::Captured.
    void applyPointerDelta(float dx, float dy) noexcept;

    // Directly sets normalized position (clamped to [-1, 1]) for testing or reset.
    void setPosition(float x, float y) noexcept;

    ExpressionOutputs computeOutputs() const noexcept;

private:
    float x_ { 0.0f };
    float y_ { 0.0f };
    float sensitivity_ { kDefaultSensitivity };
    float deadzone_ { kDefaultDeadzone };
    CaptureState captureState_ { CaptureState::Idle };
    ReleaseMode releaseMode_ { ReleaseMode::Spring };
    bool soundOn_ { false };
};

} // namespace leeos::poc
