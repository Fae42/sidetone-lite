#include "app_window.h"

#include "com_utils.h"
#include "resource.h"
#include "settings.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

namespace {
constexpr wchar_t kClassName[] = L"JiantingWindow";
constexpr UINT kAudioMessage = WM_APP + 1;
constexpr UINT kDeviceMessage = WM_APP + 2;
constexpr UINT_PTR kMeterTimerId = 1;
constexpr UINT kMeterIntervalMs = 33;

constexpr int kDevice = 1001;
constexpr int kVolume = 1002;
constexpr int kGate = 1003;
constexpr int kStart = 1004;
constexpr int kStatus = 1005;
constexpr int kInputLabel = 1006;
constexpr int kVolumeLabel = 1007;
constexpr int kVolumeValue = 1008;
constexpr int kFooter = 1009;

constexpr DWORD kDeviceState = 1;
constexpr DWORD kDeviceAdded = 2;
constexpr DWORD kDeviceRemoved = 3;
constexpr DWORD kDefaultChanged = 4;

constexpr int kClientWidth = 360;
constexpr int kClientHeight = 304;

constexpr COLORREF kBackground = RGB(15, 17, 16);
constexpr COLORREF kControl = RGB(27, 31, 28);
constexpr COLORREF kText = RGB(231, 235, 232);
constexpr COLORREF kMuted = RGB(139, 150, 143);
constexpr COLORREF kAccent = RGB(124, 226, 167);
constexpr COLORREF kWarning = RGB(242, 201, 119);
constexpr COLORREF kError = RGB(242, 129, 119);
constexpr COLORREF kBorder = RGB(53, 63, 56);

struct AudioMessage {
    AudioState state;
    std::wstring text;
};

struct DeviceChangeMessage {
    DWORD kind;
    std::wstring id;
};

float PeakToMeterLevel(float peak) noexcept {
    if (peak <= 0.0001f) {
        return 0.0f;
    }
    const float db = 20.0f * std::log10(peak);
    return std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
}

HWND MakeControl(
    DWORD extendedStyle,
    const wchar_t* className,
    const wchar_t* text,
    DWORD style,
    int id,
    HWND parent,
    HINSTANCE instance) {
    return CreateWindowExW(
        extendedStyle, className, text, WS_CHILD | WS_VISIBLE | style,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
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
    engine_.Stop();
    DeleteObject(font_);
    DeleteObject(smallFont_);
    DeleteObject(backgroundBrush_);
    DeleteObject(controlBrush_);
}

bool AppWindow::Create(HINSTANCE instance) {
    instance_ = instance;
    WNDCLASSW windowClass{};
    windowClass.hInstance = instance_;
    windowClass.lpszClassName = kClassName;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APPICON));
    if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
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
        L"监听",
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
        if (!IsDialogMessageW(window_, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return static_cast<int>(message.wParam);
}

LRESULT CALLBACK AppWindow::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    AppWindow* self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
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

void AppWindow::AudioEvent(AudioState state, const std::wstring& message, void* context) {
    auto* self = static_cast<AppWindow*>(context);
    auto event = std::make_unique<AudioMessage>(AudioMessage{state, message});
    if (PostMessageW(self->window_, kAudioMessage, 0, reinterpret_cast<LPARAM>(event.get()))) {
        event.release();
    }
}

LRESULT AppWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        OnCreate();
        return 0;
    case WM_COMMAND:
        OnCommand(LOWORD(wParam));
        return 0;
    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(lParam) == volumeSlider_) {
            const UINT code = LOWORD(wParam);
            const bool persist = (code == TB_ENDTRACK || code == TB_THUMBPOSITION ||
                code == TB_PAGEUP || code == TB_PAGEDOWN || code == TB_LINEUP ||
                code == TB_LINEDOWN || code == TB_TOP || code == TB_BOTTOM);
            UpdateVolume(persist);
        }
        return 0;
    case WM_TIMER:
        if (wParam == kMeterTimerId) {
            OnTimer();
        }
        return 0;
    case kAudioMessage: {
        std::unique_ptr<AudioMessage> event(reinterpret_cast<AudioMessage*>(lParam));
        if (event->state == AudioState::Error) {
            StopMeterTimer();
            engine_.Stop();
            running_ = false;
            SetRunningUi(false);
            UpdateFooter(true);
            SetStatus(event->text, 2);
        } else if (event->state == AudioState::Running) {
            running_ = true;
            SetRunningUi(true);
            StartMeterTimer();
            UpdateFooter(true);
            SetStatus(event->text, 1);
        } else {
            StopMeterTimer();
            running_ = false;
            SetRunningUi(false);
            UpdateFooter(true);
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
    case WM_ERASEBKGND: {
        RECT rectangle;
        GetClientRect(window_, &rectangle);
        FillRect(reinterpret_cast<HDC>(wParam), &rectangle, backgroundBrush_);
        return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window_, &paint);
        const COLORREF color = statusKind_ == 1 ? kAccent : statusKind_ == 2 ? kError : kMuted;
        HBRUSH brush = CreateSolidBrush(color);
        RECT dot{Scale(24), Scale(23), Scale(32), Scale(31)};
        FillRect(dc, &dot, brush);
        DeleteObject(brush);

        HPEN pen = CreatePen(PS_SOLID, 1, kBorder);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        MoveToEx(dc, Scale(24), Scale(49), nullptr);
        LineTo(dc, Scale(336), Scale(49));
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(pen);

        DrawMeter(dc);
        EndPaint(window_, &paint);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetBkMode(dc, TRANSPARENT);
        const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
        if (id == kFooter) {
            SetTextColor(dc, footerWarning_ ? kError : kMuted);
        } else if (id == kInputLabel || id == kVolumeLabel) {
            SetTextColor(dc, kMuted);
        } else {
            SetTextColor(dc, kText);
        }
        return reinterpret_cast<LRESULT>(backgroundBrush_);
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetBkColor(dc, kControl);
        SetTextColor(dc, kText);
        return reinterpret_cast<LRESULT>(controlBrush_);
    }
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kText);
        return reinterpret_cast<LRESULT>(backgroundBrush_);
    }
    case WM_NOTIFY: {
        auto& draw = *reinterpret_cast<NMCUSTOMDRAW*>(lParam);
        if (draw.hdr.hwndFrom != volumeSlider_ || draw.hdr.code != NM_CUSTOMDRAW) {
            return 0;
        }
        if (draw.dwDrawStage == CDDS_PREPAINT) {
            return CDRF_NOTIFYITEMDRAW;
        }
        if (draw.dwDrawStage != CDDS_ITEMPREPAINT) {
            return CDRF_DODEFAULT;
        }
        if (draw.dwItemSpec == TBCD_THUMB) {
            HBRUSH brush = CreateSolidBrush(kAccent);
            HPEN pen = CreatePen(PS_SOLID, 1, kAccent);
            HGDIOBJ oldBrush = SelectObject(draw.hdc, brush);
            HGDIOBJ oldPen = SelectObject(draw.hdc, pen);
            RoundRect(draw.hdc, draw.rc.left, draw.rc.top, draw.rc.right, draw.rc.bottom, Scale(6), Scale(6));
            SelectObject(draw.hdc, oldBrush);
            SelectObject(draw.hdc, oldPen);
            DeleteObject(brush);
            DeleteObject(pen);
            return CDRF_SKIPDEFAULT;
        }
        if (draw.dwItemSpec == TBCD_CHANNEL) {
            RECT thumb{};
            SendMessageW(volumeSlider_, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&thumb));
            RECT track = draw.rc;
            const int centerY = (track.top + track.bottom) / 2;
            track.top = centerY - Scale(1);
            track.bottom = centerY + Scale(2);
            HBRUSH background = CreateSolidBrush(kBorder);
            FillRect(draw.hdc, &track, background);
            DeleteObject(background);
            track.right = std::min(track.right, (thumb.left + thumb.right) / 2);
            if (track.right > track.left) {
                HBRUSH played = CreateSolidBrush(kAccent);
                FillRect(draw.hdc, &track, played);
                DeleteObject(played);
            }
            return CDRF_SKIPDEFAULT;
        }
        return CDRF_DODEFAULT;
    }
    case WM_DRAWITEM:
        DrawItem(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam));
        return TRUE;
    case WM_DPICHANGED: {
        const auto* suggested = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(window_, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOACTIVATE | SWP_NOZORDER);
        dpi_ = HIWORD(wParam);
        UpdateFonts();
        Layout();
        InvalidateRect(window_, nullptr, TRUE);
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
        SetWindowPos(window_, nullptr, 0, 0,
            rectangle.right - rectangle.left,
            rectangle.bottom - rectangle.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    backgroundBrush_ = CreateSolidBrush(kBackground);
    controlBrush_ = CreateSolidBrush(kControl);
    BOOL dark = TRUE;
    if (FAILED(DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark)))) {
        DwmSetWindowAttribute(window_, 19, &dark, sizeof(dark));
    }

    const settings::AppSettings loaded = settings::LoadSettings();
    rememberedInputId_ = loaded.inputId;
    volumePercent_ = loaded.volumePercent;
    gateEnabled_ = loaded.noiseGate;

    wchar_t volumeText[16];
    std::swprintf(volumeText, 16, L"%d%%", volumePercent_);

    statusText_ = MakeControl(0, L"STATIC", L"正在准备", SS_LEFT, kStatus, window_, instance_);
    inputLabel_ = MakeControl(0, L"STATIC", L"麦克风", SS_LEFT, kInputLabel, window_, instance_);
    volumeLabel_ = MakeControl(0, L"STATIC", L"监听音量", SS_LEFT, kVolumeLabel, window_, instance_);
    volumeValue_ = MakeControl(0, L"STATIC", volumeText, SS_RIGHT, kVolumeValue, window_, instance_);
    footerText_ = MakeControl(0, L"STATIC", L"共享低延迟 · 请使用耳机", SS_LEFT, kFooter, window_, instance_);
    deviceCombo_ = MakeControl(0, WC_COMBOBOXW, nullptr, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, kDevice, window_, instance_);
    volumeSlider_ = MakeControl(0, TRACKBAR_CLASSW, nullptr, TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, kVolume, window_, instance_);
    gateCheck_ = MakeControl(0, L"BUTTON", L"轻量噪声门", BS_OWNERDRAW | WS_TABSTOP, kGate, window_, instance_);
    startButton_ = MakeControl(0, L"BUTTON", L"开始监听", BS_OWNERDRAW | WS_TABSTOP, kStart, window_, instance_);

    SetWindowTheme(deviceCombo_, L"DarkMode_CFD", nullptr);
    SetWindowTheme(volumeSlider_, L"DarkMode_Explorer", nullptr);
    SendMessageW(volumeSlider_, TBM_SETRANGE, TRUE, MAKELONG(0, 800));
    SendMessageW(volumeSlider_, TBM_SETPOS, TRUE, volumePercent_);
    SendMessageW(gateCheck_, BM_SETCHECK, gateEnabled_ ? BST_CHECKED : BST_UNCHECKED, 0);
    engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
    engine_.SetNoiseGateEnabled(gateEnabled_);
    SendMessageW(deviceCombo_, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Scale(24));

    UpdateFonts();
    Layout();
    UpdateFooter(true);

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
        SetStatus(L"无法监视音频设备变化，已禁用监听", 2);
        EnableWindow(startButton_, FALSE);
    }
}

