// VEXORA Emulator - MSI App Player 5 / BlueStacks 5-style keymap editor overlay:
// dark graphite floating panel, MSI red header/accent, blue aim + d-pad zones, red fire
// button; draggable controls, wheel resize, tooltips, sliders.
#include "ui_panels.h"
#include "ui_theme.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace vx::ui {
namespace {

constexpr ImU32 kPanelBg = IM_COL32(0x13, 0x16, 0x1D, 250);
constexpr ImU32 kToolbarBg = IM_COL32(0x17, 0x1B, 0x24, 252);
constexpr ImU32 kChipBg = IM_COL32(0x0F, 0x11, 0x16, 242);
constexpr ImU32 kChipBadgeBg = IM_COL32(0x0B, 0x0D, 0x12, 245);
constexpr ImU32 kPadFace = IM_COL32(0x13, 0x16, 0x1D, 224);
constexpr ImU32 kTooltipBg = IM_COL32(0x0E, 0x10, 0x15, 248);
constexpr float kToolbarH = 64.0f;

float ClampF(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

bool HitTestControl(const KeymapProfile& prof, const KeymapControl& c, ImVec2 m, ImVec2 v0,
                    float vw, float vh) {
  const float cx = v0.x + c.x * vw;
  const float cy = v0.y + c.y * vh;
  const float dx = m.x - cx;
  const float dy = m.y - cy;
  if (c.kind == "dpad") {
    const float r = prof.dpadRadius * vh + 10.0f;
    return dx * dx + dy * dy <= r * r;
  }
  if (c.kind == "aim") {
    if (std::fabs(dx) <= 24.0f && std::fabs(dy) <= 24.0f) return true;
    return std::fabs(dx) <= prof.aimHalfWidth * vw && std::fabs(dy) <= prof.aimHalfHeight * vh;
  }
  const float r = std::max(16.0f, c.radius * vh) + 4.0f;
  return dx * dx + dy * dy <= r * r;
}

// Width/height of a pill-shaped label chip: [key badge] [label].
ImVec2 TagChipSize(const char* badge, const char* label, float fs = 10.5f) {
  ImFont* f = theme::FontBold();
  const ImVec2 bs = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, badge ? badge : "");
  const bool hasLabel = label && label[0];
  const ImVec2 ls = hasLabel ? f->CalcTextSizeA(fs, FLT_MAX, 0.0f, label) : ImVec2(0.0f, 0.0f);
  const float bw = std::max(18.0f, bs.x + 10.0f);
  const float bh = bs.y + 6.0f;
  return ImVec2(4.0f + bw + (hasLabel ? 6.0f : 0.0f) + ls.x + 4.0f, bh + 8.0f);
}

void DrawTagChip(ImDrawList* dl, ImVec2 topLeft, const char* badge, const char* label,
                 ImU32 accent, float fs = 10.5f) {
  ImFont* f = theme::FontBold();
  const ImVec2 bs = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, badge ? badge : "");
  const bool hasLabel = label && label[0];
  const ImVec2 ls = hasLabel ? f->CalcTextSizeA(fs, FLT_MAX, 0.0f, label) : ImVec2(0.0f, 0.0f);
  const float bw = std::max(18.0f, bs.x + 10.0f);
  const float bh = bs.y + 6.0f;
  const float w = 4.0f + bw + (hasLabel ? 6.0f : 0.0f) + ls.x + 4.0f;
  const float h = bh + 8.0f;
  const ImVec2 p0 = topLeft;
  const ImVec2 p1(topLeft.x + w, topLeft.y + h);

  dl->AddRectFilled(ImVec2(p0.x, p0.y + 1.5f), ImVec2(p1.x, p1.y + 1.5f), IM_COL32(0, 0, 0, 80),
                    h * 0.5f);
  dl->AddRectFilled(p0, p1, kChipBg, h * 0.5f);
  dl->AddRect(p0, p1, theme::WithAlpha(accent, 165), h * 0.5f, 0, 1.2f);

  const ImVec2 b0(p0.x + 4.0f, p0.y + 4.0f);
  const ImVec2 b1(b0.x + bw, b0.y + bh);
  dl->AddRectFilled(b0, b1, theme::WithAlpha(accent, 56), 4.0f);
  dl->AddRect(b0, b1, theme::WithAlpha(accent, 235), 4.0f, 0, 1.1f);
  dl->AddText(f, fs, ImVec2(b0.x + (bw - bs.x) * 0.5f, b0.y + (bh - bs.y) * 0.5f),
              theme::kText, badge ? badge : "");
  if (hasLabel) {
    dl->AddText(f, fs, ImVec2(b1.x + 6.0f, p0.y + (h - ls.y) * 0.5f), theme::kText, label);
  }
}

