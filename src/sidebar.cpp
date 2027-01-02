// VEXORA Emulator - BlueStacks 5 parity chrome: navy 34px top bar (VEXORA emblem + wordmark,
// Home/Instances, help/menu/window buttons/collapse chevron), 38px navy right rail (14 top
// tool icons + 4 pinned bottom buttons), anchored panels (volume, operation recorder,
// multi-instance, video, shared folder, location), activity log drawer and settings page.
#include "ui_panels.h"
#include "bs_actions.h"
#include "guest_ui.h"
#include "main_window.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <shellapi.h>
#include <string>
#include <vector>

namespace vx::ui {

namespace {

const ImGuiWindowFlags kChromeFlags =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavFocus |
    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

// Top bar / right rail geometry (BlueStacks 5 reference: 30px bar, 33px rail -> VEXORA 34/38).
constexpr float kTopBarH = 34.0f;
constexpr float kRailW = 52.0f;
constexpr float kTopBtn = 32.0f;  // right-side top bar button box

// Right rail: 15 top tools (added Game Boost / Free RAM), 4 bottom pinned buttons.
constexpr int kRailTopCount = 15;
constexpr int kRailBottomCount = 4;
constexpr float kRailTopPad = 6.0f;
constexpr float kRailGroupGap = 6.0f;
constexpr float kRailBottomBtn = 34.0f;
constexpr float kRailBottomPitch = 36.0f;
constexpr float kRailBottomPad = 4.0f;
constexpr float kRailPitchMax = 36.0f;
constexpr float kRailBtnMax = 34.0f;
constexpr float kRailBtnMin = 26.0f;

struct RailMetrics {
  float pitch = 36.0f;   // top group vertical pitch
  float btn = 34.0f;     // top group button size
  float topY = 0.0f;     // first top button y (screen)
  float bottomY = 0.0f;  // gear (first bottom) button y (screen)
};

RailMetrics ComputeRailMetrics(float railY, float railH) {
  RailMetrics m;
  const float bottomH = (kRailBottomCount - 1) * kRailBottomPitch + kRailBottomBtn;  // 142
  m.bottomY = railY + railH - kRailBottomPad - bottomH;
  const float topStart = railY + kRailTopPad;
  float pitch = std::min(kRailPitchMax, (m.bottomY - kRailGroupGap - topStart) / kRailTopCount);
  if (pitch < kRailBtnMin + 2.0f) pitch = kRailBtnMin + 2.0f;
  m.pitch = pitch;
  float btn = std::min(kRailBtnMax, pitch - 2.0f);
  if (btn < kRailBtnMin) btn = kRailBtnMin;
  m.btn = btn;
  m.topY = topStart + (pitch - btn) * 0.5f;
  return m;
}

void DrawTooltip(const char* text) {
  if (!text || !text[0]) return;
  ImGui::PushFont(theme::FontUi());
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.0f, 5.0f));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(theme::kPanelAlt, 0.98f));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(theme::kBorder));
  ImGui::SetTooltip("%s", text);
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar();
  ImGui::PopFont();
}

std::string ClipMono(const std::string& s, size_t maxLen) {
  if (s.size() <= maxLen) return s;
  if (maxLen < 4) return s.substr(0, maxLen);
  return s.substr(0, maxLen - 3) + "...";
}

// Flat top bar icon button (32x32 or 34x34): rounded-4 subtle hover, red hover for Close.
bool TopBarIconButton(ImDrawList* dl, float x, float y, float w, float h, const char* id,
                      theme::Icon icon, float iconSize, const char* tooltip, bool active,
                      bool danger, bool enabled = true) {
  ImGui::SetCursorScreenPos(ImVec2(x, y));
  ImGui::PushID(id);
  if (!enabled) ImGui::BeginDisabled();
  const bool clicked = ImGui::InvisibleButton("##tbb", ImVec2(w, h));
  if (!enabled) ImGui::EndDisabled();
  ImGui::PopID();
  const bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
  const bool act = ImGui::IsItemActive();
  if (hov) {
    const ImU32 hb = danger ? theme::kOrange
                            : (act ? IM_COL32(255, 255, 255, 30) : IM_COL32(255, 255, 255, 18));
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), hb, 4.0f);
  }
  ImU32 col = active ? theme::kOrange
                     : (hov ? IM_COL32(255, 255, 255, 255)
                            : (enabled ? theme::kTextDim : theme::kTextFaint));
  if (danger && hov) col = IM_COL32(255, 255, 255, 255);
  theme::DrawIcon(dl, icon, ImVec2(x + w * 0.5f, y + h * 0.5f), iconSize, col, 1.6f);
  if (hov) DrawTooltip(tooltip);
  return clicked && enabled;
}

// Adaptive rail button: flat BlueStacks style, rounded-4 hover, 2px red bar on the rail inner
// edge when active, 20px outline icon, tooltip, optional right-click flag.
bool RailButton(ImDrawList* dl, float railX, float railW, float y, float sz, const char* id,
                theme::Icon icon, bool active, const char* tooltip, bool enabled,
                bool* rightClicked = nullptr) {
  const float bx = railX + (railW - sz) * 0.5f;
  ImGui::SetCursorScreenPos(ImVec2(bx, y));
  if (!enabled) ImGui::BeginDisabled();
  ImGui::PushID(id);
  bool clicked = ImGui::InvisibleButton("##rb", ImVec2(sz, sz));
  if (rightClicked) *rightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
  ImGui::PopID();
  if (!enabled) ImGui::EndDisabled();
  bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);

  const bool pressed = ImGui::IsItemActive();
  ImU32 bg = active ? theme::kOrangeSoft
                    : ((hovered && enabled) ? (pressed ? theme::WithAlpha(theme::kHover, 255)
                                                       : theme::WithAlpha(theme::kHover, 235))
                                            : 0);
  if (bg) dl->AddRectFilled(ImVec2(bx, y), ImVec2(bx + sz, y + sz), bg, 4.0f);
  if (active) {
    const float barH = sz * 0.55f;
    dl->AddRectFilled(ImVec2(railX + 1.0f, y + (sz - barH) * 0.5f),
                      ImVec2(railX + 3.0f, y + (sz + barH) * 0.5f), theme::kOrange, 1.0f);
  }
  ImU32 col = active ? theme::kOrange
                     : ((hovered && enabled)
                            ? IM_COL32(255, 255, 255, 255)
                            : (enabled ? theme::kTextDim : theme::kTextFaint));
  theme::DrawIcon(dl, icon, ImVec2(bx + sz * 0.5f, y + sz * 0.5f), std::min(20.0f, sz * 0.68f),
                  col, 1.55f);
  if (hovered) DrawTooltip(tooltip);
  return clicked && enabled;
}

std::string ClipToWidth(ImFont* font, float size, const std::string& s, float maxW) {
  if (maxW <= 4.0f) return {};
  if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, s.c_str()).x <= maxW) return s;
  std::string out = s;
  while (out.size() > 1) {
    out.pop_back();
    const std::string trial = out + "..";
    if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, trial.c_str()).x <= maxW) return trial;
  }
  return s.substr(0, 1);
}

void PushPopupStyle(float padX, float padY) {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f, 2.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 6.0f);
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(theme::kPanel, 0.99f));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(theme::kBorder));
  ImGui::PushStyleColor(ImGuiCol_Header, theme::ToVec4(theme::kHover));
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, theme::ToVec4(theme::kHover));
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, theme::ToVec4(theme::kHover));
  ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(theme::kText));
}

void PopPopupStyle() {
  ImGui::PopStyleColor(6);
  ImGui::PopStyleVar(3);
}

}  // namespace

