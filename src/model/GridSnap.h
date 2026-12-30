#pragma once

#include "engine/EngineConstants.h"

#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace leeos
{

enum class GridSnap : uint8_t
{
    Bar = 0,
    Half = 1,
    Quarter = 2,
    Eighth = 3,
    Sixteenth = 4,
    ThirtySecond = 5,
    TripletQuarter = 6,
    TripletEighth = 7,
    None = 8
};

inline constexpr int64_t kNoneSnapMicroStepTicks = 15;

inline constexpr int64_t gridSnapTicks(GridSnap snap) noexcept
{
    switch (snap)
    {
        case GridSnap::Bar:            return kTicksPerBar;        // 3840
        case GridSnap::Half:           return 1920;
        case GridSnap::Quarter:        return 960;
        case GridSnap::Eighth:         return 480;
        case GridSnap::Sixteenth:      return 240;
        case GridSnap::ThirtySecond:   return 120;
        case GridSnap::TripletQuarter: return 640;                 // 960 * 2 / 3
        case GridSnap::TripletEighth:  return 320;                 // 960 / 3
        case GridSnap::None:           return kNoneSnapMicroStepTicks;
    }
    return 240;
}

inline constexpr int64_t gridSnapQuantizeTicks(GridSnap snap) noexcept
{
    return (snap == GridSnap::None) ? 0 : gridSnapTicks(snap);
}

inline constexpr const char* gridSnapLabel(GridSnap snap) noexcept
{
    switch (snap)
    {
        case GridSnap::Bar:            return "bar";
        case GridSnap::Half:           return "1/2";
        case GridSnap::Quarter:        return "1/4";
        case GridSnap::Eighth:         return "1/8";
        case GridSnap::Sixteenth:      return "1/16";
        case GridSnap::ThirtySecond:   return "1/32";
        case GridSnap::TripletQuarter: return "1/3";
        case GridSnap::TripletEighth:  return "1/6";
        case GridSnap::None:           return "none";
    }
    return "1/16";
}

inline std::optional<GridSnap> parseGridSnap(std::string_view token)
{
    std::string lower(token);
    for (char& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (lower == "bar" || lower == "1/1") return GridSnap::Bar;
    if (lower == "1/2")  return GridSnap::Half;
    if (lower == "1/4")  return GridSnap::Quarter;
    if (lower == "1/8")  return GridSnap::Eighth;
    if (lower == "1/16") return GridSnap::Sixteenth;
    if (lower == "1/32") return GridSnap::ThirtySecond;
    if (lower == "1/3")  return GridSnap::TripletQuarter;
    if (lower == "1/6")  return GridSnap::TripletEighth;
    if (lower == "none" || lower == "off") return GridSnap::None;
    return std::nullopt;
}

inline constexpr GridSnap nextGridSnap(GridSnap snap) noexcept
{
    const auto nextIdx = (static_cast<uint8_t>(snap) + 1u) % 9u;
    return static_cast<GridSnap>(nextIdx);
}

inline constexpr int64_t snapTickToNearest(int64_t tick, GridSnap snap) noexcept
{
    if (snap == GridSnap::None)
        return tick;
    const int64_t step = gridSnapTicks(snap);
    if (step <= 0)
        return tick;
    if (tick < 0)
        return 0;
    return ((tick + step / 2) / step) * step;
}

} // namespace leeos
