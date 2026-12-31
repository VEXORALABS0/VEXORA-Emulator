// VEXORA Emulator - raw-input gaming keymapper (WASD d-pad, mouse aim, tap keys).
#include "keymapper.h"

#include <algorithm>
#include <cmath>

namespace vx {
namespace {

float ClampF(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

TouchEvent MakeTouch(TouchEvent::Kind kind, int slot, float x = 0.0f, float y = 0.0f) {
  TouchEvent ev;
  ev.kind = kind;
  ev.slot = slot;
  ev.x = x;
  ev.y = y;
  return ev;
}

const KeymapControl* FindTapForVk(const KeymapProfile& profile, int vk) {
  if (vk <= 0) return nullptr;
  for (const KeymapControl& c : profile.controls) {
    if (c.kind == "tap" && c.vk == vk) return &c;
  }
  return nullptr;
}

void ClipToViewport(HWND hwnd, const RECT& viewportPx) {
  if (!hwnd) return;
  POINT tl{viewportPx.left, viewportPx.top};
  POINT br{viewportPx.right, viewportPx.bottom};
  if (!ClientToScreen(hwnd, &tl) || !ClientToScreen(hwnd, &br)) return;
  RECT clip{tl.x, tl.y, br.x, br.y};
  if (clip.right <= clip.left || clip.bottom <= clip.top) return;
  ClipCursor(&clip);
}

}  // namespace

bool Keymapper::Init(HWND hwnd) {
  hwnd_ = hwnd;
  RAWINPUTDEVICE rid[2] = {};
  rid[0].usUsagePage = 0x01;
  rid[0].usUsage = 0x06;  // keyboard
  rid[0].dwFlags = RIDEV_INPUTSINK;
  rid[0].hwndTarget = hwnd;
  rid[1].usUsagePage = 0x01;
  rid[1].usUsage = 0x02;  // mouse
  rid[1].dwFlags = RIDEV_INPUTSINK;
  rid[1].hwndTarget = hwnd;
  return RegisterRawInputDevices(rid, 2u, static_cast<UINT>(sizeof(RAWINPUTDEVICE))) == TRUE;
}

void Keymapper::Shutdown() {
  ReleaseAll();
  RAWINPUTDEVICE rid[2] = {};
  rid[0].usUsagePage = 0x01;
  rid[0].usUsage = 0x06;
  rid[0].dwFlags = RIDEV_REMOVE;
  rid[0].hwndTarget = nullptr;
  rid[1].usUsagePage = 0x01;
  rid[1].usUsage = 0x02;
  rid[1].dwFlags = RIDEV_REMOVE;
  rid[1].hwndTarget = nullptr;
  RegisterRawInputDevices(rid, 2u, static_cast<UINT>(sizeof(RAWINPUTDEVICE)));
  hwnd_ = nullptr;
}

void Keymapper::SetEnabled(bool enabled) {
  if (enabled_ == enabled) return;
  enabled_ = enabled;
  if (!enabled_) ReleaseAll();
}

bool Keymapper::HandleRawInput(HRAWINPUT raw) {
  if (!raw) return false;

  UINT size = 0;
  if (GetRawInputData(raw, RID_INPUT, nullptr, &size, static_cast<UINT>(sizeof(RAWINPUTHEADER))) ==
      static_cast<UINT>(-1)) {
    return false;
  }
  if (size < static_cast<UINT>(sizeof(RAWINPUTHEADER))) return false;

  std::vector<char> buffer(size);
  UINT read = GetRawInputData(raw, RID_INPUT, buffer.data(), &size,
                              static_cast<UINT>(sizeof(RAWINPUTHEADER)));
  if (read == static_cast<UINT>(-1) || read < static_cast<UINT>(sizeof(RAWINPUTHEADER))) {
    return false;
  }

  const RAWINPUT* ri = reinterpret_cast<const RAWINPUT*>(buffer.data());

  if (ri->header.dwType == RIM_TYPEKEYBOARD) {
    const RAWKEYBOARD& k = ri->data.keyboard;
    int vk = static_cast<int>(k.VKey);
    if (vk == 0 || vk == 0x00FF) return false;
    const bool down = (k.Flags & RI_KEY_BREAK) == 0;
    if (vk == VK_SHIFT) {
      vk = 0xA0;  // VK_LSHIFT
    } else if (vk == VK_CONTROL) {
      vk = 0xA2;  // VK_LCONTROL
    } else if (vk == VK_MENU) {
      vk = 0xA4;  // VK_LMENU
    }
    HandleKey(vk, down);
    if (vk == VK_F1) return true;
    if (vk == 0x57 || vk == 0x41 || vk == 0x53 || vk == 0x44) return true;  // W/A/S/D
    return FindTapForVk(profile_, vk) != nullptr;
  }

  if (ri->header.dwType == RIM_TYPEMOUSE) {
    const RAWMOUSE& m = ri->data.mouse;
    const USHORT btnFlags = m.usButtonFlags;
    const bool wasAiming = AimActive();
    bool consumed = false;

    if (btnFlags & RI_MOUSE_LEFT_BUTTON_DOWN) {
      if (wasAiming) consumed = true;
      HandleMouseButton(1, true);
    }
    if (btnFlags & RI_MOUSE_LEFT_BUTTON_UP) {
      if (wasAiming || lmbDown_) consumed = true;
      HandleMouseButton(1, false);
    }
    if (btnFlags & RI_MOUSE_RIGHT_BUTTON_DOWN) {
      if (enabled_ && !overlay_) consumed = true;
      HandleMouseButton(2, true);
    }
    if (btnFlags & RI_MOUSE_RIGHT_BUTTON_UP) {
      if (enabled_ && !overlay_) consumed = true;
      HandleMouseButton(2, false);
    }
    if (!(m.usFlags & MOUSE_MOVE_ABSOLUTE)) {
      if (AimActive() && enabled_ && !overlay_) {
        HandleMouseMove(static_cast<int>(m.lLastX), static_cast<int>(m.lLastY));
        consumed = true;
      }
    }
    return consumed && (wasAiming || AimActive());
  }

  return false;
}

void Keymapper::Update(float dt) {
  if (!enabled_) return;
  // Re-assert the cursor clip while aiming: a fullscreen toggle or window move can
  // drop the old clip rect, and aim deltas must stay inside the viewport.
  if (AimActive() && !overlay_) {
    const UINT64 now = GetTickCount64();
    if (now - lastCursorClip_ >= 200) {
      ClipToViewport(hwnd_, viewport_);
      lastCursorClip_ = (now != 0) ? now : 1;
    }
  }
  TickDpad();
  TickAim(dt);
}

void Keymapper::OnFocusLost() {
  ReleaseAll();
}

void Keymapper::ReleaseAll() {
  if (injector_ && injector_->Ready()) {
    if (dpadTouchActive_) {
      injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 0));
    }
    if (aimTouchDown_) {
      injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 1));
    }
  }
  dpadTouchActive_ = false;
  dpadCurX_ = 0.0f;
  dpadCurY_ = 0.0f;
  aimTouchDown_ = false;
  aimHeld_ = false;
  aimLatched_ = false;
  lmbDown_ = false;
  aimAccX_ = 0.0f;
  aimAccY_ = 0.0f;
  keyDown_.fill(false);
  lastCursorClip_ = 0;
  ClipCursor(nullptr);
}

