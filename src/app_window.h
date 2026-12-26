#pragma once

#include "audio_engine.h"

#include <windows.h>
#include <mmdeviceapi.h>

#include <string>
#include <vector>

class AppWindow {
public:
    AppWindow() = default;
    ~AppWindow();
    AppWindow(const AppWindow&) = delete;
    AppWindow& operator=(const AppWindow&) = delete;

    bool Create(HINSTANCE instance);
    int Run(int showCommand);

private:
    class DeviceNotifier;

    enum class ControlId {
        None,
        DeviceCombo,
        VolumeSlider,
        UnityLabel,
        NoiseGate,
        ActionButton,
    };

    struct LayoutMetrics {
        RECT displayBay{};
        RECT meterRect{};
        RECT deviceCombo{};
        RECT sliderHit{};
        RECT sliderTrack{};
        RECT unityLabel{};
        RECT gateKeycap{};
        RECT gateSwitch{};
        RECT actionButton{};
    };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK PopupProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static void AudioEvent(AudioState state, const std::wstring& message, void* context);

    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandlePopupMessage(HWND popup, UINT message, WPARAM wParam, LPARAM lParam);
    void ApplyWindowChrome(HWND target);
    void OnCreate();
    void OnTimer();
    void OnAnimTimer();
    void OnDestroy();
    void OnMouseMove(int x, int y);
    void OnMouseLeave();
    void OnLButtonDown(int x, int y);
    void OnLButtonUp(int x, int y);
    void OnLButtonDblClk(int x, int y);
    void OnMouseWheel(int delta, int x, int y);
    void OnKeyDown(WPARAM key);
    void OnDeviceChange(DWORD kind, const wchar_t* id);

    void RefreshDevices();
    void ToggleListening();
    void StopListening();
    void ToggleNoiseGate();
    void SetGateThresholdDb(int openDb, bool persist);
    void SetVolumePercent(int volume, bool persist);
    void UpdateVolumeFromPoint(int x, bool snapUnity, bool persist);
    void PersistSettings();
    void SetStatus(const std::wstring& text, int kind);
    void StartMeterTimer();
    void StopMeterTimer();
    void StopAnimTimer();
    void InvalidateAll();

    void OpenDevicePopup();
    void CloseDevicePopup(bool focusMain = false);
    void SelectDeviceIndex(int index);
    int VisiblePopupRows() const;
    void EnsurePopupVisible(int index);

    void RenderMain(HDC targetDc);
    void RenderPopup(HWND popup, HDC targetDc);
    LayoutMetrics ComputeLayout() const;
    ControlId HitTest(int x, int y, const LayoutMetrics& layout) const;
    void CycleFocus(bool reverse);
    void UpdateFonts();
    int Scale(int value) const;
    float ScaleF(float value) const;

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    HWND popup_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontBodyBold_ = nullptr;
    HFONT fontSmall_ = nullptr;
    HFONT fontTiny_ = nullptr;
    HFONT fontReadout_ = nullptr;
    HFONT fontMono_ = nullptr;

    AudioEngine engine_;
    DeviceNotifier* notifier_ = nullptr;
    std::vector<InputDevice> devices_;
    int selectedDeviceIndex_ = -1;
    std::wstring activeInputId_;
    std::wstring rememberedInputId_;
    std::wstring statusText_ = L"就绪";

    UINT dpi_ = 96;
    int volumePercent_ = 50;
    int gateThresholdDb_ = -50;
    float meterLevel_ = 0.0f;
    float peakHoldLevel_ = 0.0f;
    int peakHoldTicks_ = 0;

    float gateAnim_ = 0.0f;
    float gateAnimFrom_ = 0.0f;
    ULONGLONG gateAnimStartMs_ = 0;
    bool gateAnimating_ = false;

    bool running_ = false;
    bool starting_ = false;
    bool gateEnabled_ = false;
    bool meterTimerActive_ = false;
    bool trackingMouse_ = false;
    bool draggingSlider_ = false;
    bool keyboardFocus_ = false;
    int statusKind_ = 0;

    ControlId hoverControl_ = ControlId::None;
    ControlId pressControl_ = ControlId::None;
    ControlId focusControl_ = ControlId::None;

    int popupHoverIndex_ = -1;
    int popupScrollOffset_ = 0;
    int popupItemHeight_ = 34;
    bool popupTrackingMouse_ = false;
};
