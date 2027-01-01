#include "ExpressionPadModel.h"

#include <algorithm>
#include <cmath>

namespace leeos::poc
{

namespace
{
float clampUnit(float v) noexcept
{
    return std::clamp(v, -1.0f, 1.0f);
}
} // namespace

void ExpressionPadModel::setSensitivity(float sensitivity) noexcept
{
    sensitivity_ = std::max(0.0001f, sensitivity);
}

void ExpressionPadModel::setDeadzone(float deadzone) noexcept
{
    deadzone_ = std::clamp(deadzone, 0.0f, 0.9f);
}

void ExpressionPadModel::setCaptureState(CaptureState state) noexcept
{
    if (captureState_ == state)
        return;

    const bool exitingCapture = (captureState_ == CaptureState::Captured && state == CaptureState::Idle);
    captureState_ = state;

    if (exitingCapture && releaseMode_ == ReleaseMode::Spring)
        resetPosition();
}

void ExpressionPadModel::toggleCapture() noexcept
{
    setCaptureState(captureState_ == CaptureState::Captured ? CaptureState::Idle : CaptureState::Captured);
}

void ExpressionPadModel::releaseEscape() noexcept
{
    setCaptureState(CaptureState::Idle);
}

void ExpressionPadModel::setReleaseMode(ReleaseMode mode) noexcept
{
    releaseMode_ = mode;
}

void ExpressionPadModel::toggleReleaseMode() noexcept
{
    releaseMode_ = (releaseMode_ == ReleaseMode::Spring) ? ReleaseMode::Latch : ReleaseMode::Spring;
}

void ExpressionPadModel::setSoundOn(bool on) noexcept
{
    soundOn_ = on;
}

void ExpressionPadModel::toggleSound() noexcept
{
    soundOn_ = !soundOn_;
}

void ExpressionPadModel::resetPosition() noexcept
{
    x_ = 0.0f;
    y_ = 0.0f;
}

void ExpressionPadModel::applyPointerDelta(float dx, float dy) noexcept
{
    if (captureState_ != CaptureState::Captured)
        return;

    // Screen Y grows downward; expression Y grows upward.
    x_ = clampUnit(x_ + dx * sensitivity_);
    y_ = clampUnit(y_ - dy * sensitivity_);
}

void ExpressionPadModel::setPosition(float x, float y) noexcept
{
    x_ = clampUnit(x);
    y_ = clampUnit(y);
}

ExpressionOutputs ExpressionPadModel::computeOutputs() const noexcept
{
    ExpressionOutputs out;

    // Vertical axis (Y): Volume / Expression.
    // Neutral center (Y = 0) is unity gain (1.0).
    // Moving up boosts smoothly toward kMaxBoost (1.5).
    // Moving down attenuates smoothly toward kVolumeFloor (0.15) so pure
    // horizontal sweeps along Y = 0 stay clearly audible, muting only at
    // the extreme bottom (Y <= kMuteThreshold).
    if (y_ >= 0.0f)
    {
        out.volume = 1.0f + (kMaxBoost - 1.0f) * y_;
    }
    else if (y_ <= kMuteThreshold)
    {
        out.volume = 0.0f;
    }
    else
    {
        const float normDown = (-y_) / (-kMuteThreshold); // 0 .. 1
        out.volume = 1.0f - normDown * (1.0f - kVolumeFloor);
    }

    // Horizontal axis (X): Normalized filter cutoff / timbre [0, 1].
    out.axisB = std::clamp(0.5f * (x_ + 1.0f), 0.0f, 1.0f);

    // Zone classification & diagonal emergent parameter (Diagonal C).
    const float absX = std::abs(x_);
    const float absY = std::abs(y_);
    const bool activeX = absX > deadzone_;
    const bool activeY = absY > deadzone_;

    if (activeX && activeY)
    {
        out.zone = PadZone::Diagonal;
        const float denom = 1.0f - deadzone_;
        const float ex = std::clamp((absX - deadzone_) / denom, 0.0f, 1.0f);
        const float ey = std::clamp((absY - deadzone_) / denom, 0.0f, 1.0f);
        out.diagonalC = std::clamp(std::sqrt(ex * ey), 0.0f, 1.0f);
    }
    else if (activeY)
    {
        out.zone = PadZone::Vertical;
        out.diagonalC = 0.0f;
    }
    else if (activeX)
    {
        out.zone = PadZone::Horizontal;
        out.diagonalC = 0.0f;
    }
    else
    {
        out.zone = PadZone::Center;
        out.diagonalC = 0.0f;
    }

    return out;
}

} // namespace leeos::poc