void Keymapper::SetOverlay(bool on) {
  if (overlay_ == on) return;
  overlay_ = on;
  ReleaseAll();
  if (overlayCb_) overlayCb_(on);
}

void Keymapper::SetAim(bool held) {
  if (held) {
    const bool alreadyEntered = aimTouchDown_ || aimLatched_ || lastCursorClip_ != 0;
    if (!alreadyEntered) {
      if (injector_ && injector_->Ready()) {
        aimX_ = ClampF(profile_.aimAnchorX, 0.02f, 0.98f);
        aimY_ = ClampF(profile_.aimAnchorY, 0.02f, 0.98f);
        injector_->Enqueue(MakeTouch(TouchEvent::Kind::Down, 1, aimX_, aimY_));
        aimTouchDown_ = true;
      }
      aimAccX_ = 0.0f;
      aimAccY_ = 0.0f;
    }
    ClipToViewport(hwnd_, viewport_);
    lastCursorClip_ = GetTickCount64();
    if (lastCursorClip_ == 0) lastCursorClip_ = 1;
    return;
  }

  const bool wasActive = aimTouchDown_ || aimHeld_ || aimLatched_ || lastCursorClip_ != 0;
  if (!wasActive) return;
  if (aimTouchDown_ && injector_ && injector_->Ready()) {
    injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 1));
  }
  aimTouchDown_ = false;
  lastCursorClip_ = 0;
  ClipCursor(nullptr);
  aimAccX_ = 0.0f;
  aimAccY_ = 0.0f;
  aimHeld_ = false;
  aimLatched_ = false;
}

