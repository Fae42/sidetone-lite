#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>

namespace settings {
std::wstring GetSettingsPath() {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }
    const std::wstring executable(path, length);
    const size_t separator = executable.find_last_of(L"\\/");
    if (separator == std::wstring::npos) {
        return {};
    }
    return executable.substr(0, separator + 1) + L"Jianting.ini";
}

AppSettings LoadSettings() {
    AppSettings result;
    const std::wstring path = GetSettingsPath();
    if (path.empty()) {
        return result;
    }

    wchar_t id[2048];
    const DWORD length = GetPrivateProfileStringW(L"Audio", L"LastInputId", L"", id, 2048, path.c_str());
    if (length > 0 && length < 2047) {
        result.inputId.assign(id, length);
    }

    const int rawVolume = static_cast<int>(GetPrivateProfileIntW(L"Audio", L"Volume", 50, path.c_str()));
    result.volumePercent = std::clamp(rawVolume, 0, 800);

    const UINT rawGate = GetPrivateProfileIntW(L"Audio", L"NoiseGate", 0, path.c_str());
    result.noiseGate = (rawGate != 0);

    wchar_t gateDbText[32]{};
    const DWORD gateDbLen = GetPrivateProfileStringW(
        L"Audio", L"GateThresholdDb", L"", gateDbText, 32, path.c_str());
    if (gateDbLen > 0 && gateDbLen < 31) {
        wchar_t* endPtr = nullptr;
        const long parsed = std::wcstol(gateDbText, &endPtr, 10);
        if (endPtr != gateDbText && *endPtr == L'\0') {
            result.gateThresholdDb = std::clamp(static_cast<int>(parsed), -60, -24);
        }
    }
    return result;
}

void SaveSettings(const AppSettings& value) {
    const std::wstring path = GetSettingsPath();
    if (path.empty()) {
        return;
    }
    if (!value.inputId.empty()) {
        WritePrivateProfileStringW(L"Audio", L"LastInputId", value.inputId.c_str(), path.c_str());
    }

    wchar_t volumeText[16];
    _snwprintf(volumeText, 15, L"%d", std::clamp(value.volumePercent, 0, 800));
    volumeText[15] = L'\0';
    WritePrivateProfileStringW(L"Audio", L"Volume", volumeText, path.c_str());
    WritePrivateProfileStringW(L"Audio", L"NoiseGate", value.noiseGate ? L"1" : L"0", path.c_str());

    wchar_t gateDbText[16];
    _snwprintf(gateDbText, 15, L"%d", std::clamp(value.gateThresholdDb, -60, -24));
    gateDbText[15] = L'\0';
    WritePrivateProfileStringW(L"Audio", L"GateThresholdDb", gateDbText, path.c_str());
}
} // namespace settings
