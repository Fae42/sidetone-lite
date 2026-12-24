#pragma once

#include <string>

namespace settings {
struct AppSettings {
    std::wstring inputId;
    int volumePercent = 50;
    bool noiseGate = false;
};

std::wstring GetSettingsPath();
AppSettings LoadSettings();
void SaveSettings(const AppSettings& value);
} // namespace settings