void DrawCenteredTagChip(ImDrawList* dl, float cx, float top, const char* badge, const char* label,
                         ImU32 accent, float fs = 10.5f, float maxBottom = 1e9f) {
  const ImVec2 sz = TagChipSize(badge, label, fs);
  float y = top;
  if (y + sz.y > maxBottom) y = maxBottom - sz.y;
  DrawTagChip(dl, ImVec2(cx - sz.x * 0.5f, y), badge, label, accent, fs);
}

// Floating tooltip card shown next to the hovered control while not dragging.
void DrawHoverTooltip(ImDrawList* dl, ImVec2 mouse, ImVec2 p0, ImVec2 p1, float topMin,
                      const char* badge, const char* label, const char* hint, ImU32 accent) {
  ImFont* fb = theme::FontBold();
  ImFont* fu = theme::FontUi();
  const float tfs = 12.0f;
  const float hfs = 10.8f;
  const ImVec2 bs = fb->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, badge);
  const ImVec2 ts = fb->CalcTextSizeA(tfs, FLT_MAX, 0.0f, label);
  const ImVec2 hs = fu->CalcTextSizeA(hfs, FLT_MAX, 0.0f, hint);
  const float bw = std::max(22.0f, bs.x + 12.0f);
  const float bh = bs.y + 7.0f;
  const float titleW = bw + 8.0f + ts.x;
  const float w = std::max(titleW, hs.x) + 26.0f;
  const float rowH = std::max(bh, ts.y);
  const float h = 9.0f + rowH + 7.0f + hs.y + 10.0f;

  ImVec2 q0(mouse.x + 16.0f, mouse.y + 20.0f);
  if (q0.x + w > p1.x - 8.0f) q0.x = mouse.x - 16.0f - w;
  if (q0.y + h > p1.y - 40.0f) q0.y = mouse.y - 16.0f - h;
  const float maxX = std::max(p0.x + 8.0f, p1.x - w - 8.0f);
  const float maxY = std::max(topMin, p1.y - h - 8.0f);
  q0.x = ClampF(q0.x, p0.x + 8.0f, maxX);
  q0.y = ClampF(q0.y, topMin, maxY);
  const ImVec2 q1(q0.x + w, q0.y + h);

  dl->AddRectFilled(ImVec2(q0.x + 1.5f, q0.y + 3.0f), ImVec2(q1.x + 1.5f, q1.y + 3.0f),
                    IM_COL32(0, 0, 0, 95), 9.0f);
  dl->AddRectFilled(q0, q1, kTooltipBg, 9.0f);
  dl->AddRect(q0, q1, theme::WithAlpha(accent, 215), 9.0f, 0, 1.3f);
  dl->AddRectFilled(ImVec2(q0.x + 4.0f, q0.y + 8.0f), ImVec2(q0.x + 7.0f, q1.y - 8.0f), accent,
                    1.5f);

  const ImVec2 b0(q0.x + 14.0f, q0.y + 9.0f);
  const ImVec2 b1(b0.x + bw, b0.y + bh);
  dl->AddRectFilled(b0, b1, theme::WithAlpha(accent, 58), 4.0f);
  dl->AddRect(b0, b1, theme::WithAlpha(accent, 235), 4.0f, 0, 1.1f);
  dl->AddText(fb, 10.5f, ImVec2(b0.x + (bw - bs.x) * 0.5f, b0.y + (bh - bs.y) * 0.5f),
              theme::kText, badge);
  dl->AddText(fb, tfs, ImVec2(b1.x + 8.0f, b0.y + (bh - ts.y) * 0.5f), theme::kText, label);
  dl->AddText(fu, hfs, ImVec2(q0.x + 14.0f, b0.y + bh + 7.0f), theme::kTextDim, hint);
}