void DrawTopBar(App& app) {
  const Layout& l = app.layout;
  if (app.fullscreen || l.width < 64.0f || l.topBarH <= 0.0f) return;

  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(l.width, l.topBarH));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##topbar", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float W = l.width;
  const float H = l.topBarH;
  const float cy = H * 0.5f;

  dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), theme::kSidebar);
  dl->AddLine(ImVec2(0.0f, 0.5f), ImVec2(W, 0.5f), IM_COL32(255, 255, 255, 16), 1.0f);
  dl->AddLine(ImVec2(0.0f, H - 0.5f), ImVec2(W, H - 0.5f), theme::kBorder, 1.0f);

  ImFont* fontBold = theme::FontBold();
  const bool running = app.emu.IsRunning();

  // ---- Brand: VEXORA emblem 22px + "VEXORA" wordmark.
  theme::DrawLogo(dl, ImVec2(17.0f, cy), 22.0f, theme::kText);
  ImVec2 brandSize = fontBold->CalcTextSizeA(15.0f, FLT_MAX, 0.0f, "VEXORA");
  dl->AddText(fontBold, 15.0f, ImVec2(36.0f, cy - brandSize.y * 0.5f - 0.5f), theme::kText,
              "VEXORA");

  // ---- Left group: Home (center x=186) and Instances (center x=222), 34x34 hit boxes.
  const float leftBtn = 34.0f;
  const float leftBtnY = cy - leftBtn * 0.5f;
  if (TopBarIconButton(dl, 186.0f - leftBtn * 0.5f, leftBtnY, leftBtn, leftBtn, "##t_home",
                       theme::Icon::Home, 17.0f, "Home", app.activeAppTab == 0, false)) {
    guest::LaunchHome();
    app.activeAppTab = 0;
  }
  if (TopBarIconButton(dl, 222.0f - leftBtn * 0.5f, leftBtnY, leftBtn, leftBtn, "##t_inst",
                       theme::Icon::Recents, 17.0f, "Multi-instance manager",
                       app.railPanel == RailPanel::Instances, false)) {
    if (app.showSettings) app.showSettings = false;
    if (app.showLogs) app.showLogs = false;
    if (app.railCollapsed) {
      app.railCollapsed = false;
      app.railPanel = RailPanel::Instances;
    } else {
      app.railPanel =
          (app.railPanel == RailPanel::Instances) ? RailPanel::None : RailPanel::Instances;
    }
  }

  // ---- Right group: 32x32 buttons anchored to the right edge.
  // From RIGHT edge: Collapse, Close, Maximize/Restore, Minimize, Menu, Help.
  const float btn = kTopBtn;
  const float btnY = cy - btn * 0.5f;
  const float xHelp = W - btn * 6.0f;
  const float xMenu = W - btn * 5.0f;
  const float xMin = W - btn * 4.0f;
  const float xMax = W - btn * 3.0f;
  const float xClose = W - btn * 2.0f;
  const float xCollapse = W - btn;

  const bool helpClicked =
      TopBarIconButton(dl, xHelp, btnY, btn, btn, "##t_help", theme::Icon::Help, 17.0f,
                       "About VEXORA & shortcuts", false, false);
  const bool menuClicked =
      TopBarIconButton(dl, xMenu, btnY, btn, btn, "##t_menu", theme::Icon::Menu, 17.0f, "Menu",
                       false, false);
  if (TopBarIconButton(dl, xMin, btnY, btn, btn, "##t_min", theme::Icon::Minimize, 16.0f,
                       "Minimize", false, false)) {
    ShowWindow(app.hwnd, SW_MINIMIZE);
  }
  const bool maxed = IsMaximized(app.hwnd);
  if (TopBarIconButton(dl, xMax, btnY, btn, btn, "##t_max",
                       maxed ? theme::Icon::Restore : theme::Icon::Maximize, 16.0f,
                       maxed ? "Restore" : "Maximize", false, false)) {
    ToggleMaximize(app.hwnd);
  }
  if (TopBarIconButton(dl, xClose, btnY, btn, btn, "##t_close", theme::Icon::Close, 16.0f,
                       "Close", false, true)) {
    PostMessageW(app.hwnd, WM_CLOSE, 0, 0);
  }
  if (TopBarIconButton(dl, xCollapse, btnY, btn, btn, "##t_collapse",
                       app.railCollapsed ? theme::Icon::Expand : theme::Icon::Collapse, 16.0f,
                       app.railCollapsed ? "Expand right rail" : "Collapse right rail", false,
                       false)) {
    app.railCollapsed = !app.railCollapsed;
    if (app.railCollapsed) app.railPanel = RailPanel::None;
    app.Log(app.railCollapsed ? "right rail collapsed" : "right rail expanded");
  }

  // ---- Menu popup (navy): Settings, Activity log, Fullscreen, Restart/Stop engine, About.
  bool openHelpFromMenu = false;
  if (menuClicked) ImGui::OpenPopup("##topmenu");
  const float menuW = 204.0f;
  ImGui::SetNextWindowPos(ImVec2(xMenu + btn - menuW, H + 2.0f), ImGuiCond_Appearing);
  ImGui::SetNextWindowSize(ImVec2(menuW, 0.0f), ImGuiCond_Always);
  PushPopupStyle(6.0f, 6.0f);
  if (ImGui::BeginPopup("##topmenu")) {
    ImDrawList* pdl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const float itemW = menuW - 12.0f;
    auto item = [&](const char* label, bool enabled, ImU32 col) -> bool {
      if (!enabled) ImGui::BeginDisabled();
      ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(col));
      const bool hit = ImGui::Selectable(label, false, 0, ImVec2(itemW, 30.0f));
      ImGui::PopStyleColor();
      if (!enabled) ImGui::EndDisabled();
      return hit && enabled;
    };
    auto separator = [&]() {
      const float ly = ImGui::GetCursorScreenPos().y + 3.0f;
      pdl->AddLine(ImVec2(wp.x + 12.0f, ly), ImVec2(wp.x + menuW - 12.0f, ly),
                   theme::WithAlpha(theme::kBorder, 180), 1.0f);
      ImGui::Dummy(ImVec2(1.0f, 7.0f));
    };
    if (item("Settings", true, theme::kText)) {
      app.draftConfig = app.config;
      app.settingsTab = 0;
      app.showSettings = true;
      app.showLogs = false;
      app.railPanel = RailPanel::None;
      ImGui::CloseCurrentPopup();
    }
    if (item("Activity log", true, theme::kText)) {
      app.showLogs = !app.showLogs;
      if (app.showLogs) {
        app.showSettings = false;
        app.railPanel = RailPanel::None;
      }
      ImGui::CloseCurrentPopup();
    }
    if (item("Fullscreen", true, theme::kText)) {
      ImGui::CloseCurrentPopup();
      app.ToggleFullscreen();
    }
    separator();
    if (item("Restart engine", running, theme::kText)) {
      ImGui::CloseCurrentPopup();
      app.RestartEngine();
    }
    if (item("Stop engine", running, theme::kRed)) {
      ImGui::CloseCurrentPopup();
      app.StopEngine();
    }
    separator();
    if (item("About VEXORA", true, theme::kText)) {
      openHelpFromMenu = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  PopPopupStyle();
  if (openHelpFromMenu) ImGui::OpenPopup("##helppopup");

  // ---- Help / About popup: app info + shortcuts list.
  if (helpClicked) ImGui::OpenPopup("##helppopup");
  const float helpW = 340.0f;
  ImGui::SetNextWindowPos(ImVec2(xHelp + btn - helpW, H + 2.0f), ImGuiCond_Appearing);
  ImGui::SetNextWindowSize(ImVec2(helpW, 0.0f), ImGuiCond_Always);
  PushPopupStyle(0.0f, 0.0f);
  if (ImGui::BeginPopup("##helppopup")) {
    const ImVec2 wp = ImGui::GetWindowPos();
    ImDrawList* pdl = ImGui::GetWindowDrawList();
    ImFont* fUi = theme::FontUi();
    const float x0 = wp.x + 16.0f;
    const float x1 = wp.x + helpW - 16.0f;
    float y = wp.y + 14.0f;

    theme::DrawLogo(pdl, ImVec2(x0 + 9.0f, y + 9.0f), 20.0f, theme::kText);
    pdl->AddText(fontBold, 14.0f, ImVec2(x0 + 26.0f, y), theme::kText, "VEXORA Emulator");
    y += 21.0f;
    pdl->AddText(fUi, 11.5f, ImVec2(x0 + 26.0f, y), theme::kTextDim,
                 "Android 9 (AOSP) x86_64 - Win32 + DirectX 11");
    y += 25.0f;
    pdl->AddLine(ImVec2(x0, y), ImVec2(x1, y), theme::WithAlpha(theme::kBorder, 180), 1.0f);
    y += 10.0f;
    pdl->AddText(fontBold, 9.5f, ImVec2(x0, y), theme::kTextFaint, "SHORTCUTS");
    y += 19.0f;
    static const struct {
      const char* key;
      const char* desc;
    } kRows[] = {
        {"F1", "Keymapping overlay"},
        {"F11", "Toggle fullscreen"},
        {"Esc", "Exit fullscreen / close dialog"},
        {"Drag & drop .apk", "Install APK"},
        {"Sync input", "Broadcast keys to running instances"},
        {"Macro recorder", "Record & replay touches and keys"},
    };
    for (const auto& r : kRows) {
      pdl->AddText(fontBold, 11.5f, ImVec2(x0, y), theme::kText, r.key);
      pdl->AddText(fUi, 11.5f, ImVec2(x0 + 116.0f, y), theme::kTextDim, r.desc);
      y += 21.0f;
    }
    y += 3.0f;
    pdl->AddLine(ImVec2(x0, y), ImVec2(x1, y), theme::WithAlpha(theme::kBorder, 180), 1.0f);
    y += 9.0f;
    pdl->AddText(fUi, 10.5f, ImVec2(x0, y), theme::kTextFaint,
                 "Switch AVDs from the Multi-instance panel (top bar or rail).");
    y += 18.0f;
    ImGui::Dummy(ImVec2(helpW - 32.0f, y - wp.y));
    ImGui::EndPopup();
  }
  PopPopupStyle();

  // Drag the borderless window by its top bar; double-click toggles maximize.
  if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
      ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered()) {
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      ToggleMaximize(app.hwnd);
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      ReleaseCapture();
      SendMessageW(app.hwnd, WM_NCLBUTTONDOWN, static_cast<WPARAM>(HTCAPTION), 0);
    }
  }

  ImGui::End();
  ImGui::PopStyleVar(2);
}

namespace {

ImVec2 ClampPanelPos(ImVec2 p, ImVec2 size, float minY, float maxY) {
  if (p.y < minY) p.y = minY;
  if (p.y + size.y > maxY) p.y = maxY - size.y;
  if (p.y < minY) p.y = minY;
  return p;
}

bool PointInRect(ImVec2 p, ImVec2 a, ImVec2 b) {
  return p.x >= a.x && p.x <= b.x && p.y >= a.y && p.y <= b.y;
}

// Anchored media volume panel (opened from the rail volume button).
void DrawVolumePanel(App& app, ImVec2 r0, ImVec2 r1) {
  const float w = r1.x - r0.x;
  const float h = r1.y - r0.y;
  ImGui::SetNextWindowPos(r0);
  ImGui::SetNextWindowSize(ImVec2(w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##volpanel", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(r0.x + 2.0f, r0.y + 5.0f), ImVec2(r1.x + 2.0f, r1.y + 5.0f),
                    IM_COL32(0, 0, 0, 90), 10.0f);
  dl->AddRectFilled(r0, r1, theme::kPanel, 10.0f);
  dl->AddRect(r0, r1, theme::kBorder, 10.0f, 0, 1.0f);

  const guest::Snapshot snap = guest::Get();
  const uint64_t now = NowMs();
  int level = snap.mediaVolume;
  if (app.volumeUiAt != 0 && now - app.volumeUiAt < 2500 && app.volumeUiLevel >= 0) {
    level = app.volumeUiLevel;
  }
  const bool known = level >= 0;
  const int shown = known ? std::min(15, std::max(0, level)) : 0;
  const bool running = app.emu.IsRunning();

  ImFont* fontUi = theme::FontUi();
  ImFont* fontBold = theme::FontBold();
  dl->AddText(fontBold, 12.0f, ImVec2(r0.x + 14.0f, r0.y + 10.0f), theme::kText, "Media volume");
  const std::string lvl = known ? FormatString("%d / 15", shown) : std::string("unknown");
  ImVec2 ls = fontUi->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, lvl.c_str());
  dl->AddText(fontUi, 12.0f, ImVec2(r1.x - 14.0f - ls.x, r0.y + 10.0f),
              known ? theme::kTextDim : theme::kTextFaint, lvl.c_str());

  auto apply = [&](int v) {
    if (v < 0) v = 0;
    if (v > 15) v = 15;
    guest::SetMediaVolume(v);
    app.volumeUiLevel = v;
    app.volumeUiAt = NowMs();
    app.Log("media volume -> " + std::to_string(v));
  };

  const float rowY = r0.y + 40.0f;
  const float btn = 28.0f;
  const float rowCy = rowY + btn * 0.5f;
  const float minusX = r0.x + 12.0f;
  const float plusX = r1.x - 12.0f - btn;
  const float sliderX0 = minusX + btn + 10.0f;
  const float sliderX1 = plusX - 10.0f;
  const float sliderW = std::max(10.0f, sliderX1 - sliderX0);

  auto drawStep = [&](float bx, const char* id, bool plus) -> bool {
    ImGui::SetCursorScreenPos(ImVec2(bx, rowY));
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##sb", ImVec2(btn, btn));
    ImGui::PopID();
    bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    dl->AddRectFilled(ImVec2(bx, rowY), ImVec2(bx + btn, rowY + btn),
                      (hov && running) ? theme::kHover : theme::kPanelAlt, 6.0f);
    dl->AddRect(ImVec2(bx, rowY), ImVec2(bx + btn, rowY + btn),
                theme::WithAlpha(theme::kBorder, 200), 6.0f, 0, 1.0f);
    ImU32 c = running ? (hov ? theme::kText : theme::kTextDim) : theme::kTextFaint;
    dl->AddLine(ImVec2(bx + 8.0f, rowCy), ImVec2(bx + btn - 8.0f, rowCy), c, 1.6f);
    if (plus) dl->AddLine(ImVec2(bx + btn * 0.5f, rowY + 8.0f), ImVec2(bx + btn * 0.5f, rowY + btn - 8.0f), c, 1.6f);
    return clicked && running;
  };
  if (drawStep(minusX, "##volm", false)) apply((known ? shown : 8) - 1);
  if (drawStep(plusX, "##volp", true)) apply((known ? shown : 8) + 1);

  // Slider 0..15.
  ImGui::SetCursorScreenPos(ImVec2(sliderX0, rowY));
  ImGui::PushID(880);
  ImGui::InvisibleButton("##volslider", ImVec2(sliderW, btn));
  ImGui::PopID();
  const bool sActive = ImGui::IsItemActive();
  const bool sHover = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
  if (sActive && running) {
    float t = (ImGui::GetIO().MousePos.x - sliderX0) / sliderW;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    const int v = static_cast<int>(t * 15.0f + 0.5f);
    if (v != app.volumeUiLevel || app.volumeUiAt == 0) apply(v);
  }
  const float knobX = sliderX0 + (static_cast<float>(shown) / 15.0f) * sliderW;
  dl->AddRectFilled(ImVec2(sliderX0, rowCy - 2.0f), ImVec2(sliderX1, rowCy + 2.0f), theme::kPanelAlt, 2.0f);
  if (known) {
    dl->AddRectFilled(ImVec2(sliderX0, rowCy - 2.0f), ImVec2(knobX, rowCy + 2.0f), theme::kOrange, 2.0f);
    dl->AddCircleFilled(ImVec2(knobX, rowCy), (sHover || sActive) ? 8.0f : 7.0f,
                        sActive ? theme::kText : theme::kOrange, 24);
  } else {
    dl->AddRect(ImVec2(sliderX0, rowCy - 3.0f), ImVec2(sliderX1, rowCy + 3.0f),
                theme::WithAlpha(theme::kBorder, 220), 2.0f, 0, 1.0f);
  }

  if (!running) {
    dl->AddText(fontUi, 11.0f, ImVec2(r0.x + 14.0f, r0.y + h - 20.0f), theme::kTextFaint,
                "engine stopped - volume unavailable");
  }

  ImGui::End();
  ImGui::PopStyleVar(2);
}

// ---- Rail panel helpers + BlueStacks 5 parity panels ----------------------

void BeginPanelWindow(const char* id, ImVec2 r0, ImVec2 r1) {
  ImGui::SetNextWindowPos(r0);
  ImGui::SetNextWindowSize(ImVec2(r1.x - r0.x, r1.y - r0.y));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  ImGui::Begin(id, nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
}

void EndPanelWindow() {
  ImGui::End();
  ImGui::PopStyleVar(2);
}

void PanelChrome(ImDrawList* dl, ImVec2 r0, ImVec2 r1, const char* title) {
  dl->AddRectFilled(ImVec2(r0.x + 2.0f, r0.y + 5.0f), ImVec2(r1.x + 2.0f, r1.y + 5.0f),
                    IM_COL32(0, 0, 0, 90), 10.0f);
  dl->AddRectFilled(r0, r1, theme::kPanel, 10.0f);
  dl->AddRect(r0, r1, theme::kBorder, 10.0f, 0, 1.0f);
  ImFont* fontBold = theme::FontBold();
  dl->AddText(fontBold, 10.5f, ImVec2(r0.x + 14.0f, r0.y + 10.0f), theme::kTextFaint, title);
  dl->AddLine(ImVec2(r0.x + 12.0f, r0.y + 28.0f), ImVec2(r1.x - 12.0f, r0.y + 28.0f),
              theme::WithAlpha(theme::kBorder, 170), 1.0f);
}

bool PanelButton(ImDrawList* dl, ImVec2 a, ImVec2 b, const char* id, const char* label, bool enabled,
                 ImU32 bg, ImU32 hoverBg, ImU32 fg) {
  ImGui::SetCursorScreenPos(a);
  ImGui::PushID(id);
  if (!enabled) ImGui::BeginDisabled();
  const bool clicked = ImGui::InvisibleButton("##pb", ImVec2(b.x - a.x, b.y - a.y));
  const bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
  const bool act = ImGui::IsItemActive();
  if (!enabled) ImGui::EndDisabled();
  ImGui::PopID();
  ImU32 fill = !enabled ? theme::kPanelAlt
                        : (act ? theme::WithAlpha(hoverBg, 255)
                               : (hov ? theme::WithAlpha(hoverBg, 255) : bg));
  dl->AddRectFilled(a, b, fill, 6.0f);
  dl->AddRect(a, b, theme::WithAlpha(theme::kBorder, enabled ? 215 : 120), 6.0f, 0, 1.0f);
  ImFont* f = theme::FontBold();
  const float fs = 11.5f;
  ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
  dl->AddText(f, fs, ImVec2(a.x + (b.x - a.x - ts.x) * 0.5f, a.y + (b.y - a.y - ts.y) * 0.5f),
              enabled ? fg : theme::kTextFaint, label);
  return clicked && enabled;
}

void StyleInputText() {
  ImGui::PushStyleColor(ImGuiCol_FrameBg, theme::ToVec4(theme::kPanelAlt));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, theme::ToVec4(theme::kHover));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, theme::ToVec4(theme::kHover));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(theme::kBorder));
  ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(theme::kText));
  ImGui::PushStyleColor(ImGuiCol_TextDisabled, theme::ToVec4(theme::kTextFaint));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 5.0f));
}