void AppWindow::OnCommand(int id) {
    if (id == kStart) {
        ToggleListening();
    } else if (id == kGate) {
        gateEnabled_ = !gateEnabled_;
        SendMessageW(gateCheck_, BM_SETCHECK, gateEnabled_ ? BST_CHECKED : BST_UNCHECKED, 0);
        engine_.SetNoiseGateEnabled(gateEnabled_);
        PersistSettings();
        InvalidateRect(gateCheck_, nullptr, FALSE);
    }
}

void AppWindow::OnTimer() {
    if (!running_) {
        StopMeterTimer();
        return;
    }

    const float peak = engine_.TakeInputPeak();
    const float targetLevel = PeakToMeterLevel(peak);
    if (targetLevel >= meterLevel_) {
        meterLevel_ = targetLevel;
    } else {
        meterLevel_ *= 0.82f;
        if (meterLevel_ < 0.005f) {
            meterLevel_ = 0.0f;
        }
    }
    if (peak >= meterPeak_) {
        meterPeak_ = peak;
    } else {
        meterPeak_ *= 0.85f;
        if (meterPeak_ < 0.005f) {
            meterPeak_ = 0.0f;
        }
    }

    const RECT meter = MeterRect();
    InvalidateRect(window_, &meter, FALSE);
    UpdateFooter(false);
}

