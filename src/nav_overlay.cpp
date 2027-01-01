// VEXORA Emulator - floating Android navigation pill (Back / Home / Recents).
// Layered child window (per-pixel alpha via UpdateLayeredWindow, Win8+ child support)
// positioned at the bottom-center of the Android viewport; clicks outside the pill
// fall through to the embedded emulator window because alpha-0 pixels are hit-test
// transparent on layered windows.
#include "nav_overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vx {
namespace {

constexpr int kW = 156;
constexpr int kH = 40;
constexpr int kBtnW = 44;
constexpr int kBtnH = 32;
constexpr int kBtnY = 4;
constexpr int kFirstBtnX = 8;
constexpr int kBtnPitch = 48;
constexpr int kNumBtns = 3;
const int kNavKeys[kNumBtns] = {4, 3, 187};  // Back, Home, Recents
const wchar_t kNavClassName[] = L"VexoraNavOverlay";

struct RGB {
  float r, g, b;
};

RGB U8(int r, int g, int b) {
  return RGB{static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
             static_cast<float>(b) / 255.0f};
}

struct Pixel {
  float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
};

float Clamp01(float v) {
  return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

// Premultiplied source-over compositing.
void Blend(Pixel& d, const RGB& c, float sa) {
  if (sa <= 0.0f) return;
  if (sa > 1.0f) sa = 1.0f;
  const float inv = 1.0f - sa;
  d.r = c.r * sa + d.r * inv;
  d.g = c.g * sa + d.g * inv;
  d.b = c.b * sa + d.b * inv;
  d.a = sa + d.a * inv;
}

float SdRoundBox(float px, float py, float hx, float hy, float rad) {
  const float qx = std::fabs(px) - (hx - rad);
  const float qy = std::fabs(py) - (hy - rad);
  const float ox = std::max(qx, 0.0f);
  const float oy = std::max(qy, 0.0f);
  return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - rad;
}

float DistSegment(float px, float py, float ax, float ay, float bx, float by) {
  const float vx = bx - ax;
  const float vy = by - ay;
  const float wx = px - ax;
  const float wy = py - ay;
  const float len2 = vx * vx + vy * vy;
  float t = len2 > 1e-6f ? (wx * vx + wy * vy) / len2 : 0.0f;
  t = Clamp01(t);
  const float dx = px - (ax + vx * t);
  const float dy = py - (ay + vy * t);
  return std::sqrt(dx * dx + dy * dy);
}

void StrokeRoundRect(std::vector<Pixel>& buf, float cx, float cy, float hx, float hy, float rad,
                     float width, const RGB& col, float alpha) {
  const float hw = width * 0.5f;
  const int x0 = std::max(0, static_cast<int>(std::floor(cx - hx - hw - 1.0f)));
  const int x1 = std::min(kW - 1, static_cast<int>(std::ceil(cx + hx + hw + 1.0f)));
  const int y0 = std::max(0, static_cast<int>(std::floor(cy - hy - hw - 1.0f)));
  const int y1 = std::min(kH - 1, static_cast<int>(std::ceil(cy + hy + hw + 1.0f)));
  for (int y = y0; y <= y1; ++y) {
    for (int x = x0; x <= x1; ++x) {
      const float px = static_cast<float>(x) + 0.5f;
      const float py = static_cast<float>(y) + 0.5f;
      const float d = std::fabs(SdRoundBox(px - cx, py - cy, hx, hy, rad));
      const float cov = Clamp01(hw + 0.5f - d);
      if (cov > 0.0f) Blend(buf[y * kW + x], col, alpha * cov);
    }
  }
}

void StrokeSegment(std::vector<Pixel>& buf, float ax, float ay, float bx, float by, float hw,
                   const RGB& col, float alpha) {
  const float pad = hw + 1.5f;
  const int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, bx) - pad)));
  const int x1 = std::min(kW - 1, static_cast<int>(std::ceil(std::max(ax, bx) + pad)));
  const int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, by) - pad)));
  const int y1 = std::min(kH - 1, static_cast<int>(std::ceil(std::max(ay, by) + pad)));
  for (int y = y0; y <= y1; ++y) {
    for (int x = x0; x <= x1; ++x) {
      const float px = static_cast<float>(x) + 0.5f;
      const float py = static_cast<float>(y) + 0.5f;
      const float d = DistSegment(px, py, ax, ay, bx, by);
      const float cov = Clamp01(hw + 0.5f - d);
      if (cov > 0.0f) Blend(buf[y * kW + x], col, alpha * cov);
    }
  }
}

