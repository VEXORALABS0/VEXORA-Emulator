// VEXORA Emulator - Win32 borderless window + DirectX 11 swapchain host.
#pragma once
#include "common.h"

// MinGW's winuser.h defines IsMaximized as a macro alias of IsZoomed; clear it so
// vx::IsMaximized is a real function in every translation unit.
#ifdef IsMaximized
#undef IsMaximized
#endif

namespace vx {

class App;

// Creates the window + D3D11 device, runs app.Init()/app.Frame()/app.Shutdown(), returns exit code.
int RunMainWindow(HINSTANCE instance, App& app);

void ToggleMaximize(HWND hwnd);
bool IsMaximized(HWND hwnd);

// Borderless monitor fullscreen with saved placement restore.
void SetWindowFullscreen(HWND hwnd, bool fullscreen);

}  // namespace vx
