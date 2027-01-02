#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace leeos
{

enum class ExpressionReleaseMode : uint8_t
{
    Spring = 0,
    Latch  = 1
};

inline const char* expressionReleaseModeName(ExpressionReleaseMode mode) noexcept
{
    switch (mode)
    {
    case ExpressionReleaseMode::Spring: return "SPRING";
    case ExpressionReleaseMode::Latch:  return "LATCH";
    }
    return "SPRING";
}

enum class ExpressionZone : uint8_t
{
    Neutral    = 0,
    Vertical   = 1,
    Horizontal = 2,
    Diagonal   = 3
};

inline const char* expressionZoneName(ExpressionZone zone) noexcept
{
    switch (zone)
    {
    case ExpressionZone::Neutral:    return "NEUTRAL";
    case ExpressionZone::Vertical:   return "VOL";
    case ExpressionZone::Horizontal: return "AXIS-B";
    case ExpressionZone::Diagonal:   return "DIAG-C";
    }
    return "NEUTRAL";
}

enum class ExpressionAxisTarget : uint8_t
{
    None       = 0,
    Pan        = 1,
    Pitch      = 2,
    PluginParam = 3,
    MixerSend  = 4
};

inline const char* expressionAxisTargetName(ExpressionAxisTarget target) noexcept
{
    switch (target)
    {
    case ExpressionAxisTarget::None:        return "None";
    case ExpressionAxisTarget::Pan:         return "Pan";
    case ExpressionAxisTarget::Pitch:       return "Pitch";
    case ExpressionAxisTarget::PluginParam: return "PluginParam";
    case ExpressionAxisTarget::MixerSend:   return "MixerSend";
    }
    return "None";
}

struct ExpressionOutput
{
    float x = 0.0f;           // [-1, +1]
    float y = 0.0f;           // [-1, +1]
    float volumeDb = 0.0f;    // dB readout (-inf at extreme bottom)
    float volumeGain = 1.0f;  // linear gain (1.0 at Y = 0)
    float axisB = 0.0f;       // [-1, +1], 0 inside horizontal deadzone
    float axisC = 0.0f;       // [0, 1], strictly 0 on pure cardinal axes
    ExpressionZone zone = ExpressionZone::Neutral;
};

/**
 * @brief Pure, hardware-independent 2D pointer expression controller model.
 *
 * Shared mapping design with standalone POC (#45): relative pointer deltas
 * accumulate into a bounded normalized 2D space [-1, +1]^2 centered at (0, 0).
 * - Vertical axis (Y): Volume / Expression. Neutral Y=0 is unity gain (0 dB).
 *   Positive Y boosts up to +6 dB; negative Y attenuates toward -24 dB floor,
 *   muting only at extreme bottom (Y <= -0.98).
 * - Horizontal axis (X): Axis B (selectable target), silent inside deadzone.
 * - Diagonal zone (|X| > deadzone && |Y| > deadzone): Axis C blooms smoothly.
 */
class ExpressionController
{
public:
    static constexpr float kDefaultSensitivity = 0.004f;
    static constexpr float kDefaultDeadzone    = 0.15f;
    static constexpr float kMinDeadzone        = 0.02f;
    static constexpr float kMaxDeadzone        = 0.45f;
    static constexpr float kMuteThresholdY     = -0.98f;
    static constexpr float kMaxBoostDb         = 6.0f;
    static constexpr float kFloorDb            = -24.0f;

    bool isCaptured() const noexcept { return captured_; }
    ExpressionReleaseMode releaseMode() const noexcept { return releaseMode_; }
    ExpressionAxisTarget axisBTarget() const noexcept { return axisBTarget_; }
    ExpressionAxisTarget axisCTarget() const noexcept { return axisCTarget_; }
    float sensitivity() const noexcept { return sensitivity_; }
    float deadzone() const noexcept { return deadzone_; }
    float x() const noexcept { return x_; }
    float y() const noexcept { return y_; }

    void setSensitivity(float value) noexcept
    {
        sensitivity_ = std::clamp(value, 0.0005f, 0.05f);
    }

    void setDeadzone(float value) noexcept
    {
        deadzone_ = std::clamp(value, kMinDeadzone, kMaxDeadzone);
    }

    void setReleaseMode(ExpressionReleaseMode mode) noexcept
    {
        releaseMode_ = mode;
    }

    void toggleReleaseMode() noexcept
    {
        releaseMode_ = (releaseMode_ == ExpressionReleaseMode::Spring)
            ? ExpressionReleaseMode::Latch
            : ExpressionReleaseMode::Spring;
    }

    void setAxisBTarget(ExpressionAxisTarget target) noexcept { axisBTarget_ = target; }
    void setAxisCTarget(ExpressionAxisTarget target) noexcept { axisCTarget_ = target; }

    void setCaptured(bool capture) noexcept
    {
        if (captured_ == capture)
            return;
        captured_ = capture;
        if (!captured_ && releaseMode_ == ExpressionReleaseMode::Spring)
            resetToCenter();
    }

    bool toggleCaptured() noexcept
    {
        setCaptured(!captured_);
        return captured_;
    }

    void forceRelease() noexcept
    {
        captured_ = false;
        if (releaseMode_ == ExpressionReleaseMode::Spring)
            resetToCenter();
    }

    void resetToCenter() noexcept
    {
        x_ = 0.0f;
        y_ = 0.0f;
    }

    void setPosition(float nx, float ny) noexcept
    {
        x_ = std::clamp(nx, -1.0f, 1.0f);
        y_ = std::clamp(ny, -1.0f, 1.0f);
    }

    /**
     * @brief Apply relative screen pointer delta (dx right+, dy down+).
     * Screen dy > 0 moves downward, which maps to negative Y (attenuate).
     */
    void applyDelta(float dx, float dy) noexcept
    {
        if (!captured_)
            return;
        x_ = std::clamp(x_ + dx * sensitivity_, -1.0f, 1.0f);
        y_ = std::clamp(y_ - dy * sensitivity_, -1.0f, 1.0f);
    }

    ExpressionOutput evaluate() const noexcept
    {
        ExpressionOutput out;
        out.x = x_;
        out.y = y_;

        const float dz = deadzone_;
        const float absX = std::fabs(x_);
        const float absY = std::fabs(y_);
        const float span = 1.0f - dz;

        if (absX <= dz && absY <= dz)
            out.zone = ExpressionZone::Neutral;
        else if (absX > dz && absY > dz)
            out.zone = ExpressionZone::Diagonal;
        else if (absY >= absX)
            out.zone = ExpressionZone::Vertical;
        else
            out.zone = ExpressionZone::Horizontal;

        // Vertical axis (Y): Volume / Expression
        if (absY <= dz)
        {
            out.volumeDb = 0.0f;
            out.volumeGain = 1.0f;
        }
        else if (y_ > 0.0f)
        {
            const float normUp = std::clamp((y_ - dz) / span, 0.0f, 1.0f);
            out.volumeDb = normUp * kMaxBoostDb;
            out.volumeGain = std::pow(10.0f, out.volumeDb / 20.0f);
        }
        else if (y_ <= kMuteThresholdY)
        {
            out.volumeDb = -60.0f;
            out.volumeGain = 0.0f;
        }
        else
        {
            const float normDown = std::clamp((absY - dz) / (std::fabs(kMuteThresholdY) - dz), 0.0f, 1.0f);
            out.volumeDb = normDown * kFloorDb;
            out.volumeGain = std::pow(10.0f, out.volumeDb / 20.0f);
        }

        // Horizontal axis (X): Axis B
        if (absX > dz)
        {
            const float mag = std::clamp((absX - dz) / span, 0.0f, 1.0f);
            out.axisB = (x_ >= 0.0f) ? mag : -mag;
        }
        else
        {
            out.axisB = 0.0f;
        }

        // Diagonal emergent axis (C): strictly zero on pure cardinal sweeps
        if (absX > dz && absY > dz)
        {
            const float dxNorm = std::clamp((absX - dz) / span, 0.0f, 1.0f);
            const float dyNorm = std::clamp((absY - dz) / span, 0.0f, 1.0f);
            out.axisC = dxNorm * dyNorm;
        }
        else
        {
            out.axisC = 0.0f;
        }

        return out;
    }

    std::string formatStatusBadge() const
    {
        if (!captured_)
            return {};
        const ExpressionOutput out = evaluate();
        char buf[128];
        std::snprintf(buf, sizeof(buf),
                      "EXPR [%s | %s | V:%+.1fdB B:%+.2f C:%.2f]",
                      expressionReleaseModeName(releaseMode_),
                      expressionZoneName(out.zone),
                      static_cast<double>(out.volumeDb),
                      static_cast<double>(out.axisB),
                      static_cast<double>(out.axisC));
        return std::string(buf);
    }

private:
    bool captured_ = false;
    ExpressionReleaseMode releaseMode_ = ExpressionReleaseMode::Spring;
    ExpressionAxisTarget axisBTarget_ = ExpressionAxisTarget::Pan;
    ExpressionAxisTarget axisCTarget_ = ExpressionAxisTarget::MixerSend;
    float sensitivity_ = kDefaultSensitivity;
    float deadzone_ = kDefaultDeadzone;
    float x_ = 0.0f;
    float y_ = 0.0f;
};

} // namespace leeos