void DrawAimZone(ImDrawList* dl, const KeymapProfile& prof, const KeymapControl& c, ImVec2 v0,
                 ImVec2 v1, float vw, float vh, bool hot) {
  ImVec2 ctr(v0.x + c.x * vw, v0.y + c.y * vh);
  const float hw = prof.aimHalfWidth * vw;
  const float hh = prof.aimHalfHeight * vh;
  ImVec2 b0(std::max(v0.x + 2.0f, ctr.x - hw), std::max(v0.y + 2.0f, ctr.y - hh));
  ImVec2 b1(std::min(v1.x - 2.0f, ctr.x + hw), std::min(v1.y - 2.0f, ctr.y + hh));
  if (b1.x - b0.x < 8.0f || b1.y - b0.y < 8.0f) return;

  const ImU32 blue = theme::kBlue;
  dl->AddRectFilled(b0, b1, theme::WithAlpha(blue, hot ? 34 : 20), 14.0f);
  dl->AddRectFilled(b0, ImVec2(b1.x, b0.y + 34.0f), theme::WithAlpha(blue, hot ? 30 : 18), 14.0f,
                    ImDrawFlags_RoundCornersTop);
  dl->AddRect(b0, b1, theme::WithAlpha(blue, hot ? 255 : 195), 14.0f, 0, hot ? 2.6f : 1.8f);

  // Subtle interior grid so the drag box reads as a BlueStacks-style aim pad.
  const float gridStep = 28.0f;
  if (b1.x - b0.x > gridStep * 2.0f && b1.y - b0.y > gridStep * 2.0f) {
    dl->PushClipRect(ImVec2(b0.x + 10.0f, b0.y + 38.0f), ImVec2(b1.x - 10.0f, b1.y - 10.0f), true);
    const ImU32 gridCol = theme::WithAlpha(blue, 26);
    for (float x = b0.x + gridStep; x < b1.x - 8.0f; x += gridStep) {
      dl->AddLine(ImVec2(x, b0.y + 38.0f), ImVec2(x, b1.y - 10.0f), gridCol, 1.0f);
    }
    for (float y = b0.y + 38.0f + gridStep; y < b1.y - 8.0f; y += gridStep) {
      dl->AddLine(ImVec2(b0.x + 10.0f, y), ImVec2(b1.x - 10.0f, y), gridCol, 1.0f);
    }
    dl->PopClipRect();
  }

  // Corner brackets.
  const float tick = 18.0f;
  const ImU32 tickCol = theme::WithAlpha(blue, hot ? 255 : 235);
  for (int i = 0; i < 4; ++i) {
    const float x = (i & 1) ? b1.x : b0.x;
    const float y = (i & 2) ? b1.y : b0.y;
    const float sx = (i & 1) ? -1.0f : 1.0f;
    const float sy = (i & 2) ? -1.0f : 1.0f;
    dl->AddLine(ImVec2(x, y), ImVec2(x + sx * tick, y), tickCol, 2.8f);
    dl->AddLine(ImVec2(x, y), ImVec2(x, y + sy * tick), tickCol, 2.8f);
  }

  // Center handle + crosshair.
  dl->AddLine(ImVec2(ctr.x - 26.0f, ctr.y), ImVec2(ctr.x + 26.0f, ctr.y),
              theme::WithAlpha(blue, 185), 1.4f);
  dl->AddLine(ImVec2(ctr.x, ctr.y - 26.0f), ImVec2(ctr.x, ctr.y + 26.0f),
              theme::WithAlpha(blue, 185), 1.4f);
  dl->AddCircleFilled(ctr, 21.0f, theme::WithAlpha(blue, hot ? 52 : 32), 32);
  dl->AddCircle(ctr, 20.0f, theme::WithAlpha(blue, hot ? 255 : 215), 32, hot ? 2.6f : 1.9f);
  dl->AddCircleFilled(ctr, 7.0f, blue, 20);
  dl->AddCircle(ctr, 10.5f, theme::WithAlpha(blue, 120), 24, 1.2f);

  // Top-left chip: [RMB] AIM ZONE, with hint below.
  const ImVec2 chipPos(b0.x + 10.0f, b0.y + 7.0f);
  const ImVec2 chipSize = TagChipSize("RMB", "AIM ZONE", 11.0f);
  DrawTagChip(dl, chipPos, "RMB", "AIM ZONE", blue, 11.0f);
  if (b1.y - (chipPos.y + chipSize.y) > 20.0f) {
    dl->AddText(theme::FontUi(), 10.8f, ImVec2(chipPos.x + 2.0f, chipPos.y + chipSize.y + 3.0f),
                theme::WithAlpha(blue, 215), "hold to aim  |  F1 exits");
  }
}

