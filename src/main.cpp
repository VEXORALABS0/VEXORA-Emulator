// VEXORA Emulator — application entry point (wWinMain).
// DPI awareness + COM init happen before the frontend creates its window.
#include <windows.h>
#include <objbase.h>

#include "ui/app.h"

#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#endif

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    // Per-monitor DPI v2 when available, else system DPI awareness.
    HMODULE user32 = GetModuleHandleW(L"user32");
    if (user32) {
        using SetCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        auto setCtx = reinterpret_cast<SetCtxFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));
        if (setCtx) {
            setCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        } else {
            SetProcessDPIAware();
        }
    } else {
        SetProcessDPIAware();
    }

    // COM is needed by the shell file dialogs (IFileDialog fallback path).
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool comInit = SUCCEEDED(hr);

    vexora::App app;
    int rc = app.run(hInst, nCmdShow);

    if (comInit) CoUninitialize();
    return rc;
}