void Keymapper::HandleKey(int vk, bool down) {
  if (vk < 0 || vk > 255) return;

  if (down && vk == VK_F1 && !keyDown_[vk]) {
    if (overlay_) {
      SetOverlay(false);
    } else if (AimActive()) {
      SetAim(false);
      aimLatched_ = false;
      aimHeld_ = false;
    } else {
      SetOverlay(true);
    }
    keyDown_[vk] = down;
    return;
  }

  const bool wasDown = keyDown_[vk];
  keyDown_[vk] = down;

  if (!enabled_ || overlay_) {
    if (dpadTouchActive_) {
      if (injector_ && injector_->Ready()) {
        injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 0));
      }
      dpadTouchActive_ = false;
      dpadCurX_ = 0.0f;
      dpadCurY_ = 0.0f;
    }
    return;
  }

  if (down && !wasDown) {
    const KeymapControl* tap = FindTapForVk(profile_, vk);
    if (tap) TapAt(tap->x, tap->y);
  }
}

void Keymapper::HandleMouseButton(int vk, bool down) {
  if (!enabled_ || overlay_) {
    if (vk == 2 && !down && (aimHeld_ || aimLatched_)) SetAim(false);
    return;
  }

  if (vk == 1) {
    lmbDown_ = down;
    if (down && AimActive()) {
      const KeymapControl* fire = profile_.Find("fire");
      if (!fire) fire = profile_.FindById("fire");
      if (fire) TapAt(fire->x, fire->y);
    }
  } else if (vk == 2) {
    if (down) {
      aimHeld_ = true;
      SetAim(true);
    } else {
      aimHeld_ = false;
      if (!aimLatched_) SetAim(false);
    }
  }
}

void Keymapper::HandleMouseMove(int dx, int dy) {
  if (!AimActive()) return;
  aimAccX_ += static_cast<float>(dx);
  aimAccY_ += static_cast<float>(dy);
}

void Keymapper::TickDpad() {
  if (!enabled_ || overlay_ || !injector_ || !injector_->Ready()) {
    if (dpadTouchActive_ && injector_ && injector_->Ready()) {
      injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 0));
    }
    dpadTouchActive_ = false;
    dpadCurX_ = 0.0f;
    dpadCurY_ = 0.0f;
    return;
  }

  const int rawX = (keyDown_[0x44] ? 1 : 0) - (keyDown_[0x41] ? 1 : 0);
  const int rawY = (keyDown_[0x53] ? 1 : 0) - (keyDown_[0x57] ? 1 : 0);
  if (rawX == 0 && rawY == 0) {
    if (dpadTouchActive_) {
      injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 0));
      dpadTouchActive_ = false;
      dpadCurX_ = 0.0f;
      dpadCurY_ = 0.0f;
    }
    return;
  }

  float dx = static_cast<float>(rawX);
  float dy = static_cast<float>(rawY);
  const float len = std::sqrt(dx * dx + dy * dy);
  dx /= len;
  dy /= len;

  const KeymapControl* dpad = profile_.Find("dpad");
  if (!dpad) dpad = profile_.FindById("dpad");
  float cx = 0.14f;
  float cy = 0.66f;
  if (dpad) {
    cx = dpad->x;
    cy = dpad->y;
  }

  const float vpW = std::max(1.0f, static_cast<float>(viewport_.right - viewport_.left));
  const float vpH = std::max(1.0f, static_cast<float>(viewport_.bottom - viewport_.top));
  const float rPx = profile_.dpadRadius * vpH;
  float tx = cx + dx * rPx / vpW;
  float ty = cy + dy * rPx / vpH;
  tx = ClampF(tx, 0.001f, 0.999f);
  ty = ClampF(ty, 0.001f, 0.999f);

  if (!dpadTouchActive_) {
    injector_->Enqueue(MakeTouch(TouchEvent::Kind::Down, 0, tx, ty));
    dpadTouchActive_ = true;
    dpadCurX_ = tx;
    dpadCurY_ = ty;
  } else if (std::fabs(tx - dpadCurX_) + std::fabs(ty - dpadCurY_) > 0.0015f) {
    injector_->Enqueue(MakeTouch(TouchEvent::Kind::Move, 0, tx, ty));
    dpadCurX_ = tx;
    dpadCurY_ = ty;
  }
}

