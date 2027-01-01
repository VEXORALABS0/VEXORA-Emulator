// VEXORA Emulator - theme + vector icon renderer + textured VEXORA emblem.
#include "ui_theme.h"
#include "common.h"
#include "main_window.h"
#include "logo_asset.h"
#include <cmath>
#include <cstdint>

namespace vx::theme {

namespace {
ImFont* g_fontUi = nullptr;
ImFont* g_fontBold = nullptr;
ImFont* g_fontTitle = nullptr;
ImFont* g_fontMono = nullptr;
ImTextureID g_logoTex = 0;

ImFont* TryLoad(const char* file, float px) {
  std::string path = std::string("C:\\Windows\\Fonts\\") + file;
  if (!vx::FileExists(path)) return nullptr;
  ImGuiIO& io = ImGui::GetIO();
  return io.Fonts->AddFontFromFileTTF(path.c_str(), px);
}

ImU32 Lighten(ImU32 c, int delta) {
  int r = ((c >> IM_COL32_R_SHIFT) & 0xFF) + delta;
  int g = ((c >> IM_COL32_G_SHIFT) & 0xFF) + delta;
  int b = ((c >> IM_COL32_B_SHIFT) & 0xFF) + delta;
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (b > 255) b = 255;
  return IM_COL32(r, g, b, (c >> IM_COL32_A_SHIFT) & 0xFF);
}

}  // namespace

ImVec4 ToVec4(ImU32 color, float alpha) {
  return ImVec4(((color >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
                ((color >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
                ((color >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f,
                alpha < 0.0f ? ((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f : alpha);
}

ImU32 WithAlpha(ImU32 color, int alpha) {
  return (color & ~IM_COL32_A_MASK) | (IM_COL32(0, 0, 0, alpha) & IM_COL32_A_MASK);
}

void ApplyStyle() {
  ImGuiStyle& s = ImGui::GetStyle();
  s.WindowRounding = 0.0f;
  s.ChildRounding = 8.0f;
  s.PopupRounding = 8.0f;
  s.FrameRounding = 6.0f;
  s.GrabRounding = 6.0f;
  s.TabRounding = 6.0f;
  s.ScrollbarRounding = 8.0f;
  s.WindowBorderSize = 0.0f;
  s.ChildBorderSize = 1.0f;
  s.PopupBorderSize = 1.0f;
  s.FrameBorderSize = 0.0f;
  s.WindowPadding = ImVec2(14, 14);
  s.FramePadding = ImVec2(12, 7);
  s.CellPadding = ImVec2(8, 5);
  s.ItemSpacing = ImVec2(10, 8);
  s.ItemInnerSpacing = ImVec2(8, 6);
  s.GrabMinSize = 10.0f;
  s.ScrollbarSize = 9.0f;
  s.DisabledAlpha = 0.45f;
  s.AntiAliasedLines = true;
  s.AntiAliasedLinesUseTex = true;
  s.AntiAliasedFill = true;

  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = ToVec4(kText);
  c[ImGuiCol_TextDisabled] = ToVec4(kTextFaint);
  c[ImGuiCol_WindowBg] = ToVec4(kBg);
  c[ImGuiCol_ChildBg] = ToVec4(kPanel);
  c[ImGuiCol_PopupBg] = ToVec4(kPanel);
  c[ImGuiCol_Border] = ToVec4(kBorder);
  c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_FrameBg] = ToVec4(kPanelAlt);
  c[ImGuiCol_FrameBgHovered] = ToVec4(kHover);
  c[ImGuiCol_FrameBgActive] = ToVec4(Lighten(kHover, 10));
  c[ImGuiCol_TitleBg] = ToVec4(kSidebar);
  c[ImGuiCol_TitleBgActive] = ToVec4(kSidebar);
  c[ImGuiCol_TitleBgCollapsed] = ToVec4(kSidebar);
  c[ImGuiCol_MenuBarBg] = ToVec4(kSidebar);
  c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ScrollbarGrab] = ToVec4(kHover);
  c[ImGuiCol_ScrollbarGrabHovered] = ToVec4(kBorder);
  c[ImGuiCol_ScrollbarGrabActive] = ToVec4(kOrange);
  c[ImGuiCol_CheckMark] = ToVec4(kOrange);
  c[ImGuiCol_SliderGrab] = ToVec4(kOrange);
  c[ImGuiCol_SliderGrabActive] = ToVec4(Lighten(kOrange, 30));
  c[ImGuiCol_Button] = ToVec4(kPanelAlt);
  c[ImGuiCol_ButtonHovered] = ToVec4(kHover);
  c[ImGuiCol_ButtonActive] = ToVec4(Lighten(kHover, 12));
  c[ImGuiCol_Header] = ToVec4(kOrangeSoft);
  c[ImGuiCol_HeaderHovered] = ToVec4(kHover);
  c[ImGuiCol_HeaderActive] = ToVec4(kOrangeSoft);
  c[ImGuiCol_Separator] = ToVec4(kBorder);
  c[ImGuiCol_SeparatorHovered] = ToVec4(kOrange);
  c[ImGuiCol_SeparatorActive] = ToVec4(kOrange);
  c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ResizeGripHovered] = ToVec4(kHover);
  c[ImGuiCol_ResizeGripActive] = ToVec4(kOrange);
  c[ImGuiCol_TableHeaderBg] = ToVec4(kPanelAlt);
  c[ImGuiCol_TableBorderStrong] = ToVec4(kBorder);
  c[ImGuiCol_TableBorderLight] = ToVec4(WithAlpha(kBorder, 120));
  c[ImGuiCol_TextSelectedBg] = ToVec4(kBlueSoft);
  c[ImGuiCol_NavHighlight] = ToVec4(kOrange);
  c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.025f, 0.035f, 0.72f);
}

void LoadFonts(float scale) {
  g_fontUi = TryLoad("segoeui.ttf", 16.0f * scale);
  g_fontBold = TryLoad("seguisb.ttf", 16.0f * scale);
  g_fontTitle = TryLoad("segoeuib.ttf", 20.0f * scale);
  g_fontMono = TryLoad("consola.ttf", 13.5f * scale);
  if (!g_fontUi) g_fontUi = TryLoad("segoeui.ttf", 16.0f);
  if (!g_fontBold) g_fontBold = g_fontUi;
  if (!g_fontTitle) g_fontTitle = g_fontBold;
  if (!g_fontMono) g_fontMono = g_fontUi;
  if (g_fontUi) ImGui::GetIO().FontDefault = g_fontUi;
}

ImFont* FontUi() { return g_fontUi ? g_fontUi : ImGui::GetFont(); }
ImFont* FontBold() { return g_fontBold ? g_fontBold : ImGui::GetFont(); }
ImFont* FontTitle() { return g_fontTitle ? g_fontTitle : ImGui::GetFont(); }
ImFont* FontMono() { return g_fontMono ? g_fontMono : ImGui::GetFont(); }

void LoadAssets() {
  if (g_logoTex != 0) return;
  g_logoTex = CreateTextureRGBA(vx::asset::kLogoRgba, vx::asset::kLogoWidth, vx::asset::kLogoHeight);
}

bool LogoReady() { return g_logoTex != 0; }

void DrawLogo(ImDrawList* dl, ImVec2 c, float size, ImU32 tint) {
  const float h = size * 0.5f;
  if (g_logoTex != 0) {
    // Real emblem: white pixels, alpha = coverage. Tint at draw time.
    dl->AddImage(g_logoTex, ImVec2(c.x - h, c.y - h), ImVec2(c.x + h, c.y + h),
                 ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
    return;
  }
  // Vector fallback: hexagon ring + "V" chevron.
  const bool plainWhite = (tint == IM_COL32(255, 255, 255, 255));
  const ImU32 ring = plainWhite ? kOrange : tint;
  const ImU32 mark = plainWhite ? kText : tint;
  auto P = [&](float x, float y) { return ImVec2(c.x + x * h, c.y + y * h); };
  ImVec2 hex[6] = {P(0.0f, -0.95f), P(0.86f, -0.48f), P(0.86f, 0.48f),
                   P(0.0f, 0.95f), P(-0.86f, 0.48f), P(-0.86f, -0.48f)};
  dl->AddConvexPolyFilled(hex, 6, WithAlpha(ring, 44));
  dl->AddPolyline(hex, 6, ring, ImDrawFlags_Closed, 2.0f);
  ImVec2 v[3] = {P(-0.42f, -0.34f), P(0.0f, 0.40f), P(0.42f, -0.34f)};
  dl->AddPolyline(v, 3, mark, 0, 3.0f);
}

void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color, float thickness) {
  const float h = size * 0.5f;
  const float t = thickness;
  auto P = [&](float x, float y) { return ImVec2(center.x + x * h, center.y + y * h); };
  auto L = [&](float x0, float y0, float x1, float y1) { dl->AddLine(P(x0, y0), P(x1, y1), color, t); };
  auto R = [&](float x0, float y0, float x1, float y1, float r, float th) {
    dl->AddRect(P(x0, y0), P(x1, y1), color, r * h, 0, th);
  };
  auto RF = [&](float x0, float y0, float x1, float y1, float r) {
    dl->AddRectFilled(P(x0, y0), P(x1, y1), color, r * h, 0);
  };
  auto C = [&](float x, float y, float r, float th) { dl->AddCircle(P(x, y), r * h, color, 24, th); };
  auto CF = [&](float x, float y, float r) { dl->AddCircleFilled(P(x, y), r * h, color, 20); };

  switch (icon) {
    case Icon::Keymap: {
      R(-0.95f, -0.62f, 0.95f, 0.62f, 0.18f, t);
      for (int i = 0; i < 4; ++i) {
        float x = -0.60f + i * 0.40f;
        RF(x - 0.06f, -0.32f, x + 0.06f, -0.20f, 0.0f);
        if (i < 3) RF(x + 0.14f, -0.32f, x + 0.26f, -0.20f, 0.0f);
      }
      RF(-0.55f, 0.08f, -0.43f, 0.20f, 0.0f);
      RF(0.43f, 0.08f, 0.55f, 0.20f, 0.0f);
      RF(-0.22f, 0.22f, 0.22f, 0.34f, 0.04f);
      break;
    }
    case Icon::Apk: {
      R(-0.78f, -0.95f, 0.78f, 0.95f, 0.16f, t);
      L(0.0f, -0.55f, 0.0f, 0.30f);
      ImVec2 a[3] = {P(-0.30f, 0.05f), P(0.0f, 0.36f), P(0.30f, 0.05f)};
      dl->AddPolyline(a, 3, color, 0, t);
      L(-0.40f, 0.62f, 0.40f, 0.62f);
      break;
    }
    case Icon::Camera: {
      R(-0.92f, -0.50f, 0.92f, 0.70f, 0.16f, t);
      ImVec2 bump[4] = {P(-0.36f, -0.50f), P(-0.24f, -0.76f), P(0.24f, -0.76f), P(0.36f, -0.50f)};
      dl->AddPolyline(bump, 4, color, 0, t);
      C(0.0f, 0.10f, 0.36f, t);
      CF(0.60f, -0.22f, 0.07f);
      break;
    }
    case Icon::VolumeUp:
    case Icon::VolumeDown: {
      ImVec2 spk[7] = {P(-0.88f, -0.26f), P(-0.48f, -0.26f), P(-0.04f, -0.74f), P(-0.04f, 0.74f),
                       P(-0.48f, 0.26f), P(-0.88f, 0.26f), P(-0.88f, -0.26f)};
      dl->AddPolyline(spk, 7, color, 0, t);
      dl->PathArcTo(P(0.0f, 0.0f), 0.42f * h, -0.85f, 0.85f, 14);
      dl->PathStroke(color, 0, t);
      if (icon == Icon::VolumeUp) {
        dl->PathArcTo(P(0.0f, 0.0f), 0.76f * h, -0.85f, 0.85f, 18);
        dl->PathStroke(color, 0, t);
      }
      break;
    }
    case Icon::Rotate: {
      dl->PathArcTo(center, 0.68f * h, -3.6f, -0.5f, 28);
      dl->PathStroke(color, 0, t);
      // Arrow head at the arc end (angle -0.5 rad).
      float ax = center.x + std::cos(-0.5f) * 0.68f * h;
      float ay = center.y + std::sin(-0.5f) * 0.68f * h;
      dl->AddTriangleFilled(ImVec2(ax + 0.20f * h, ay - 0.02f * h), ImVec2(ax - 0.16f * h, ay - 0.22f * h),
                            ImVec2(ax - 0.06f * h, ay + 0.22f * h), color);
      CF(0.0f, 0.0f, 0.10f);
      break;
    }
    case Icon::Shake: {
      R(-0.34f, -0.88f, 0.34f, 0.88f, 0.14f, t);
      L(-0.12f, 0.66f, 0.12f, 0.66f);
      dl->PathArcTo(P(-0.62f, 0.0f), 0.5f * h, 2.35f, 3.9f, 8);
      dl->PathStroke(color, 0, t);
      dl->PathArcTo(P(0.62f, 0.0f), 0.5f * h, -0.78f, 0.78f, 8);
      dl->PathStroke(color, 0, t);
      break;
    }
    case Icon::Gear: {
      C(0.0f, 0.0f, 0.36f, t);
      for (int i = 0; i < 8; ++i) {
        float a = i * 0.785398f;
        L(std::cos(a) * 0.58f, std::sin(a) * 0.58f, std::cos(a) * 0.86f, std::sin(a) * 0.86f);
      }
      break;
    }
    case Icon::Back: {
      ImVec2 tri[3] = {P(0.55f, -0.62f), P(-0.55f, 0.0f), P(0.55f, 0.62f)};
      dl->AddTriangleFilled(tri[0], tri[1], tri[2], color);
      break;
    }
    case Icon::Home: {
      C(0.0f, 0.0f, 0.56f, t);
      break;
    }
    case Icon::Recents: {
      R(-0.52f, -0.52f, 0.52f, 0.52f, 0.10f, t);
      break;
    }
    case Icon::Play: {
      ImVec2 tri[3] = {P(-0.45f, -0.72f), P(0.72f, 0.0f), P(-0.45f, 0.72f)};
      dl->AddTriangleFilled(tri[0], tri[1], tri[2], color);
      break;
    }
    case Icon::Stop: {
      RF(-0.55f, -0.55f, 0.55f, 0.55f, 0.10f);
      break;
    }
    case Icon::Minimize:
      L(-0.6f, 0.0f, 0.6f, 0.0f);
      break;
    case Icon::Maximize:
      R(-0.52f, -0.52f, 0.52f, 0.52f, 0.0f, t);
      break;
    case Icon::Restore: {
      R(-0.60f, -0.30f, 0.30f, 0.60f, 0.0f, t);
      L(0.30f, -0.60f, 0.60f, -0.60f);
      L(0.60f, -0.60f, 0.60f, 0.30f);
      L(-0.30f, -0.60f, 0.60f, -0.60f);
      break;
    }
    case Icon::Close:
      L(-0.52f, -0.52f, 0.52f, 0.52f);
      L(-0.52f, 0.52f, 0.52f, -0.52f);
      break;
    case Icon::Check: {
      ImVec2 pts[3] = {P(-0.64f, 0.04f), P(-0.20f, 0.48f), P(0.68f, -0.48f)};
      dl->AddPolyline(pts, 3, color, 0, t);
      break;
    }
    case Icon::Warning: {
      ImVec2 tri[4] = {P(0.0f, -0.78f), P(0.88f, 0.72f), P(-0.88f, 0.72f), P(0.0f, -0.78f)};
      dl->AddPolyline(tri, 4, color, 0, t);
      L(0.0f, -0.28f, 0.0f, 0.22f);
      CF(0.0f, 0.48f, 0.08f);
      break;
    }
    case Icon::Info: {
      C(0.0f, 0.0f, 0.82f, t);
      CF(0.0f, -0.42f, 0.09f);
      L(0.0f, -0.12f, 0.0f, 0.46f);
      break;
    }
    case Icon::Log: {
      R(-0.65f, -0.88f, 0.65f, 0.88f, 0.12f, t);
      L(-0.36f, -0.42f, 0.36f, -0.42f);
      L(-0.36f, -0.08f, 0.36f, -0.08f);
      L(-0.36f, 0.26f, 0.20f, 0.26f);
      break;
    }
    case Icon::Engine:
    case Icon::Cpu:
    case Icon::Memory: {
      R(-0.46f, -0.46f, 0.46f, 0.46f, 0.10f, t);
      for (int i = -1; i <= 1; ++i) {
        float o = i * 0.30f;
        L(o, -0.82f, o, -0.46f);
        L(o, 0.46f, o, 0.82f);
        L(-0.82f, o, -0.46f, o);
        L(0.46f, o, 0.82f, o);
      }
      if (icon == Icon::Engine) CF(0.0f, 0.0f, 0.14f);
      if (icon == Icon::Memory) R(-0.2f, -0.2f, 0.2f, 0.2f, 0.03f, t);
      break;
    }
    case Icon::Monitor: {
      R(-0.88f, -0.72f, 0.88f, 0.36f, 0.10f, t);
      L(0.0f, 0.36f, 0.0f, 0.66f);
      L(-0.40f, 0.72f, 0.40f, 0.72f);
      break;
    }
    case Icon::Save: {
      ImVec2 floppy[6] = {P(-0.80f, -0.80f), P(0.46f, -0.80f), P(0.80f, -0.46f),
                          P(0.80f, 0.80f), P(-0.80f, 0.80f), P(-0.80f, -0.80f)};
      dl->AddPolyline(floppy, 6, color, 0, t);
      R(-0.42f, -0.80f, 0.26f, -0.34f, 0.02f, t);
      R(-0.48f, 0.10f, 0.48f, 0.80f, 0.02f, t);
      break;
    }
    case Icon::Target: {
      C(0.0f, 0.0f, 0.72f, t);
      CF(0.0f, 0.0f, 0.12f);
      L(0.0f, -0.95f, 0.0f, -0.55f);
      L(0.0f, 0.55f, 0.0f, 0.95f);
      L(-0.95f, 0.0f, -0.55f, 0.0f);
      L(0.55f, 0.0f, 0.95f, 0.0f);
      break;
    }
    case Icon::Aim: {
      C(0.0f, 0.0f, 0.50f, t);
      L(0.0f, -0.92f, 0.0f, -0.50f);
      L(0.0f, 0.50f, 0.0f, 0.92f);
      L(-0.92f, 0.0f, -0.50f, 0.0f);
      L(0.50f, 0.0f, 0.92f, 0.0f);
      CF(0.0f, 0.0f, 0.10f);
      break;
    }
    case Icon::Dpad: {
      R(-0.22f, -0.85f, 0.22f, 0.85f, 0.12f, t);
      R(-0.85f, -0.22f, 0.85f, 0.22f, 0.12f, t);
      break;
    }
    case Icon::Tap: {
      C(0.0f, 0.0f, 0.62f, t);
      CF(0.0f, 0.0f, 0.20f);
      break;
    }
    case Icon::Trash: {
      L(-0.78f, -0.56f, 0.78f, -0.56f);
      L(-0.28f, -0.56f, -0.20f, -0.86f);
      L(0.28f, -0.56f, 0.20f, -0.86f);
      L(-0.20f, -0.86f, 0.20f, -0.86f);
      R(-0.56f, -0.56f, 0.56f, 0.86f, 0.10f, t);
      L(-0.18f, -0.24f, -0.18f, 0.54f);
      L(0.18f, -0.24f, 0.18f, 0.54f);
      break;
    }
    case Icon::ChevronDown: {
      ImVec2 pts[3] = {P(-0.55f, -0.25f), P(0.0f, 0.32f), P(0.55f, -0.25f)};
      dl->AddPolyline(pts, 3, color, 0, t);
      break;
    }
    case Icon::Bolt: {
      ImVec2 bolt[6] = {P(0.22f, -0.92f), P(-0.50f, 0.08f), P(-0.06f, 0.08f), P(-0.22f, 0.92f),
                        P(0.50f, -0.10f), P(0.06f, -0.10f)};
      dl->AddConvexPolyFilled(bolt, 6, color);
      break;
    }
    case Icon::Fullscreen: {
      // Four outward corner brackets.
      L(-0.82f, -0.34f, -0.82f, -0.82f); L(-0.82f, -0.82f, -0.34f, -0.82f);
      L(0.82f, -0.34f, 0.82f, -0.82f);  L(0.82f, -0.82f, 0.34f, -0.82f);
      L(-0.82f, 0.34f, -0.82f, 0.82f);  L(-0.82f, 0.82f, -0.34f, 0.82f);
      L(0.82f, 0.34f, 0.82f, 0.82f);    L(0.82f, 0.82f, 0.34f, 0.82f);
      break;
    }
    case Icon::FullscreenExit: {
      // Four inward corner brackets.
      L(-0.82f, -0.34f, -0.82f, -0.82f); L(-0.82f, -0.82f, -0.34f, -0.82f);
      L(0.82f, -0.34f, 0.82f, -0.82f);  L(0.82f, -0.82f, 0.34f, -0.82f);
      L(-0.82f, 0.34f, -0.82f, 0.82f);  L(-0.82f, 0.82f, -0.34f, 0.82f);
      L(0.82f, 0.34f, 0.82f, 0.82f);    L(0.82f, 0.82f, 0.34f, 0.82f);
      L(-0.34f, -0.34f, -0.34f, -0.68f); L(-0.34f, -0.68f, -0.68f, -0.68f);
      L(0.34f, -0.34f, 0.34f, -0.68f);  L(0.34f, -0.68f, 0.68f, -0.68f);
      L(-0.34f, 0.34f, -0.34f, 0.68f);  L(-0.34f, 0.68f, -0.68f, 0.68f);
      L(0.34f, 0.34f, 0.34f, 0.68f);    L(0.34f, 0.68f, 0.68f, 0.68f);
      break;
    }
    case Icon::More: {
      CF(-0.62f, 0.0f, 0.13f);
      CF(0.0f, 0.0f, 0.13f);
      CF(0.62f, 0.0f, 0.13f);
      break;
    }
    case Icon::Wrench: {
      // Diagonal handle + open jaw ring.
      L(-0.68f, 0.68f, 0.16f, -0.16f);
      dl->PathArcTo(P(0.42f, -0.42f), 0.34f * h, -2.55f, 1.35f, 20);
      dl->PathStroke(color, 0, t);
      break;
    }
    case Icon::Power: {
      dl->PathArcTo(center, 0.66f * h, -1.05f, 4.19f, 30);
      dl->PathStroke(color, 0, t);
      L(0.0f, -0.86f, 0.0f, -0.06f);
      break;
    }
    case Icon::Restart: {
      dl->PathArcTo(center, 0.66f * h, -2.6f, 1.1f, 26);
      dl->PathStroke(color, 0, t);
      // Arrow head at the arc start (upper-left, angle -2.6).
      float ax = center.x + std::cos(-2.6f) * 0.66f * h;
      float ay = center.y + std::sin(-2.6f) * 0.66f * h;
      dl->AddTriangleFilled(ImVec2(ax - 0.26f * h, ay + 0.04f * h), ImVec2(ax + 0.14f * h, ay - 0.18f * h),
                            ImVec2(ax + 0.08f * h, ay + 0.26f * h), color);
      break;
    }
    case Icon::Volume: {
      ImVec2 spk[7] = {P(-0.88f, -0.26f), P(-0.48f, -0.26f), P(-0.04f, -0.74f), P(-0.04f, 0.74f),
                       P(-0.48f, 0.26f), P(-0.88f, 0.26f), P(-0.88f, -0.26f)};
      dl->AddPolyline(spk, 7, color, 0, t);
      dl->PathArcTo(P(0.0f, 0.0f), 0.42f * h, -0.85f, 0.85f, 14);
      dl->PathStroke(color, 0, t);
      break;
    }
    case Icon::ChevronUp: {
      ImVec2 pts[3] = {P(-0.55f, 0.25f), P(0.0f, -0.32f), P(0.55f, 0.25f)};
      dl->AddPolyline(pts, 3, color, 0, t);
      break;
    }
    case Icon::Snapshot: {
      // Down-arrow into a tray: save snapshot.
      L(0.0f, -0.78f, 0.0f, 0.20f);
      ImVec2 a[3] = {P(-0.34f, -0.08f), P(0.0f, 0.26f), P(0.34f, -0.08f)};
      dl->AddPolyline(a, 3, color, 0, t);
      L(-0.72f, 0.52f, -0.72f, 0.80f);
      L(-0.72f, 0.80f, 0.72f, 0.80f);
      L(0.72f, 0.80f, 0.72f, 0.52f);
      break;
    }
    case Icon::Folder: {
      ImVec2 fold[7] = {P(-0.86f, -0.60f), P(-0.24f, -0.60f), P(-0.08f, -0.38f),
                        P(0.86f, -0.38f), P(0.86f, 0.66f), P(-0.86f, 0.66f), P(-0.86f, -0.60f)};
      dl->AddPolyline(fold, 7, color, 0, t);
      break;
    }
    case Icon::Apps: {
      RF(-0.76f, -0.76f, -0.16f, -0.16f, 0.10f);
      RF(0.16f, -0.76f, 0.76f, -0.16f, 0.10f);
      RF(-0.76f, 0.16f, -0.16f, 0.76f, 0.10f);
      RF(0.16f, 0.16f, 0.76f, 0.76f, 0.10f);
      break;
    }
    case Icon::Record: {
      C(0.0f, 0.0f, 0.62f, t);
      CF(0.0f, 0.0f, 0.34f);
      break;
    }
    case Icon::Video: {
      R(-0.92f, -0.52f, 0.34f, 0.52f, 0.14f, t);
      ImVec2 lens[4] = {P(0.40f, -0.26f), P(0.90f, -0.52f), P(0.90f, 0.52f), P(0.40f, 0.26f)};
      dl->AddPolyline(lens, 4, color, ImDrawFlags_Closed, t);
      break;
    }
    case Icon::Sync: {
      L(-0.78f, -0.34f, 0.56f, -0.34f);
      ImVec2 ar1[3] = {P(0.34f, -0.62f), P(0.74f, -0.34f), P(0.34f, -0.06f)};
      dl->AddPolyline(ar1, 3, color, 0, t);
      L(0.78f, 0.34f, -0.56f, 0.34f);
      ImVec2 ar2[3] = {P(-0.34f, 0.06f), P(-0.74f, 0.34f), P(-0.34f, 0.62f)};
      dl->AddPolyline(ar2, 3, color, 0, t);
      break;
    }
    case Icon::Location: {
      C(0.0f, -0.26f, 0.42f, t);
      CF(0.0f, -0.26f, 0.13f);
      L(-0.31f, 0.04f, 0.0f, 0.86f);
      L(0.31f, 0.04f, 0.0f, 0.86f);
      break;
    }
  }
}

bool AccentButton(const char* label, ImVec2 size, ImU32 accent, bool enabled) {
  ImVec4 base = ToVec4(accent);
  ImVec4 hov = ToVec4(Lighten(accent, 26));
  ImVec4 act = ToVec4(Lighten(accent, 8));
  act.x *= 0.86f; act.y *= 0.86f; act.z *= 0.86f;
  ImGui::PushStyleColor(ImGuiCol_Button, base);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
  ImGui::PushStyleColor(ImGuiCol_Text, accent == kWarn ? ImVec4(0.055f, 0.065f, 0.085f, 1.0f)
                                                         : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16, 8));
  if (ImFont* f = FontBold()) ImGui::PushFont(f);
  if (!enabled) ImGui::BeginDisabled();
  bool clicked = ImGui::Button(label, size);
  if (!enabled) ImGui::EndDisabled();
  if (FontBold()) ImGui::PopFont();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(4);
  return clicked && enabled;
}

bool GhostButton(const char* label, ImVec2 size, bool enabled) {
  ImGui::PushStyleColor(ImGuiCol_Button, ToVec4(kPanel, 0.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ToVec4(kHover));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ToVec4(kPanelAlt));
  ImGui::PushStyleColor(ImGuiCol_Border, ToVec4(kBorder));
  ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(enabled ? kText : kTextFaint));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 7));
  if (!enabled) ImGui::BeginDisabled();
  bool clicked = ImGui::Button(label, size);
  if (!enabled) ImGui::EndDisabled();
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor(5);
  return clicked && enabled;
}

bool DangerButton(const char* label, ImVec2 size) {
  return AccentButton(label, size, kRed, true);
}

float DrawPill(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 dot, ImU32 textColor, ImFont* font) {
  ImFont* f = font ? font : FontUi();
  const float fontSize = f->FontSize;
  const float padX = 10.0f;
  const float height = 24.0f;
  ImVec2 ts = f->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
  const float w = padX + (dot ? 11.0f : 0.0f) + ts.x + padX;
  dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + height), kPanelAlt, height * 0.5f);
  dl->AddRect(pos, ImVec2(pos.x + w, pos.y + height), WithAlpha(kBorder, 190), height * 0.5f, 0, 1.0f);
  float tx = pos.x + padX;
  if (dot) {
    dl->AddCircleFilled(ImVec2(tx + 3.5f, pos.y + height * 0.5f), 3.5f, dot, 12);
    tx += 11.0f;
  }
  dl->AddText(f, fontSize, ImVec2(tx, pos.y + (height - ts.y) * 0.5f), textColor, text);
  return w;
}

