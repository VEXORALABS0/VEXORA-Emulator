// VEXORA Emulator - raw-input gaming keymapper (WASD d-pad, mouse aim, tap keys).
#pragma once
#include "common.h"
#include "config.h"
#include "touch_injector.h"
#include <array>
#include <functional>

namespace vx {

class Keymapper {
 public:
  Keymapper() = default;

  // Registers for background raw keyboard + mouse input on hwnd.
  bool Init(HWND hwnd);
  void Shutdown();

  void SetInjector(TouchInjector* injector) { injector_ = injector; }
  void SetViewportPx(RECT px) { viewport_ = px; }
  RECT ViewportPx() const { return viewport_; }

  void SetProfile(const KeymapProfile& p) { profile_ = p; }
  KeymapProfile& Profile() { return profile_; }
  const KeymapProfile& Profile() const { return profile_; }

  // Master enable: when false every key is ignored and all touches are released.
  void SetEnabled(bool enabled);
  bool Enabled() const { return enabled_; }

  // WM_INPUT entry point. Returns true when the input was consumed by the keymapper.
  bool HandleRawInput(HRAWINPUT raw);

  // Call once per frame (drives d-pad vector, aim deltas, real cursor hide state).
  void Update(float dt);

  void OnFocusLost();
  void ReleaseAll();

  // Overlay (keymap editor) state.
  bool OverlayActive() const { return overlay_; }
  void SetOverlay(bool on);
  void SetOverlayToggleCallback(std::function<void(bool)> cb) { overlayCb_ = std::move(cb); }

  // Mouse-look capture state (right mouse button hold, F1 exits).
  bool AimActive() const { return aimHeld_ || aimLatched_; }
  bool CursorHidden() const { return AimActive() && enabled_; }

 private:
  void SetAim(bool held);
  void HandleKey(int vk, bool down);
  void HandleMouseButton(int vk, bool down);
  void HandleMouseMove(int dx, int dy);
  void TickDpad();
  void TickAim(float dt);
  void TapAt(float nx, float ny);

  TouchInjector* injector_ = nullptr;
  HWND hwnd_ = nullptr;
  KeymapProfile profile_;
  RECT viewport_{0, 0, 1280, 720};

  bool enabled_ = false;
  bool overlay_ = false;
  std::function<void(bool)> overlayCb_;

  std::array<bool, 256> keyDown_{};
  bool dpadTouchActive_ = false;
  float dpadCurX_ = 0, dpadCurY_ = 0;  // normalized touch position while active

  bool aimHeld_ = false;      // right mouse button held
  bool aimLatched_ = false;   // sticky aim capture
  bool aimTouchDown_ = false;
  float aimX_ = 0, aimY_ = 0; // normalized look touch position
  float aimAccX_ = 0, aimAccY_ = 0;  // accumulated raw pixel deltas for this frame
  bool lmbDown_ = false;

  UINT64 lastCursorClip_ = 0;
};

}  // namespace vx
