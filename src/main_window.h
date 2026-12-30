// VEXORA Emulator - Win32 borderless window + DirectX 11 swapchain host.
#pragma once
#include "common.h"

namespace vx {

class App;

// Creates the window + D3D11 device, runs app.Init()/app.Frame()/app.Shutdown(), returns exit code.
int RunMainWindow(HINSTANCE instance, App& app);

void ToggleMaximize(HWND hwnd);
bool IsMaximized(HWND hwnd);

}  // namespace vx
