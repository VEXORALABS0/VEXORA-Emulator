// VEXORA Emulator - borderless Win32 window, DirectX 11 swapchain, ImGui frame loop.
#include "main_window.h"
#include "app.h"
#include "ui_theme.h"

#include <chrono>
#include <d3d11.h>
#include <dxgi.h>
#include <shellapi.h>
#include <windowsx.h>

#ifdef IsMaximized
#undef IsMaximized
#endif

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT)-4)
#endif

// ImGui's backend header intentionally leaves this declaration commented out.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace vx {
namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
App* g_app = nullptr;
HWND g_hwnd = nullptr;
bool g_running = true;

void CreateRenderTarget() {
  ID3D11Texture2D* back = nullptr;
  if (SUCCEEDED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back))) && back) {
    g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
    back->Release();
  }
}

void CleanupRenderTarget() {
  if (g_rtv) {
    g_rtv->Release();
    g_rtv = nullptr;
  }
}

bool CreateDeviceD3D(HWND hwnd) {
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 2;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  D3D_FEATURE_LEVEL got{};
  HRESULT hr = D3D11CreateDeviceAndSwapChain(
      nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_swap,
      &g_device, &got, &g_context);
  if (FAILED(hr)) {
    // Software rasterizer fallback so the shell still opens on VMs / headless GPUs.
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                       D3D11_SDK_VERSION, &sd, &g_swap, &g_device, &got, &g_context);
  }
  if (FAILED(hr)) return false;
  CreateRenderTarget();
  return g_rtv != nullptr;
}

void CleanupDeviceD3D() {
  CleanupRenderTarget();
  if (g_swap) {
    g_swap->Release();
    g_swap = nullptr;
  }
  if (g_context) {
    g_context->Release();
    g_context = nullptr;
  }
  if (g_device) {
    g_device->Release();
    g_device = nullptr;
  }
}

bool HasApkExtension(const std::wstring& path) {
  if (path.size() < 4) return false;
  const size_t slash = path.find_last_of(L"\\/");
  const size_t dot = path.find_last_of(L'.');
  if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return false;
  if (path.size() - dot != 4) return false;
  auto lower = [](wchar_t c) {
    return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c - L'A' + L'a') : c;
  };
  return lower(path[dot]) == L'.' && lower(path[dot + 1]) == L'a' && lower(path[dot + 2]) == L'p' &&
         lower(path[dot + 3]) == L'k';
}

