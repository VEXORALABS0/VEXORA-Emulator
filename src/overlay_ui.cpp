// VEXORA Emulator - keymap editor overlay (drag controls, wheel resize, sliders, save).
#include "ui_panels.h"
#include "ui_theme.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vx::ui {
namespace {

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

void DrawAimZone(ImDrawList* dl, const KeymapProfile& prof, const KeymapControl& c, ImVec2 v0,
                 ImVec2 v1, float vw, float vh, bool hot) {
  ImVec2 ctr(v0.x + c.x * vw, v0.y + c.y * vh);
  const float hw = prof.aimHalfWidth * vw;
  const float hh = prof.aimHalfHeight * vh;
  ImVec2 b0(std::max(v0.x + 2.0f, ctr.x - hw), std::max(v0.y + 2.0f, ctr.y - hh));
  ImVec2 b1(std::min(v1.x - 2.0f, ctr.x + hw), std::min(v1.y - 2.0f, ctr.y + hh));

  const ImU32 blue = theme::kBlue;
  dl->AddRectFilled(b0, b1, theme::WithAlpha(blue, hot ? 30 : 18), 12.0f);
  dl->AddRect(b0, b1, theme::WithAlpha(blue, hot ? 255 : 185), 12.0f, 0, hot ? 2.4f : 1.6f);

  // Corner brackets.
  const float tick = 16.0f;
  const ImU32 tickCol = theme::WithAlpha(blue, hot ? 255 : 230);
  for (int i = 0; i < 4; ++i) {
    const float x = (i & 1) ? b1.x : b0.x;
    const float y = (i & 2) ? b1.y : b0.y;
    const float sx = (i & 1) ? -1.0f : 1.0f;
    const float sy = (i & 2) ? -1.0f : 1.0f;
    dl->AddLine(ImVec2(x, y), ImVec2(x + sx * tick, y), tickCol, 2.6f);
    dl->AddLine(ImVec2(x, y), ImVec2(x, y + sy * tick), tickCol, 2.6f);
  }

  // Center handle + crosshair.
  dl->AddLine(ImVec2(ctr.x - 24.0f, ctr.y), ImVec2(ctr.x + 24.0f, ctr.y),
              theme::WithAlpha(blue, 210), 1.5f);
  dl->AddLine(ImVec2(ctr.x, ctr.y - 24.0f), ImVec2(ctr.x, ctr.y + 24.0f),
              theme::WithAlpha(blue, 210), 1.5f);
  dl->AddCircle(ctr, 20.0f, theme::WithAlpha(blue, hot ? 255 : 210), 32, hot ? 2.4f : 1.8f);
  dl->AddCircleFilled(ctr, 7.0f, blue, 20);

  dl->AddText(theme::FontBold(), 11.5f, ImVec2(b0.x + 10.0f, b0.y + 8.0f), blue,
              "AIM ZONE");
  dl->AddText(theme::FontUi(), 11.0f, ImVec2(b0.x + 10.0f, b0.y + 24.0f),
              theme::WithAlpha(blue, 200), "RMB hold   F1 exit");
}

void DrawDpadZone(ImDrawList* dl, const KeymapProfile& prof, const KeymapControl& c, ImVec2 v0,
                  float vw, float vh, bool hot) {
  ImVec2 ctr(v0.x + c.x * vw, v0.y + c.y * vh);
  const float R = prof.dpadRadius * vh;
  const ImU32 orange = theme::kOrange;

  dl->AddCircleFilled(ctr, R, theme::WithAlpha(orange, hot ? 36 : 22), 56);
  dl->AddCircle(ctr, R, theme::WithAlpha(orange, hot ? 255 : 185), 56, hot ? 2.8f : 2.0f);
  dl->AddCircle(ctr, R * 0.34f, theme::WithAlpha(orange, 90), 40, 1.4f);
  dl->AddLine(ImVec2(ctr.x - R, ctr.y), ImVec2(ctr.x + R, ctr.y), theme::WithAlpha(orange, 70),
              1.3f);
  dl->AddLine(ImVec2(ctr.x, ctr.y - R), ImVec2(ctr.x, ctr.y + R), theme::WithAlpha(orange, 70),
              1.3f);

  const char* keys[4] = {"W", "D", "S", "A"};
  const float angles[4] = {-1.5707963f, 0.0f, 1.5707963f, 3.1415926f};
  for (int i = 0; i < 4; ++i) {
    const float ax = std::cos(angles[i]);
    const float ay = std::sin(angles[i]);
    const float px = -ay;
    const float py = ax;
    // Arrowhead pointing outward near the rim.
    const float tipR = R - 4.0f;
    const float baseR = R - 18.0f;
    ImVec2 tip(ctr.x + ax * tipR, ctr.y + ay * tipR);
    ImVec2 bl(ctr.x + ax * baseR + px * 7.5f, ctr.y + ay * baseR + py * 7.5f);
    ImVec2 br(ctr.x + ax * baseR - px * 7.5f, ctr.y + ay * baseR - py * 7.5f);
    dl->AddTriangleFilled(tip, bl, br, theme::WithAlpha(orange, hot ? 240 : 180));
    // Key label inside the rim.
    const float labelR = R - 36.0f;
    if (labelR > 12.0f) {
      ImVec2 lp(ctr.x + ax * labelR, ctr.y + ay * labelR);
      ImVec2 ts = theme::FontBold()->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, keys[i]);
      dl->AddText(theme::FontBold(), 13.0f, ImVec2(lp.x - ts.x * 0.5f, lp.y - ts.y * 0.5f),
                  theme::kText, keys[i]);
    }
  }
  dl->AddCircleFilled(ctr, 13.0f, theme::WithAlpha(theme::kPanel, 235), 24);
  dl->AddCircle(ctr, 13.0f, orange, 24, 1.7f);
  dl->AddCircleFilled(ctr, 4.5f, orange, 12);

