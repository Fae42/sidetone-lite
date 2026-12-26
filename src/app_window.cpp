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
#include <memory>

namespace {
constexpr wchar_t kClassName[] = L"JiantingWindow";
constexpr wchar_t kPopupClassName[] = L"JiantingDevicePopup";
constexpr UINT kAudioMessage = WM_APP + 1;
constexpr UINT kDeviceMessage = WM_APP + 2;
constexpr UINT_PTR kMeterTimerId = 1;
constexpr UINT kMeterIntervalMs = 33;

constexpr DWORD kDeviceState = 1;
constexpr DWORD kDeviceAdded = 2;
constexpr DWORD kDeviceRemoved = 3;
constexpr DWORD kDefaultChanged = 4;

constexpr int kClientWidth = 384;
constexpr int kClientHeight = 412;
constexpr int kMaxPopupRows = 6;
constexpr int kPeakHoldFrames = 14; // ~460 ms at 33 ms timer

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

int MeasureTextWidth(HDC dc, HFONT font, const wchar_t* text) {
    HGDIOBJ old = SelectObject(dc, font);
    RECT rc{0, 0, 0, 0};
    DrawTextW(dc, text, -1, &rc, DT_SINGLELINE | DT_CALCRECT);
    SelectObject(dc, old);
    return rc.right - rc.left;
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

Gdiplus::Color LevelColorForFraction(float fraction) {
    if (fraction >= 0.89f) {
        return ui::colors::Error();
    }
    if (fraction >= 0.72f) {
        return ui::colors::Warning();
    }
    return ui::colors::Accent();
}

void FillMeterGradient(Gdiplus::Graphics& g, const Gdiplus::RectF& fullTrack, float fillWidth, float radius) {
    if (fillWidth <= 0.5f || fullTrack.Height <= 0.0f) {
        return;
    }
    Gdiplus::GraphicsPath clipPath;
    const float clampedW = std::min(fullTrack.Width, std::max(fullTrack.Height, fillWidth));
    ui::AddRoundedRectPath(clipPath, Gdiplus::RectF(fullTrack.X, fullTrack.Y, clampedW, fullTrack.Height), radius);

    Gdiplus::GraphicsState state = g.Save();
    g.SetClip(&clipPath, Gdiplus::CombineModeIntersect);

    Gdiplus::LinearGradientBrush brush(
        Gdiplus::PointF(fullTrack.X, fullTrack.Y),
        Gdiplus::PointF(fullTrack.X + fullTrack.Width, fullTrack.Y),
        ui::colors::AccentDeep(),
        ui::colors::Error());
    const Gdiplus::Color stopColors[4] = {
        ui::colors::AccentDeep(),
        ui::colors::Accent(),
        ui::colors::Warning(),
        ui::colors::Error(),
    };
    const Gdiplus::REAL stopPos[4] = {0.0f, 0.56f, 0.80f, 1.0f};
    brush.SetInterpolationColors(stopColors, stopPos, 4);
    brush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    g.FillRectangle(&brush, fullTrack);
    g.Restore(state);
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
    DeleteObject(fontValue_);
    DeleteObject(fontBadge_);
}

bool AppWindow::Create(HINSTANCE instance) {
    instance_ = instance;

    WNDCLASSW mainClass{};
    mainClass.hInstance = instance_;
    mainClass.lpszClassName = kClassName;
    mainClass.lpfnWndProc = WindowProc;
    mainClass.style = CS_DBLCLKS;
    mainClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mainClass.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APPICON));
    if (!RegisterClassW(&mainClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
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
        COLORREF border = RGB(48, 60, 54);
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
            SetStatus(L"正在监听", 1);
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
    engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
    engine_.SetNoiseGateEnabled(gateEnabled_);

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
        SetStatus(L"无法监视设备变化", 2);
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

    if (peak >= meterPeak_) {
        meterPeak_ = peak;
    } else {
        meterPeak_ *= 0.85f;
        if (meterPeak_ < 0.004f) {
            meterPeak_ = 0.0f;
        }
    }

    if (targetLevel >= peakHoldLevel_) {
        peakHoldLevel_ = targetLevel;
        peakHoldTicks_ = kPeakHoldFrames;
    } else if (peakHoldTicks_ > 0) {
        --peakHoldTicks_;
    } else {
        peakHoldLevel_ -= 0.025f;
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
    if (PtInRectXY(layout.controlCard, x, y) || focusControl_ == ControlId::VolumeSlider) {
        const int step = (volumePercent_ < 100 || (volumePercent_ == 100 && delta < 0)) ? 5 : 25;
        const int dir = delta > 0 ? 1 : -1;
        SetVolumePercent(volumePercent_ + dir * step, true);
    }
}

void AppWindow::OnKeyDown(WPARAM key) {
    if (key == VK_TAB) {
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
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
            SetStatus(L"默认输出已变化", 2);
        }
        return;
    }
    if ((kind == kDeviceRemoved || kind == kDeviceState) && running_ && activeInputId_ == id) {
        StopListening();
        SetStatus(L"麦克风已断开", 2);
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
        SetStatus(error, 2);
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
        SetStatus(notifier_ ? L"就绪" : L"无法监视设备变化", notifier_ ? 0 : 2);
    } else {
        SetStatus(L"没有可用麦克风", 2);
    }
    InvalidateAll();
}

void AppWindow::ToggleListening() {
    if (running_) {
        StopListening();
        return;
    }
    if (!notifier_) {
        SetStatus(L"无法监视设备变化", 2);
        return;
    }
    if (selectedDeviceIndex_ < 0 || static_cast<size_t>(selectedDeviceIndex_) >= devices_.size()) {
        SetStatus(L"请选择麦克风", 2);
        return;
    }

    CloseDevicePopup(false);
    starting_ = true;
    SetStatus(L"正在启动…", 0);
    UpdateWindow(window_);

    std::wstring statusOrError;
    engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
    engine_.SetNoiseGateEnabled(gateEnabled_);
    activeInputId_ = devices_[selectedDeviceIndex_].id;
    if (engine_.Start(activeInputId_, AudioEvent, this, statusOrError)) {
        rememberedInputId_ = activeInputId_;
        PersistSettings();
        running_ = true;
        starting_ = false;
        StartMeterTimer();
        SetStatus(L"正在监听", 1);
    } else {
        activeInputId_.clear();
        running_ = false;
        starting_ = false;
        StopMeterTimer();
        SetStatus(statusOrError, 2);
    }
}

void AppWindow::StopListening() {
    StopMeterTimer();
    engine_.Stop();
    running_ = false;
    starting_ = false;
    activeInputId_.clear();
    RefreshDevices();
    SetStatus(L"已停止", 0);
}

void AppWindow::ToggleNoiseGate() {
    gateEnabled_ = !gateEnabled_;
    engine_.SetNoiseGateEnabled(gateEnabled_);
    PersistSettings();
    InvalidateAll();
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
    settings::SaveSettings(settings::AppSettings{rememberedInputId_, volumePercent_, gateEnabled_});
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
    meterPeak_ = 0.0f;
    peakHoldLevel_ = 0.0f;
    peakHoldTicks_ = 0;
}

void AppWindow::InvalidateAll() {
    if (window_) {
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void AppWindow::InvalidateMeter() {
    if (window_) {
        const LayoutMetrics layout = ComputeLayout();
        RECT area{layout.inputCard.left, layout.meterTrack.top - Scale(4), layout.inputCard.right, layout.meterLabels.bottom};
        InvalidateRect(window_, &area, FALSE);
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
    const int padX = Scale(20);
    const int contentW = Scale(kClientWidth) - padX * 2;
    const int cardPadX = Scale(16);
    const int innerX = padX + cardPadX;
    const int innerW = contentW - cardPadX * 2;

    l.statusArea = RECT{padX, Scale(14), padX + contentW, Scale(42)};
    l.inputCard = RECT{padX, Scale(56), padX + contentW, Scale(170)};
    l.deviceCombo = RECT{innerX, Scale(93), innerX + innerW, Scale(129)};
    l.meterTrack = RECT{innerX, Scale(141), innerX + innerW, Scale(149)};
    l.meterLabels = RECT{innerX, Scale(151), innerX + innerW, Scale(165)};

    l.controlCard = RECT{padX, Scale(182), padX + contentW, Scale(320)};
    l.volumeValue = RECT{innerX + innerW - Scale(96), Scale(192), innerX + innerW, Scale(218)};
    l.sliderTrack = RECT{innerX + Scale(8), Scale(230), innerX + innerW - Scale(8), Scale(236)};
    l.sliderHit = RECT{innerX, Scale(220), innerX + innerW, Scale(246)};
    const int unityCenter = (l.sliderTrack.left + l.sliderTrack.right) / 2;
    l.unityLabel = RECT{unityCenter - Scale(24), Scale(244), unityCenter + Scale(24), Scale(260)};

    l.gateRow = RECT{padX + Scale(8), Scale(272), padX + contentW - Scale(8), Scale(314)};
    l.gateSwitch = RECT{innerX + innerW - Scale(40), Scale(282), innerX + innerW, Scale(304)};

    l.actionButton = RECT{padX, Scale(334), padX + contentW, Scale(378)};
    l.footer = RECT{padX, Scale(388), padX + contentW, Scale(404)};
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
    if (PtInRectXY(l.gateRow, x, y)) {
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

    // Measure top bar pills before GDI+ vector pass.
    const int statusTextW = MeasureTextWidth(memDc, fontSmall_, statusText_.c_str());
    const int statusPillW = std::min(
        Scale(210),
        std::max(Scale(54), Scale(37) + statusTextW));
    const RECT statusPill{
        l.statusArea.left,
        l.statusArea.top + Scale(1),
        l.statusArea.left + statusPillW,
        l.statusArea.bottom - Scale(1),
    };

    wchar_t periodText[32]{};
    RECT periodPill{};
    RECT rawPill{};
    if (running_) {
        if (stream.periodMs > 0.0) {
            std::swprintf(periodText, 32, L"%.2f ms", stream.periodMs);
        } else {
            std::swprintf(periodText, 32, L"默认周期");
        }
        const int periodW = MeasureTextWidth(memDc, fontBadge_, periodText) + Scale(16);
        periodPill = RECT{
            l.statusArea.right - periodW,
            l.statusArea.top + Scale(3),
            l.statusArea.right,
            l.statusArea.bottom - Scale(3),
        };
        if (stream.rawCapture) {
            const int rawW = MeasureTextWidth(memDc, fontBadge_, L"RAW") + Scale(14);
            rawPill = RECT{
                periodPill.left - Scale(6) - rawW,
                l.statusArea.top + Scale(3),
                periodPill.left - Scale(6),
                l.statusArea.bottom - Scale(3),
            };
        }
    }

    // 1. GDI+ anti-aliased vector pass.
    {
        Gdiplus::Graphics g(memDc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.Clear(ui::colors::Bg());

        // Top status pill
        const Gdiplus::Color statusColor = statusKind_ == 1
            ? ui::colors::Accent()
            : statusKind_ == 2 ? ui::colors::Error() : ui::colors::Subtle();
        const Gdiplus::Color statusBg = statusKind_ == 1
            ? ui::colors::AccentTint(210)
            : statusKind_ == 2 ? ui::colors::ErrorTint(220) : ui::colors::Card();
        const Gdiplus::Color statusBorder = statusKind_ == 1
            ? Gdiplus::Color(255, 45, 78, 59)
            : statusKind_ == 2 ? Gdiplus::Color(255, 92, 46, 43) : ui::colors::Border();

        ui::FillRoundedRect(g, ui::ToRectF(statusPill), ScaleF(13.0f), statusBg);
        ui::StrokeRoundedRect(g, ui::ToRectF(statusPill), ScaleF(13.0f), statusBorder, 1.0f);
        ui::DrawGlowDot(
            g,
            static_cast<float>(statusPill.left + Scale(14)),
            static_cast<float>(statusPill.top + statusPill.bottom) * 0.5f,
            ScaleF(3.3f),
            statusColor,
            statusKind_ == 1);

        // Right telemetry pills while running
        if (running_) {
            ui::FillRoundedRect(g, ui::ToRectF(periodPill), ScaleF(6.0f), ui::colors::Card());
            ui::StrokeRoundedRect(g, ui::ToRectF(periodPill), ScaleF(6.0f), ui::colors::Border(), 1.0f);
            if (stream.rawCapture) {
                ui::FillRoundedRect(g, ui::ToRectF(rawPill), ScaleF(6.0f), ui::colors::AccentTint(210));
                ui::StrokeRoundedRect(g, ui::ToRectF(rawPill), ScaleF(6.0f), Gdiplus::Color(255, 48, 86, 65), 1.0f);
            }
        }

        // Input Card
        const Gdiplus::RectF inputCardF = ui::ToRectF(l.inputCard);
        ui::FillRoundedRect(g, inputCardF, ScaleF(12.0f), ui::colors::Card());
        ui::StrokeRoundedRect(g, inputCardF, ScaleF(12.0f), ui::colors::Border(), 1.0f);

        // System mic muted badge in input card header
        if (running_ && mic.muted) {
            const int badgeW = MeasureTextWidth(memDc, fontTiny_, L"系统麦已静音") + Scale(14);
            const RECT muteRect{
                l.deviceCombo.right - badgeW,
                l.inputCard.top + Scale(10),
                l.deviceCombo.right,
                l.inputCard.top + Scale(29),
            };
            ui::FillRoundedRect(g, ui::ToRectF(muteRect), ScaleF(9.0f), ui::colors::ErrorTint(230));
            ui::StrokeRoundedRect(g, ui::ToRectF(muteRect), ScaleF(9.0f), Gdiplus::Color(255, 110, 52, 48), 1.0f);
        }

        // Device Combo Box
        const bool comboHot = !comboDisabled && (hoverControl_ == ControlId::DeviceCombo || popup_ != nullptr);
        const Gdiplus::Color comboFill = comboDisabled
            ? Gdiplus::Color(255, 16, 20, 18)
            : comboHot ? ui::colors::ControlHover() : ui::colors::Control();
        const Gdiplus::Color comboBorder = (popup_ != nullptr || focusControl_ == ControlId::DeviceCombo)
            ? ui::colors::Accent(200)
            : comboHot ? ui::colors::BorderStrong() : Gdiplus::Color(255, 40, 50, 45);
        ui::FillRoundedRect(g, ui::ToRectF(l.deviceCombo), ScaleF(8.0f), comboFill);
        ui::StrokeRoundedRect(g, ui::ToRectF(l.deviceCombo), ScaleF(8.0f), comboBorder, 1.0f);

        const float comboCy = static_cast<float>(l.deviceCombo.top + l.deviceCombo.bottom) * 0.5f;
        ui::DrawMicIcon(
            g,
            static_cast<float>(l.deviceCombo.left + Scale(17)),
            comboCy,
            ScaleF(14.0f),
            comboDisabled ? ui::colors::Dim() : ui::colors::Accent(220),
            ScaleF(1.4f));
        ui::DrawChevronIcon(
            g,
            static_cast<float>(l.deviceCombo.right - Scale(16)),
            comboCy,
            ScaleF(12.0f),
            popup_ != nullptr,
            comboDisabled ? ui::colors::Dim() : ui::colors::Subtle(),
            ScaleF(1.5f));

        // Level Meter Track + Gradient Fill + Peak Hold Tick
        const Gdiplus::RectF meterF = ui::ToRectF(l.meterTrack);
        const float meterRadius = meterF.Height * 0.5f;
        ui::FillRoundedRect(g, meterF, meterRadius, ui::colors::Track());
        if (running_ && meterLevel_ > 0.005f) {
            const float fillW = meterF.Width * std::clamp(meterLevel_, 0.0f, 1.0f);
            FillMeterGradient(g, meterF, fillW, meterRadius);
        }
        if (running_ && peakHoldLevel_ > 0.01f) {
            const float tickW = std::max(2.0f, ScaleF(2.0f));
            const float px = std::clamp(
                meterF.X + meterF.Width * peakHoldLevel_ - tickW * 0.5f,
                meterF.X,
                meterF.X + meterF.Width - tickW);
            const Gdiplus::RectF tickRect(px, meterF.Y - ScaleF(1.0f), tickW, meterF.Height + ScaleF(2.0f));
            ui::FillRoundedRect(g, tickRect, 1.0f, LevelColorForFraction(peakHoldLevel_));
        }
        // Subtle studio dB scale ticks below meter track
        {
            Gdiplus::Pen meterTickPen(ui::colors::BorderStrong(160), 1.0f);
            const float tickDbs[] = {-48.0f, -24.0f, -12.0f, -6.0f, 0.0f};
            for (float db : tickDbs) {
                const float pos = (db + 54.0f) / 54.0f;
                const float tx = (db == 0.0f)
                    ? (meterF.X + meterF.Width - 0.5f)
                    : (meterF.X + meterF.Width * pos);
                g.DrawLine(&meterTickPen, tx, meterF.Y + meterF.Height + ScaleF(1.5f), tx, meterF.Y + meterF.Height + ScaleF(4.0f));
            }
        }

        // Control Card
        const Gdiplus::RectF controlCardF = ui::ToRectF(l.controlCard);
        ui::FillRoundedRect(g, controlCardF, ScaleF(12.0f), ui::colors::Card());
        ui::StrokeRoundedRect(g, controlCardF, ScaleF(12.0f), ui::colors::Border(), 1.0f);

        // Volume Slider
        const Gdiplus::RectF sliderF = ui::ToRectF(l.sliderTrack);
        const float sliderRadius = sliderF.Height * 0.5f;
        const float fraction = ui::VolumeToSliderFraction(volumePercent_);
        const float thumbX = sliderF.X + sliderF.Width * fraction;
        const float sliderCy = sliderF.Y + sliderF.Height * 0.5f;

        ui::FillRoundedRect(g, sliderF, sliderRadius, ui::colors::Track());
        if (thumbX > sliderF.X + 1.0f) {
            const Gdiplus::RectF activeF(sliderF.X, sliderF.Y, thumbX - sliderF.X, sliderF.Height);
            const Gdiplus::Color rightCol = volumePercent_ > 300
                ? ui::colors::Warning()
                : ui::colors::Accent();
            ui::FillRoundedHorizontalGradient(g, activeF, sliderRadius, ui::colors::AccentDeep(), rightCol);
        }

        // Unity 100% tick notch on slider track
        const float unityX = sliderF.X + sliderF.Width * 0.5f;
        Gdiplus::Pen tickPen(Gdiplus::Color(120, 233, 238, 235), std::max(1.0f, ScaleF(1.2f)));
        g.DrawLine(&tickPen, unityX, sliderF.Y + sliderF.Height + ScaleF(2.0f), unityX, sliderF.Y + sliderF.Height + ScaleF(6.0f));

        // Slider Thumb
        const bool sliderActive = draggingSlider_ || hoverControl_ == ControlId::VolumeSlider || focusControl_ == ControlId::VolumeSlider;
        const float thumbR = ScaleF(sliderActive ? 8.5f : 7.5f);
        if (sliderActive) {
            const float haloR = thumbR + ScaleF(4.0f);
            Gdiplus::SolidBrush halo(Gdiplus::Color(40, 124, 226, 167));
            g.FillEllipse(&halo, thumbX - haloR, sliderCy - haloR, haloR * 2.0f, haloR * 2.0f);
        }
        Gdiplus::SolidBrush thumbBrush(volumePercent_ > 300 ? ui::colors::Warning() : ui::colors::Accent());
        g.FillEllipse(&thumbBrush, thumbX - thumbR, sliderCy - thumbR, thumbR * 2.0f, thumbR * 2.0f);
        Gdiplus::Pen thumbEdge(ui::colors::Bg(), std::max(1.0f, ScaleF(1.5f)));
        g.DrawEllipse(&thumbEdge, thumbX - thumbR, sliderCy - thumbR, thumbR * 2.0f, thumbR * 2.0f);
        Gdiplus::SolidBrush thumbCore(ui::colors::White(225));
        const float coreR = ScaleF(2.4f);
        g.FillEllipse(&thumbCore, thumbX - coreR, sliderCy - coreR, coreR * 2.0f, coreR * 2.0f);

        // Card divider
        Gdiplus::Pen divPen(ui::colors::Divider(), 1.0f);
        const float divY = static_cast<float>(l.controlCard.top + Scale(84));
        g.DrawLine(&divPen, static_cast<float>(l.deviceCombo.left), divY, static_cast<float>(l.deviceCombo.right), divY);

        // Noise Gate Row Hover
        if (hoverControl_ == ControlId::NoiseGate || focusControl_ == ControlId::NoiseGate) {
            ui::FillRoundedRect(g, ui::ToRectF(l.gateRow), ScaleF(8.0f), ui::colors::CardHover());
            if (focusControl_ == ControlId::NoiseGate) {
                ui::StrokeRoundedRect(g, ui::ToRectF(l.gateRow), ScaleF(8.0f), ui::colors::Accent(140), 1.0f);
            }
        }

        // Capsule Toggle Switch
        const Gdiplus::RectF swF = ui::ToRectF(l.gateSwitch);
        const float swRadius = swF.Height * 0.5f;
        if (gateEnabled_) {
            ui::FillRoundedRect(g, swF, swRadius, ui::colors::Accent());
        } else {
            ui::FillRoundedRect(g, swF, swRadius, ui::colors::Track());
            ui::StrokeRoundedRect(g, swF, swRadius, ui::colors::BorderStrong(), 1.0f);
        }
        const float knobPad = ScaleF(3.0f);
        const float knobD = swF.Height - knobPad * 2.0f;
        const float knobX = gateEnabled_ ? (swF.X + swF.Width - knobPad - knobD) : (swF.X + knobPad);
        Gdiplus::SolidBrush knobBrush(gateEnabled_ ? ui::colors::AccentDark() : ui::colors::Subtle());
        g.FillEllipse(&knobBrush, knobX, swF.Y + knobPad, knobD, knobD);

        // Primary Action Button
        const Gdiplus::RectF btnF = ui::ToRectF(l.actionButton);
        const bool btnHot = !actionDisabled && hoverControl_ == ControlId::ActionButton;
        const bool btnPress = !actionDisabled && pressControl_ == ControlId::ActionButton;
        if (actionDisabled) {
            ui::FillRoundedRect(g, btnF, ScaleF(10.0f), ui::colors::Card());
            ui::StrokeRoundedRect(g, btnF, ScaleF(10.0f), ui::colors::Border(), 1.0f);
        } else if (running_) {
            const Gdiplus::Color fill = btnPress
                ? Gdiplus::Color(255, 22, 26, 24)
                : btnHot ? Gdiplus::Color(255, 34, 41, 37) : ui::colors::Control();
            const Gdiplus::Color border = btnHot
                ? Gdiplus::Color(255, 130, 72, 68)
                : ui::colors::BorderStrong();
            ui::FillRoundedRect(g, btnF, ScaleF(10.0f), fill);
            ui::StrokeRoundedRect(g, btnF, ScaleF(10.0f), border, 1.0f);
        } else {
            const Gdiplus::Color topCol = btnPress
                ? Gdiplus::Color(255, 102, 200, 143)
                : btnHot ? Gdiplus::Color(255, 150, 242, 189) : ui::colors::AccentTop();
            const Gdiplus::Color botCol = btnPress
                ? Gdiplus::Color(255, 86, 178, 124)
                : btnHot ? Gdiplus::Color(255, 126, 226, 168) : ui::colors::AccentBottom();
            ui::FillRoundedVerticalGradient(g, btnF, ScaleF(10.0f), topCol, botCol);
        }
        if (focusControl_ == ControlId::ActionButton && !actionDisabled) {
            ui::StrokeRoundedRect(g, btnF, ScaleF(10.0f), ui::colors::White(120), ScaleF(1.4f));
        }

        // Action Button Icon + centered position
        const wchar_t* btnLabel = starting_ ? L"正在启动…" : running_ ? L"停止监听" : L"开始监听";
        const int btnTextW = MeasureTextWidth(memDc, fontBodyBold_, btnLabel);
        const float iconSize = ScaleF(14.0f);
        const float iconGap = ScaleF(8.0f);
        const float totalW = iconSize + iconGap + static_cast<float>(btnTextW);
        const float startX = btnF.X + (btnF.Width - totalW) * 0.5f;
        const float btnCy = btnF.Y + btnF.Height * 0.5f;
        if (!starting_) {
            if (running_) {
                ui::DrawStopIcon(g, startX + iconSize * 0.5f, btnCy, iconSize * 0.85f, ui::colors::Error());
            } else {
                ui::DrawWaveIcon(
                    g,
                    startX + iconSize * 0.5f,
                    btnCy,
                    iconSize,
                    actionDisabled ? ui::colors::Dim() : ui::colors::AccentDark(),
                    ScaleF(1.7f));
            }
        }
    }

    // 2. Native GDI ClearType text pass (crisp subpixel typography).
    const int statusTextLeft = statusPill.left + Scale(24);
    RECT statusTextRect{statusTextLeft, statusPill.top, statusPill.right - Scale(10), statusPill.bottom};
    const COLORREF statusTextColor = statusKind_ == 1
        ? ui::kColorRefAccent
        : statusKind_ == 2 ? ui::kColorRefError : ui::kColorRefText;
    DrawTextBox(memDc, fontSmall_, statusTextColor, statusTextRect, statusText_.c_str(),
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    if (running_) {
        DrawTextBox(memDc, fontBadge_, ui::kColorRefText, periodPill, periodText,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (stream.rawCapture) {
            DrawTextBox(memDc, fontBadge_, ui::kColorRefAccent, rawPill, L"RAW",
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    // Input Card Header
    RECT inputHeaderLeft{l.deviceCombo.left, l.inputCard.top + Scale(10), l.deviceCombo.left + Scale(120), l.inputCard.top + Scale(29)};
    DrawTextBox(memDc, fontSmall_, ui::kColorRefSubtle, inputHeaderLeft, L"输入麦克风",
        DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (running_) {
        if (mic.muted) {
            const int badgeW = MeasureTextWidth(memDc, fontTiny_, L"系统麦已静音") + Scale(14);
            RECT muteRect{l.deviceCombo.right - badgeW, l.inputCard.top + Scale(10), l.deviceCombo.right, l.inputCard.top + Scale(29)};
            DrawTextBox(memDc, fontTiny_, ui::kColorRefError, muteRect, L"系统麦已静音",
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else if (mic.volumePercent >= 0) {
            wchar_t micText[32];
            std::swprintf(micText, 32, L"系统麦 %d%%", mic.volumePercent);
            RECT micRect{l.deviceCombo.right - Scale(110), l.inputCard.top + Scale(10), l.deviceCombo.right, l.inputCard.top + Scale(29)};
            DrawTextBox(memDc, fontTiny_, ui::kColorRefSubtle, micRect, micText,
                DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }

    // Device Name inside Combo Box
    std::wstring deviceName = L"无可用麦克风";
    if (selectedDeviceIndex_ >= 0 && static_cast<size_t>(selectedDeviceIndex_) < devices_.size()) {
        deviceName = devices_[selectedDeviceIndex_].name;
    }
    RECT deviceTextRect{l.deviceCombo.left + Scale(32), l.deviceCombo.top, l.deviceCombo.right - Scale(28), l.deviceCombo.bottom};
    DrawTextBox(memDc, fontBody_, comboDisabled ? ui::kColorRefDim : ui::kColorRefText, deviceTextRect,
        deviceName.c_str(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    // dB Scale Labels under Level Meter
    struct DbMark { float db; const wchar_t* label; };
    const DbMark dbMarks[] = {
        {-48.0f, L"-48"},
        {-24.0f, L"-24"},
        {-12.0f, L"-12"},
        {-6.0f,  L"-6"},
        {0.0f,   L"0"},
    };
    const int meterW = l.meterTrack.right - l.meterTrack.left;
    for (const auto& mark : dbMarks) {
        const float pos = (mark.db + 54.0f) / 54.0f;
        const int cx = l.meterTrack.left + static_cast<int>(std::lround(meterW * pos));
        const bool isRightEdge = (mark.db == 0.0f);
        RECT rc{
            isRightEdge ? cx - Scale(24) : cx - Scale(14),
            l.meterLabels.top,
            isRightEdge ? cx : cx + Scale(14),
            l.meterLabels.bottom,
        };
        DrawTextBox(memDc, fontTiny_, ui::kColorRefDim, rc, mark.label,
            (isRightEdge ? DT_RIGHT : DT_CENTER) | DT_VCENTER | DT_SINGLELINE);
    }

    // Volume Header
    RECT volLabel{l.deviceCombo.left, l.controlCard.top + Scale(13), l.deviceCombo.left + Scale(120), l.controlCard.top + Scale(33)};
    DrawTextBox(memDc, fontSmall_, ui::kColorRefSubtle, volLabel, L"监听音量",
        DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    wchar_t volText[16];
    std::swprintf(volText, 16, L"%d%%", volumePercent_);
    const COLORREF volColor = volumePercent_ > 300
        ? ui::kColorRefWarning
        : volumePercent_ > 100 ? ui::kColorRefAccent : ui::kColorRefText;
    DrawTextBox(memDc, fontValue_, volColor, l.volumeValue, volText,
        DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    // Slider Scale Labels (0% / 100% / 800%)
    RECT leftScale{l.sliderTrack.left, l.unityLabel.top, l.sliderTrack.left + Scale(40), l.unityLabel.bottom};
    RECT rightScale{l.sliderTrack.right - Scale(46), l.unityLabel.top, l.sliderTrack.right, l.unityLabel.bottom};
    DrawTextBox(memDc, fontTiny_, ui::kColorRefDim, leftScale, L"0%", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    const bool unityHot = hoverControl_ == ControlId::UnityLabel || volumePercent_ == 100;
    DrawTextBox(memDc, fontTiny_, unityHot ? ui::kColorRefAccent : ui::kColorRefSubtle, l.unityLabel, L"100%",
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextBox(memDc, fontTiny_, ui::kColorRefDim, rightScale, L"800%", DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    // Noise Gate Text
    RECT gateTitle{l.deviceCombo.left, l.gateRow.top + Scale(3), l.gateSwitch.left - Scale(12), l.gateRow.top + Scale(22)};
    RECT gateSub{l.deviceCombo.left, l.gateRow.top + Scale(21), l.gateSwitch.left - Scale(12), l.gateRow.bottom - Scale(2)};
    DrawTextBox(memDc, fontBody_, ui::kColorRefText, gateTitle, L"轻量噪声门", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    DrawTextBox(memDc, fontTiny_, ui::kColorRefDim, gateSub, L"静音间隙自动压低底噪", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Action Button Label
    const wchar_t* btnLabel = starting_ ? L"正在启动…" : running_ ? L"停止监听" : L"开始监听";
    const int btnTextW = MeasureTextWidth(memDc, fontBodyBold_, btnLabel);
    const int btnW = l.actionButton.right - l.actionButton.left;
    const int iconSize = starting_ ? 0 : Scale(14);
    const int iconGap = starting_ ? 0 : Scale(8);
    const int textLeft = l.actionButton.left + (btnW - (iconSize + iconGap + btnTextW)) / 2 + iconSize + iconGap;
    RECT btnTextRect{textLeft, l.actionButton.top, l.actionButton.right, l.actionButton.bottom};
    const COLORREF btnTextColor = actionDisabled
        ? ui::kColorRefDim
        : running_ ? ui::kColorRefText : ui::kColorRefAccentDark;
    DrawTextBox(memDc, fontBodyBold_, btnTextColor, btnTextRect, btnLabel, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Footer Hint
    DrawTextBox(memDc, fontTiny_, ui::kColorRefDim, l.footer, L"共享低延迟 · 建议使用有线耳机",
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
        g.Clear(ui::colors::Card());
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
                ui::FillRoundedRect(g, ui::ToRectF(itemRect), ScaleF(6.0f), ui::colors::ControlHover());
            } else if (selected) {
                ui::FillRoundedRect(g, ui::ToRectF(itemRect), ScaleF(6.0f), ui::colors::AccentTint(160));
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

        // Scrollbar indicator if list overflows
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
            selected ? ui::kColorRefAccent : ui::kColorRefText,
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
    swap(fontBodyBold_, CreateUiFont(Scale(14), FW_SEMIBOLD, L"Microsoft YaHei UI"));
    swap(fontSmall_, CreateUiFont(Scale(12), FW_NORMAL, L"Microsoft YaHei UI"));
    swap(fontTiny_, CreateUiFont(Scale(11), FW_NORMAL, L"Microsoft YaHei UI"));
    swap(fontValue_, CreateUiFont(Scale(19), FW_SEMIBOLD, L"Segoe UI"));
    swap(fontBadge_, CreateUiFont(Scale(11), FW_SEMIBOLD, L"Segoe UI"));
}

int AppWindow::Scale(int value) const {
    return MulDiv(value, static_cast<int>(dpi_), 96);
}

float AppWindow::ScaleF(float value) const {
    return value * static_cast<float>(dpi_) / 96.0f;
}
