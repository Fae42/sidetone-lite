#include "app_window.h"
#include "ui_theme.h"

#include <objbase.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(comResult)) {
        return 1;
    }

    ui::GdiplusScope gdiplus;
    if (!gdiplus.valid()) {
        CoUninitialize();
        return 1;
    }

    AppWindow app;
    int result = 1;
    if (app.Create(instance)) {
        result = app.Run(showCommand);
    }
    CoUninitialize();
    return result;
}
