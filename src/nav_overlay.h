// VEXORA Emulator - floating Android navigation pill (Back / Home / Recents).
// Native layered child window so it renders above the embedded emulator child HWND,
// which paints over the D3D11 ImGui shell.
#pragma once
#include "common.h"
#include <functional>

namespace vx {

class NavOverlay {
 public:
  NavOverlay() = default;
  ~NavOverlay();
  NavOverlay(const NavOverlay&) = delete;
  NavOverlay& operator=(const NavOverlay&) = delete;

  // onKey receives Android keycodes 4 (Back), 3 (Home), 187 (Recents).
  bool Create(HWND parent, std::function<void(int)> onKey, std::function<bool()> isEnabled);
  void Destroy();

  // Call once per frame with the Android viewport rect in parent client pixels.
  void Update(const RECT& viewportPx, bool visible);
  bool Exists() const;

  struct Impl;  // defined in nav_overlay.cpp (window proc needs access)

 private:
  Impl* impl_ = nullptr;
};

}  // namespace vx