void DrawDpadZone(ImDrawList* dl, const KeymapProfile& prof, const KeymapControl& c, ImVec2 v0,
                  float vw, float vh, bool hot, float chipMaxBottom) {
  ImVec2 ctr(v0.x + c.x * vw, v0.y + c.y * vh);
  const float R = prof.dpadRadius * vh;
  const ImU32 accent = theme::kBlue;
  const ImU32 ringCol = theme::WithAlpha(accent, hot ? 255 : 205);

  dl->AddCircleFilled(ctr, R + 7.0f, theme::WithAlpha(accent, hot ? 30 : 14), 64);
  dl->AddCircleFilled(ctr, R, kPadFace, 64);
  dl->AddCircle(ctr, R, ringCol, 64, hot ? 3.0f : 2.0f);
  dl->AddCircle(ctr, R * 0.74f, theme::WithAlpha(accent, 58), 48, 1.2f);
  dl->AddLine(ImVec2(ctr.x - R * 0.74f, ctr.y), ImVec2(ctr.x + R * 0.74f, ctr.y),
              theme::WithAlpha(accent, 46), 1.1f);
  dl->AddLine(ImVec2(ctr.x, ctr.y - R * 0.74f), ImVec2(ctr.x, ctr.y + R * 0.74f),
              theme::WithAlpha(accent, 46), 1.1f);

  const char* keys[4] = {"W", "D", "S", "A"};
  const float angles[4] = {-1.5707963f, 0.0f, 1.5707963f, 3.1415926f};
  const bool showKeycaps = R >= 46.0f;
  const float kc = ClampF(R * 0.27f, 14.0f, 21.0f);
  for (int i = 0; i < 4; ++i) {
    const float ax = std::cos(angles[i]);
    const float ay = std::sin(angles[i]);
    const float px = -ay;
    const float py = ax;
    // Arrowhead pointing outward near the rim.
    const float tipR = R - 3.5f;
    const float baseR = R - 12.5f;
    ImVec2 tip(ctr.x + ax * tipR, ctr.y + ay * tipR);
    ImVec2 bl(ctr.x + ax * baseR + px * 5.5f, ctr.y + ay * baseR + py * 5.5f);
    ImVec2 br(ctr.x + ax * baseR - px * 5.5f, ctr.y + ay * baseR - py * 5.5f);
    dl->AddTriangleFilled(tip, bl, br, theme::WithAlpha(accent, hot ? 250 : 205));

    if (showKeycaps) {
      const float off = R - 16.5f - kc * 0.5f;
      const ImVec2 kp(ctr.x + ax * off, ctr.y + ay * off);
      const ImVec2 k0(kp.x - kc * 0.5f, kp.y - kc * 0.5f);
      const ImVec2 k1(kp.x + kc * 0.5f, kp.y + kc * 0.5f);
      dl->AddRectFilled(ImVec2(k0.x, k0.y + 1.5f), ImVec2(k1.x, k1.y + 1.5f), IM_COL32(0, 0, 0, 90),
                        5.0f);
      dl->AddRectFilled(k0, k1, kChipBadgeBg, 5.0f);
      dl->AddRect(k0, k1, theme::WithAlpha(accent, hot ? 255 : 215), 5.0f, 0, 1.4f);
      const float kfs = ClampF(kc * 0.62f, 9.5f, 13.0f);
      ImVec2 ts = theme::FontBold()->CalcTextSizeA(kfs, FLT_MAX, 0.0f, keys[i]);
      dl->AddText(theme::FontBold(), kfs,
                  ImVec2(kp.x - ts.x * 0.5f, kp.y - ts.y * 0.5f), theme::kText, keys[i]);
    } else {
      const float labelR = R - 30.0f;
      if (labelR > 8.0f) {
        ImVec2 lp(ctr.x + ax * labelR, ctr.y + ay * labelR);
        ImVec2 ts = theme::FontBold()->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, keys[i]);
        dl->AddText(theme::FontBold(), 10.5f, ImVec2(lp.x - ts.x * 0.5f, lp.y - ts.y * 0.5f),
                    theme::kText, keys[i]);
      }
    }
  }

  // Center hub.
  const float hubR = ClampF(R * 0.22f, 9.0f, 14.0f);
  dl->AddCircleFilled(ctr, hubR, theme::WithAlpha(kChipBadgeBg, 245), 24);
  dl->AddCircle(ctr, hubR, accent, 24, 1.8f);
  dl->AddCircleFilled(ctr, hubR * 0.34f, accent, 12);

  DrawCenteredTagChip(dl, ctr.x, ctr.y + R + 8.0f, "WASD", "D-PAD", accent, 10.5f, chipMaxBottom);
}