LRESULT CALLBACK VexoraWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  // Raw input must be consumed before DefWindowProc (it handles buffer cleanup).
  if (msg == WM_INPUT) {
    if (g_app && lParam != 0) {
      g_app->km.HandleRawInput(reinterpret_cast<HRAWINPUT>(lParam));
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
  }

  // Drag-and-drop APK install (first dropped file).
  if (msg == WM_DROPFILES) {
    HDROP hdrop = reinterpret_cast<HDROP>(wParam);
    if (hdrop) {
      const UINT count = DragQueryFileW(hdrop, 0xFFFFFFFFu, nullptr, 0);
      if (count > 0) {
        const UINT len = DragQueryFileW(hdrop, 0, nullptr, 0);
        if (len > 0) {
          std::wstring path(len + 1, L'\0');
          const UINT copied = DragQueryFileW(hdrop, 0, path.data(), len + 1);
          path.resize(copied);
          if (copied > 0) {
            if (HasApkExtension(path)) {
              if (g_app) g_app->InstallApkFile(Narrow(path));
            } else if (g_app) {
              g_app->PostToast("Drop an .apk file to install", 2);
            }
          }
        }
      }
      DragFinish(hdrop);
    }
    return 0;
  }

  // F11 toggles borderless fullscreen; Escape exits fullscreen only.
  if (msg == WM_KEYDOWN) {
    if (wParam == VK_F11) {
      if (g_app) g_app->ToggleFullscreen();
      return 0;
    }
    if (wParam == VK_ESCAPE && g_app && g_app->showSettings) {
      g_app->showSettings = false;
      return 0;
    }
    if (wParam == VK_ESCAPE && g_app && g_app->fullscreen) {
      g_app->ToggleFullscreen();
      return 0;
    }
  }

  if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return TRUE;

  switch (msg) {
    case WM_NCCALCSIZE:
      if (wParam) return 0;
      break;
    case WM_NCACTIVATE:
      return TRUE;
    case WM_ERASEBKGND:
      return 1;
    case WM_GETMINMAXINFO: {
      auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
      MONITORINFO mi{};
      mi.cbSize = sizeof(mi);
      if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
        mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
        mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
        mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
        mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
        mmi->ptMaxTrackSize = mmi->ptMaxSize;
      }
      return 0;
    }
    case WM_NCHITTEST: {
      if (IsZoomed(hwnd)) return HTCLIENT;
      POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      RECT r{};
      GetWindowRect(hwnd, &r);
      const int border = 6;
      const bool left = p.x >= r.left && p.x < r.left + border;
      const bool right = p.x <= r.right && p.x > r.right - border;
      const bool top = p.y >= r.top && p.y < r.top + border;
      const bool bottom = p.y <= r.bottom && p.y > r.bottom - border;
      if (top && left) return HTTOPLEFT;
      if (top && right) return HTTOPRIGHT;
      if (bottom && left) return HTBOTTOMLEFT;
      if (bottom && right) return HTBOTTOMRIGHT;
      if (left) return HTLEFT;
      if (right) return HTRIGHT;
      if (top) return HTTOP;
      if (bottom) return HTBOTTOM;
      return HTCLIENT;
    }
    case WM_SETCURSOR: {
      if (LOWORD(lParam) == HTCLIENT && g_app && g_app->km.CursorHidden()) {
        SetCursor(nullptr);
        return TRUE;
      }
      break;
    }
    case WM_KILLFOCUS: {
      if (g_app) g_app->km.OnFocusLost();
      break;
    }
    case WM_SIZE: {
      if (wParam != SIZE_MINIMIZED && g_swap && g_device) {
        const UINT w = LOWORD(lParam);
        const UINT h = HIWORD(lParam);
        if (w > 0 && h > 0) {
          CleanupRenderTarget();
          g_swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
          CreateRenderTarget();
        }
      }
      break;
    }
    case WM_CLOSE: {
      g_running = false;
      DestroyWindow(hwnd);
      return 0;
    }
    case WM_DESTROY: {
      PostQuitMessage(0);
      return 0;
    }
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

void ToggleMaximize(HWND hwnd) {
  if (!hwnd) return;
  ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
}

bool IsMaximized(HWND hwnd) { return hwnd && IsZoomed(hwnd); }

void SetWindowFullscreen(HWND hwnd, bool fullscreen) {
  if (!hwnd) return;

  static HWND s_hwnd = nullptr;
  static bool s_fullscreen = false;
  static WINDOWPLACEMENT s_savedPlacement{};
  static LONG_PTR s_savedStyle = 0;

  if (s_hwnd != hwnd) {
    s_hwnd = hwnd;
    s_fullscreen = false;
    s_savedPlacement = WINDOWPLACEMENT{};
    s_savedPlacement.length = sizeof(WINDOWPLACEMENT);
    s_savedStyle = 0;
  }
  if (fullscreen == s_fullscreen) return;

  if (fullscreen) {
    s_savedPlacement = WINDOWPLACEMENT{};
    s_savedPlacement.length = sizeof(WINDOWPLACEMENT);
    GetWindowPlacement(hwnd, &s_savedPlacement);
    // Preserve non-frame style bits (WS_CLIPCHILDREN, WS_CLIPSIBLINGS) and drop
    // minimize state so F11 always lands on a normal fullscreen window even if
    // it was pressed while minimized.
    s_savedStyle = GetWindowLongPtrW(hwnd, GWL_STYLE) & ~static_cast<LONG_PTR>(WS_MINIMIZE);
    if (s_savedPlacement.showCmd == SW_SHOWMINIMIZED) s_savedPlacement.showCmd = SW_SHOWNORMAL;

    RECT target{};
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
      target = mi.rcMonitor;
    } else {
      GetWindowRect(hwnd, &target);
    }

    // Keep WS_CLIPCHILDREN: without it the DXGI parent swapchain paints over the
    // embedded emulator child and fullscreen shows an empty dark frame.
    const LONG_PTR frameBits = WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                               WS_SYSMENU | WS_BORDER | WS_DLGFRAME | WS_POPUP | WS_MINIMIZE;
    const LONG_PTR fsStyle = (s_savedStyle & ~frameBits) | WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN;
    SetWindowLongPtrW(hwnd, GWL_STYLE, fsStyle);
    ShowWindow(hwnd, SW_RESTORE);
    SetWindowPos(hwnd, HWND_TOP, target.left, target.top, target.right - target.left,
                 target.bottom - target.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    s_fullscreen = true;
    return;
  }

  SetWindowLongPtrW(hwnd, GWL_STYLE, s_savedStyle | WS_CLIPCHILDREN);
  if (s_savedPlacement.length == sizeof(WINDOWPLACEMENT)) {
    SetWindowPlacement(hwnd, &s_savedPlacement);
  }
  SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
               SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  SetForegroundWindow(hwnd);
  s_fullscreen = false;
}

int RunMainWindow(HINSTANCE instance, App& app) {
  // Per-monitor DPI awareness (resolved dynamically so older SDK headers still build).
  if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    auto setDpi = reinterpret_cast<SetDpiCtxFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));
    if (setDpi) {
      setDpi(reinterpret_cast<HANDLE>(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
    } else {
      SetProcessDPIAware();
    }
  }

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_CLASSDC;
  wc.lpfnWndProc = VexoraWndProc;
  wc.hInstance = instance;
  wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = nullptr;
  wc.lpszClassName = L"VexoraMainWindow";
  if (!RegisterClassExW(&wc)) return 1;

  RECT work{0, 0, 1280, 800};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int workW = work.right - work.left;
  const int workH = work.bottom - work.top;
  int winW = workW - 80;
  int winH = workH - 80;
  if (winW > 1440) winW = 1440;
  if (winH > 880) winH = 880;
  if (winW < 960) winW = workW;
  if (winH < 600) winH = workH;
  const int winX = work.left + (workW - winW) / 2;
  const int winY = work.top + (workH - winH) / 2;

  HWND hwnd = CreateWindowExW(0, L"VexoraMainWindow", L"VEXORA Emulator",
                              WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU |
                                  WS_CLIPCHILDREN,
                              winX, winY, winW, winH, nullptr, nullptr, instance, nullptr);
  if (!hwnd) {
    UnregisterClassW(L"VexoraMainWindow", instance);
    return 1;
  }
  DragAcceptFiles(hwnd, TRUE);
  g_hwnd = hwnd;
  g_app = &app;
  g_running = true;

  if (!CreateDeviceD3D(hwnd)) {
    DestroyWindow(hwnd);
    UnregisterClassW(L"VexoraMainWindow", instance);
    g_app = nullptr;
    return 1;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.ConfigWindowsMoveFromTitleBarOnly = true;
  ImGui_ImplWin32_Init(hwnd);
  ImGui_ImplDX11_Init(g_device, g_context);
  theme::ApplyStyle();

  if (!app.Init(hwnd, instance)) {
    app.Shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClassW(L"VexoraMainWindow", instance);
    g_app = nullptr;
    return 1;
  }

  ShowWindow(hwnd, SW_SHOW);
  UpdateWindow(hwnd);
  SetForegroundWindow(hwnd);

  using Clock = std::chrono::steady_clock;
  auto prev = Clock::now();

  while (g_running) {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) {
        g_running = false;
        break;
      }
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (!g_running) break;

    if (IsIconic(hwnd)) {
      SleepMs(16);
      prev = Clock::now();
      continue;
    }

    const auto frameStart = Clock::now();
    float dt = std::chrono::duration<float>(frameStart - prev).count();
    prev = frameStart;
    if (dt > 0.1f) dt = 0.1f;
    if (dt < 0.0001f) dt = 0.0001f;

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    app.Frame(dt);
    ImGui::Render();

    const ImVec4 clear = theme::ToVec4(theme::kBgDeep);
    const float clearColor[4] = {clear.x, clear.y, clear.z, 1.0f};
    g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
    g_context->ClearRenderTargetView(g_rtv, clearColor);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    g_swap->Present(app.config.vsync ? 1 : 0, 0);

    const int cap = app.config.fpsCap;
    if (cap > 0) {
      const float target = 1.0f / static_cast<float>(cap);
      const float spent = std::chrono::duration<float>(Clock::now() - frameStart).count();
      if (spent < target - 0.0005f) {
        const float remainingMs = (target - spent) * 1000.0f;
        if (remainingMs >= 1.0f) SleepMs(static_cast<int>(remainingMs));
      }
    }
  }

  app.Shutdown();
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  CleanupDeviceD3D();
  if (IsWindow(hwnd)) DestroyWindow(hwnd);
  g_hwnd = nullptr;
  g_app = nullptr;
  UnregisterClassW(L"VexoraMainWindow", instance);
  return 0;
}

}  // namespace vx