void UnstyleInputText() {
  ImGui::PopStyleVar(3);
  ImGui::PopStyleColor(6);
}

// Operation recorder (macro) panel: record, list, play, stop, delete.
void DrawMacroPanel(App& app, ImVec2 r0, ImVec2 r1) {
  BeginPanelWindow("##macropanel", r0, r1);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  PanelChrome(dl, r0, r1, "OPERATION RECORDER");
  ImFont* fontUi = theme::FontUi();
  ImFont* fontBold = theme::FontBold();
  const bool running = app.emu.IsRunning();
  const bool recording = bs::MacroRecording();
  const bool playing = bs::MacroPlaying();
  const uint64_t now = NowMs();
  const float innerX = r0.x + 14.0f;
  const float innerW = (r1.x - r0.x) - 28.0f;

  static std::vector<bs::MacroInfo> cached;
  static uint64_t refreshAt = 0;
  static uint64_t lastRefresh = 0;
  if (lastRefresh == 0 || now >= refreshAt) {
    cached = bs::ListMacros();
    lastRefresh = now;
    refreshAt = now + 700;
  }
  static std::string confirmDelete;
  static uint64_t confirmAt = 0;

  // Status row.
  const float sy = r0.y + 48.0f;
  ImU32 dotCol = recording ? theme::kRed : (playing ? theme::kGreen : theme::kTextFaint);
  dl->AddCircleFilled(ImVec2(innerX + 5.0f, sy), 4.5f, dotCol, 14);
  std::string status = "Idle";
  if (recording) {
    const double secs = static_cast<double>(bs::RecordElapsedMs()) / 1000.0;
    status = FormatString("Recording %.1f s", secs);
  } else if (playing) {
    status = "Playing macro";
  }
  dl->AddText(fontUi, 12.5f, ImVec2(innerX + 16.0f, sy - 8.0f),
              (recording || playing) ? theme::kText : theme::kTextDim, status.c_str());
  if (playing) {
    if (PanelButton(dl, ImVec2(r1.x - 14.0f - 58.0f, sy - 12.0f), ImVec2(r1.x - 14.0f, sy + 12.0f),
                    "##macstop", "Stop", true, theme::kOrange,
                    theme::WithAlpha(theme::kOrange, 230), IM_COL32(255, 255, 255, 255))) {
      bs::MacroStop();
      refreshAt = 0;
    }
  }

  // Record / stop recording.
  if (PanelButton(dl, ImVec2(innerX, r0.y + 68.0f), ImVec2(r1.x - 14.0f, r0.y + 100.0f), "##macrec",
                  recording ? "Stop recording" : "Record operation", running && !playing,
                  recording ? theme::kOrange : theme::kPanelAlt,
                  recording ? theme::WithAlpha(theme::kOrange, 230) : theme::kHover,
                  recording ? IM_COL32(255, 255, 255, 255) : theme::kText)) {
    if (recording) {
      bs::MacroRecordStop();
    } else {
      bs::MacroRecordStart();
    }
    refreshAt = 0;
  }
  dl->AddText(fontUi, 10.5f, ImVec2(innerX, r0.y + 106.0f), theme::kTextFaint,
              recording ? "Capturing touches and navigation keys..."
                        : (running ? "Record a sequence, then replay it from Saved macros."
                                   : "Start the engine to record or play macros."));

  dl->AddText(fontBold, 9.5f, ImVec2(innerX, r0.y + 130.0f), theme::kTextFaint, "SAVED MACROS");
  dl->AddLine(ImVec2(r0.x + 12.0f, r0.y + 144.0f), ImVec2(r1.x - 12.0f, r0.y + 144.0f),
              theme::WithAlpha(theme::kBorder, 170), 1.0f);

  const float rowH = 36.0f;
  const float listTop = r0.y + 150.0f;
  const int maxRows = 4;
  if (cached.empty()) {
    dl->AddText(fontUi, 11.5f, ImVec2(innerX, listTop + 10.0f), theme::kTextFaint,
                "No macros yet - press Record operation.");
  } else {
    const int rows = std::min<int>(maxRows, static_cast<int>(cached.size()));
    for (int i = 0; i < rows; ++i) {
      const bs::MacroInfo& m = cached[static_cast<size_t>(i)];
      const float ry = listTop + i * rowH;
      dl->AddLine(ImVec2(r0.x + 12.0f, ry + rowH - 1.0f), ImVec2(r1.x - 12.0f, ry + rowH - 1.0f),
                  theme::WithAlpha(theme::kBorder, 90), 1.0f);
      const std::string nameShown = ClipToWidth(fontBold, 11.5f, m.name, innerW - 94.0f);
      dl->AddText(fontBold, 11.5f, ImVec2(innerX, ry + 5.0f), theme::kText, nameShown.c_str());
      const std::string meta = FormatString("%d events  %.1f s", m.events,
                                            static_cast<double>(m.durationMs) / 1000.0);
      dl->AddText(fontUi, 10.0f, ImVec2(innerX, ry + 19.0f), theme::kTextFaint, meta.c_str());
      const float btnX = r1.x - 14.0f;
      const bool delConfirm = !confirmDelete.empty() && confirmDelete == m.name &&
                              now >= confirmAt && now - confirmAt < 3500;
      const std::string delId = "##macdel" + std::to_string(i);
      if (PanelButton(dl, ImVec2(btnX - 24.0f, ry + 6.0f), ImVec2(btnX, ry + 30.0f), delId.c_str(),
                      delConfirm ? "!" : "x", !recording,
                      delConfirm ? theme::kOrange : theme::kPanelAlt, theme::kHover,
                      delConfirm ? IM_COL32(255, 255, 255, 255) : theme::kRed)) {
        if (delConfirm) {
          bs::MacroDelete(m.path);
          confirmDelete.clear();
          refreshAt = 0;
        } else {
          confirmDelete = m.name;
          confirmAt = now;
        }
      }
      const std::string playId = "##macplay" + std::to_string(i);
      if (PanelButton(dl, ImVec2(btnX - 24.0f - 6.0f - 44.0f, ry + 6.0f),
                      ImVec2(btnX - 24.0f - 6.0f, ry + 30.0f), playId.c_str(), "Play",
                      running && !recording && !playing, theme::kPanelAlt, theme::kHover,
                      theme::kText)) {
        bs::MacroPlay(m.path);
        confirmDelete.clear();
      }
    }
    if (static_cast<int>(cached.size()) > maxRows) {
      const std::string more = FormatString("+%d more", static_cast<int>(cached.size()) - maxRows);
      dl->AddText(fontUi, 10.0f, ImVec2(innerX, listTop + maxRows * rowH + 2.0f), theme::kTextFaint,
                  more.c_str());
    }
  }
  EndPanelWindow();
}