void DrawTapControl(ImDrawList* dl, const KeymapControl& c, ImVec2 v0, float vw, float vh,
                    bool hot, float chipMaxBottom) {
  ImVec2 ctr(v0.x + c.x * vw, v0.y + c.y * vh);
  const float r = std::max(16.0f, c.radius * vh);
  const bool fire = (c.kind == "fire");
  const ImU32 accent = fire ? theme::kRed : theme::kBlue;

  dl->AddCircleFilled(ctr, r + 6.0f, theme::WithAlpha(accent, hot ? 30 : 12), 44);
  dl->AddCircleFilled(ctr, r, theme::WithAlpha(accent, hot ? 92 : 58), 44);
  dl->AddCircle(ctr, r, theme::WithAlpha(accent, hot ? 255 : 225), 44, hot ? 2.8f : 2.0f);
  dl->AddCircle(ctr, r - 4.0f, theme::WithAlpha(accent, 72), 40, 1.0f);
  if (hot) dl->AddCircle(ctr, r + 4.5f, theme::WithAlpha(theme::kText, 100), 44, 1.2f);

  const char* label = c.label.empty() ? c.id.c_str() : c.label.c_str();
  const float fs = ClampF(r * 0.52f, 9.5f, 14.0f);
  ImFont* f = theme::FontBold();
  ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
  dl->AddText(f, fs, ImVec2(ctr.x - ts.x * 0.5f, ctr.y - ts.y * 0.5f), theme::kText, label);

  if (fire) {
    DrawCenteredTagChip(dl, ctr.x, ctr.y + r + 5.0f, "LMB", "FIRE", accent, 10.5f, chipMaxBottom);
  } else {
    DrawCenteredTagChip(dl, ctr.x, ctr.y + r + 5.0f, label, "TAP", accent, 10.5f, chipMaxBottom);
  }
}

}  // namespace