void DrawIcon(std::vector<Pixel>& buf, int index, float cx, float cy, const RGB& col) {
  const float hw = 0.92f;
  if (index == 0) {
    // Back: left arrow (shaft + chevron head).
    StrokeSegment(buf, cx + 6.5f, cy, cx - 6.0f, cy, hw, col, 1.0f);
    StrokeSegment(buf, cx - 6.0f, cy, cx - 0.8f, cy - 5.4f, hw, col, 1.0f);
    StrokeSegment(buf, cx - 6.0f, cy, cx - 0.8f, cy + 5.4f, hw, col, 1.0f);
  } else if (index == 1) {
    // Home: house outline (roof + walls).
    StrokeSegment(buf, cx - 6.8f, cy - 0.8f, cx, cy - 6.6f, hw, col, 1.0f);
    StrokeSegment(buf, cx, cy - 6.6f, cx + 6.8f, cy - 0.8f, hw, col, 1.0f);
    StrokeSegment(buf, cx - 4.9f, cy - 0.2f, cx - 4.9f, cy + 6.2f, hw, col, 1.0f);
    StrokeSegment(buf, cx + 4.9f, cy - 0.2f, cx + 4.9f, cy + 6.2f, hw, col, 1.0f);
    StrokeSegment(buf, cx - 4.9f, cy + 6.2f, cx + 4.9f, cy + 6.2f, hw, col, 1.0f);
  } else {
    // Recents: rounded square outline.
    StrokeRoundRect(buf, cx, cy, 6.3f, 6.3f, 1.9f, 1.85f, col, 1.0f);
  }
}

void Paint(std::vector<Pixel>& buf, int hover, int pressed, bool enabled) {
  buf.assign(kW * kH, Pixel{});
  const float cxPill = kW * 0.5f;
  const float cyPill = kH * 0.5f;
  const RGB pillBg = U8(17, 18, 21);
  const RGB pillBorder = U8(62, 65, 74);
  const RGB hoverBg = U8(40, 43, 50);
  const RGB pressBg = U8(58, 62, 72);

  // Pill body + 1px border. Pill covers the full canvas; outside is alpha 0 so
  // the layered window is click-through there.
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      const float px = static_cast<float>(x) + 0.5f;
      const float py = static_cast<float>(y) + 0.5f;
      const float d = SdRoundBox(px - cxPill, py - cyPill, cxPill, cyPill, cyPill);
      const float fillCov = Clamp01(0.5f - d);
      if (fillCov <= 0.0f) continue;
      Pixel& p = buf[y * kW + x];
      Blend(p, pillBg, (215.0f / 255.0f) * fillCov);
      const float ring = Clamp01(1.0f - std::fabs(d));
      if (ring > 0.0f) Blend(p, pillBorder, (235.0f / 255.0f) * ring);
    }
  }

  if (enabled && (hover >= 0 || pressed >= 0)) {
    for (int i = 0; i < kNumBtns; ++i) {
      const bool isPressed = pressed == i;
      const bool isHover = hover == i || isPressed;
      if (!isHover) continue;
      const float bx = static_cast<float>(kFirstBtnX + i * kBtnPitch + kBtnW / 2);
      const float by = static_cast<float>(kBtnY + kBtnH / 2);
      // Clip the hover square to the pill body so pill corners stay clean.
      for (int y = kBtnY; y < kBtnY + kBtnH; ++y) {
        for (int x = kFirstBtnX + i * kBtnPitch; x < kFirstBtnX + i * kBtnPitch + kBtnW; ++x) {
          const float px = static_cast<float>(x) + 0.5f;
          const float py = static_cast<float>(y) + 0.5f;
          const float clip = Clamp01(0.5f - SdRoundBox(px - cxPill, py - cyPill, cxPill, cyPill, cyPill));
          if (clip <= 0.0f) continue;
          const float d = SdRoundBox(px - bx, py - by, kBtnW * 0.5f, kBtnH * 0.5f, 9.0f);
          const float cov = Clamp01(0.5f - d) * clip;
          if (cov > 0.0f) Blend(buf[y * kW + x], isPressed ? pressBg : hoverBg, 0.94f * cov);
        }
      }
    }
  }

  const RGB colHover = U8(247, 248, 250);
  const RGB colOn = U8(190, 193, 200);
  const RGB colOff = U8(96, 100, 108);
  for (int i = 0; i < kNumBtns; ++i) {
    const float bx = static_cast<float>(kFirstBtnX + i * kBtnPitch + kBtnW / 2);
    const float by = static_cast<float>(kBtnY + kBtnH / 2);
    const bool hot = enabled && (hover == i || pressed == i);
    DrawIcon(buf, i, bx, by, !enabled ? colOff : (hot ? colHover : colOn));
  }
}