bool SidebarButton(const char* id, Icon icon, bool active, const char* tooltip, bool enabled) {
  const float sz = 40.0f;
  ImVec2 p = ImGui::GetCursorScreenPos();
  if (!enabled) ImGui::BeginDisabled();
  bool clicked = ImGui::InvisibleButton(id, ImVec2(sz, sz));
  if (!enabled) ImGui::EndDisabled();
  bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImU32 bg = active ? kOrangeSoft : ((hovered && enabled) ? kHover : 0);
  if (bg) dl->AddRectFilled(p, ImVec2(p.x + sz, p.y + sz), bg, 9.0f);
  if (active) dl->AddRectFilled(ImVec2(p.x, p.y + 8.0f), ImVec2(p.x + 3.0f, p.y + sz - 8.0f), kOrange, 2.0f);
  ImU32 col = active ? kOrange : ((hovered && enabled) ? kText : (enabled ? kTextDim : kTextFaint));
  DrawIcon(dl, icon, ImVec2(p.x + sz * 0.5f, p.y + sz * 0.5f), 19.0f, col);
  if (hovered && tooltip && tooltip[0]) {
    ImGui::PushFont(FontUi());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 6));
    ImGui::SetTooltip("%s", tooltip);
    ImGui::PopStyleVar();
    ImGui::PopFont();
  }
  return clicked && enabled;
}

}  // namespace vx::theme