void AppWindow::OnDestroy() {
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

void AppWindow::OnDeviceChange(DWORD kind, const wchar_t* id) {
    if (kind == kDefaultChanged) {
        if (running_) {
            StopListening();
            SetStatus(L"默认输出已变化，请重新开始", 2);
        }
        return;
    }
    if ((kind == kDeviceRemoved || kind == kDeviceState) && running_ && activeInputId_ == id) {
        StopListening();
        SetStatus(L"所选麦克风已断开或停用", 2);
        return;
    }
    if (!running_) {
        RefreshDevices();
    }
}

void AppWindow::RefreshDevices() {
    if (running_) {
        return;
    }
    std::wstring preferred = activeInputId_;
    const LRESULT oldSelection = SendMessageW(deviceCombo_, CB_GETCURSEL, 0, 0);
    if (preferred.empty() && oldSelection != CB_ERR) {
        const LRESULT oldIndex = SendMessageW(deviceCombo_, CB_GETITEMDATA, oldSelection, 0);
        if (oldIndex != CB_ERR && static_cast<size_t>(oldIndex) < devices_.size()) {
            preferred = devices_[oldIndex].id;
        }
    }
    if (preferred.empty()) {
        preferred = rememberedInputId_;
    }

    std::wstring error;
    if (!engine_.ListInputs(devices_, error)) {
        SetStatus(error, 2);
        EnableWindow(startButton_, FALSE);
        return;
    }
    SendMessageW(deviceCombo_, CB_RESETCONTENT, 0, 0);
    LRESULT selection = 0;
    for (size_t index = 0; index < devices_.size(); ++index) {
        const LRESULT item = SendMessageW(deviceCombo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(devices_[index].name.c_str()));
        SendMessageW(deviceCombo_, CB_SETITEMDATA, item, index);
        if (devices_[index].id == preferred) {
            selection = item;
        }
    }
    if (devices_.empty()) {
        EnableWindow(startButton_, FALSE);
        SetStatus(L"没有可用麦克风", 2);
    } else {
        SendMessageW(deviceCombo_, CB_SETCURSEL, selection, 0);
        EnableWindow(startButton_, notifier_ != nullptr);
        SetStatus(notifier_ ? L"就绪" : L"无法监视音频设备变化，已禁用监听", notifier_ ? 0 : 2);
    }
}

void AppWindow::ToggleListening() {
    if (running_) {
        StopListening();
        return;
    }
    if (!notifier_) {
        SetStatus(L"无法监视音频设备变化，已禁用监听", 2);
        return;
    }
    const LRESULT selection = SendMessageW(deviceCombo_, CB_GETCURSEL, 0, 0);
    if (selection == CB_ERR) {
        SetStatus(L"请选择麦克风", 2);
        return;
    }
    const LRESULT index = SendMessageW(deviceCombo_, CB_GETITEMDATA, selection, 0);
    if (index == CB_ERR || static_cast<size_t>(index) >= devices_.size()) {
        SetStatus(L"麦克风选择已失效", 2);
        return;
    }

    EnableWindow(startButton_, FALSE);
    SetWindowTextW(startButton_, L"启动中…");
    SetStatus(L"正在启动音频", 0);
    std::wstring statusOrError;
    volumePercent_ = static_cast<int>(SendMessageW(volumeSlider_, TBM_GETPOS, 0, 0));
    engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
    engine_.SetNoiseGateEnabled(gateEnabled_);
    activeInputId_ = devices_[index].id;
    if (engine_.Start(activeInputId_, AudioEvent, this, statusOrError)) {
        rememberedInputId_ = activeInputId_;
        PersistSettings();
        running_ = true;
        SetRunningUi(true);
        StartMeterTimer();
        UpdateFooter(true);
        SetStatus(statusOrError, 1);
    } else {
        activeInputId_.clear();
        running_ = false;
        StopMeterTimer();
        SetRunningUi(false);
        UpdateFooter(true);
        SetStatus(statusOrError, 2);
    }
}

void AppWindow::StopListening() {
    EnableWindow(startButton_, FALSE);
    StopMeterTimer();
    engine_.Stop();
    running_ = false;
    activeInputId_.clear();
    SetRunningUi(false);
    UpdateFooter(true);
    RefreshDevices();
    SetStatus(L"已停止", 0);
}

void AppWindow::SetRunningUi(bool running) {
    const bool canStart = notifier_ != nullptr && !devices_.empty();
    EnableWindow(deviceCombo_, !running && canStart);
    EnableWindow(startButton_, running || canStart);
    SetWindowTextW(startButton_, running ? L"停止监听" : L"开始监听");
    InvalidateRect(startButton_, nullptr, FALSE);
}

void AppWindow::SetStatus(const std::wstring& text, int kind) {
    statusKind_ = kind;
    SetWindowTextW(statusText_, text.c_str());
    InvalidateRect(window_, nullptr, FALSE);
}

void AppWindow::UpdateVolume(bool persist) {
    volumePercent_ = static_cast<int>(SendMessageW(volumeSlider_, TBM_GETPOS, 0, 0));
    wchar_t text[16];
    std::swprintf(text, 16, L"%d%%", volumePercent_);
    SetWindowTextW(volumeValue_, text);
    engine_.SetVolume(static_cast<float>(volumePercent_) / 100.0f);
    if (persist) {
        PersistSettings();
    }
    InvalidateRect(volumeSlider_, nullptr, FALSE);
}

void AppWindow::PersistSettings() {
    settings::SaveSettings(settings::AppSettings{rememberedInputId_, volumePercent_, gateEnabled_});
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
    if (window_) {
        const RECT meter = MeterRect();
        InvalidateRect(window_, &meter, FALSE);
    }
}

void AppWindow::UpdateFooter(bool force) {
    std::wstring text = L"共享低延迟 · 请使用耳机";
    bool warning = false;
    if (running_) {
        const MicHealth health = engine_.GetMicHealth();
        if (health.muted) {
            text = L"警告：Windows 麦克风已静音";
            warning = true;
        } else if (health.volumePercent >= 0) {
            wchar_t buffer[64];
            std::swprintf(buffer, 64, L"系统麦 %d%% · 共享低延迟 · 请使用耳机", health.volumePercent);
            text = buffer;
        }
    }
    if (force || text != lastFooterText_ || warning != footerWarning_) {
        lastFooterText_ = text;
        footerWarning_ = warning;
        SetWindowTextW(footerText_, text.c_str());
        InvalidateRect(footerText_, nullptr, TRUE);
    }
}

RECT AppWindow::MeterRect() const {
    return RECT{Scale(24), Scale(122), Scale(336), Scale(128)};
}

void AppWindow::DrawMeter(HDC dc) {
    const RECT bar = MeterRect();
    const int width = bar.right - bar.left;
    const int height = bar.bottom - bar.top;
    const int radius = std::min(Scale(4), height);

    HBRUSH trackBrush = CreateSolidBrush(kControl);
    HPEN trackPen = CreatePen(PS_SOLID, 1, kControl);
    HGDIOBJ oldBrush = SelectObject(dc, trackBrush);
    HGDIOBJ oldPen = SelectObject(dc, trackPen);
    RoundRect(dc, bar.left, bar.top, bar.right, bar.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(trackBrush);
    DeleteObject(trackPen);

    if (meterLevel_ <= 0.005f) {
        return;
    }

    const int fillWidth = std::max(height, static_cast<int>(std::lround(width * std::clamp(meterLevel_, 0.0f, 1.0f))));
    const COLORREF fillColor = meterPeak_ >= 0.95f ? kError : meterPeak_ >= 0.7f ? kWarning : kAccent;
    HBRUSH fillBrush = CreateSolidBrush(fillColor);
    HPEN fillPen = CreatePen(PS_SOLID, 1, fillColor);
    oldBrush = SelectObject(dc, fillBrush);
    oldPen = SelectObject(dc, fillPen);
    RoundRect(dc, bar.left, bar.top, std::min(bar.right, bar.left + fillWidth), bar.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(fillBrush);
    DeleteObject(fillPen);
}

void AppWindow::UpdateFonts() {
    HFONT oldFont = font_;
    HFONT oldSmallFont = smallFont_;
    font_ = CreateFontW(-Scale(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    smallFont_ = CreateFontW(-Scale(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    const HWND normal[] = {statusText_, deviceCombo_, volumeValue_, gateCheck_, startButton_};
    for (HWND control : normal) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    const HWND small[] = {inputLabel_, volumeLabel_, footerText_};
    for (HWND control : small) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont_), TRUE);
    }
    DeleteObject(oldFont);
    DeleteObject(oldSmallFont);
}

void AppWindow::Layout() {
    SendMessageW(deviceCombo_, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Scale(24));
    SetWindowPos(statusText_, nullptr, Scale(42), Scale(18), Scale(294), Scale(22), SWP_NOZORDER);
    SetWindowPos(inputLabel_, nullptr, Scale(24), Scale(61), Scale(312), Scale(18), SWP_NOZORDER);
    SetWindowPos(deviceCombo_, nullptr, Scale(24), Scale(82), Scale(312), Scale(180), SWP_NOZORDER);
    // Input level meter sits at y = 122..128 (drawn in WM_PAINT).
    SetWindowPos(volumeLabel_, nullptr, Scale(24), Scale(143), Scale(180), Scale(18), SWP_NOZORDER);
    SetWindowPos(volumeValue_, nullptr, Scale(268), Scale(140), Scale(68), Scale(22), SWP_NOZORDER);
    SetWindowPos(volumeSlider_, nullptr, Scale(20), Scale(164), Scale(320), Scale(25), SWP_NOZORDER);
    SetWindowPos(gateCheck_, nullptr, Scale(24), Scale(199), Scale(180), Scale(24), SWP_NOZORDER);
    SetWindowPos(startButton_, nullptr, Scale(24), Scale(235), Scale(312), Scale(38), SWP_NOZORDER);
    SetWindowPos(footerText_, nullptr, Scale(24), Scale(281), Scale(312), Scale(16), SWP_NOZORDER);
}

void AppWindow::DrawItem(const DRAWITEMSTRUCT& item) {
    HDC dc = item.hDC;
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, font_);
    if (item.CtlID == kGate) {
        RECT box{item.rcItem.left, item.rcItem.top + Scale(4), item.rcItem.left + Scale(16), item.rcItem.top + Scale(20)};
        HBRUSH fill = CreateSolidBrush(gateEnabled_ ? kAccent : kControl);
        HPEN border = CreatePen(PS_SOLID, 1, gateEnabled_ ? kAccent : kBorder);
        HGDIOBJ oldBrush = SelectObject(dc, fill);
        HGDIOBJ oldPen = SelectObject(dc, border);
        RoundRect(dc, box.left, box.top, box.right, box.bottom, Scale(5), Scale(5));
        if (gateEnabled_) {
            HPEN check = CreatePen(PS_SOLID, Scale(2), kBackground);
            SelectObject(dc, check);
            MoveToEx(dc, box.left + Scale(4), box.top + Scale(8), nullptr);
            LineTo(dc, box.left + Scale(7), box.top + Scale(11));
            LineTo(dc, box.left + Scale(12), box.top + Scale(5));
            SelectObject(dc, border);
            DeleteObject(check);
        }
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(fill);
        DeleteObject(border);
        RECT text = item.rcItem;
        text.left += Scale(27);
        SetTextColor(dc, kText);
        DrawTextW(dc, L"轻量噪声门", -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (item.itemState & ODS_FOCUS) {
            RECT focus = item.rcItem;
            InflateRect(&focus, -Scale(2), -Scale(2));
            DrawFocusRect(dc, &focus);
        }
        return;
    }

    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const bool hot = (item.itemState & ODS_HOTLIGHT) != 0;
    const COLORREF fillColor = disabled ? kControl : running_ ? (hot ? RGB(35, 41, 37) : kControl) : pressed ? RGB(105, 198, 145) : hot ? RGB(143, 234, 181) : kAccent;
    const COLORREF textColor = disabled ? kMuted : running_ ? kText : kBackground;
    HBRUSH fill = CreateSolidBrush(fillColor);
    HPEN border = CreatePen(PS_SOLID, 1, running_ ? kBorder : fillColor);
    HGDIOBJ oldBrush = SelectObject(dc, fill);
    HGDIOBJ oldPen = SelectObject(dc, border);
    RoundRect(dc, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom, Scale(8), Scale(8));
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(fill);
    DeleteObject(border);

    wchar_t text[64];
    GetWindowTextW(item.hwndItem, text, 64);
    RECT textRectangle = item.rcItem;
    SetTextColor(dc, textColor);
    DrawTextW(dc, text, -1, &textRectangle, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (item.itemState & ODS_FOCUS) {
        RECT focus = item.rcItem;
        InflateRect(&focus, -Scale(4), -Scale(4));
        DrawFocusRect(dc, &focus);
    }
}

int AppWindow::Scale(int value) const {
    return MulDiv(value, static_cast<int>(dpi_), 96);
}