bool PointInPillButton(int x, int y, int* outIndex) {
  if (y < kBtnY || y >= kBtnY + kBtnH) return false;
  for (int i = 0; i < kNumBtns; ++i) {
    const int bx = kFirstBtnX + i * kBtnPitch;
    if (x >= bx && x < bx + kBtnW) {
      if (outIndex) *outIndex = i;
      return true;
    }
  }
  return false;
}

}  // namespace

struct NavOverlay::Impl {
  HWND hwnd = nullptr;
  HWND parent = nullptr;
  std::function<void(int)> onKey;
  std::function<bool()> isEnabled;
  int hover = -1;
  int pressed = -1;
  bool trackingLeave = false;
  bool lastEnabled = false;
  bool shown = false;
  RECT lastRect{0, 0, 0, 0};
  bool hasRect = false;

  bool Enabled() const { return isEnabled ? isEnabled() : false; }

  // Rebuilds the premultiplied BGRA bitmap and pushes it to the layered window.
  void Repaint() {
    if (!hwnd || !IsWindow(hwnd)) return;
    std::vector<Pixel> buf;
    const bool en = Enabled();
    Paint(buf, en ? hover : -1, en ? pressed : -1, en);
    std::vector<unsigned char> bgra(static_cast<size_t>(kW) * kH * 4, 0);
    for (int i = 0; i < kW * kH; ++i) {
      const Pixel& p = buf[static_cast<size_t>(i)];
      bgra[static_cast<size_t>(i) * 4 + 0] = static_cast<unsigned char>(
          std::lround(Clamp01(p.b) * 255.0f));
      bgra[static_cast<size_t>(i) * 4 + 1] = static_cast<unsigned char>(
          std::lround(Clamp01(p.g) * 255.0f));
      bgra[static_cast<size_t>(i) * 4 + 2] = static_cast<unsigned char>(
          std::lround(Clamp01(p.r) * 255.0f));
      bgra[static_cast<size_t>(i) * 4 + 3] = static_cast<unsigned char>(
          std::lround(Clamp01(p.a) * 255.0f));
    }
    HDC screenDc = GetDC(nullptr);
    if (!screenDc) return;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = kW;
    bmi.bmiHeader.biHeight = -kH;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib && bits) {
      std::memcpy(bits, bgra.data(), bgra.size());
      HDC memDc = CreateCompatibleDC(screenDc);
      if (memDc) {
        HGDIOBJ old = SelectObject(memDc, dib);
        POINT src{0, 0};
        BLENDFUNCTION blend{};
        blend.BlendOp = AC_SRC_OVER;
        blend.SourceConstantAlpha = 255;
        blend.AlphaFormat = AC_SRC_ALPHA;
        UpdateLayeredWindow(hwnd, screenDc, nullptr, nullptr, memDc, &src, 0, &blend, ULW_ALPHA);
        SelectObject(memDc, old);
        DeleteDC(memDc);
      }
    }
    if (dib) DeleteObject(dib);
    ReleaseDC(nullptr, screenDc);
  }

  void UpdateHover(int x, int y) {
    int hit = -1;
    if (Enabled() && PointInPillButton(x, y, &hit)) {
      // hit stays the button index.
    } else {
      hit = -1;
    }
    if (hit != hover) {
      hover = hit;
      Repaint();
    }
    if (!trackingLeave) {
      TRACKMOUSEEVENT tme{};
      tme.cbSize = sizeof(tme);
      tme.dwFlags = TME_LEAVE;
      tme.hwndTrack = hwnd;
      if (TrackMouseEvent(&tme)) trackingLeave = true;
    }
  }
};

