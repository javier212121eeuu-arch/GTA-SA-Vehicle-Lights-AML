#pragma once

#include <cstdint>

enum class LightMode : std::uint8_t {
    Low = 0,
    Off = 1,
    High = 2,
    Fog = 3,
    Wide = 4
};

constexpr LightMode NextLightMode(LightMode current) noexcept {
    switch (current) {
        case LightMode::Low:  return LightMode::Off;
        case LightMode::Off:  return LightMode::High;
        case LightMode::High: return LightMode::Fog;
        case LightMode::Fog:  return LightMode::Wide;
        case LightMode::Wide: return LightMode::Low;
    }
    return LightMode::Low;
}

constexpr const char* LightModeLabel(LightMode mode) noexcept {
    switch (mode) {
        case LightMode::Low:  return "LOW";
        case LightMode::Off:  return "OFF";
        case LightMode::High: return "HIGH";
        case LightMode::Fog:  return "FOG";
        case LightMode::Wide: return "WIDE";
    }
    return "UNKNOWN";
}