// Multi-instance manager: list, start/stop, delete (two-step), create clone.
void DrawInstancesPanel(App& app, ImVec2 r0, ImVec2 r1) {
  BeginPanelWindow("##instancespanel", r0, r1);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  PanelChrome(dl, r0, r1, "MULTI-INSTANCE MANAGER");
  ImFont* fontUi = theme::FontUi();
  ImFont* fontBold = theme::FontBold();
  const uint64_t now = NowMs();
  const float innerX = r0.x + 14.0f;
  const float innerW = (r1.x - r0.x) - 28.0f;

  static std::vector<bs::InstanceInfo> cached;
  static uint64_t refreshAt = 0;
  static uint64_t lastRefresh = 0;
  if (lastRefresh == 0 || now >= refreshAt) {
    cached = bs::ListInstances();
    lastRefresh = now;
    refreshAt = now + 1500;
  }
  static std::string confirmDelete;
  static uint64_t confirmAt = 0;

  const float rowH = 46.0f;
  const float listTop = r0.y + 36.0f;
  const int maxRows = 5;
  if (cached.empty()) {
    dl->AddText(fontUi, 11.5f, ImVec2(innerX, listTop + 8.0f), theme::kTextFaint,
                "No AVD instances found.");
  } else {
    const int rows = std::min<int>(maxRows, static_cast<int>(cached.size()));
    for (int i = 0; i < rows; ++i) {
      const bs::InstanceInfo& inst = cached[static_cast<size_t>(i)];
      const float ry = listTop + i * rowH;
      dl->AddLine(ImVec2(r0.x + 12.0f, ry + rowH - 1.0f), ImVec2(r1.x - 12.0f, ry + rowH - 1.0f),
                  theme::WithAlpha(theme::kBorder, 100), 1.0f);
      dl->AddCircleFilled(ImVec2(innerX + 4.5f, ry + 15.0f), 4.0f,
                          inst.running ? theme::kGreen : theme::kTextFaint, 12);
      const std::string nameShown = ClipToWidth(fontBold, 12.0f, inst.name, innerW - 126.0f);
      dl->AddText(fontBold, 12.0f, ImVec2(innerX + 16.0f, ry + 7.0f), theme::kText,
                  nameShown.c_str());
      std::string sub = inst.running
                            ? (inst.serial.empty() ? std::string("running") : inst.serial)
                            : std::string("stopped");
      if (inst.primary) sub += "  |  PRIMARY";
      dl->AddText(fontUi, 10.0f, ImVec2(innerX + 16.0f, ry + 24.0f),
                  inst.primary ? theme::kOrange : theme::kTextFaint, sub.c_str());

      if (inst.primary) continue;  // bound to this shell: no start/stop/delete
      const float btnRight = r1.x - 14.0f;
      const bool delConfirm = !confirmDelete.empty() && confirmDelete == inst.name &&
                              now >= confirmAt && now - confirmAt < 3500;
      const std::string delId = "##insdel" + std::to_string(i);
      if (PanelButton(dl, ImVec2(btnRight - 24.0f, ry + 10.0f), ImVec2(btnRight, ry + 34.0f),
                      delId.c_str(), delConfirm ? "!" : "x", !inst.running,
                      delConfirm ? theme::kOrange : theme::kPanelAlt, theme::kHover,
                      delConfirm ? IM_COL32(255, 255, 255, 255) : theme::kRed)) {
        if (delConfirm) {
          bs::DeleteInstance(inst.name);
          app.Log("instance deleted: " + inst.name);
          confirmDelete.clear();
          refreshAt = 0;
        } else {
          confirmDelete = inst.name;
          confirmAt = now;
        }
      }
      const float sx1 = btnRight - 24.0f - 6.0f;
      const float sx0 = sx1 - 52.0f;
      if (inst.running) {
        const std::string stopId = "##insstop" + std::to_string(i);
        if (PanelButton(dl, ImVec2(sx0, ry + 10.0f), ImVec2(sx1, ry + 34.0f), stopId.c_str(), "Stop",
                        true, theme::kPanelAlt, theme::kHover, theme::kWarn)) {
          bs::StopInstance(inst.serial);
          app.Log("stopping instance: " + inst.name);
          refreshAt = 0;
        }
      } else {
        const std::string startId = "##insstart" + std::to_string(i);
        if (PanelButton(dl, ImVec2(sx0, ry + 10.0f), ImVec2(sx1, ry + 34.0f), startId.c_str(),
                        "Start", true, theme::kPanelAlt, theme::kHover, theme::kText)) {
          std::string err;
          if (bs::StartInstance(inst.name, err)) {
            app.Log("starting instance: " + inst.name);
          } else {
            app.PostToast("Start failed: " + err, 3);
          }
          refreshAt = 0;
        }
      }
    }
  }

  // Create instance row pinned to the bottom of the panel.
  const float createH = 66.0f;
  const float cy0 = r1.y - createH;
  dl->AddLine(ImVec2(r0.x + 12.0f, cy0), ImVec2(r1.x - 12.0f, cy0),
              theme::WithAlpha(theme::kBorder, 170), 1.0f);
  const std::string newLabel = "NEW INSTANCE (clone of " + app.config.avdName + ")";
  dl->AddText(fontBold, 9.5f, ImVec2(innerX, cy0 + 9.0f), theme::kTextFaint,
              ClipToWidth(fontBold, 9.5f, newLabel, innerW).c_str());
  StyleInputText();
  ImGui::SetCursorScreenPos(ImVec2(innerX, cy0 + 26.0f));
  ImGui::SetNextItemWidth(innerW - 68.0f);
  ImGui::PushID(940);
  ImGui::InputTextWithHint("##newinst", "Instance name", app.newInstanceBuf,
                           sizeof(app.newInstanceBuf));
  ImGui::PopID();
  UnstyleInputText();
  const bool canCreate = app.newInstanceBuf[0] != '\0';
  if (PanelButton(dl, ImVec2(r1.x - 14.0f - 60.0f, cy0 + 28.0f), ImVec2(r1.x - 14.0f, cy0 + 56.0f),
                  "##createinst", "Create", canCreate, theme::kOrange,
                  theme::WithAlpha(theme::kOrange, 230), IM_COL32(255, 255, 255, 255))) {
    std::string err;
    if (bs::CreateInstance(app.config.avdName, app.newInstanceBuf, err)) {
      app.Log(std::string("instance created: ") + app.newInstanceBuf);
      app.newInstanceBuf[0] = '\0';
    } else {
      app.PostToast("Create failed: " + err, 3);
    }
    refreshAt = 0;
  }
  EndPanelWindow();
}

// Video recorder panel: adb shell screenrecord into screenshots\*.mp4.
void DrawVideoPanel(App& app, ImVec2 r0, ImVec2 r1) {
  BeginPanelWindow("##videopanel", r0, r1);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  PanelChrome(dl, r0, r1, "VIDEO RECORDER");
  ImFont* fontUi = theme::FontUi();
  const bool running = app.emu.IsRunning();
  const bool rec = bs::IsVideoRecording();
  const float sy = r0.y + 48.0f;
  dl->AddCircleFilled(ImVec2(r0.x + 19.0f, sy), 4.5f, rec ? theme::kRed : theme::kTextFaint, 14);
  dl->AddText(fontUi, 12.5f, ImVec2(r0.x + 30.0f, sy - 8.0f), rec ? theme::kText : theme::kTextDim,
              rec ? "Recording screen video" : "Idle - not recording");
  if (PanelButton(dl, ImVec2(r0.x + 14.0f, r0.y + 66.0f), ImVec2(r1.x - 14.0f, r0.y + 98.0f),
                  "##vidrec", rec ? "Stop recording" : "Start recording", running,
                  rec ? theme::kOrange : theme::kPanelAlt,
                  rec ? theme::WithAlpha(theme::kOrange, 230) : theme::kHover, theme::kText)) {
    if (rec) {
      bs::StopVideoRecord(app.screenshotsDir);
    } else {
      bs::StartVideoRecord(app.screenshotsDir);
    }
  }
  if (!running) {
    dl->AddText(fontUi, 10.5f, ImVec2(r0.x + 14.0f, r0.y + 108.0f), theme::kTextFaint,
                "Start the engine to record video");
  } else {
    const std::string outDir =
        ClipToWidth(fontUi, 10.5f, app.screenshotsDir, (r1.x - r0.x) - 40.0f);
    const std::string out = "Output: " + outDir + "\\*.mp4";
    dl->AddText(fontUi, 10.5f, ImVec2(r0.x + 14.0f, r0.y + 108.0f), theme::kTextFaint,
                out.c_str());
  }
  dl->AddText(fontUi, 10.5f, ImVec2(r0.x + 14.0f, r0.y + 126.0f), theme::kTextFaint,
              "adb shell screenrecord (max 180 s per clip)");
  EndPanelWindow();
}

// Shared folder panel: host share\ <-> /sdcard/Download/VEXORA Shared.
void DrawSharedFolderPanel(App& app, ImVec2 r0, ImVec2 r1) {
  BeginPanelWindow("##sharedfolderpanel", r0, r1);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  PanelChrome(dl, r0, r1, "SHARED FOLDER");
  ImFont* fontUi = theme::FontUi();
  ImFont* fontBold = theme::FontBold();
  const bool running = app.emu.IsRunning();
  std::string hostDir = bs::SharedFolderPath();
  if (hostDir.empty()) hostDir = JoinPath(app.exeDir, "share");
  const float innerX = r0.x + 14.0f;
  const float innerW = (r1.x - r0.x) - 28.0f;

  dl->AddText(fontBold, 9.5f, ImVec2(innerX, r0.y + 38.0f), theme::kTextFaint, "HOST FOLDER");
  const std::string hostShown = ClipToWidth(fontUi, 11.5f, hostDir, innerW);
  dl->AddText(fontUi, 11.5f, ImVec2(innerX, r0.y + 53.0f), theme::kText, hostShown.c_str());
  dl->AddText(fontBold, 9.5f, ImVec2(innerX, r0.y + 78.0f), theme::kTextFaint, "ANDROID FOLDER");
  dl->AddText(fontUi, 11.5f, ImVec2(innerX, r0.y + 93.0f), theme::kText,
              "/sdcard/Download/VEXORA Shared");

  const float bw = (innerW - 8.0f) * 0.5f;
  const float by = r0.y + 120.0f;
  if (PanelButton(dl, ImVec2(innerX, by), ImVec2(innerX + bw, by + 30.0f), "##shpush",
                  "Push to Android", running && !hostDir.empty(), theme::kPanelAlt, theme::kHover,
                  theme::kText)) {
    bs::PushSharedFolder(hostDir);
  }
  if (PanelButton(dl, ImVec2(r1.x - 14.0f - bw, by), ImVec2(r1.x - 14.0f, by + 30.0f), "##shpull",
                  "Pull from Android", running, theme::kPanelAlt, theme::kHover, theme::kText)) {
    bs::PullSharedFolder(hostDir);
  }
  if (PanelButton(dl, ImVec2(innerX, by + 38.0f), ImVec2(r1.x - 14.0f, by + 68.0f), "##shopendir",
                  "Open shared folder", true, theme::kPanelAlt, theme::kHover, theme::kText)) {
    EnsureDir(hostDir);
    const std::wstring dir = Widen(hostDir);
    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }
  EndPanelWindow();
}

