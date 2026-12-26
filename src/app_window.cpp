#include "app_window.h"

#include "com_utils.h"
#include "resource.h"
#include "settings.h"
#include "ui_metrics.h"
#include "ui_theme.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <memory>

namespace {
constexpr wchar_t kClassName[] = L"JiantingWindow";
constexpr wchar_t kPopupClassName[] = L"JiantingDevicePopup";
constexpr UINT kAudioMessage = WM_APP + 1;
constexpr UINT kDeviceMessage = WM_APP + 2;
constexpr UINT_PTR kMeterTimerId = 1;
constexpr UINT_PTR kAnimTimerId = 2;
constexpr UINT kMeterIntervalMs = 33;
constexpr UINT kAnimIntervalMs = 16; // ~60 fps
constexpr ULONGLONG kGateAnimDurationMs = 150;

constexpr DWORD kDeviceState = 1;
constexpr DWORD kDeviceAdded = 2;
constexpr DWORD kDeviceRemoved = 3;
constexpr DWORD kDefaultChanged = 4;

constexpr int kClientWidth = 392;
constexpr int kClientHeight = 286;
constexpr int kMaxPopupRows = 6;
constexpr int kMeterSegments = 14;
constexpr int kPeakHoldFrames = 14; // ~460 ms at 33 ms timer
constexpr int kRulerTicks = 16;     // 17 vertical marks: 0 .. 8 .. 16

// DWM attributes (Windows 10/11; silently ignored if unsupported)
constexpr DWORD kDwmDarkModeOld = 19;
constexpr DWORD kDwmDarkMode = 20;
constexpr DWORD kDwmCornerPreference = 33;
constexpr DWORD kDwmBorderColor = 34;
constexpr DWORD kDwmCaptionColor = 35;
constexpr DWORD kDwmCornerRound = 2;
constexpr DWORD kDwmCornerRoundSmall = 3;

struct AudioMessage {
    AudioState state;
    std::wstring text;
};

struct DeviceChangeMessage {
    DWORD kind;
    std::wstring id;
};

bool PtInRectXY(const RECT& r, int x, int y) noexcept {
    POINT pt{x, y};
    return PtInRect(&r, pt) != FALSE;
}

void DrawTextBox(
    HDC dc,
    HFONT font,
    COLORREF color,
    const RECT& rect,
    const wchar_t* text,
    UINT format) {
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    RECT copy = rect;
    DrawTextW(dc, text, -1, &copy, format);
    SelectObject(dc, old);
}

Gdiplus::Color SegmentColor(int index) {
    if (index >= kMeterSegments - 2) {
        return ui::colors::Accent(); // Clip segments (13-14): signal orange
    }
    return ui::colors::LedOn(); // Normal segments (1-12): stark off-white
}

HFONT CreateUiFont(int pixelHeight, int weight, const wchar_t* face) {
    return CreateFontW(
        -pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}
} // namespace

class AppWindow::DeviceNotifier final : public IMMNotificationClient {
public:
    explicit DeviceNotifier(HWND window) : window_(window) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&references_));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = static_cast<ULONG>(InterlockedDecrement(&references_));
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) {
            return E_POINTER;
        }
        if (id == __uuidof(IUnknown) || id == __uuidof(IMMNotificationClient)) {
            *object = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR id, DWORD) override {
        Post(kDeviceState, id);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR id) override {
        Post(kDeviceAdded, id);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR id) override {
        Post(kDeviceRemoved, id);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR id) override {
        if (flow == eRender && role == eMultimedia) {
            Post(kDefaultChanged, id);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    void Post(DWORD kind, LPCWSTR id) {
        auto message = std::make_unique<DeviceChangeMessage>(DeviceChangeMessage{kind, id ? id : L""});
        if (PostMessageW(window_, kDeviceMessage, 0, reinterpret_cast<LPARAM>(message.get()))) {
            message.release();
        }
    }

    HWND window_;
    LONG references_ = 1;
};

AppWindow::~AppWindow() {
    CloseDevicePopup(false);
    engine_.Stop();
    DeleteObject(fontBody_);
    DeleteObject(fontBodyBold_);
    DeleteObject(fontSmall_);
    DeleteObject(fontTiny_);
    DeleteObject(fontReadout_);
    DeleteObject(fontMono_);
}

bool AppWindow::Create(HINSTANCE instance) {
    instance_ = instance;

    WNDCLASSEXW mainClass{};
    mainClass.cbSize = sizeof(mainClass);
    mainClass.hInstance = instance_;
    mainClass.lpszClassName = kClassName;
    mainClass.lpfnWndProc = WindowProc;
    mainClass.style = CS_DBLCLKS;
    mainClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mainClass.hIcon = static_cast<HICON>(LoadImageW(
        instance_, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    mainClass.hIconSm = static_cast<HICON>(LoadImageW(
        instance_, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (!RegisterClassExW(&mainClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    WNDCLASSW popupClass{};
    popupClass.hInstance = instance_;
    popupClass.lpszClassName = kPopupClassName;
    popupClass.lpfnWndProc = PopupProc;
    popupClass.style = CS_DROPSHADOW;
    popupClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&popupClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    dpi_ = GetDpiForSystem();
    RECT rectangle{0, 0, Scale(kClientWidth), Scale(kClientHeight)};
    AdjustWindowRectExForDpi(
        &rectangle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        FALSE,
        0,
        dpi_);
    window_ = CreateWindowExW(
        0,
        kClassName,
        L"Sidetone Lite",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rectangle.right - rectangle.left,
        rectangle.bottom - rectangle.top,
        nullptr,
        nullptr,
        instance_,
        this);
    return window_ != nullptr;
}

int AppWindow::Run(int showCommand) {
    ShowWindow(window_, showCommand);
    UpdateWindow(window_);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

LRESULT CALLBACK AppWindow::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<AppWindow*>(create->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) {
        return self->HandleMessage(message, wParam, lParam);
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

LRESULT CALLBACK AppWindow::PopupProc(HWND popup, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(popup, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<AppWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(popup, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) {
        return self->HandlePopupMessage(popup, message, wParam, lParam);
    }
    return DefWindowProcW(popup, message, wParam, lParam);
}

void AppWindow::AudioEvent(AudioState state, const std::wstring& message, void* context) {
    auto* self = static_cast<AppWindow*>(context);
    auto event = std::make_unique<AudioMessage>(AudioMessage{state, message});
    if (PostMessageW(self->window_, kAudioMessage, 0, reinterpret_cast<LPARAM>(event.get()))) {
        event.release();
    }
}

void AppWindow::ApplyWindowChrome(HWND target) {
    BOOL dark = TRUE;
    if (FAILED(DwmSetWindowAttribute(target, kDwmDarkMode, &dark, sizeof(dark)))) {
        DwmSetWindowAttribute(target, kDwmDarkModeOld, &dark, sizeof(dark));
    }
    if (target == window_) {
        DWORD corner = kDwmCornerRound;
        DwmSetWindowAttribute(target, kDwmCornerPreference, &corner, sizeof(corner));
        COLORREF caption = ui::kColorRefBg;
        DwmSetWindowAttribute(target, kDwmCaptionColor, &caption, sizeof(caption));
        COLORREF border = ui::kColorRefBorder;
        DwmSetWindowAttribute(target, kDwmBorderColor, &border, sizeof(border));
    } else {
        DWORD corner = kDwmCornerRoundSmall;
        DwmSetWindowAttribute(target, kDwmCornerPreference, &corner, sizeof(corner));
        COLORREF border = RGB(58, 58, 66);
        DwmSetWindowAttribute(target, kDwmBorderColor, &border, sizeof(border));
    }
}

LRESULT AppWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        OnCreate();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window_, &paint);
        RenderMain(dc);
        EndPaint(window_, &paint);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kMeterTimerId) {
            OnTimer();
        } else if (wParam == kAnimTimerId) {
            OnAnimTimer();
        }
        return 0;
    case WM_MOUSEMOVE:
        OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_MOUSELEAVE:
        OnMouseLeave();
        return 0;
    case WM_LBUTTONDOWN:
        OnLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_LBUTTONUP:
        OnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_LBUTTONDBLCLK:
        OnLButtonDblClk(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_CAPTURECHANGED:
        if (draggingSlider_) {
            draggingSlider_ = false;
            PersistSettings();
            InvalidateAll();
        }
        if (pressControl_ != ControlId::None) {
            pressControl_ = ControlId::None;
            InvalidateAll();
        }
        return 0;
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(window_, &pt);
        OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam), pt.x, pt.y);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(window_, &pt);
            const LayoutMetrics layout = ComputeLayout();
            const ControlId hit = HitTest(pt.x, pt.y, layout);
            const bool interactive = (hit != ControlId::None) &&
                !(hit == ControlId::DeviceCombo && (running_ || devices_.empty() || !notifier_)) &&
                !(hit == ControlId::ActionButton && (!running_ && (devices_.empty() || !notifier_ || starting_)));
            SetCursor(LoadCursorW(nullptr, interactive ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        return DefWindowProcW(window_, message, wParam, lParam);
    case WM_KEYDOWN:
        OnKeyDown(wParam);
        return 0;
    case WM_MOVE:
        if (popup_) {
            CloseDevicePopup(false);
        }
        return 0;
    case kAudioMessage: {
        std::unique_ptr<AudioMessage> event(reinterpret_cast<AudioMessage*>(lParam));
        if (event->state == AudioState::Error) {
            StopMeterTimer();
            engine_.Stop();
            running_ = false;
            starting_ = false;
            activeInputId_.clear();
            SetStatus(event->text, 2);
        } else if (event->state == AudioState::Running) {
            running_ = true;
            starting_ = false;
            StartMeterTimer();
            SetStatus(L"监听中", 1);
        } else {
            StopMeterTimer();
            running_ = false;
            starting_ = false;
            if (statusKind_ != 2) {
                SetStatus(L"已停止", 0);
            }
        }
        return 0;
    }
    case kDeviceMessage: {
        std::unique_ptr<DeviceChangeMessage> event(reinterpret_cast<DeviceChangeMessage*>(lParam));
        OnDeviceChange(event->kind, event->id.c_str());
        return 0;
    }
    case WM_DPICHANGED: {
        CloseDevicePopup(false);
        const auto* suggested = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(
            window_, nullptr,
            suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOACTIVATE | SWP_NOZORDER);
        dpi_ = HIWORD(wParam);
        UpdateFonts();
        InvalidateAll();
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(window_);
        return 0;
    case WM_DESTROY:
        OnDestroy();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window_, message, wParam, lParam);
    }
}

LRESULT AppWindow::HandlePopupMessage(HWND popup, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(popup, &paint);
        RenderPopup(popup, dc);
        EndPaint(popup, &paint);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!popupTrackingMouse_) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, popup, 0};
            TrackMouseEvent(&tme);
            popupTrackingMouse_ = true;
        }
        const int y = GET_Y_LPARAM(lParam);
        const int pad = Scale(6);
        int hovered = -1;
        if (y >= pad) {
            const int row = (y - pad) / popupItemHeight_;
            const int idx = popupScrollOffset_ + row;
            if (row >= 0 && row < VisiblePopupRows() && idx >= 0 && idx < static_cast<int>(devices_.size())) {
                hovered = idx;
            }
        }
        if (hovered != popupHoverIndex_) {
            popupHoverIndex_ = hovered;
            InvalidateRect(popup, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        popupTrackingMouse_ = false;
        if (popupHoverIndex_ != -1) {
            popupHoverIndex_ = -1;
            InvalidateRect(popup, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        const int y = GET_Y_LPARAM(lParam);
        const int pad = Scale(6);
        if (y >= pad) {
            const int row = (y - pad) / popupItemHeight_;
            const int idx = popupScrollOffset_ + row;
            if (row >= 0 && row < VisiblePopupRows() && idx >= 0 && idx < static_cast<int>(devices_.size())) {
                SelectDeviceIndex(idx);
                CloseDevicePopup(true);
                return 0;
            }
        }
        CloseDevicePopup(true);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        const int visible = VisiblePopupRows();
        const int total = static_cast<int>(devices_.size());
        if (total > visible) {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            const int step = delta > 0 ? -1 : 1;
            popupScrollOffset_ = std::clamp(popupScrollOffset_ + step, 0, total - visible);
            InvalidateRect(popup, nullptr, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        const int total = static_cast<int>(devices_.size());
        if (wParam == VK_ESCAPE) {
            CloseDevicePopup(true);
        } else if (wParam == VK_DOWN && total > 0) {
            popupHoverIndex_ = (popupHoverIndex_ < 0)
                ? std::max(0, selectedDeviceIndex_)
                : std::min(total - 1, popupHoverIndex_ + 1);
            EnsurePopupVisible(popupHoverIndex_);
            InvalidateRect(popup, nullptr, FALSE);
        } else if (wParam == VK_UP && total > 0) {
            popupHoverIndex_ = (popupHoverIndex_ < 0)
                ? std::max(0, selectedDeviceIndex_)
                : std::max(0, popupHoverIndex_ - 1);
            EnsurePopupVisible(popupHoverIndex_);
            InvalidateRect(popup, nullptr, FALSE);
        } else if (wParam == VK_HOME && total > 0) {
            popupHoverIndex_ = 0;
            EnsurePopupVisible(0);
            InvalidateRect(popup, nullptr, FALSE);
        } else if (wParam == VK_END && total > 0) {
            popupHoverIndex_ = total - 1;
            EnsurePopupVisible(total - 1);
            InvalidateRect(popup, nullptr, FALSE);
        } else if (wParam == VK_RETURN || wParam == VK_SPACE) {
            if (popupHoverIndex_ >= 0 && popupHoverIndex_ < total) {
                SelectDeviceIndex(popupHoverIndex_);
            }
            CloseDevicePopup(true);
        }
        return 0;
    }
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) {
            CloseDevicePopup(false);
        }
        return 0;
    case WM_DESTROY:
        if (popup_ == popup) {
            popup_ = nullptr;
            popupTrackingMouse_ = false;
            InvalidateAll();
        }
        return 0;
    default:
        return DefWindowProcW(popup, message, wParam, lParam);
    }
}

void AppWindow::OnCreate() {
    const UINT windowDpi = GetDpiForWindow(window_);
    if (windowDpi != dpi_ && windowDpi > 0) {
        dpi_ = windowDpi;
        RECT rectangle{0, 0, Scale(kClientWidth), Scale(kClientHeight)};
        AdjustWindowRectExForDpi(
            &rectangle,
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            FALSE,
            0,
            dpi_);
        SetWindowPos(
            window_, nullptr, 0, 0,
            rectangle.right - rectangle.left,
            rectangle.bottom - rectangle.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    ApplyWindowChrome(window_);
    UpdateFonts();

    const settings::AppSettings loaded = settings::LoadSettings();
    rememberedInputId_ = loaded.inputId;
    volumePercent_ = loaded.volumePercent;
    gateEnabled_ = loaded.noiseGate;
    gateThresholdDb_ = loaded.gateThresholdDb;
    gateAnim_ = gateEnabled_ ? 1.0f : 0.0f;
    engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
    engine_.SetNoiseGateEnabled(gateEnabled_);
    engine_.SetNoiseGateThresholdDb(gateThresholdDb_);

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT result = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator), enumerator.AddressOf());
    if (SUCCEEDED(result)) {
        ComPtr<DeviceNotifier> notifier;
        notifier.Attach(new DeviceNotifier(window_));
        result = enumerator->RegisterEndpointNotificationCallback(notifier.Get());
        if (SUCCEEDED(result)) {
            notifier_ = notifier.Detach();
        }
    }

    RefreshDevices();
    if (!notifier_) {
        SetStatus(L"设备监视异常", 2);
    }
}

void AppWindow::OnTimer() {
    if (!running_) {
        StopMeterTimer();
        return;
    }

    const float peak = engine_.TakeInputPeak();
    const float targetLevel = ui::PeakToMeterLevel(peak);
    if (targetLevel >= meterLevel_) {
        meterLevel_ = targetLevel;
    } else {
        meterLevel_ *= 0.80f;
        if (meterLevel_ < 0.004f) {
            meterLevel_ = 0.0f;
        }
    }

    if (targetLevel >= peakHoldLevel_) {
        peakHoldLevel_ = targetLevel;
        peakHoldTicks_ = kPeakHoldFrames;
    } else if (peakHoldTicks_ > 0) {
        --peakHoldTicks_;
    } else {
        peakHoldLevel_ -= 0.03f;
        if (peakHoldLevel_ < meterLevel_) {
            peakHoldLevel_ = meterLevel_;
        }
        if (peakHoldLevel_ < 0.004f) {
            peakHoldLevel_ = 0.0f;
        }
    }

    InvalidateAll();
}

void AppWindow::OnDestroy() {
    CloseDevicePopup(false);
    StopMeterTimer();
    StopAnimTimer();
    PersistSettings();
    if (notifier_) {
        ComPtr<IMMDeviceEnumerator> enumerator;
        if (SUCCEEDED(CoCreateInstance(
                __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                __uuidof(IMMDeviceEnumerator), enumerator.AddressOf()))) {
            enumerator->UnregisterEndpointNotificationCallback(notifier_);
        }
        notifier_->Release();
        notifier_ = nullptr;
    }
    engine_.Stop();
    running_ = false;
}

void AppWindow::OnMouseMove(int x, int y) {
    if (!trackingMouse_) {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, window_, 0};
        TrackMouseEvent(&tme);
        trackingMouse_ = true;
    }

    if (draggingSlider_) {
        UpdateVolumeFromPoint(x, true, false);
        return;
    }

    const LayoutMetrics layout = ComputeLayout();
    const ControlId hit = HitTest(x, y, layout);
    if (hit != hoverControl_) {
        hoverControl_ = hit;
        InvalidateAll();
    }
}

void AppWindow::OnMouseLeave() {
    trackingMouse_ = false;
    if (hoverControl_ != ControlId::None) {
        hoverControl_ = ControlId::None;
        InvalidateAll();
    }
}

void AppWindow::OnLButtonDown(int x, int y) {
    SetFocus(window_);
    const LayoutMetrics layout = ComputeLayout();
    const ControlId hit = HitTest(x, y, layout);
    if (hit == ControlId::None) {
        focusControl_ = ControlId::None;
        InvalidateAll();
        return;
    }

    pressControl_ = hit;
    focusControl_ = hit;
    keyboardFocus_ = false;

    if (hit == ControlId::VolumeSlider) {
        draggingSlider_ = true;
        SetCapture(window_);
        UpdateVolumeFromPoint(x, true, false);
    } else if (hit == ControlId::DeviceCombo && !running_ && !devices_.empty() && notifier_) {
        if (popup_) {
            CloseDevicePopup(true);
        } else {
            OpenDevicePopup();
        }
        pressControl_ = ControlId::None;
    }
    InvalidateAll();
}

void AppWindow::OnLButtonUp(int x, int y) {
    if (draggingSlider_) {
        draggingSlider_ = false;
        UpdateVolumeFromPoint(x, true, true);
        ReleaseCapture();
        pressControl_ = ControlId::None;
        InvalidateAll();
        return;
    }

    const LayoutMetrics layout = ComputeLayout();
    const ControlId hit = HitTest(x, y, layout);
    const ControlId pressed = pressControl_;
    pressControl_ = ControlId::None;

    if (pressed == hit) {
        if (hit == ControlId::UnityLabel) {
            SetVolumePercent(100, true);
        } else if (hit == ControlId::NoiseGate) {
            ToggleNoiseGate();
        } else if (hit == ControlId::ActionButton && !starting_) {
            ToggleListening();
        }
    }
    InvalidateAll();
}

void AppWindow::OnLButtonDblClk(int x, int y) {
    const LayoutMetrics layout = ComputeLayout();
    const ControlId hit = HitTest(x, y, layout);
    if (hit == ControlId::VolumeSlider || hit == ControlId::UnityLabel) {
        SetVolumePercent(100, true);
    } else {
        OnLButtonDown(x, y);
    }
}

void AppWindow::OnMouseWheel(int delta, int x, int y) {
    const LayoutMetrics layout = ComputeLayout();
    if (PtInRectXY(layout.gateKeycap, x, y)) {
        const int dir = delta > 0 ? 1 : -1;
        SetGateThresholdDb(gateThresholdDb_ + dir * 2, true);
        return;
    }
    const bool inFaderZone = (y >= layout.deviceCombo.bottom && y <= layout.gateKeycap.top &&
        x >= layout.displayBay.left && x <= layout.displayBay.right);
    if (inFaderZone || PtInRectXY(layout.displayBay, x, y) || focusControl_ == ControlId::VolumeSlider) {
        const int step = (volumePercent_ < 100 || (volumePercent_ == 100 && delta < 0)) ? 5 : 25;
        const int dir = delta > 0 ? 1 : -1;
        SetVolumePercent(volumePercent_ + dir * step, true);
    }
}

void AppWindow::OnKeyDown(WPARAM key) {
    if (key == VK_TAB) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        keyboardFocus_ = true;
        CycleFocus(shift);
        return;
    }
    if (key == VK_ESCAPE && popup_) {
        CloseDevicePopup(true);
        return;
    }
    if (key == VK_SPACE || key == VK_RETURN) {
        switch (focusControl_) {
        case ControlId::DeviceCombo:
            if (!running_ && !devices_.empty() && notifier_) {
                OpenDevicePopup();
            }
            break;
        case ControlId::NoiseGate:
            ToggleNoiseGate();
            break;
        case ControlId::ActionButton:
        case ControlId::None:
            if (!starting_) {
                ToggleListening();
            }
            break;
        case ControlId::UnityLabel:
        case ControlId::VolumeSlider:
            SetVolumePercent(100, true);
            break;
        }
        return;
    }
    if (focusControl_ == ControlId::VolumeSlider) {
        const bool coarse = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const int step = coarse ? 50 : (volumePercent_ < 100 ? 5 : 20);
        if (key == VK_LEFT || key == VK_DOWN) {
            SetVolumePercent(volumePercent_ - step, true);
        } else if (key == VK_RIGHT || key == VK_UP) {
            SetVolumePercent(volumePercent_ + step, true);
        } else if (key == VK_HOME) {
            SetVolumePercent(0, true);
        } else if (key == VK_END) {
            SetVolumePercent(800, true);
        }
    } else if (focusControl_ == ControlId::NoiseGate) {
        if (key == VK_LEFT) {
            SetGateThresholdDb(gateThresholdDb_ - 2, true);
        } else if (key == VK_RIGHT) {
            SetGateThresholdDb(gateThresholdDb_ + 2, true);
        }
    } else if (focusControl_ == ControlId::DeviceCombo && !running_ && !devices_.empty() && notifier_) {
        if (key == VK_DOWN || key == VK_UP) {
            OpenDevicePopup();
        }
    }
}

void AppWindow::OnDeviceChange(DWORD kind, const wchar_t* id) {
    if (kind == kDefaultChanged) {
        if (running_) {
            StopListening();
            SetStatus(L"输出已变化", 2);
        }
        return;
    }
    if ((kind == kDeviceRemoved || kind == kDeviceState) && running_ && activeInputId_ == id) {
        StopListening();
        SetStatus(L"麦克风断开", 2);
        return;
    }
    if (!running_) {
        CloseDevicePopup(false);
        RefreshDevices();
    }
}

void AppWindow::RefreshDevices() {
    if (running_) {
        return;
    }
    std::wstring preferred = activeInputId_;
    if (preferred.empty() && selectedDeviceIndex_ >= 0 &&
        static_cast<size_t>(selectedDeviceIndex_) < devices_.size()) {
        preferred = devices_[selectedDeviceIndex_].id;
    }
    if (preferred.empty()) {
        preferred = rememberedInputId_;
    }

    std::wstring error;
    if (!engine_.ListInputs(devices_, error)) {
        devices_.clear();
        selectedDeviceIndex_ = -1;
        SetStatus(L"设备读取失败", 2);
        return;
    }

    selectedDeviceIndex_ = -1;
    if (!devices_.empty()) {
        selectedDeviceIndex_ = 0;
        for (size_t i = 0; i < devices_.size(); ++i) {
            if (devices_[i].id == preferred) {
                selectedDeviceIndex_ = static_cast<int>(i);
                break;
            }
        }
        SetStatus(notifier_ ? L"就绪" : L"设备监视异常", notifier_ ? 0 : 2);
    } else {
        SetStatus(L"无可用麦", 2);
    }
    InvalidateAll();
}

void AppWindow::ToggleListening() {
    if (running_) {
        StopListening();
        return;
    }
    if (!notifier_) {
        SetStatus(L"设备监视异常", 2);
        return;
    }
    if (selectedDeviceIndex_ < 0 || static_cast<size_t>(selectedDeviceIndex_) >= devices_.size()) {
        SetStatus(L"请选择麦克风", 2);
        return;
    }

    CloseDevicePopup(false);
    starting_ = true;
    SetStatus(L"启动中", 0);
    UpdateWindow(window_);

    std::wstring statusOrError;
    engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
    engine_.SetNoiseGateEnabled(gateEnabled_);
    engine_.SetNoiseGateThresholdDb(gateThresholdDb_);
    activeInputId_ = devices_[selectedDeviceIndex_].id;
    if (engine_.Start(activeInputId_, AudioEvent, this, statusOrError)) {
        rememberedInputId_ = activeInputId_;
        PersistSettings();
        running_ = true;
        starting_ = false;
        StartMeterTimer();
        SetStatus(L"监听中", 1);
    } else {
        activeInputId_.clear();
        running_ = false;
        starting_ = false;
        StopMeterTimer();
        SetStatus(L"启动失败", 2);
    }
}

void AppWindow::StopListening() {
    StopMeterTimer();
    engine_.Stop();
    running_ = false;
    starting_ = false;
    activeInputId_.clear();
    RefreshDevices();
    SetStatus(L"就绪", 0);
}

void AppWindow::ToggleNoiseGate() {
    gateEnabled_ = !gateEnabled_;
    engine_.SetNoiseGateEnabled(gateEnabled_);
    PersistSettings();

    gateAnimFrom_ = gateAnim_;
    gateAnimStartMs_ = GetTickCount64();
    if (!gateAnimating_) {
        gateAnimating_ = (SetTimer(window_, kAnimTimerId, kAnimIntervalMs, nullptr) != 0);
    }
    if (!gateAnimating_) {
        gateAnim_ = gateEnabled_ ? 1.0f : 0.0f;
    }
    const LayoutMetrics l = ComputeLayout();
    InvalidateRect(window_, &l.gateKeycap, FALSE);
}

void AppWindow::OnAnimTimer() {
    const float target = gateEnabled_ ? 1.0f : 0.0f;
    const ULONGLONG elapsed = GetTickCount64() - gateAnimStartMs_;
    const float rawT = std::min(1.0f, static_cast<float>(elapsed) / static_cast<float>(kGateAnimDurationMs));
    const float eased = ui::EaseOutCubic(rawT);
    gateAnim_ = gateAnimFrom_ + (target - gateAnimFrom_) * eased;

    if (rawT >= 1.0f) {
        gateAnim_ = target;
        StopAnimTimer();
    }
    const LayoutMetrics l = ComputeLayout();
    InvalidateRect(window_, &l.gateKeycap, FALSE);
}

void AppWindow::StopAnimTimer() {
    if (gateAnimating_) {
        KillTimer(window_, kAnimTimerId);
        gateAnimating_ = false;
    }
}

void AppWindow::SetGateThresholdDb(int openDb, bool persist) {
    const int clamped = std::clamp(openDb, -60, -24);
    if (clamped != gateThresholdDb_) {
        gateThresholdDb_ = clamped;
        engine_.SetNoiseGateThresholdDb(gateThresholdDb_);
        const LayoutMetrics l = ComputeLayout();
        InvalidateRect(window_, &l.gateKeycap, FALSE);
    }
    if (persist) {
        PersistSettings();
    }
}

void AppWindow::SetVolumePercent(int volume, bool persist) {
    const int clamped = std::clamp(volume, 0, 800);
    if (clamped != volumePercent_) {
        volumePercent_ = clamped;
        engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
        InvalidateAll();
    }
    if (persist) {
        PersistSettings();
    }
}

void AppWindow::UpdateVolumeFromPoint(int x, bool snapUnity, bool persist) {
    const LayoutMetrics layout = ComputeLayout();
    const float trackW = static_cast<float>(std::max(1L, layout.sliderTrack.right - layout.sliderTrack.left));
    const float fraction = static_cast<float>(x - layout.sliderTrack.left) / trackW;
    SetVolumePercent(ui::SliderFractionToVolume(fraction, snapUnity), persist);
}

void AppWindow::PersistSettings() {
    settings::SaveSettings(settings::AppSettings{rememberedInputId_, volumePercent_, gateEnabled_, gateThresholdDb_});
}

void AppWindow::SetStatus(const std::wstring& text, int kind) {
    statusText_ = text;
    statusKind_ = kind;
    InvalidateAll();
}

void AppWindow::StartMeterTimer() {
    if (!meterTimerActive_) {
        meterTimerActive_ = (SetTimer(window_, kMeterTimerId, kMeterIntervalMs, nullptr) != 0);
    }
}

void AppWindow::StopMeterTimer() {
    if (meterTimerActive_) {
        KillTimer(window_, kMeterTimerId);
        meterTimerActive_ = false;
    }
    meterLevel_ = 0.0f;
    peakHoldLevel_ = 0.0f;
    peakHoldTicks_ = 0;
}

void AppWindow::InvalidateAll() {
    if (window_) {
        InvalidateRect(window_, nullptr, FALSE);
    }
}

int AppWindow::VisiblePopupRows() const {
    return std::min(kMaxPopupRows, static_cast<int>(devices_.size()));
}

void AppWindow::EnsurePopupVisible(int index) {
    const int visible = VisiblePopupRows();
    const int total = static_cast<int>(devices_.size());
    if (total <= visible) {
        popupScrollOffset_ = 0;
        return;
    }
    if (index < popupScrollOffset_) {
        popupScrollOffset_ = index;
    } else if (index >= popupScrollOffset_ + visible) {
        popupScrollOffset_ = index - visible + 1;
    }
    popupScrollOffset_ = std::clamp(popupScrollOffset_, 0, total - visible);
}

void AppWindow::OpenDevicePopup() {
    if (popup_ || devices_.empty()) {
        return;
    }
    const LayoutMetrics layout = ComputeLayout();
    popupItemHeight_ = Scale(34);
    const int pad = Scale(6);
    const int visible = VisiblePopupRows();
    const int width = layout.deviceCombo.right - layout.deviceCombo.left;
    const int height = visible * popupItemHeight_ + pad * 2;

    POINT anchor{layout.deviceCombo.left, layout.deviceCombo.bottom + Scale(5)};
    ClientToScreen(window_, &anchor);

    HMONITOR monitor = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        if (anchor.y + height > info.rcWork.bottom) {
            POINT topAnchor{layout.deviceCombo.left, layout.deviceCombo.top - Scale(5)};
            ClientToScreen(window_, &topAnchor);
            anchor.y = std::max(info.rcWork.top, topAnchor.y - height);
        }
    }

    popupHoverIndex_ = selectedDeviceIndex_;
    popupScrollOffset_ = 0;
    EnsurePopupVisible(std::max(0, selectedDeviceIndex_));

    popup_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kPopupClassName,
        nullptr,
        WS_POPUP,
        anchor.x, anchor.y, width, height,
        window_,
        nullptr,
        instance_,
        this);
    if (!popup_) {
        return;
    }
    ApplyWindowChrome(popup_);
    ShowWindow(popup_, SW_SHOW);
    UpdateWindow(popup_);
    SetFocus(popup_);
    InvalidateAll();
}

void AppWindow::CloseDevicePopup(bool focusMain) {
    if (popup_) {
        HWND toDestroy = popup_;
        popup_ = nullptr;
        DestroyWindow(toDestroy);
        if (focusMain && window_) {
            SetFocus(window_);
        }
        InvalidateAll();
    }
}

void AppWindow::SelectDeviceIndex(int index) {
    if (index >= 0 && static_cast<size_t>(index) < devices_.size()) {
        selectedDeviceIndex_ = index;
        rememberedInputId_ = devices_[index].id;
        PersistSettings();
        InvalidateAll();
    }
}

AppWindow::LayoutMetrics AppWindow::ComputeLayout() const {
    LayoutMetrics l{};
    const int padX = Scale(18);
    const int contentW = Scale(kClientWidth) - padX * 2; // 356

    l.displayBay = RECT{padX, Scale(12), padX + contentW, Scale(104)};
    l.meterRect = RECT{l.displayBay.right - Scale(16) - Scale(151), Scale(73), l.displayBay.right - Scale(16), Scale(86)};

    l.deviceCombo = RECT{padX, Scale(116), padX + contentW, Scale(154)};

    l.sliderTrack = RECT{padX + Scale(9), Scale(185), padX + contentW - Scale(9), Scale(189)};
    l.sliderHit = RECT{padX, Scale(168), padX + contentW, Scale(204)};
    const int unityCenter = (l.sliderTrack.left + l.sliderTrack.right) / 2;
    l.unityLabel = RECT{unityCenter - Scale(24), Scale(202), unityCenter + Scale(24), Scale(218)};

    const int gap = Scale(12);
    const int gateW = Scale(158);
    l.gateKeycap = RECT{padX, Scale(228), padX + gateW, Scale(270)};
    l.gateSwitch = RECT{l.gateKeycap.right - Scale(13) - Scale(42), Scale(239), l.gateKeycap.right - Scale(13), Scale(259)};
    l.actionButton = RECT{l.gateKeycap.right + gap, Scale(228), padX + contentW, Scale(270)};
    return l;
}

AppWindow::ControlId AppWindow::HitTest(int x, int y, const LayoutMetrics& l) const {
    if (PtInRectXY(l.deviceCombo, x, y)) {
        return ControlId::DeviceCombo;
    }
    if (PtInRectXY(l.sliderHit, x, y)) {
        return ControlId::VolumeSlider;
    }
    if (PtInRectXY(l.unityLabel, x, y)) {
        return ControlId::UnityLabel;
    }
    if (PtInRectXY(l.gateKeycap, x, y)) {
        return ControlId::NoiseGate;
    }
    if (PtInRectXY(l.actionButton, x, y)) {
        return ControlId::ActionButton;
    }
    return ControlId::None;
}

void AppWindow::CycleFocus(bool reverse) {
    const ControlId order[] = {
        ControlId::DeviceCombo,
        ControlId::VolumeSlider,
        ControlId::NoiseGate,
        ControlId::ActionButton,
    };
    const int count = static_cast<int>(std::size(order));
    int current = -1;
    for (int i = 0; i < count; ++i) {
        if (order[i] == focusControl_) {
            current = i;
            break;
        }
    }
    if (current < 0) {
        focusControl_ = reverse ? order[count - 1] : order[0];
    } else {
        const int next = (current + (reverse ? -1 : 1) + count) % count;
        focusControl_ = order[next];
    }
    InvalidateAll();
}

void AppWindow::RenderMain(HDC targetDc) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    HDC memDc = CreateCompatibleDC(targetDc);
    HBITMAP bitmap = CreateCompatibleBitmap(targetDc, width, height);
    HGDIOBJ oldBitmap = SelectObject(memDc, bitmap);

    const LayoutMetrics l = ComputeLayout();
    const bool comboDisabled = running_ || devices_.empty() || !notifier_;
    const bool actionDisabled = (!running_ && (devices_.empty() || !notifier_)) || starting_;
    const StreamInfo stream = engine_.GetStreamInfo();
    const MicHealth mic = engine_.GetMicHealth();

    // Measure status text right inside the display bay.
    HGDIOBJ oldFont = SelectObject(memDc, fontSmall_);
    RECT statusMeasure{0, 0, 0, 0};
    DrawTextW(memDc, statusText_.c_str(), -1, &statusMeasure, DT_SINGLELINE | DT_CALCRECT);
    SelectObject(memDc, oldFont);
    const int statusW = statusMeasure.right - statusMeasure.left;
    const int displayRight = l.displayBay.right - Scale(16);
    const int statusDotCx = displayRight - statusW - Scale(11);

    // 1. GDI+ anti-aliased vector pass.
    {
        Gdiplus::Graphics g(memDc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.Clear(ui::colors::Bg());

        // Recessed Instrument Display Bay
        const Gdiplus::RectF bayF = ui::ToRectF(l.displayBay);
        ui::FillRoundedRect(g, bayF, ScaleF(8.0f), ui::colors::Display());
        ui::StrokeRoundedRect(g, bayF, ScaleF(8.0f), ui::colors::DisplayBorder(), 1.0f);

        // Status LED Dot (top right of display bay)
        const Gdiplus::Color dotColor = statusKind_ == 1
            ? ui::colors::Accent()
            : statusKind_ == 2 ? ui::colors::Accent() : ui::colors::Subtle();
        ui::DrawGlowDot(
            g,
            static_cast<float>(statusDotCx),
            static_cast<float>(l.displayBay.top + Scale(21)),
            ScaleF(3.5f),
            dotColor,
            statusKind_ == 1 || statusKind_ == 2);

        // 14-Segment Micro LED Peak Meter (bottom right of display bay)
        const float meterW = static_cast<float>(l.meterRect.right - l.meterRect.left);
        const float meterH = static_cast<float>(l.meterRect.bottom - l.meterRect.top);
        const float segGap = ScaleF(3.0f);
        const float segW = (meterW - segGap * (kMeterSegments - 1)) / kMeterSegments;
        const int activeCount = running_
            ? std::clamp(static_cast<int>(std::lround(meterLevel_ * kMeterSegments)), 0, kMeterSegments)
            : 0;
        const int holdIndex = (running_ && peakHoldLevel_ > 0.04f)
            ? std::clamp(static_cast<int>(std::ceil(peakHoldLevel_ * kMeterSegments)) - 1, 0, kMeterSegments - 1)
            : -1;

        for (int i = 0; i < kMeterSegments; ++i) {
            const float sx = static_cast<float>(l.meterRect.left) + i * (segW + segGap);
            const Gdiplus::RectF seg(sx, static_cast<float>(l.meterRect.top), segW, meterH);
            const bool isLit = (i < activeCount) || (i == holdIndex);
            ui::FillRoundedRect(g, seg, ScaleF(1.6f), isLit ? SegmentColor(i) : ui::colors::LedOff());
        }

        // Matte Microphone Selector Bar
        const bool comboHot = !comboDisabled && (hoverControl_ == ControlId::DeviceCombo || popup_ != nullptr);
        const Gdiplus::Color comboFill = comboDisabled
            ? Gdiplus::Color(255, 25, 25, 28)
            : comboHot ? ui::colors::KeycapHover() : ui::colors::Keycap();
        const Gdiplus::Color comboBorder = (popup_ != nullptr || (keyboardFocus_ && focusControl_ == ControlId::DeviceCombo))
            ? ui::colors::BorderStrong()
            : comboHot ? Gdiplus::Color(255, 72, 72, 82) : ui::colors::KeycapBorder();
        ui::FillRoundedRect(g, ui::ToRectF(l.deviceCombo), ScaleF(6.0f), comboFill);
        ui::StrokeRoundedRect(g, ui::ToRectF(l.deviceCombo), ScaleF(6.0f), comboBorder, 1.0f);

        const float comboCy = static_cast<float>(l.deviceCombo.top + l.deviceCombo.bottom) * 0.5f;
        ui::DrawChevronIcon(
            g,
            static_cast<float>(l.deviceCombo.right - Scale(16)),
            comboCy,
            ScaleF(12.0f),
            popup_ != nullptr,
            comboDisabled ? ui::colors::Dim() : ui::colors::Subtle(),
            ScaleF(1.5f));

        // Precision Machined Horizontal Fader
        const Gdiplus::RectF trackF = ui::ToRectF(l.sliderTrack);
        const float fraction = ui::VolumeToSliderFraction(volumePercent_);
        const float thumbX = trackF.X + trackF.Width * fraction;
        const float trackCy = trackF.Y + trackF.Height * 0.5f;

        // 17 Ruler Ticks above and below the fader track
        Gdiplus::Pen minorPen(ui::colors::TickMinor(), 1.0f);
        Gdiplus::Pen majorPen(ui::colors::TickMajor(), std::max(1.0f, ScaleF(1.2f)));
        for (int i = 0; i <= kRulerTicks; ++i) {
            const bool isMajor = (i == 0 || i == kRulerTicks / 2 || i == kRulerTicks);
            const float tx = trackF.X + trackF.Width * (static_cast<float>(i) / kRulerTicks);
            const float tickH = ScaleF(isMajor ? 6.5f : 3.8f);
            Gdiplus::Pen& pen = isMajor ? majorPen : minorPen;
            g.DrawLine(&pen, tx, trackF.Y - ScaleF(5.0f) - tickH, tx, trackF.Y - ScaleF(5.0f));
            g.DrawLine(&pen, tx, trackF.Y + trackF.Height + ScaleF(5.0f), tx, trackF.Y + trackF.Height + ScaleF(5.0f) + tickH);
        }

        // Recessed slider slot + active fill
        ui::FillRoundedRect(g, trackF, trackF.Height * 0.5f, ui::colors::Track());
        ui::StrokeRoundedRect(g, trackF, trackF.Height * 0.5f, Gdiplus::Color(255, 38, 38, 43), 1.0f);
        if (thumbX > trackF.X + 1.0f) {
            const Gdiplus::RectF activeF(trackF.X, trackF.Y, thumbX - trackF.X, trackF.Height);
            ui::FillRoundedRect(g, activeF, trackF.Height * 0.5f, ui::colors::TrackFill());
        }

        // Rectangular Machined Fader Cap
        const bool sliderActive = draggingSlider_ || hoverControl_ == ControlId::VolumeSlider ||
            (keyboardFocus_ && focusControl_ == ControlId::VolumeSlider);
        ui::DrawFaderCap(
            g,
            thumbX,
            trackCy,
            ScaleF(18.0f),
            ScaleF(24.0f),
            sliderActive,
            draggingSlider_,
            ScaleF(1.0f));

        // Left Keycap: Noise Gate Toggle Switch (rectangular mechanical slide switch)
        const Gdiplus::RectF gateF = ui::ToRectF(l.gateKeycap);
        const bool gateHot = hoverControl_ == ControlId::NoiseGate;
        const bool gatePress = pressControl_ == ControlId::NoiseGate;
        const Gdiplus::Color gateFill = gatePress
            ? ui::colors::KeycapPress()
            : gateHot ? ui::colors::KeycapHover() : ui::colors::Keycap();
        const Gdiplus::Color gateBorder = (keyboardFocus_ && focusControl_ == ControlId::NoiseGate)
            ? ui::colors::Accent(170)
            : gateHot ? ui::colors::BorderStrong() : ui::colors::KeycapBorder();
        // Bottom bevel lip
        if (!gatePress) {
            ui::FillRoundedRect(
                g,
                Gdiplus::RectF(gateF.X, gateF.Y + ScaleF(1.5f), gateF.Width, gateF.Height),
                ScaleF(7.0f),
                ui::colors::KeycapBevel());
        }
        ui::FillRoundedRect(g, gateF, ScaleF(7.0f), gateFill);
        ui::StrokeRoundedRect(g, gateF, ScaleF(7.0f), gateBorder, 1.0f);

        ui::DrawSlideSwitch(g, ui::ToRectF(l.gateSwitch), gateAnim_, gateHot, ScaleF(1.0f));

        // Right Primary Mechanical Keycap: Start / Stop
        const Gdiplus::RectF btnF = ui::ToRectF(l.actionButton);
        const bool btnHot = !actionDisabled && hoverControl_ == ControlId::ActionButton;
        const bool btnPress = !actionDisabled && pressControl_ == ControlId::ActionButton;
        if (actionDisabled) {
            ui::FillRoundedRect(g, btnF, ScaleF(7.0f), Gdiplus::Color(255, 27, 27, 31));
            ui::StrokeRoundedRect(g, btnF, ScaleF(7.0f), ui::colors::Border(), 1.0f);
        } else if (running_) {
            const Gdiplus::Color fill = btnPress
                ? ui::colors::KeycapPress()
                : btnHot ? Gdiplus::Color(255, 44, 44, 50) : Gdiplus::Color(255, 35, 35, 40);
            const Gdiplus::Color border = btnHot
                ? Gdiplus::Color(255, 130, 68, 52)
                : ui::colors::BorderStrong();
            ui::FillRoundedRect(g, btnF, ScaleF(7.0f), fill);
            ui::StrokeRoundedRect(g, btnF, ScaleF(7.0f), border, 1.0f);
            ui::DrawStopIcon(
                g,
                btnF.X + btnF.Width - ScaleF(20.0f),
                btnF.Y + btnF.Height * 0.5f,
                ScaleF(11.0f),
                ui::colors::Accent());
        } else {
            if (!btnPress) {
                ui::FillRoundedRect(
                    g,
                    Gdiplus::RectF(btnF.X, btnF.Y + ScaleF(1.5f), btnF.Width, btnF.Height),
                    ScaleF(7.0f),
                    ui::colors::KeycapBevel());
            }
            if (btnHot) {
                ui::FillRoundedRect(g, btnF, ScaleF(7.0f), ui::colors::KeycapLightHot());
            } else if (btnPress) {
                ui::FillRoundedRect(g, btnF, ScaleF(7.0f), Gdiplus::Color(255, 214, 214, 219));
            } else {
                ui::FillRoundedVerticalGradient(g, btnF, ScaleF(7.0f), ui::colors::KeycapLightTop(), ui::colors::KeycapLightBot());
            }
            // Surgical signal-orange pip on the off-white keycap
            ui::DrawGlowDot(
                g,
                btnF.X + btnF.Width - ScaleF(19.0f),
                btnF.Y + btnF.Height * 0.5f,
                ScaleF(3.5f),
                ui::colors::Accent(),
                false);
        }
        if (keyboardFocus_ && focusControl_ == ControlId::ActionButton && !actionDisabled) {
            ui::StrokeRoundedRect(g, btnF, ScaleF(7.0f), ui::colors::Accent(170), ScaleF(1.4f));
        }
    }

    // 2. Native GDI ClearType text pass.
    // Display Bay left: micro label + giant tabular readout
    RECT gainLabelRect{l.displayBay.left + Scale(16), l.displayBay.top + Scale(12), l.displayBay.left + Scale(160), l.displayBay.top + Scale(28)};
    DrawTextBox(memDc, fontTiny_, ui::kColorRefSubtle, gainLabelRect, L"GAIN · 监听音量",
        DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    wchar_t volText[16];
    _snwprintf(volText, 15, L"%d%%", volumePercent_);
    volText[15] = L'\0';
    RECT readoutRect{l.displayBay.left + Scale(15), l.displayBay.top + Scale(32), l.displayBay.left + Scale(185), l.displayBay.bottom - Scale(10)};
    DrawTextBox(memDc, fontReadout_, ui::kColorRefText, readoutRect, volText,
        DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Display Bay right: status + live telemetry
    RECT statusRect{statusDotCx + Scale(7), l.displayBay.top + Scale(12), displayRight, l.displayBay.top + Scale(30)};
    const COLORREF statusTextColor = statusKind_ == 2
        ? ui::kColorRefAccent
        : statusKind_ == 1 ? ui::kColorRefText : ui::kColorRefSubtle;
    DrawTextBox(memDc, fontSmall_, statusTextColor, statusRect, statusText_.c_str(),
        DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    if (running_) {
        wchar_t telemetry[64]{};
        COLORREF telColor = ui::kColorRefDim;
        if (mic.muted) {
            _snwprintf(telemetry, 63, L"系统麦已静音");
            telColor = ui::kColorRefAccent;
        } else {
            wchar_t periodPart[24]{};
            if (stream.periodMs > 0.0) {
                _snwprintf(periodPart, 23, L"%.2fms", stream.periodMs);
            } else {
                _snwprintf(periodPart, 23, L"默认");
            }
            periodPart[23] = L'\0';
            if (stream.rawCapture && mic.volumePercent >= 0) {
                _snwprintf(telemetry, 63, L"%ls · RAW · 麦%d%%", periodPart, mic.volumePercent);
            } else if (stream.rawCapture) {
                _snwprintf(telemetry, 63, L"%ls · RAW", periodPart);
            } else if (mic.volumePercent >= 0) {
                _snwprintf(telemetry, 63, L"%ls · 麦%d%%", periodPart, mic.volumePercent);
            } else {
                _snwprintf(telemetry, 63, L"%ls", periodPart);
            }
        }
        telemetry[63] = L'\0';
        RECT telRect{l.displayBay.left + Scale(165), l.displayBay.top + Scale(32), displayRight, l.displayBay.top + Scale(48)};
        DrawTextBox(memDc, fontMono_, telColor, telRect, telemetry,
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    // Microphone Selector Name
    std::wstring deviceName = L"无可用麦克风";
    if (selectedDeviceIndex_ >= 0 && static_cast<size_t>(selectedDeviceIndex_) < devices_.size()) {
        deviceName = devices_[selectedDeviceIndex_].name;
    }
    RECT deviceTextRect{l.deviceCombo.left + Scale(14), l.deviceCombo.top, l.deviceCombo.right - Scale(30), l.deviceCombo.bottom};
    DrawTextBox(memDc, fontBody_, comboDisabled ? ui::kColorRefDim : ui::kColorRefText, deviceTextRect,
        deviceName.c_str(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    // Fader Scale Labels (0% / 100% / 800%)
    RECT leftScale{l.sliderTrack.left, l.unityLabel.top, l.sliderTrack.left + Scale(40), l.unityLabel.bottom};
    RECT rightScale{l.sliderTrack.right - Scale(48), l.unityLabel.top, l.sliderTrack.right, l.unityLabel.bottom};
    DrawTextBox(memDc, fontTiny_, ui::kColorRefDim, leftScale, L"0%", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    const bool unityHot = hoverControl_ == ControlId::UnityLabel || volumePercent_ == 100;
    DrawTextBox(memDc, fontTiny_, unityHot ? ui::kColorRefText : ui::kColorRefSubtle, l.unityLabel, L"100%",
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextBox(memDc, fontTiny_, ui::kColorRefDim, rightScale, L"800%", DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    // Noise Gate Keycap Label + Threshold Readout
    const int gateTextLeft = l.gateKeycap.left + Scale(15);
    const int gateTextRight = l.gateSwitch.left - Scale(6);
    RECT gateLabelRect{gateTextLeft, l.gateKeycap.top + Scale(4), gateTextRight, l.gateKeycap.top + Scale(23)};
    DrawTextBox(memDc, fontBodyBold_, ui::kColorRefText, gateLabelRect, L"噪声门",
        DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    wchar_t gateDbText[16];
    _snwprintf(gateDbText, 15, L"%d dB", gateThresholdDb_);
    gateDbText[15] = L'\0';
    const bool gateTextActive = gateEnabled_ || hoverControl_ == ControlId::NoiseGate ||
        (keyboardFocus_ && focusControl_ == ControlId::NoiseGate);
    const COLORREF gateDbColor = gateTextActive ? RGB(120, 120, 130) : RGB(82, 82, 91);
    RECT gateDbRect{gateTextLeft, l.gateKeycap.top + Scale(22), gateTextRight, l.gateKeycap.bottom - Scale(4)};
    DrawTextBox(memDc, fontMono_, gateDbColor, gateDbRect, gateDbText,
        DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Primary Keycap Label
    const wchar_t* btnLabel = starting_ ? L"正在启动…" : running_ ? L"停止监听" : L"开始监听";
    const COLORREF btnTextColor = actionDisabled
        ? ui::kColorRefDim
        : running_ ? ui::kColorRefText : ui::kColorRefKeycapText;
    RECT btnTextRect{l.actionButton.left, l.actionButton.top, l.actionButton.right - Scale(10), l.actionButton.bottom};
    DrawTextBox(memDc, fontBodyBold_, btnTextColor, btnTextRect, btnLabel,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    BitBlt(targetDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memDc);
}

void AppWindow::RenderPopup(HWND popup, HDC targetDc) {
    RECT client{};
    GetClientRect(popup, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    HDC memDc = CreateCompatibleDC(targetDc);
    HBITMAP bitmap = CreateCompatibleBitmap(targetDc, width, height);
    HGDIOBJ oldBitmap = SelectObject(memDc, bitmap);

    const int pad = Scale(6);
    const int visible = VisiblePopupRows();

    {
        Gdiplus::Graphics g(memDc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.Clear(ui::colors::Display());
        ui::StrokeRoundedRect(g, ui::ToRectF(client), ScaleF(4.0f), ui::colors::BorderStrong(), 1.0f);

        for (int row = 0; row < visible; ++row) {
            const int idx = popupScrollOffset_ + row;
            if (idx < 0 || idx >= static_cast<int>(devices_.size())) {
                continue;
            }
            const int y = pad + row * popupItemHeight_;
            RECT itemRect{pad, y, width - pad, y + popupItemHeight_};
            const bool hovered = (idx == popupHoverIndex_);
            const bool selected = (idx == selectedDeviceIndex_);

            if (hovered) {
                ui::FillRoundedRect(g, ui::ToRectF(itemRect), ScaleF(5.0f), ui::colors::KeycapHover());
            } else if (selected) {
                ui::FillRoundedRect(g, ui::ToRectF(itemRect), ScaleF(5.0f), ui::colors::Keycap());
            }
            if (selected) {
                ui::DrawCheckIcon(
                    g,
                    static_cast<float>(itemRect.right - Scale(16)),
                    static_cast<float>(itemRect.top + itemRect.bottom) * 0.5f,
                    ScaleF(13.0f),
                    ui::colors::Accent(),
                    ScaleF(1.7f));
            }
        }

        const int total = static_cast<int>(devices_.size());
        if (total > visible) {
            const float trackTop = static_cast<float>(pad);
            const float trackH = static_cast<float>(visible * popupItemHeight_);
            const float thumbH = std::max(ScaleF(20.0f), trackH * visible / total);
            const float thumbTop = trackTop + (trackH - thumbH) * popupScrollOffset_ / (total - visible);
            ui::FillRoundedRect(
                g,
                Gdiplus::RectF(static_cast<float>(width - Scale(5)), thumbTop, ScaleF(3.0f), thumbH),
                ScaleF(1.5f),
                ui::colors::BorderStrong());
        }
    }

    for (int row = 0; row < visible; ++row) {
        const int idx = popupScrollOffset_ + row;
        if (idx < 0 || idx >= static_cast<int>(devices_.size())) {
            continue;
        }
        const int y = pad + row * popupItemHeight_;
        const bool selected = (idx == selectedDeviceIndex_);
        RECT textRect{pad + Scale(10), y, width - pad - Scale(28), y + popupItemHeight_};
        DrawTextBox(
            memDc,
            selected ? fontBodyBold_ : fontBody_,
            selected ? ui::kColorRefText : ui::kColorRefSubtle,
            textRect,
            devices_[idx].name.c_str(),
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    BitBlt(targetDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memDc);
}

void AppWindow::UpdateFonts() {
    auto swap = [](HFONT& target, HFONT next) {
        if (target) {
            DeleteObject(target);
        }
        target = next;
    };
    swap(fontBody_, CreateUiFont(Scale(13), FW_NORMAL, L"Microsoft YaHei UI"));
    swap(fontBodyBold_, CreateUiFont(Scale(13), FW_SEMIBOLD, L"Microsoft YaHei UI"));
    swap(fontSmall_, CreateUiFont(Scale(12), FW_NORMAL, L"Microsoft YaHei UI"));
    swap(fontTiny_, CreateUiFont(Scale(11), FW_NORMAL, L"Microsoft YaHei UI"));
    swap(fontReadout_, CreateUiFont(Scale(38), FW_SEMIBOLD, L"Segoe UI"));
    swap(fontMono_, CreateUiFont(Scale(11), FW_NORMAL, L"Segoe UI"));
}

int AppWindow::Scale(int value) const {
    return MulDiv(value, static_cast<int>(dpi_), 96);
}

float AppWindow::ScaleF(float value) const {
    return value * static_cast<float>(dpi_) / 96.0f;
}
