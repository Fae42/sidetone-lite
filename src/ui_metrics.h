#pragma once

#include <algorithm>
#include <cmath>

namespace ui {

inline float PeakToMeterLevel(float peak) noexcept {
    if (peak <= 0.0001f) {
        return 0.0f;
    }
    const float db = 20.0f * std::log10(peak);
    return std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
}

// Non-linear ergonomic volume mapping:
//   0% .. 100% -> 0.0 .. 0.5 (fine control in everyday range)
// 100% .. 800% -> 0.5 .. 1.0 (boost range)
inline float VolumeToSliderFraction(int volumePercent) noexcept {
    const int clamped = std::clamp(volumePercent, 0, 800);
    if (clamped <= 100) {
        return static_cast<float>(clamped) / 200.0f;
    }
    return 0.5f + static_cast<float>(clamped - 100) / 1400.0f;
}

inline int SliderFractionToVolume(float fraction, bool snapUnity = false) noexcept {
    const float clamped = std::clamp(fraction, 0.0f, 1.0f);
    if (snapUnity && std::abs(clamped - 0.5f) <= 0.02f) {
        return 100;
    }
    if (clamped <= 0.5f) {
        return std::clamp(static_cast<int>(std::lround(clamped * 200.0f)), 0, 100);
    }
    return std::clamp(100 + static_cast<int>(std::lround((clamped - 0.5f) * 1400.0f)), 100, 800);
}

inline float EaseOutCubic(float t) noexcept {
    const float clamped = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - clamped;
    return 1.0f - inv * inv * inv;
}

} // namespace ui
