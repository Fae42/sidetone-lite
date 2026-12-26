#pragma once

#include <string>
#include <vector>

struct InputDevice {
    std::wstring id;
    std::wstring name;
};

struct MicHealth {
    int volumePercent = -1;
    bool muted = false;
};

struct StreamInfo {
    double periodMs = 0.0;
    bool rawCapture = false;
};

enum class AudioState {
    Stopped,
    Running,
    Error,
};

using AudioEventCallback = void (*)(AudioState state, const std::wstring& message, void* context);

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool ListInputs(std::vector<InputDevice>& devices, std::wstring& error);
    bool Start(const std::wstring& inputId, AudioEventCallback callback, void* context, std::wstring& statusOrError);
    void Stop() noexcept;
    void SetVolume(float normalized) noexcept;
    void SetNoiseGateEnabled(bool enabled) noexcept;
    void SetNoiseGateThresholdDb(int openDb) noexcept;
    float TakeInputPeak() noexcept;
    MicHealth GetMicHealth() const noexcept;
    StreamInfo GetStreamInfo() const noexcept;

private:
    struct Impl;
    Impl* impl_;
};