void Keymapper::TickAim(float dt) {
  (void)dt;
  if (!AimActive() || !enabled_ || overlay_ || !injector_ || !injector_->Ready()) {
    if (aimTouchDown_ && !AimActive() && injector_ && injector_->Ready()) {
      injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 1));
      aimTouchDown_ = false;
    }
    return;
  }

  if (!aimTouchDown_) {
    aimX_ = ClampF(profile_.aimAnchorX, 0.02f, 0.98f);
    aimY_ = ClampF(profile_.aimAnchorY, 0.02f, 0.98f);
    injector_->Enqueue(MakeTouch(TouchEvent::Kind::Down, 1, aimX_, aimY_));
    aimTouchDown_ = true;
    aimAccX_ = 0.0f;
    aimAccY_ = 0.0f;
    return;
  }

  const float vpH = std::max(1.0f, static_cast<float>(viewport_.bottom - viewport_.top));
  const float dxN = aimAccX_ * profile_.mouseSensitivity / vpH;
  const float dyN = aimAccY_ * profile_.mouseSensitivity / vpH;
  aimAccX_ = 0.0f;
  aimAccY_ = 0.0f;
  if (std::fabs(dxN) + std::fabs(dyN) < 1e-6f) return;

  const float anchorX = ClampF(profile_.aimAnchorX, 0.02f, 0.98f);
  const float anchorY = ClampF(profile_.aimAnchorY, 0.02f, 0.98f);
  const float minX = ClampF(anchorX - profile_.aimHalfWidth, 0.01f, 0.99f);
  const float maxX = ClampF(anchorX + profile_.aimHalfWidth, 0.01f, 0.99f);
  const float minY = ClampF(anchorY - profile_.aimHalfHeight, 0.01f, 0.99f);
  const float maxY = ClampF(anchorY + profile_.aimHalfHeight, 0.01f, 0.99f);
  const float nx = aimX_ + dxN;
  const float ny = aimY_ + dyN;

  if (nx < minX || nx > maxX || ny < minY || ny > maxY) {
    injector_->Enqueue(MakeTouch(TouchEvent::Kind::Up, 1));
    injector_->Enqueue(MakeTouch(TouchEvent::Kind::Down, 1, anchorX, anchorY));
    aimX_ = anchorX;
    aimY_ = anchorY;
    aimTouchDown_ = true;
    return;
  }

  aimX_ = nx;
  aimY_ = ny;
  injector_->Enqueue(MakeTouch(TouchEvent::Kind::Move, 1, aimX_, aimY_));
}

void Keymapper::TapAt(float nx, float ny) {
  if (!injector_ || !injector_->Ready() || !enabled_ || overlay_) return;
  nx = ClampF(nx, 0.005f, 0.995f);
  ny = ClampF(ny, 0.005f, 0.995f);
  injector_->Enqueue(MakeTouch(TouchEvent::Kind::Tap, 9, nx, ny));
}

}  // namespace vx