// Location panel: GPS lat/lon (adb emu geo fix <lon> <lat>) + city presets.
void DrawLocationPanel(App& app, ImVec2 r0, ImVec2 r1) {
  BeginPanelWindow("##locationpanel", r0, r1);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  PanelChrome(dl, r0, r1, "LOCATION");
  ImFont* fontUi = theme::FontUi();
  ImFont* fontBold = theme::FontBold();
  const bool running = app.emu.IsRunning();
  const float innerX = r0.x + 14.0f;
  const float innerW = (r1.x - r0.x) - 28.0f;
  const float fieldW = (innerW - 12.0f) * 0.5f;

  dl->AddText(fontBold, 9.5f, ImVec2(innerX, r0.y + 38.0f), theme::kTextFaint, "LATITUDE");
  dl->AddText(fontBold, 9.5f, ImVec2(innerX + fieldW + 12.0f, r0.y + 38.0f), theme::kTextFaint,
              "LONGITUDE");
  StyleInputText();
  ImGui::SetCursorScreenPos(ImVec2(innerX, r0.y + 54.0f));
  ImGui::SetNextItemWidth(fieldW);
  ImGui::PushID(901);
  ImGui::InputText("##lat", app.locationLatBuf, sizeof(app.locationLatBuf));
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(innerX + fieldW + 12.0f, r0.y + 54.0f));
  ImGui::SetNextItemWidth(fieldW);
  ImGui::PushID(902);
  ImGui::InputText("##lon", app.locationLonBuf, sizeof(app.locationLonBuf));
  ImGui::PopID();
  UnstyleInputText();

  char* endLat = nullptr;
  char* endLon = nullptr;
  const double lat = std::strtod(app.locationLatBuf, &endLat);
  const double lon = std::strtod(app.locationLonBuf, &endLon);
  const bool latOk = endLat != app.locationLatBuf && *endLat == '\0' && lat >= -90.0 && lat <= 90.0;
  const bool lonOk =
      endLon != app.locationLonBuf && *endLon == '\0' && lon >= -180.0 && lon <= 180.0;
  const bool valid = latOk && lonOk;

  static const struct {
    const char* label;
    const char* lat;
    const char* lon;
  } kPresets[4] = {{"SF", "37.7749", "-122.4194"},
                   {"NYC", "40.7128", "-74.0060"},
                   {"London", "51.5074", "-0.1278"},
                   {"Tokyo", "35.6762", "139.6503"}};
  static const char* kPresetIds[4] = {"##lp0", "##lp1", "##lp2", "##lp3"};
  const float py = r0.y + 96.0f;
  const float chipGap = 6.0f;
  const float chipW = (innerW - chipGap * 3.0f) / 4.0f;
  for (int i = 0; i < 4; ++i) {
    const ImVec2 a(innerX + i * (chipW + chipGap), py);
    const ImVec2 b(a.x + chipW, py + 24.0f);
    const bool sel = std::strcmp(app.locationLatBuf, kPresets[i].lat) == 0 &&
                     std::strcmp(app.locationLonBuf, kPresets[i].lon) == 0;
    if (PanelButton(dl, a, b, kPresetIds[i], kPresets[i].label, true,
                    sel ? theme::kOrangeSoft : theme::kPanelAlt, theme::kHover,
                    sel ? theme::kOrange : theme::kTextDim)) {
      std::snprintf(app.locationLatBuf, sizeof(app.locationLatBuf), "%s", kPresets[i].lat);
      std::snprintf(app.locationLonBuf, sizeof(app.locationLonBuf), "%s", kPresets[i].lon);
    }
  }

  if (PanelButton(dl, ImVec2(innerX, r0.y + 132.0f), ImVec2(r1.x - 14.0f, r0.y + 164.0f),
                  "##setloc", "Set location", running && valid, theme::kOrange,
                  theme::WithAlpha(theme::kOrange, 230), IM_COL32(255, 255, 255, 255))) {
    bs::SetLocation(lat, lon);
  }
  const char* msg = !running ? "Start the engine to set a location"
                             : (valid ? "adb emu geo fix <lon> <lat>"
                                      : "Lat -90..90, Lon -180..180");
  dl->AddText(fontUi, 10.5f, ImVec2(innerX, r0.y + 176.0f),
              (!running ? theme::kTextFaint : (valid ? theme::kTextFaint : theme::kWarn)), msg);
  EndPanelWindow();
}

}  // namespace

void DrawSidebar(App& app) {
  const Layout& l = app.layout;
  if (app.fullscreen) {
    app.railPanel = RailPanel::None;
    return;
  }
  if (app.railCollapsed) {
    app.railPanel = RailPanel::None;
    return;
  }
  const float x = l.width - l.sideBarW;
  const float y = l.topBarH;
  const float w = l.sideBarW;
  const float h = l.canvasMax.y - l.topBarH;
  if (w < 16.0f || h < 60.0f) return;

  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##sidebar", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), theme::kSidebar);
  dl->AddLine(ImVec2(x + 0.5f, y), ImVec2(x + 0.5f, y + h), theme::kBorder, 1.0f);

  const bool running = app.emu.IsRunning();
  const bool overlay = app.km.OverlayActive();
  const RailMetrics rm = ComputeRailMetrics(y, h);
  const float railPitch = rm.pitch;
  const float railBtn = rm.btn;
  const float panelMinY = y + 8.0f;
  const float panelMaxY = y + h - 8.0f;
  auto railY = [&](int index) { return rm.topY + index * railPitch; };
  auto bottomY = [&](int index) { return rm.bottomY + index * kRailBottomPitch; };

  auto stepVolume = [&](int delta) {
    const guest::Snapshot snap = guest::Get();
    int base = snap.mediaVolume;
    if (app.volumeUiAt != 0 && NowMs() - app.volumeUiAt < 2500 && app.volumeUiLevel >= 0) {
      base = app.volumeUiLevel;
    }
    if (base < 0) base = 8;
    int v = std::min(15, std::max(0, base + delta));
    guest::SetMediaVolume(v);
    app.volumeUiLevel = v;
    app.volumeUiAt = NowMs();
    app.Log("media volume -> " + std::to_string(v));
  };

  RailPanel toggleRequest = RailPanel::None;
  bool anyRailClick = false;

  // ---- Top tool group (14 buttons, top to bottom):
  // 0 Fullscreen, 1 VolumeUp, 2 VolumeDown, 3 Keymap, 4 Macro, 5 Instances, 6 Install APK,
  // 7 Screenshot, 8 Video, 9 Sync, 10 Shake, 11 Shared folder, 12 Location, 13 Rotate.
  // 0 fullscreen
  if (RailButton(dl, x, w, railY(0), railBtn, "##fullscreen",
                 app.fullscreen ? theme::Icon::FullscreenExit : theme::Icon::Fullscreen, false,
                 app.fullscreen ? "Exit fullscreen (F11)" : "Fullscreen (F11)", true)) {
    anyRailClick = true;
    app.ToggleFullscreen();
  }
  // 1 volume up (+1; right-click opens the 0..15 slider panel)
  bool volRightUp = false;
  if (RailButton(dl, x, w, railY(1), railBtn, "##volup", theme::Icon::VolumeUp,
                 app.railPanel == RailPanel::Volume,
                 "Volume up (right-click: volume slider)", running, &volRightUp)) {
    anyRailClick = true;
    stepVolume(1);
  }
  if (volRightUp) {
    anyRailClick = true;
    toggleRequest = RailPanel::Volume;
  }
  // 2 volume down (-1; right-click toggles volume panel)
  bool volRightDown = false;
  if (RailButton(dl, x, w, railY(2), railBtn, "##voldown", theme::Icon::VolumeDown,
                 app.railPanel == RailPanel::Volume,
                 "Volume down (right-click: volume slider)", running, &volRightDown)) {
    anyRailClick = true;
    stepVolume(-1);
  }
  if (volRightDown) {
    anyRailClick = true;
    toggleRequest = RailPanel::Volume;
  }
  // 3 keymapping overlay
  if (RailButton(dl, x, w, railY(3), railBtn, "##keyboard", theme::Icon::Keymap, overlay,
                 "Keymapping overlay (F1)", running)) {
    anyRailClick = true;
    app.ToggleOverlay(!overlay);
  }
  // 4 operation recorder (macro)
  const bool macroActive =
      bs::MacroRecording() || bs::MacroPlaying() || app.railPanel == RailPanel::Macro;
  if (RailButton(dl, x, w, railY(4), railBtn, "##macro", theme::Icon::Record, macroActive,
                 "Operation recorder (macros)", true)) {
    anyRailClick = true;
    toggleRequest = RailPanel::Macro;
  }
  // 5 multi-instance manager
  if (RailButton(dl, x, w, railY(5), railBtn, "##instances", theme::Icon::Apps,
                 app.railPanel == RailPanel::Instances, "Multi-instance manager", true)) {
    anyRailClick = true;
    toggleRequest = RailPanel::Instances;
  }
  // 6 install APK
  if (RailButton(dl, x, w, railY(6), railBtn, "##apk", theme::Icon::Apk, false,
                 "Install APK (or drag & drop .apk)", running)) {
    anyRailClick = true;
    app.InstallApkDialog();
  }
  // 7 screenshot
  if (RailButton(dl, x, w, railY(7), railBtn, "##shot", theme::Icon::Camera, false,
                 "Take screenshot", running)) {
    anyRailClick = true;
    app.TakeScreenshot();
  }
  // 8 video recorder
  const bool videoRecording = bs::IsVideoRecording();
  if (RailButton(dl, x, w, railY(8), railBtn, "##video", theme::Icon::Video,
                 videoRecording || app.railPanel == RailPanel::Video,
                 videoRecording ? "Video recorder (recording - open to stop)" : "Video recorder",
                 true)) {
    anyRailClick = true;
    toggleRequest = RailPanel::Video;
  }
  // 9 synchronize input
  if (RailButton(dl, x, w, railY(9), railBtn, "##sync", theme::Icon::Sync, app.syncInput,
                 app.syncInput ? "Synchronize input: on (click to turn off)"
                               : "Synchronize input across instances",
                 running)) {
    anyRailClick = true;
    app.syncInput = !app.syncInput;
    app.Log(app.syncInput
                ? "input sync on - navigation keys broadcast to all running instances"
                : "input sync off");
    app.PostToast(app.syncInput ? "Input sync on" : "Input sync off", app.syncInput ? 1 : 0);
  }
  // 10 shake (rock phone)
  if (RailButton(dl, x, w, railY(10), railBtn, "##shake", theme::Icon::Shake, false,
                 "Shake (rock phone)", running)) {
    anyRailClick = true;
    app.ShakeDevice();
  }
  // 11 shared folder
  if (RailButton(dl, x, w, railY(11), railBtn, "##shared", theme::Icon::Folder,
                 app.railPanel == RailPanel::SharedFolder, "Shared folder", true)) {
    anyRailClick = true;
    toggleRequest = RailPanel::SharedFolder;
  }
  // 12 location (GPS)
  if (RailButton(dl, x, w, railY(12), railBtn, "##location", theme::Icon::Location,
                 app.railPanel == RailPanel::Location, "Location (GPS coordinates)", true)) {
    anyRailClick = true;
    toggleRequest = RailPanel::Location;
  }
  // 13 rotate screen
  if (RailButton(dl, x, w, railY(13), railBtn, "##rotate", theme::Icon::Rotate, false,
                 "Rotate screen", running)) {
    anyRailClick = true;
    app.RotateScreen();
  }
  // 14 game boost / free RAM (kill background, trim cache, performance governor)
  if (RailButton(dl, x, w, railY(14), railBtn, "##boost", theme::Icon::Bolt, false,
                 "Game Boost / Free RAM (kill background, trim cache, perf governor)", running)) {
    anyRailClick = true;
    bs::FreeRam();
  }

  // ---- Bottom pinned group (34px, 36px pitch, 4px bottom pad): Gear, Back, Home, Recents.
  if (RailButton(dl, x, w, bottomY(0), kRailBottomBtn, "##setting", theme::Icon::Gear,
                 app.showSettings, "Settings", true)) {
    anyRailClick = true;
    app.draftConfig = app.config;
    app.settingsTab = 0;  // Performance tab
    app.showSettings = true;
    app.showLogs = false;
    app.railPanel = RailPanel::None;
  }
  if (RailButton(dl, x, w, bottomY(1), kRailBottomBtn, "##navback", theme::Icon::Back, false,
                 "Back", running)) {
    anyRailClick = true;
    app.SendKey(4);
  }
  if (RailButton(dl, x, w, bottomY(2), kRailBottomBtn, "##navhome", theme::Icon::Home, false,
                 "Home", running)) {
    anyRailClick = true;
    app.SendKey(3);
  }
  if (RailButton(dl, x, w, bottomY(3), kRailBottomBtn, "##navrecents", theme::Icon::Recents,
                 false, "Recents", running)) {
    anyRailClick = true;
    app.SendKey(187);
  }

  ImGui::End();
  ImGui::PopStyleVar(2);

  // ---- Panel geometry: anchored left of the rail, next to its rail button.
  auto rectFor = [&](RailPanel p, ImVec2* out0, ImVec2* out1) -> bool {
    float pw = 0.0f, ph = 0.0f;
    int idx = 0;
    switch (p) {
      case RailPanel::Volume: pw = 232.0f; ph = 94.0f; idx = 1; break;
      case RailPanel::Macro: pw = 286.0f; ph = 318.0f; idx = 4; break;
      case RailPanel::Instances: pw = 348.0f; ph = 340.0f; idx = 5; break;
      case RailPanel::Video: pw = 270.0f; ph = 156.0f; idx = 8; break;
      case RailPanel::SharedFolder: pw = 300.0f; ph = 212.0f; idx = 11; break;
      case RailPanel::Location: pw = 288.0f; ph = 220.0f; idx = 12; break;
      default: return false;
    }
    const ImVec2 a = ClampPanelPos(ImVec2(x - 10.0f - pw, railY(idx) - 8.0f), ImVec2(pw, ph),
                                   panelMinY, panelMaxY);
    *out0 = a;
    *out1 = ImVec2(a.x + pw, a.y + ph);
    return true;
  };

  // ---- Panel toggle + click-away close.
  if (toggleRequest != RailPanel::None) {
    app.railPanel = (app.railPanel == toggleRequest) ? RailPanel::None : toggleRequest;
  }
  if (app.showSettings && app.railPanel != RailPanel::None) app.railPanel = RailPanel::None;

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool mouseClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                            ImGui::IsMouseClicked(ImGuiMouseButton_Right);
  const bool clickedTopBar = mouse.y < y;  // top bar buttons manage their own panels
  if (app.railPanel != RailPanel::None) {
    ImVec2 pr0, pr1;
    if (rectFor(app.railPanel, &pr0, &pr1) && mouseClicked && !anyRailClick && !clickedTopBar &&
        !PointInRect(mouse, pr0, pr1)) {
      app.railPanel = RailPanel::None;
    }
  }

  if (app.railPanel != RailPanel::None) {
    ImVec2 pr0, pr1;
    if (rectFor(app.railPanel, &pr0, &pr1)) {
      switch (app.railPanel) {
        case RailPanel::Volume: DrawVolumePanel(app, pr0, pr1); break;
        case RailPanel::Macro: DrawMacroPanel(app, pr0, pr1); break;
        case RailPanel::Instances: DrawInstancesPanel(app, pr0, pr1); break;
        case RailPanel::Video: DrawVideoPanel(app, pr0, pr1); break;
        case RailPanel::SharedFolder: DrawSharedFolderPanel(app, pr0, pr1); break;
        case RailPanel::Location: DrawLocationPanel(app, pr0, pr1); break;
        default: break;
      }
    }
  }
}


