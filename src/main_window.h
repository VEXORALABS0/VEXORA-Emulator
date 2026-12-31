// VEXORA Emulator - Win32 borderless window + DirectX 11 swapchain host.
#pragma once
#include "common.h"
#include "imgui.h"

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

// Uploads a straight-alpha RGBA8 buffer as a D3D11 texture and returns it as an
// ImTextureID for ImDrawList::AddImage. Requires the DX11 ImGui backend to be
// initialized (after ImGui_ImplDX11_Init). Returns nullptr on failure.
ImTextureID CreateTextureRGBA(const unsigned char* rgba, int w, int h);
void DestroyTexture(ImTextureID tex);

}  // namespace vx