void DrawKeymapOverlay(App& app) {
  const Layout& l = app.layout;
  if (!l.viewportValid) return;
  const ImVec2 v0 = l.viewportMin;
  const ImVec2 v1 = l.viewportMax;
  const float vw = v1.x - v0.x;
  const float vh = v1.y - v0.y;
  if (vw < 160.0f || vh < 120.0f) return;

  KeymapProfile& prof = app.km.Profile();

  const ImGuiWindowFlags flags =
      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
      ImGuiWindowFlags_NoBackground;

  ImGui::SetNextWindowPos(v0);
  ImGui::SetNextWindowSize(ImVec2(vw, vh));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  ImGui::Begin("##keymap_editor", nullptr, flags);
  ImDrawList* dl = ImGui::GetWindowDrawList();

  // Floating panel geometry (sits inside the viewport with a dim backdrop behind it).
  const float margin = (vw > 420.0f && vh > 300.0f) ? 10.0f : 0.0f;
  const ImVec2 p0(v0.x + margin, v0.y + margin);
  const ImVec2 p1(v1.x - margin, v1.y - margin);
  const float pw = p1.x - p0.x;
  const float ph = p1.y - p0.y;
  const float toolbarH = kToolbarH;
  const float barBottom = p0.y + toolbarH;

  // Dim backdrop.
  dl->AddRectFilled(v0, v1, IM_COL32(5, 7, 10, 208));

  // Floating dark panel: shadow, fill, panel border drawn later above the controls.
  dl->AddRectFilled(ImVec2(p0.x + 2.0f, p0.y + 8.0f), ImVec2(p1.x + 2.0f, p1.y + 8.0f),
                    IM_COL32(0, 0, 0, 120), 14.0f);
  dl->AddRectFilled(p0, p1, kPanelBg, 14.0f);

  // Bounded control area.
  dl->PushClipRect(p0, p1, true);

  // Grid inside the panel with soft blue/orange corner wash.
  dl->AddRectFilledMultiColor(p0, ImVec2(p0.x + pw * 0.5f, p0.y + ph * 0.5f),
                              theme::WithAlpha(theme::kBlue, 16), theme::WithAlpha(theme::kBlue, 0),
                              theme::WithAlpha(theme::kBlue, 0), theme::WithAlpha(theme::kBlue, 0));
  dl->AddRectFilledMultiColor(ImVec2(p0.x + pw * 0.5f, p0.y + ph * 0.5f), p1,
                              theme::WithAlpha(theme::kOrange, 0),
                              theme::WithAlpha(theme::kOrange, 0),
                              theme::WithAlpha(theme::kOrange, 14),
                              theme::WithAlpha(theme::kOrange, 14));
  const float step = vh / 9.0f;
  for (float x = v0.x + step; x < p1.x - 1.0f; x += step) {
    dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p1.y), IM_COL32(255, 255, 255, 11), 1.0f);
  }
  for (float y = v0.y + step; y < p1.y - 1.0f; y += step) {
    if (y > p0.y) dl->AddLine(ImVec2(p0.x, y), ImVec2(p1.x, y), IM_COL32(255, 255, 255, 11), 1.0f);
  }

  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 mouse = io.MousePos;
  const bool popupOpen =
      ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ||
      app.showSettings;
  const bool inPanel = mouse.x >= p0.x && mouse.x <= p1.x && mouse.y >= p0.y && mouse.y <= p1.y;
  const float logW = std::min(760.0f, (l.canvasMax.x - l.canvasMin.x) - 32.0f) + 14.0f;
  const bool inLog = app.showLogs && mouse.x <= l.canvasMin.x + logW &&
                     mouse.y >= l.canvasMax.y - 210.0f;
  const bool interactive = inPanel && !popupOpen && !inLog && mouse.y >= barBottom;

  // Pick the top-most control under the cursor (taps before dpad/aim).
  int hovered = -1;
  if (interactive) {
    for (int i = static_cast<int>(prof.controls.size()) - 1; i >= 0; --i) {
      if (HitTestControl(prof, prof.controls[i], mouse, v0, vw, vh)) {
        hovered = i;
        break;
      }
    }
  }

  static ImVec2 dragOffset(0.0f, 0.0f);
  if (hovered >= 0 && app.dragControl < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    app.dragControl = hovered;
    const KeymapControl& c = prof.controls[hovered];
    dragOffset = ImVec2((v0.x + c.x * vw) - mouse.x, (v0.y + c.y * vh) - mouse.y);
  }

  if (app.dragControl >= 0) {
    if (app.dragControl >= static_cast<int>(prof.controls.size()) ||
        !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      app.dragControl = -1;
    } else {
      KeymapControl& c = prof.controls[app.dragControl];
      float nx = ClampF((mouse.x + dragOffset.x - v0.x) / vw, 0.02f, 0.98f);
      float ny = ClampF((mouse.y + dragOffset.y - v0.y) / vh, 0.03f, 0.97f);
      if (c.kind == "aim") {
        nx = ClampF(nx, prof.aimHalfWidth + 0.01f, 1.0f - prof.aimHalfWidth - 0.01f);
        ny = ClampF(ny, prof.aimHalfHeight + 0.01f, 1.0f - prof.aimHalfHeight - 0.01f);
      }
      if (std::fabs(c.x - nx) > 0.0001f || std::fabs(c.y - ny) > 0.0001f) {
        c.x = nx;
        c.y = ny;
        if (c.kind == "aim") {
          prof.aimAnchorX = nx;
          prof.aimAnchorY = ny;
        }
        app.overlayDirty = true;
      }
    }
  }

  // Mouse wheel resizes the hovered control.
  if (interactive && hovered >= 0 && io.MouseWheel != 0.0f) {
    KeymapControl& c = prof.controls[hovered];
    if (c.kind == "dpad") {
      prof.dpadRadius = ClampF(prof.dpadRadius + io.MouseWheel * 0.008f, 0.05f, 0.22f);
    } else if (c.kind == "aim") {
      const float factor = 1.0f + io.MouseWheel * 0.05f;
      prof.aimHalfWidth = ClampF(prof.aimHalfWidth * factor, 0.06f, 0.42f);
      prof.aimHalfHeight = ClampF(prof.aimHalfHeight * factor, 0.06f, 0.42f);
    } else {
      c.radius = ClampF(c.radius + io.MouseWheel * 0.005f, 0.028f, 0.14f);
    }
    app.overlayDirty = true;
  }

  const float chipMaxBottom = p1.y - 40.0f;

  // Draw: aim zone first, dpad second, taps/fire last (on top).
  for (int i = 0; i < static_cast<int>(prof.controls.size()); ++i) {
    const KeymapControl& c = prof.controls[i];
    if (c.kind != "aim") continue;
    const bool hot = (hovered == i) || (app.dragControl == i);
    DrawAimZone(dl, prof, c, v0, v1, vw, vh, hot);
  }
  for (int i = 0; i < static_cast<int>(prof.controls.size()); ++i) {
    const KeymapControl& c = prof.controls[i];
    if (c.kind != "dpad") continue;
    const bool hot = (hovered == i) || (app.dragControl == i);
    DrawDpadZone(dl, prof, c, v0, vw, vh, hot, chipMaxBottom);
  }
  for (int i = 0; i < static_cast<int>(prof.controls.size()); ++i) {
    const KeymapControl& c = prof.controls[i];
    if (c.kind == "dpad" || c.kind == "aim") continue;
    const bool hot = (hovered == i) || (app.dragControl == i);
    DrawTapControl(dl, c, v0, vw, vh, hot, chipMaxBottom);
  }

  dl->PopClipRect();

  // Panel border + subtle MSI red top edge above controls.
  dl->AddRect(p0, p1, theme::WithAlpha(theme::kBorder, 255), 14.0f, 0, 1.2f);
  dl->AddLine(ImVec2(p0.x + 18.0f, p0.y + 0.6f), ImVec2(p1.x - 18.0f, p0.y + 0.6f),
              theme::WithAlpha(theme::kOrange, 150), 1.4f);

  // Top toolbar inside the floating panel.
  dl->AddRectFilled(p0, ImVec2(p1.x, barBottom), kToolbarBg, 14.0f, ImDrawFlags_RoundCornersTop);
  dl->AddLine(ImVec2(p0.x + 1.0f, barBottom - 1.0f), ImVec2(p1.x - 1.0f, barBottom - 1.0f),
              theme::WithAlpha(theme::kBorder, 240), 1.0f);
  dl->AddRectFilled(ImVec2(p0.x + 14.0f, barBottom - 3.0f),
                    ImVec2(p0.x + 14.0f + std::min(96.0f, pw * 0.1f), barBottom), theme::kOrange);
  dl->AddRectFilled(ImVec2(p0.x + 1.0f, p0.y + 12.0f), ImVec2(p0.x + 4.0f, p0.y + 44.0f),
                    theme::kOrange, 1.5f);

  dl->AddText(theme::FontBold(), 10.5f, ImVec2(p0.x + 16.0f, p0.y + 9.0f), theme::kTextDim,
              "MOUSE SENSITIVITY");
  dl->AddText(theme::FontBold(), 10.5f, ImVec2(p0.x + 180.0f, p0.y + 9.0f), theme::kTextDim,
              "DPAD RADIUS");

  const float saveW = 132.0f;
  const float resetW = 92.0f;
  const float gap = 8.0f;
  const float btnX = pw - saveW - resetW - gap - 14.0f;
  const bool wide = btnX > 330.0f;
  if (wide) {
    const char* stateText = app.overlayDirty ? "UNSAVED CHANGES" : "PROFILE SAVED";
    const ImU32 stateCol =
        app.overlayDirty ? theme::kWarn : theme::WithAlpha(theme::kGreen, 220);
    dl->AddCircleFilled(ImVec2(p0.x + 337.0f, p0.y + 15.5f), 3.5f, stateCol, 14);
    dl->AddText(theme::FontBold(), 10.5f, ImVec2(p0.x + 345.0f, p0.y + 9.0f), stateCol,
                stateText);
    const float stateW =
        theme::FontBold()->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, stateText).x;
    const float titleX = 345.0f + stateW + 18.0f;
    if (titleX + 152.0f < btnX - 8.0f) {
      dl->AddLine(ImVec2(p0.x + titleX - 9.0f, p0.y + 9.0f),
                  ImVec2(p0.x + titleX - 9.0f, p0.y + 22.0f), theme::kBorder, 1.0f);
      theme::DrawIcon(dl, theme::Icon::Keymap, ImVec2(p0.x + titleX + 7.0f, p0.y + 15.0f), 14.0f,
                      theme::kOrange, 1.6f);
      dl->AddText(theme::FontBold(), 11.5f, ImVec2(p0.x + titleX + 20.0f, p0.y + 8.5f),
                  theme::kText, "KEYMAP EDITOR");
    }
  }

  // Sliders (cursor coordinates are window-relative, window origin is v0).
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
  ImGui::SetCursorPos(ImVec2(margin + 16.0f, margin + 25.0f));
  ImGui::SetNextItemWidth(150.0f);
  if (ImGui::SliderFloat("##km_sens", &prof.mouseSensitivity, 0.2f, 3.0f, "%.2fx")) {
    app.overlayDirty = true;
  }
  ImGui::SetCursorPos(ImVec2(margin + 180.0f, margin + 25.0f));
  ImGui::SetNextItemWidth(132.0f);
  float dpadR = prof.dpadRadius;
  if (ImGui::SliderFloat("##km_dpadr", &dpadR, 0.05f, 0.2f, "%.3f")) {
    prof.dpadRadius = dpadR;
    app.overlayDirty = true;
  }
  ImGui::PopStyleVar();

  ImGui::SetCursorPos(ImVec2(margin + btnX, margin + 15.0f));
  if (theme::GhostButton("RESET", ImVec2(resetW, 34.0f))) {
    const std::string keepName = prof.name;
    KeymapProfile fresh = KeymapProfile::Default();
    fresh.name = keepName;
    app.km.SetProfile(fresh);
    app.overlayDirty = true;
    app.PostToast("Keymap reset to defaults", 0);
  }
  ImGui::SetCursorPos(ImVec2(margin + btnX + resetW + gap, margin + 15.0f));
  if (theme::AccentButton("SAVE PROFILE", ImVec2(saveW, 34.0f), theme::kOrange)) {
    app.SaveProfile();
  }

  // Tooltip card for the hovered control (not while dragging).
  if (hovered >= 0 && app.dragControl < 0 && hovered < static_cast<int>(prof.controls.size())) {
    const KeymapControl& c = prof.controls[hovered];
    const char* hint = "Drag to move  -  Wheel to resize";
    if (c.kind == "dpad") {
      DrawHoverTooltip(dl, mouse, p0, p1, barBottom + 6.0f, "WASD", "D-PAD", hint, theme::kBlue);
    } else if (c.kind == "aim") {
      DrawHoverTooltip(dl, mouse, p0, p1, barBottom + 6.0f, "RMB", "AIM ZONE", hint, theme::kBlue);
    } else if (c.kind == "fire") {
      DrawHoverTooltip(dl, mouse, p0, p1, barBottom + 6.0f, "LMB", "FIRE", hint, theme::kRed);
    } else {
      const char* label = c.label.empty() ? c.id.c_str() : c.label.c_str();
      DrawHoverTooltip(dl, mouse, p0, p1, barBottom + 6.0f, label, "TAP", hint, theme::kBlue);
    }
  }

  // Hint strip at the bottom of the floating panel.
  const char* hint =
      "F1  close editor    |    drag controls to move    |    mouse wheel resizes    |    "
      "WASD d-pad    |    right-click aim, left-click fire";
  const float hintFs = 12.5f;
  ImVec2 hs = theme::FontUi()->CalcTextSizeA(hintFs, FLT_MAX, 0.0f, hint);
  if (hs.x + 64.0f <= pw) {
    const float hx = p0.x + pw * 0.5f;
    const float hy = p1.y - 19.0f;
    const ImVec2 s0(hx - hs.x * 0.5f - 26.0f, hy - 15.0f);
    const ImVec2 s1(hx + hs.x * 0.5f + 16.0f, hy + 15.0f);
    dl->AddRectFilled(ImVec2(s0.x, s0.y + 1.5f), ImVec2(s1.x, s1.y + 1.5f), IM_COL32(0, 0, 0, 90),
                      16.0f);
    dl->AddRectFilled(s0, s1, kChipBg, 16.0f);
    dl->AddRect(s0, s1, theme::WithAlpha(theme::kBorder, 235), 16.0f, 0, 1.0f);
    dl->AddCircleFilled(ImVec2(s0.x + 15.0f, hy), 3.5f, theme::kOrange, 14);
    dl->AddText(theme::FontUi(), hintFs, ImVec2(hx - hs.x * 0.5f, hy - hs.y * 0.5f),
                theme::kTextDim, hint);
  }

  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

}  // namespace vx::ui