void DrawStatusBar(App& app) {
  const Layout& l = app.layout;
  if (app.fullscreen || l.statusBarH <= 1.0f) return;
  const float y = l.height - l.statusBarH;
  if (l.width < 64.0f || y < 40.0f) return;

  ImGui::SetNextWindowPos(ImVec2(0.0f, y));
  ImGui::SetNextWindowSize(ImVec2(l.width, l.statusBarH));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##statusbar", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(0.0f, y), ImVec2(l.width, y + l.statusBarH), theme::kSidebar);
  dl->AddLine(ImVec2(0.0f, y + 0.5f), ImVec2(l.width, y + 0.5f), theme::kBorder, 1.0f);

  const EmulatorHost::State st = app.emu.GetState();
  ImU32 dot = theme::kTextFaint;
  if (st == EmulatorHost::State::Running) dot = theme::kGreen;
  else if (st == EmulatorHost::State::Launching || st == EmulatorHost::State::Booting) dot = theme::kOrange;
  else if (st == EmulatorHost::State::Failed) dot = theme::kRed;
  const float cy = y + l.statusBarH * 0.5f;
  dl->AddCircleFilled(ImVec2(15.0f, cy), 3.5f, dot, 12);

  ImFont* fm = theme::FontMono();
  const float fs = 12.0f;
  ImVec2 ts = fm->CalcTextSizeA(fs, FLT_MAX, 0.0f, app.statusLine.c_str());
  dl->AddText(fm, fs, ImVec2(26.0f, cy - ts.y * 0.5f), theme::kTextDim, app.statusLine.c_str());

  const std::string touchMode = app.injector.Ready() ? app.injector.Mode() : std::string("off");
  const std::string right = "KEYMAP " + app.config.keymapProfile + "   TOUCH " + touchMode +
                            "   F1 overlay   RMB aim";
  ImVec2 rs = fm->CalcTextSizeA(fs, FLT_MAX, 0.0f, right.c_str());
  if (26.0f + ts.x + 24.0f < l.width - rs.x - 16.0f) {
    dl->AddText(fm, fs, ImVec2(l.width - rs.x - 16.0f, cy - rs.y * 0.5f), theme::kTextFaint, right.c_str());
  }
  ImGui::End();
  ImGui::PopStyleVar();
}

void DrawLogDrawer(App& app) {
  const Layout& l = app.layout;
  const float panelW = std::min(760.0f, (l.canvasMax.x - l.canvasMin.x) - 32.0f);
  const float panelH = 196.0f;
  if (panelW < 220.0f) return;
  ImVec2 p0(14.0f, l.canvasMax.y - panelH - 14.0f);
  ImVec2 p1(p0.x + panelW, p0.y + panelH);
  ImDrawList* dl = ImGui::GetWindowDrawList();

  dl->AddRectFilled(ImVec2(p0.x + 2.0f, p0.y + 5.0f), ImVec2(p1.x + 2.0f, p1.y + 5.0f),
                    IM_COL32(0, 0, 0, 80), 10.0f);
  dl->AddRectFilled(p0, p1, theme::WithAlpha(theme::kPanel, 248), 10.0f);
  dl->AddRect(p0, p1, theme::kBorder, 10.0f, 0, 1.0f);

  // Flat header band, rounded top corners only.
  const float hdrH = 36.0f;
  dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + hdrH), theme::kSidebar, 10.0f);
  dl->AddRectFilled(ImVec2(p0.x, p0.y + hdrH - 10.0f), ImVec2(p1.x, p0.y + hdrH), theme::kSidebar, 0.0f);
  dl->AddLine(ImVec2(p0.x + 1.0f, p0.y + hdrH + 0.5f), ImVec2(p1.x - 1.0f, p0.y + hdrH + 0.5f),
              theme::kBorder, 1.0f);
  dl->AddRectFilled(ImVec2(p0.x + 16.0f, p0.y + 11.0f), ImVec2(p0.x + 19.0f, p0.y + 25.0f),
                    theme::kOrange, 1.5f);
  ImVec2 titleSz = theme::FontBold()->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, "ACTIVITY LOG");
  dl->AddText(theme::FontBold(), 12.5f,
              ImVec2(p0.x + 27.0f, p0.y + (hdrH - titleSz.y) * 0.5f), theme::kText, "ACTIVITY LOG");

  ImGui::SetCursorScreenPos(ImVec2(p1.x - 36.0f, p0.y + 6.0f));
  ImGui::PushID(900);
  bool closeClicked = ImGui::InvisibleButton("##logclose", ImVec2(26.0f, 24.0f));
  ImGui::PopID();
  bool closeHovered = ImGui::IsItemHovered();
  if (closeHovered) dl->AddRectFilled(ImVec2(p1.x - 36.0f, p0.y + 6.0f), ImVec2(p1.x - 10.0f, p0.y + 30.0f), theme::kHover, 5.0f);
  theme::DrawIcon(dl, theme::Icon::Close, ImVec2(p1.x - 23.0f, p0.y + 18.0f), 11.0f,
                  closeHovered ? theme::kText : theme::kTextDim, 1.4f);
  if (closeClicked) app.showLogs = false;

  ImFont* fm = theme::FontMono();
  const float fs = 12.5f;
  const float lh = 17.0f;
  const float textTop = p0.y + hdrH + 8.0f;
  const int maxLines = static_cast<int>((p1.y - 6.0f - textTop) / lh);
  const int total = static_cast<int>(app.logs.size());
  const int first = std::max(0, total - maxLines);
  const float maxTextW = panelW - 32.0f;
  const size_t maxChars = static_cast<size_t>(std::max(24.0f, maxTextW / (fs * 0.56f)));

  dl->PushClipRect(ImVec2(p0.x + 14.0f, textTop - 2.0f), ImVec2(p1.x - 10.0f, p1.y - 6.0f), true);
  float ty = textTop;
  for (int i = first; i < total; ++i) {
    const std::string line = ClipMono(app.logs[static_cast<size_t>(i)], maxChars);
    const bool newest = (i == total - 1);
    dl->AddText(fm, fs, ImVec2(p0.x + 16.0f, ty), newest ? theme::kText : theme::kTextDim, line.c_str());
    ty += lh;
  }
  if (total == 0) {
    dl->AddText(fm, fs, ImVec2(p0.x + 16.0f, ty), theme::kTextFaint, "no activity yet");
  }
  dl->PopClipRect();
}

namespace {

// VEXORA Settings page palette: graphite surfaces, white text, VEXORA red accent.
// (Replaces the old BlueStacks navy palette.)
constexpr ImU32 kSetBg = IM_COL32(0x11, 0x12, 0x15, 255);
constexpr ImU32 kSetField = IM_COL32(0x1B, 0x1D, 0x22, 255);
constexpr ImU32 kSetFieldHover = IM_COL32(0x25, 0x28, 0x2E, 255);
constexpr ImU32 kSetBorder = IM_COL32(0x2E, 0x31, 0x38, 255);
constexpr ImU32 kSetLine = IM_COL32(0x24, 0x26, 0x2B, 255);
constexpr ImU32 kSetText = IM_COL32(0xF2, 0xF3, 0xF5, 255);
constexpr ImU32 kSetLabel = IM_COL32(0xE4, 0xE6, 0xEA, 255);
constexpr ImU32 kSetDim = IM_COL32(0x9A, 0x9E, 0xA8, 255);
constexpr ImU32 kSetFaint = IM_COL32(0x63, 0x67, 0x70, 255);
constexpr ImU32 kSetAccent = IM_COL32(0xFF, 0x2D, 0x3F, 255);   // VEXORA red #FF2D3F
constexpr ImU32 kSetAccentHover = IM_COL32(0xFF, 0x4B, 0x5B, 255);
constexpr ImU32 kSetAccentActive = IM_COL32(0xD9, 0x1F, 0x30, 255);
constexpr ImU32 kSetAccentSoft = IM_COL32(0xFF, 0x2D, 0x3F, 36);
constexpr ImU32 kSetTrackOff = IM_COL32(0x2E, 0x31, 0x38, 255);
constexpr ImU32 kSetToggleOff = IM_COL32(0x2B, 0x2E, 0x35, 255);

bool GraphiteDropdown(const char* id, ImVec2 pos, float w, float h, const char* current,
                      const char* const* items, int count, int* index) {
  ImGui::SetCursorScreenPos(pos);
  ImGui::PushID(id);
  const bool clicked = ImGui::InvisibleButton("##dd", ImVec2(w, h));
  const bool hov = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), hov ? kSetFieldHover : kSetField, 5.0f);
  dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), hov ? kSetAccent : kSetBorder, 5.0f, 0, 1.0f);
  ImFont* f = theme::FontUi();
  ImVec2 ts = f->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, current);
  dl->AddText(f, 13.0f, ImVec2(pos.x + 12.0f, pos.y + (h - ts.y) * 0.5f), kSetText, current);
  theme::DrawIcon(dl, theme::Icon::ChevronDown, ImVec2(pos.x + w - 16.0f, pos.y + h * 0.5f), 10.0f,
                  kSetDim, 1.5f);
  if (clicked) ImGui::OpenPopup("##ddpop");
  bool changed = false;
  ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y + h + 4.0f));
  ImGui::SetNextWindowSize(ImVec2(w, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 5.0f);
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(kSetField));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(kSetBorder));
  ImGui::PushStyleColor(ImGuiCol_Header, theme::ToVec4(kSetFieldHover));
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, theme::ToVec4(kSetAccentSoft));
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, theme::ToVec4(kSetAccentSoft));
  ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kSetText));
  if (ImGui::BeginPopup("##ddpop")) {
    for (int i = 0; i < count; ++i) {
      const bool sel = (i == *index);
      ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(sel ? kSetAccent : kSetText));
      if (ImGui::Selectable(items[i], sel, 0, ImVec2(w - 8.0f, 28.0f))) {
        *index = i;
        changed = true;
        ImGui::CloseCurrentPopup();
      }
      ImGui::PopStyleColor();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleColor(6);
  ImGui::PopStyleVar(3);
  ImGui::PopID();
  return changed;
}