  ImVec2 ts = theme::FontBold()->CalcTextSizeA(11.5f, FLT_MAX, 0.0f, "WASD D-PAD");
  dl->AddText(theme::FontBold(), 11.5f, ImVec2(ctr.x - ts.x * 0.5f, ctr.y + R + 7.0f),
              theme::WithAlpha(orange, 235), "WASD D-PAD");
}

void DrawTapControl(ImDrawList* dl, const KeymapControl& c, ImVec2 v0, float vw, float vh,
                    bool hot) {
  ImVec2 ctr(v0.x + c.x * vw, v0.y + c.y * vh);
  const float r = std::max(16.0f, c.radius * vh);
  const bool fire = (c.kind == "fire");
  const ImU32 accent = fire ? theme::kRed : theme::kBlue;

  dl->AddCircleFilled(ctr, r, theme::WithAlpha(accent, hot ? 72 : 44), 40);
  dl->AddCircle(ctr, r, theme::WithAlpha(accent, hot ? 255 : 215), 40, hot ? 2.8f : 1.9f);
  if (hot) dl->AddCircle(ctr, r + 5.0f, theme::WithAlpha(theme::kText, 110), 40, 1.2f);

  const char* label = c.label.empty() ? c.id.c_str() : c.label.c_str();
  const float fs = ClampF(r * 0.52f, 9.5f, 14.0f);
  ImFont* f = theme::FontBold();
  ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
  dl->AddText(f, fs, ImVec2(ctr.x - ts.x * 0.5f, ctr.y - ts.y * 0.5f), theme::kText, label);

  if (fire) {
    ImVec2 ss = theme::FontUi()->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, "LMB");
    dl->AddText(theme::FontUi(), 10.5f, ImVec2(ctr.x - ss.x * 0.5f, ctr.y + r + 4.0f),
                theme::WithAlpha(theme::kRed, 235), "LMB");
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

  // Dim backdrop + 9-row grid.
  dl->AddRectFilled(v0, v1, IM_COL32(7, 9, 13, 208));
  const float step = vh / 9.0f;
  for (float x = v0.x + step; x < v1.x - 1.0f; x += step) {
    dl->AddLine(ImVec2(x, v0.y), ImVec2(x, v1.y), IM_COL32(255, 255, 255, 14), 1.0f);
  }
  for (float y = v0.y + step; y < v1.y - 1.0f; y += step) {
    dl->AddLine(ImVec2(v0.x, y), ImVec2(v1.x, y), IM_COL32(255, 255, 255, 14), 1.0f);
  }
  dl->AddRect(v0, v1, theme::WithAlpha(theme::kOrange, 150), 0.0f, 0, 1.5f);

  const float toolbarH = 64.0f;
  ImGuiIO& io = ImGui::GetIO();
  const ImVec2 mouse = io.MousePos;
  const bool popupOpen =
      ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ||
      app.showSettings;
  const bool inRect = mouse.x >= v0.x && mouse.x <= v1.x && mouse.y >= v0.y && mouse.y <= v1.y;
  const float logW = std::min(760.0f, (l.canvasMax.x - l.canvasMin.x) - 32.0f) + 14.0f;
  const bool inLog = app.showLogs && mouse.x <= l.canvasMin.x + logW &&
                     mouse.y >= l.canvasMax.y - 210.0f;
  const bool interactive = inRect && !popupOpen && !inLog && mouse.y >= v0.y + toolbarH;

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
    DrawDpadZone(dl, prof, c, v0, vw, vh, hot);
  }
  for (int i = 0; i < static_cast<int>(prof.controls.size()); ++i) {
    const KeymapControl& c = prof.controls[i];
    if (c.kind == "dpad" || c.kind == "aim") continue;
    const bool hot = (hovered == i) || (app.dragControl == i);
    DrawTapControl(dl, c, v0, vw, vh, hot);
  }

  // Top toolbar (drawn over controls).
  const float barBottom = v0.y + toolbarH;
  dl->AddRectFilled(v0, ImVec2(v1.x, barBottom), IM_COL32(15, 18, 25, 244));
  dl->AddLine(ImVec2(v0.x, barBottom), ImVec2(v1.x, barBottom), theme::kBorder, 1.0f);
  dl->AddText(theme::FontBold(), 10.5f, ImVec2(v0.x + 16.0f, v0.y + 9.0f), theme::kTextDim,
              "MOUSE SENSITIVITY");
  dl->AddText(theme::FontBold(), 10.5f, ImVec2(v0.x + 180.0f, v0.y + 9.0f), theme::kTextDim,
              "DPAD RADIUS");

  const float saveW = 132.0f;
  const float resetW = 92.0f;
  const float gap = 8.0f;
  const float btnX = vw - saveW - resetW - gap - 12.0f;
  const bool wide = btnX > 330.0f;
  if (wide) {
    const char* stateText = app.overlayDirty ? "UNSAVED CHANGES" : "PROFILE SAVED";
    const ImU32 stateCol =
        app.overlayDirty ? theme::kWarn : theme::WithAlpha(theme::kGreen, 210);
    dl->AddText(theme::FontBold(), 10.5f, ImVec2(v0.x + 330.0f, v0.y + 9.0f), stateCol,
                stateText);
  }

  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
  ImGui::SetCursorPos(ImVec2(16.0f, 25.0f));
  ImGui::SetNextItemWidth(150.0f);
  if (ImGui::SliderFloat("##km_sens", &prof.mouseSensitivity, 0.2f, 3.0f, "%.2fx")) {
    app.overlayDirty = true;
  }
  ImGui::SetCursorPos(ImVec2(180.0f, 25.0f));
  ImGui::SetNextItemWidth(132.0f);
  float dpadR = prof.dpadRadius;
  if (ImGui::SliderFloat("##km_dpadr", &dpadR, 0.05f, 0.2f, "%.3f")) {
    prof.dpadRadius = dpadR;
    app.overlayDirty = true;
  }
  ImGui::PopStyleVar();

  ImGui::SetCursorPos(ImVec2(btnX, 15.0f));
  if (theme::GhostButton("RESET", ImVec2(resetW, 34.0f))) {
    const std::string keepName = prof.name;
    KeymapProfile fresh = KeymapProfile::Default();
    fresh.name = keepName;
    app.km.SetProfile(fresh);
    app.overlayDirty = true;
    app.PostToast("Keymap reset to defaults", 0);
  }
  ImGui::SetCursorPos(ImVec2(btnX + resetW + gap, 15.0f));
  if (theme::AccentButton("SAVE PROFILE", ImVec2(saveW, 34.0f), theme::kOrange)) {
    app.SaveProfile();
  }

  // Hint strip at the bottom.
  const char* hint =
      "F1  close editor    |    drag controls to move    |    mouse wheel resizes    |    "
      "WASD d-pad    |    right-click aim, left-click fire";
  const float hintFs = 12.5f;
  ImVec2 hs = theme::FontUi()->CalcTextSizeA(hintFs, FLT_MAX, 0.0f, hint);
  if (hs.x + 40.0f <= vw) {
    const float hx = v0.x + vw * 0.5f;
    const float hy = v1.y - 22.0f;
    dl->AddRectFilled(ImVec2(hx - hs.x * 0.5f - 16.0f, hy - 15.0f),
                      ImVec2(hx + hs.x * 0.5f + 16.0f, hy + 17.0f), IM_COL32(13, 16, 22, 232),
                      16.0f);
    dl->AddRect(ImVec2(hx - hs.x * 0.5f - 16.0f, hy - 15.0f),
                ImVec2(hx + hs.x * 0.5f + 16.0f, hy + 17.0f), theme::WithAlpha(theme::kBorder, 210),
                16.0f, 0, 1.0f);
    dl->AddText(theme::FontUi(), hintFs, ImVec2(hx - hs.x * 0.5f, hy - hs.y * 0.5f),
                theme::kTextDim, hint);
  }

  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}

}  // namespace vx::ui