namespace {

LRESULT CALLBACK NavWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  NavOverlay::Impl* impl = reinterpret_cast<NavOverlay::Impl*>(
      GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_NCCREATE: {
      const CREATESTRUCTW* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return TRUE;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      BeginPaint(hwnd, &ps);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!impl) break;
      const int x = static_cast<short>(LOWORD(lParam));
      const int y = static_cast<short>(HIWORD(lParam));
      impl->UpdateHover(x, y);
      return 0;
    }
    case WM_MOUSELEAVE: {
      if (!impl) break;
      impl->trackingLeave = false;
      if (impl->hover != -1) {
        impl->hover = -1;
        impl->Repaint();
      }
      return 0;
    }
    case WM_SETCURSOR: {
      if (!impl) break;
      if (LOWORD(lParam) == HTCLIENT && impl->Enabled() && impl->hover >= 0) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    }
    case WM_LBUTTONDOWN: {
      if (!impl) break;
      int hit = -1;
      const int x = static_cast<short>(LOWORD(lParam));
      const int y = static_cast<short>(HIWORD(lParam));
      if (impl->Enabled() && PointInPillButton(x, y, &hit)) {
        impl->pressed = hit;
        impl->hover = hit;
        SetCapture(hwnd);
        impl->Repaint();
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (!impl) break;
      int hit = -1;
      const int x = static_cast<short>(LOWORD(lParam));
      const int y = static_cast<short>(HIWORD(lParam));
      const bool inside = PointInPillButton(x, y, &hit);
      const int was = impl->pressed;
      impl->pressed = -1;
      if (GetCapture() == hwnd) ReleaseCapture();
      const bool fire = was >= 0 && inside && hit == was && impl->Enabled() && impl->onKey;
      impl->Repaint();
      if (fire) impl->onKey(kNavKeys[was]);
      return 0;
    }
    case WM_CAPTURECHANGED: {
      if (impl && impl->pressed != -1) {
        impl->pressed = -1;
        impl->Repaint();
      }
      return 0;
    }
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

NavOverlay::~NavOverlay() { Destroy(); }

bool NavOverlay::Create(HWND parent, std::function<void(int)> onKey,
                        std::function<bool()> isEnabled) {
  Destroy();
  if (!parent || !IsWindow(parent)) return false;

  HINSTANCE hinst = GetModuleHandleW(nullptr);
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = NavWndProc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kNavClassName;
    if (!RegisterClassExW(&wc)) return false;
    registered = true;
  }

  impl_ = new Impl();
  impl_->parent = parent;
  impl_->onKey = std::move(onKey);
  impl_->isEnabled = std::move(isEnabled);
  // Layered child windows are rejected on this Windows configuration (CreateWindowExW
  // returns NULL), so the pill is a WS_POPUP tool window owned by the main window:
  // owned windows track the owner's z-order/minimize state and per-pixel alpha gives
  // click-through outside the pill.
  impl_->hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kNavClassName,
                                L"", WS_POPUP, 0, 0, kW, kH, parent, nullptr, hinst, impl_);
  if (!impl_->hwnd) {
    delete impl_;
    impl_ = nullptr;
    return false;
  }
  impl_->lastEnabled = impl_->Enabled();
  impl_->Repaint();
  return true;
}

void NavOverlay::Destroy() {
  if (!impl_) return;
  if (impl_->hwnd && IsWindow(impl_->hwnd)) DestroyWindow(impl_->hwnd);
  delete impl_;
  impl_ = nullptr;
}

bool NavOverlay::Exists() const { return impl_ && impl_->hwnd && IsWindow(impl_->hwnd); }

void NavOverlay::Update(const RECT& viewportPx, bool visible) {
  if (!impl_) return;
  Impl& d = *impl_;
  if (!d.hwnd || !IsWindow(d.hwnd)) return;
  const bool enabled = d.Enabled();
  if (!visible || viewportPx.right - viewportPx.left < kW + 16 ||
      viewportPx.bottom - viewportPx.top < kH + 16) {
    if (d.shown) {
      ShowWindow(d.hwnd, SW_HIDE);
      d.shown = false;
    }
    d.hover = -1;
    d.pressed = -1;
    return;
  }

  const int cx = (viewportPx.left + viewportPx.right) / 2;
  const int top = viewportPx.bottom - kH - 8;
  POINT dst{cx - kW / 2, top};
  ClientToScreen(impl_->parent, &dst);
  RECT pill{dst.x, dst.y, dst.x + kW, dst.y + kH};
  const bool moved = !d.hasRect || pill.left != d.lastRect.left || pill.top != d.lastRect.top;
  const bool wasShown = d.shown;
  if (moved) {
    SetWindowPos(d.hwnd, HWND_TOP, pill.left, pill.top, kW, kH,
                 SWP_NOACTIVATE | (d.shown ? 0 : SWP_SHOWWINDOW));
    d.lastRect = pill;
    d.hasRect = true;
    d.hover = -1;
    d.pressed = -1;
  }
  if (!d.shown) {
    ShowWindow(d.hwnd, SW_SHOWNOACTIVATE);
    d.shown = true;
  }
  if (moved || !wasShown || enabled != d.lastEnabled) {
    d.lastEnabled = enabled;
    d.Repaint();
  }
}

}  // namespace vx