bool GraphiteToggle(const char* id, ImVec2 pos, bool* value) {
  const float w = 36.0f;
  const float h = 18.0f;
  ImGui::SetCursorScreenPos(pos);
  ImGui::PushID(id);
  const bool clicked = ImGui::InvisibleButton("##tg", ImVec2(w, h));
  ImGui::PopID();
  const bool hov = ImGui::IsItemHovered();
  if (clicked) *value = !*value;
  const bool on = *value;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImU32 track = on ? (hov ? kSetAccentHover : kSetAccent)
                         : (hov ? IM_COL32(0x38, 0x3B, 0x43, 255) : kSetToggleOff);
  dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), track, h * 0.5f);
  const float kx = on ? (pos.x + w - 9.0f) : (pos.x + 9.0f);
  dl->AddCircleFilled(ImVec2(kx, pos.y + h * 0.5f), 6.5f,
                      on ? IM_COL32(255, 255, 255, 255) : IM_COL32(0xC2, 0xC5, 0xCC, 255), 20);
  return clicked;
}

}  // namespace

void DrawSettingsModal(App& app) {
  if (app.showSettings && !ImGui::IsPopupOpen("Settings##vx")) {
    app.draftConfig = app.config;
    if (app.settingsTab < 0 || app.settingsTab > 6) app.settingsTab = 0;
    const int maxFpsOpen = app.draftConfig.highFrameRate ? 120 : 60;
    if (app.draftConfig.fpsCap < 1) app.draftConfig.fpsCap = 60;
    if (app.draftConfig.fpsCap > maxFpsOpen) app.draftConfig.fpsCap = maxFpsOpen;
    ImGui::OpenPopup("Settings##vx");
  }

  const ImVec2 ds = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
  ImGui::SetNextWindowSize(ds, ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(kSetBg));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::ToVec4(kSetBg));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(kSetBorder));
  ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kSetText));

  if (ImGui::BeginPopupModal("Settings##vx", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse)) {
    if (!app.showSettings) {
      // Esc (or the caller) closed the page.
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    } else {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const ImVec2 wp = ImGui::GetWindowPos();
      const ImVec2 ws = ImGui::GetWindowSize();
      dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), kSetBg);
      // Subtle red hairline along the top edge of the page.
      dl->AddRectFilledMultiColor(ImVec2(wp.x, wp.y), ImVec2(wp.x + ws.x, wp.y + 2.0f),
                                  theme::WithAlpha(kSetAccent, 0), kSetAccent, kSetAccent,
                                  theme::WithAlpha(kSetAccent, 0));

      ImFont* fontTitle = theme::FontTitle();
      ImFont* fontBold = theme::FontBold();
      ImFont* fontUi = theme::FontUi();

      // Centered content column.
      const float contentW = std::min(720.0f, std::max(420.0f, ws.x - 160.0f));
      const float contentX = wp.x + (ws.x - contentW) * 0.5f;
      const float contentTop = wp.y + std::max(40.0f, ws.y * 0.09f);
      const float leftW = 190.0f;
      const float paneX = contentX + leftW;
      const float paneW = contentW - leftW;

      // X close, top-right corner of the page.
      {
        const float bx = wp.x + ws.x - 52.0f;
        const float by = wp.y + 12.0f;
        ImGui::SetCursorScreenPos(ImVec2(bx, by));
        ImGui::PushID(700);
        const bool closeClicked = ImGui::InvisibleButton("##setclose", ImVec2(36.0f, 36.0f));
        ImGui::PopID();
        const bool closeHovered = ImGui::IsItemHovered();
        if (closeHovered) {
          dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 36.0f, by + 36.0f), kSetAccent, 6.0f);
        }
        theme::DrawIcon(dl, theme::Icon::Close, ImVec2(bx + 18.0f, by + 18.0f), 13.0f,
                        closeHovered ? IM_COL32(255, 255, 255, 255) : kSetDim, 1.6f);
        if (closeClicked) {
          app.showSettings = false;
          ImGui::CloseCurrentPopup();
        }
      }

      // Heading with the VEXORA emblem.
      theme::DrawLogo(dl, ImVec2(contentX + 13.0f, contentTop + 13.0f), 26.0f, kSetText);
      dl->AddText(fontTitle, 22.0f, ImVec2(contentX + 34.0f, contentTop), kSetText, "Settings");

      // Left tab list: plain text, active white + red bar.
      static const char* kTabLabels[7] = {"Performance", "Display", "Graphics", "Preferences",
                                          "Device settings", "Advanced", "About"};
      const float tabsTop = contentTop + 52.0f;
      for (int i = 0; i < 7; ++i) {
        const float ty = tabsTop + i * 32.0f;
        const bool sel = (app.settingsTab == i);
        ImGui::SetCursorScreenPos(ImVec2(contentX, ty));
        ImGui::PushID(710 + i);
        const bool clicked = ImGui::InvisibleButton("##tab", ImVec2(leftW - 20.0f, 28.0f));
        ImGui::PopID();
        const bool hov = ImGui::IsItemHovered();
        const ImU32 col = sel ? kSetText : (hov ? kSetLabel : kSetDim);
        if (sel) {
          dl->AddRectFilled(ImVec2(contentX - 8.0f, ty - 2.0f), ImVec2(contentX + leftW - 28.0f, ty + 30.0f),
                            kSetAccentSoft, 6.0f);
          dl->AddRectFilled(ImVec2(contentX - 8.0f, ty + 4.0f), ImVec2(contentX - 5.0f, ty + 24.0f),
                            kSetAccent, 1.5f);
        }
        ImVec2 lsz = fontUi->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, kTabLabels[i]);
        if (sel) {
          dl->AddText(fontBold, 13.5f, ImVec2(contentX, ty + (28.0f - lsz.y) * 0.5f), col, kTabLabels[i]);
        } else {
          dl->AddText(fontUi, 13.5f, ImVec2(contentX, ty + (28.0f - lsz.y) * 0.5f), col, kTabLabels[i]);
        }
        if (clicked) app.settingsTab = i;
      }

      AppConfig& d = app.draftConfig;
      const float labelW = 128.0f;
      const float fieldW = std::min(240.0f, paneW - labelW);
      const float rowH = 34.0f;
      const float paneTop = contentTop + 52.0f;

      auto RowLabel = [&](float y, const char* text) {
        ImVec2 ls = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, text);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + (rowH - ls.y) * 0.5f), kSetDim, text);
      };

      auto InfoRow = [&](float& y, const char* label, const std::string& value, ImU32 valueCol) {
        ImVec2 ls = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, label);
        ImVec2 vs = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, value.c_str());
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + (rowH - ls.y) * 0.5f), kSetDim, label);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX + paneW - vs.x, y + (rowH - vs.y) * 0.5f), valueCol,
                    value.c_str());
        dl->AddLine(ImVec2(paneX, y + rowH - 0.5f), ImVec2(paneX + paneW, y + rowH - 0.5f), kSetLine,
                    1.0f);
        y += rowH + 4.0f;
      };

      auto ToggleRow = [&](float& y, const char* id, const char* label, bool* value) -> bool {
        ImVec2 ls = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, label);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + (22.0f - ls.y) * 0.5f), kSetLabel, label);
        const bool clicked = GraphiteToggle(id, ImVec2(paneX + paneW - 36.0f, y + 2.0f), value);
        y += 34.0f;
        return clicked;
      };

      if (app.settingsTab == 0) {
        float y = paneTop;
        // CPU allocation dropdown.
        RowLabel(y, "CPU allocation");
        static const char* kCpuLabels[3] = {"Low (1 Core)", "Medium (2 Cores)", "High (4 Cores)"};
        static const int kCpuValues[3] = {1, 2, 4};
        int cpuIdx = 0;
        for (int i = 0; i < 3; ++i) {
          if (kCpuValues[i] == d.cores) cpuIdx = i;
        }
        if (GraphiteDropdown("cpu", ImVec2(paneX + labelW, y), fieldW, rowH, kCpuLabels[cpuIdx],
                             kCpuLabels, 3, &cpuIdx)) {
          d.cores = kCpuValues[cpuIdx];
        }
        y += 48.0f;

        // Memory allocation dropdown.
        RowLabel(y, "Memory alloc.");
        static const char* kMemLabels[3] = {"Low (1 GB)", "Medium (1.5 GB)", "High (2 GB)"};
        static const int kMemValues[3] = {1024, 1536, 2048};
        int memIdx = 1;
        for (int i = 0; i < 3; ++i) {
          if (kMemValues[i] == d.ramMb) memIdx = i;
        }
        if (GraphiteDropdown("mem", ImVec2(paneX + labelW, y), fieldW, rowH, kMemLabels[memIdx],
                             kMemLabels, 3, &memIdx)) {
          d.ramMb = kMemValues[memIdx];
        }
        y += 56.0f;

        // Frame rate slider (1..60, or up to 120 with high frame rate enabled).
        const int maxFps = d.highFrameRate ? 120 : 60;
        if (d.fpsCap < 1) d.fpsCap = 60;
        if (d.fpsCap > maxFps) d.fpsCap = maxFps;
        const std::string frLabel = FormatString("Frame rate : %d", d.fpsCap);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y), kSetDim, frLabel.c_str());
        const float trackY = y + 36.0f;
        const float sliderW = paneW;
        ImGui::SetCursorScreenPos(ImVec2(paneX, trackY - 14.0f));
        ImGui::PushID(801);
        ImGui::InvisibleButton("##fps", ImVec2(sliderW, 28.0f));
        ImGui::PopID();
        const bool sliderActive = ImGui::IsItemActive();
        const bool sliderHover = ImGui::IsItemHovered();
        if (sliderActive) {
          const float mx = ImGui::GetIO().MousePos.x;
          float t = (mx - paneX) / std::max(1.0f, sliderW);
          if (t < 0.0f) t = 0.0f;
          if (t > 1.0f) t = 1.0f;
          d.fpsCap = 1 + static_cast<int>(t * static_cast<float>(maxFps - 1) + 0.5f);
          if (d.fpsCap < 1) d.fpsCap = 1;
          if (d.fpsCap > maxFps) d.fpsCap = maxFps;
        }
        const float t =
            static_cast<float>(d.fpsCap - 1) / static_cast<float>(std::max(1, maxFps - 1));
        const float knobX = paneX + t * sliderW;
        dl->AddRectFilled(ImVec2(paneX, trackY - 1.5f), ImVec2(paneX + sliderW, trackY + 1.5f),
                          kSetTrackOff, 1.5f);
        dl->AddRectFilled(ImVec2(paneX, trackY - 1.5f), ImVec2(knobX, trackY + 1.5f), kSetAccent, 1.5f);
        dl->AddCircleFilled(ImVec2(knobX, trackY), (sliderHover || sliderActive) ? 8.0f : 7.0f,
                            kSetAccent, 24);
        dl->AddText(fontUi, 11.0f, ImVec2(paneX, trackY + 14.0f), kSetFaint, "1");
        const std::string curLabel = FormatString("%d", d.fpsCap);
        ImVec2 cus = fontUi->CalcTextSizeA(11.0f, FLT_MAX, 0.0f, curLabel.c_str());
        dl->AddText(fontUi, 11.0f, ImVec2(paneX + sliderW - cus.x, trackY + 14.0f), kSetDim,
                    curLabel.c_str());
        y += 78.0f;

        // Recommended FPS helper text.
        dl->AddText(fontBold, 12.0f, ImVec2(paneX, y), kSetDim, "Recommended FPS");
        y += 22.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kSetFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped("%s",
                           "60 FPS for smoother gameplay (may affect performance on some entry level PCs) "
                           "20 FPS for multi-instance (few games may fail to run smoothly)");
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        y += 46.0f;

        // Toggle rows.
        {
          const bool before = d.highFrameRate;
          ToggleRow(y, "hfr", "Enable high frame rate", &d.highFrameRate);
          if (before && !d.highFrameRate && d.fpsCap > 60) d.fpsCap = 60;
        }
        ToggleRow(y, "vsync", "Enable VSync (to prevent screen tearing)", &d.vsync);
        ToggleRow(y, "showfps", "Display FPS during gameplay", &d.showFps);
        ToggleRow(y, "quickboot", "Fast boot (quick-boot snapshot)", &d.quickBoot);
        y += 2.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kSetFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped("%s",
                           "Restores the saved quick-boot snapshot when one exists and skips cold "
                           "boot. Applies on the next engine start.");
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        y += 40.0f;
      } else if (app.settingsTab == 1) {
        float y = paneTop;
        RowLabel(y, "Resolution");
        static const char* kResLabels[2] = {"960 x 540", "1280 x 720"};
        int resIdx = (d.width == 960 && d.height == 540) ? 0 : 1;
        if (GraphiteDropdown("res", ImVec2(paneX + labelW, y), fieldW, rowH, kResLabels[resIdx],
                             kResLabels, 2, &resIdx)) {
          if (resIdx == 0) {
            d.width = 960;
            d.height = 540;
          } else {
            d.width = 1280;
            d.height = 720;
          }
        }
        y += 52.0f;
        InfoRow(y, "Target", FormatString("%d x %d landscape", d.width, d.height), kSetText);
        InfoRow(y, "Graphics", "ANGLE / DirectX", kSetText);
        InfoRow(y, "Writeback", "AVD config.ini + config.json", kSetDim);
      } else if (app.settingsTab == 2) {
        float y = paneTop;
        InfoRow(y, "Graphics", "ANGLE / DirectX", kSetText);
        InfoRow(y, "hw.gpu.mode", app.config.gpuMode, kSetAccent);
        InfoRow(y, "Target", FormatString("%d x %d landscape", d.width, d.height), kSetText);
        InfoRow(y, "Writeback", "AVD config.ini + config.json", kSetDim);
        InfoRow(y, "GPU translation", "OpenGL ES -> DirectX 11 (ANGLE)", kSetDim);
      } else if (app.settingsTab == 3) {
        const KeymapProfile& prof = app.km.Profile();
        float y = paneTop;
        InfoRow(y, "Profile", prof.name, kSetText);
        InfoRow(y, "Mouse sensitivity", FormatString("%.2f", prof.mouseSensitivity), kSetText);
        InfoRow(y, "D-pad radius", FormatString("%.3f (of height)", prof.dpadRadius), kSetText);
        InfoRow(y, "Aim anchor / extents",
                FormatString("%.2f, %.2f  /  %.2f, %.2f", prof.aimAnchorX, prof.aimAnchorY,
                             prof.aimHalfWidth, prof.aimHalfHeight),
                kSetText);
        InfoRow(y, "Controls bound", FormatString("%d", static_cast<int>(prof.controls.size())),
                kSetText);
        y += 12.0f;
        ToggleRow(y, "roottouch", "Root touch injection (sendevent)", &d.rootTouchInjection);
        y += 6.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kSetFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped("F1 opens the keymap overlay. Edit profiles\\%s.json for finer tuning.",
                           app.config.keymapProfile.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
      } else if (app.settingsTab == 4) {
        const EmulatorHost::State st = app.emu.GetState();
        const char* stateText = "Stopped";
        ImU32 stateCol = kSetDim;
        if (st == EmulatorHost::State::Running) {
          stateText = "Running";
          stateCol = theme::kGreen;
        } else if (st == EmulatorHost::State::Launching) {
          stateText = "Launching";
          stateCol = theme::kBlue;
        } else if (st == EmulatorHost::State::Booting) {
          stateText = "Booting";
          stateCol = theme::kBlue;
        } else if (st == EmulatorHost::State::Failed) {
          stateText = "Failed";
          stateCol = theme::kRed;
        }
        const std::string touchMode = app.injector.Mode();
        float y = paneTop;
        InfoRow(y, "Engine state", stateText, stateCol);
        InfoRow(y, "AVD name", app.config.avdName, kSetText);
        InfoRow(y, "Android", FormatString("%d (AOSP) x86_64", app.config.androidApi), kSetText);
        InfoRow(y, "GPU mode", app.config.gpuMode, kSetText);
        InfoRow(y, "Touch injection", touchMode.empty() ? "not started" : touchMode,
                touchMode.empty() ? kSetFaint : kSetText);
        InfoRow(y, "Root access", app.config.rootEnabled ? "enabled (adb root)" : "disabled (adb unroot)",
                app.config.rootEnabled ? theme::kGreen : theme::kTextDim);
        if (ToggleRow(y, "rooton", "Root access (adb root / unroot)", &d.rootEnabled)) {
          if (app.emu.IsRunning()) bs::SetRootEnabled(d.rootEnabled);
          app.PostToast(d.rootEnabled ? "Root enabled" : "Root disabled",
                       d.rootEnabled ? 1 : 1);
        }
        // System image API level: changing it requires re-running setup_engine.ps1
        // with -ApiLevel N (downloads a new x86_64 image + recreates the AVD).
        static const int kApis[6] = {28, 29, 30, 31, 32, 33};
        static const char* kApiLabels[6] = {"28 (Android 9)", "29 (Android 10)", "30 (Android 11)",
                                          "31 (Android 12)", "32 (Android 12L)", "33 (Android 13)"};
        int apiIdx = 0;
        for (int i = 0; i < 6; ++i) if (kApis[i] == app.config.androidApi) apiIdx = i;
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + 4.0f), kSetLabel, "System image API level");
        ImGui::SetCursorScreenPos(ImVec2(paneX + labelW, y + 4.0f));
        ImGui::PushID(760);
        if (ImGui::Combo("##api", &apiIdx, kApiLabels, 6)) {
          app.config.androidApi = kApis[apiIdx];
          app.PostToast(FormatString("OS set to Android %d - re-run setup_engine.ps1 -ApiLevel %d",
                                    app.config.androidApi, app.config.androidApi), 2);
        }
        ImGui::PopID();
        y += 46.0f;
      } else if (app.settingsTab == 5) {
        float y = paneTop;
        InfoRow(y, "Config", "config.json", kSetText);
        InfoRow(y, "Keymaps", "profiles\\", kSetText);
        InfoRow(y, "Engine", "engine\\", kSetText);
        InfoRow(y, "AVD state", FormatString(".android\\avd\\%s.avd", app.config.avdName.c_str()),
                kSetText);
        y += 12.0f;
        dl->AddText(fontBold, 10.0f, ImVec2(paneX, y), kSetFaint, "TOOLS");
        y += 18.0f;
        const float toolW = (paneW - 10.0f) * 0.5f;
        const bool engRun = app.emu.IsRunning();
        if (PanelButton(dl, ImVec2(paneX, y), ImVec2(paneX + toolW, y + 30.0f), "##advsave",
                        "Save fast-boot snapshot", engRun, theme::kPanelAlt, theme::kHover,
                        kSetText)) {
          app.SaveQuickbootSnapshot();
        }
        if (PanelButton(dl, ImVec2(paneX + toolW + 10.0f, y), ImVec2(paneX + paneW, y + 30.0f),
                        "##advshots", "Open screenshots folder", true, theme::kPanelAlt,
                        theme::kHover, kSetText)) {
          app.OpenScreenshotsFolder();
        }
        if (PanelButton(dl, ImVec2(paneX, y + 38.0f), ImVec2(paneX + toolW, y + 68.0f),
                        "##advrestart", "Restart engine", engRun, theme::kPanelAlt, theme::kHover,
                        kSetText)) {
          app.RestartEngine();
        }
        if (PanelButton(dl, ImVec2(paneX + toolW + 10.0f, y + 38.0f),
                        ImVec2(paneX + paneW, y + 68.0f), "##advstop", "Stop engine", engRun,
                        theme::kPanelAlt, theme::kHover, theme::kRed)) {
          app.StopEngine();
        }
        y += 86.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kSetFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped(
            "Changes to CPU, memory, resolution and GPU are written to the AVD config.ini and apply "
            "on the next engine start. F11 toggles fullscreen, Esc exits fullscreen or closes "
            "Settings, F1 opens the keymap overlay.");
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
      } else {
        float y = paneTop;
        InfoRow(y, "Shell", "VEXORA graphite shell (Win32 + DirectX 11)", kSetText);
        InfoRow(y, "Version", "VEXORA 1.0", kSetText);
        InfoRow(y, "Engine", "Android 9 (AOSP) x86_64", kSetText);
        InfoRow(y, "Renderer", "DirectX 11 + Dear ImGui", kSetText);
        InfoRow(y, "AVD", app.config.avdName, kSetText);
        y += 12.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kSetFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped(
            "No cloud calls during play. Engine in engine\\, AVD state in .android\\avd\\%s.avd, "
            "settings in config.json, keymaps in profiles\\.",
            app.config.avdName.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
      }

      // Footer: info note left, VEXORA red Save changes right.
      const float footY = wp.y + ws.y - 66.0f;
      dl->AddRectFilled(ImVec2(contentX, footY - 14.0f), ImVec2(contentX + contentW, footY - 13.0f),
                        kSetLine, 1.0f);
      theme::DrawIcon(dl, theme::Icon::Info, ImVec2(contentX + 8.0f, footY + 17.0f), 14.0f, kSetDim,
                      1.3f);
      ImVec2 ns =
          fontUi->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, "Some changes will apply on next launch");
      dl->AddText(fontUi, 12.0f, ImVec2(contentX + 24.0f, footY + 17.0f - ns.y * 0.5f), kSetFaint,
                  "Some changes will apply on next launch");

      const float saveW = 132.0f;
      const float saveH = 36.0f;
      const float saveX = contentX + contentW - saveW;
      const float saveY = footY;
      ImGui::SetCursorScreenPos(ImVec2(saveX, saveY));
      ImGui::PushID(750);
      const bool saveClicked = ImGui::InvisibleButton("##savechanges", ImVec2(saveW, saveH));
      ImGui::PopID();
      const bool saveHover = ImGui::IsItemHovered();
      const bool saveActive = ImGui::IsItemActive();
      const ImU32 saveBg =
          saveActive ? kSetAccentActive : (saveHover ? kSetAccentHover : kSetAccent);
      dl->AddRectFilled(ImVec2(saveX, saveY), ImVec2(saveX + saveW, saveY + saveH), saveBg, 5.0f);
      ImVec2 sts = fontBold->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, "Save changes");
      dl->AddText(fontBold, 13.0f,
                  ImVec2(saveX + (saveW - sts.x) * 0.5f, saveY + (saveH - sts.y) * 0.5f),
                  IM_COL32(255, 255, 255, 255), "Save changes");
      if (saveClicked) {
        app.ApplySettings(false);
        ImGui::CloseCurrentPopup();
      }

      ImGui::EndPopup();
    }
  }

  ImGui::PopStyleColor(4);
  ImGui::PopStyleVar(6);
}

}  // namespace vx::ui