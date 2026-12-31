// VEXORA Emulator - VEXORA chrome: graphite top bar (emblem, instance selector, app tabs,
// live FPS/RAM chips), right icon rail with volume panel + additional tools flyout,
// activity log drawer and the graphite/red settings page.
#include "ui_panels.h"
#include "guest_ui.h"
#include "main_window.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>

namespace vx::ui {

namespace {

const ImGuiWindowFlags kChromeFlags =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavFocus |
    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

// VEXORA graphite chrome surfaces (matches theme::kSidebar / kPanelAlt).
constexpr ImU32 kTopBarBg = IM_COL32(0x16, 0x17, 0x1B, 255);  // theme::kSidebar
constexpr ImU32 kRailBg = IM_COL32(0x11, 0x12, 0x15, 255);    // rail sits one tone under the bar
constexpr ImU32 kChipBg = IM_COL32(0x1E, 0x20, 0x25, 255);    // subtle graphite chip

// Rail geometry. Buttons are 44x44 on a 48px pitch starting at kRailPadTop below the top bar:
// fullscreen y+10, divider, volume y+72, rotate y+120, screenshot y+168, apk y+216,
// keymap y+264, settings y+312, additional tools y+360 (window-relative).
constexpr float kRailBtn = 44.0f;
constexpr float kRailPadTop = 10.0f;
constexpr float kRailVolY = 72.0f;     // volume (after divider)
constexpr float kRailToolsY = 360.0f;  // additional tools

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

// 44x44 rail button: rounded hover, left red active bar, tooltip.
bool RailButton(ImDrawList* dl, float railX, float railW, float y, const char* id, theme::Icon icon,
                bool active, const char* tooltip, bool enabled) {
  const float sz = kRailBtn;
  const float bx = railX + (railW - sz) * 0.5f;
  ImGui::SetCursorScreenPos(ImVec2(bx, y));
  if (!enabled) ImGui::BeginDisabled();
  ImGui::PushID(id);
  bool clicked = ImGui::InvisibleButton("##rb", ImVec2(sz, sz));
  ImGui::PopID();
  if (!enabled) ImGui::EndDisabled();
  bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);

  const bool pressed = ImGui::IsItemActive();
  ImU32 bg = active ? theme::kOrangeSoft
                    : ((hovered && enabled) ? (pressed ? theme::WithAlpha(theme::kHover, 255)
                                                       : theme::WithAlpha(theme::kHover, 215))
                                             : 0);
  if (bg) dl->AddRectFilled(ImVec2(bx, y), ImVec2(bx + sz, y + sz), bg, 9.0f);
  if (active) {
    dl->AddRectFilled(ImVec2(railX + 2.0f, y + 11.0f), ImVec2(railX + 5.0f, y + 33.0f),
                      theme::kOrange, 1.5f);
  }
  ImU32 col = active ? theme::kOrange
                     : ((hovered && enabled) ? theme::kText : (enabled ? theme::kTextDim : theme::kTextFaint));
  theme::DrawIcon(dl, icon, ImVec2(bx + sz * 0.5f, y + sz * 0.5f), 19.0f, col, 1.6f);
  if (hovered) DrawTooltip(tooltip);
  return clicked && enabled;
}

void RailDivider(ImDrawList* dl, float railX, float railW, float y) {
  const float cy = y + 6.0f;
  dl->AddLine(ImVec2(railX + 16.0f, cy), ImVec2(railX + railW - 16.0f, cy),
              theme::WithAlpha(theme::kBorder, 190), 1.0f);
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

  dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), kTopBarBg);
  dl->AddLine(ImVec2(0.0f, H - 0.5f), ImVec2(W, H - 0.5f), theme::kBorder, 1.0f);

  ImFont* fontBold = theme::FontBold();
  ImFont* fontTitle = theme::FontTitle();
  ImFont* fontMono = theme::FontMono();

  const EmulatorHost::State st = app.emu.GetState();
  const bool running = app.emu.IsRunning();
  const guest::Snapshot snap = guest::Get();

  // ---- Right side geometry first (window buttons, fullscreen, chips).
  const float winW = 44.0f;
  const float winBtnX = W - winW * 3.0f;
  const float fsW = 34.0f;
  const float fsH = 30.0f;
  const float fsX = winBtnX - 8.0f - fsW;
  const float fsY = cy - fsH * 0.5f;

  const float chipH = 24.0f;
  const float chipFont = 11.5f;
  const float chipPad = 8.0f;
  const float chipDot = 7.0f;
  const float chipGap = 6.0f;
  auto chipWidth = [&](const std::string& t) {
    ImVec2 ts = fontBold->CalcTextSizeA(chipFont, FLT_MAX, 0.0f, t.c_str());
    return chipPad + chipDot + ts.x + chipPad;
  };

  // RAM value: guest RAM used while running (guest::Get()), else frontend working set.
  const bool guestRam = running && snap.online && snap.ramTotalMb > 0.0f;
  const std::string fpsText = FormatString("%.0f FPS", app.fps);
  const std::string ramText = guestRam
                                  ? FormatString("RAM %.0f/%.0f MB", snap.ramUsedMb, snap.ramTotalMb)
                                  : FormatString("RAM %.0f MB", app.processRamMb);
  const bool showFpsChip = app.config.showFps;
  const float wFps = chipWidth(fpsText);
  const float wRam = chipWidth(ramText);
  const float chipsRight = fsX - 12.0f;
  const float ramX = chipsRight - wRam;
  const float fpsX = showFpsChip ? (ramX - chipGap - wFps) : ramX;
  const float chipY = cy - chipH * 0.5f;
  const float chipsLeftX = showFpsChip ? fpsX : ramX;

  // ---- Brand: real VEXORA emblem + wordmark + red EMULATOR tag.
  const float logoX = 25.0f;
  theme::DrawLogo(dl, ImVec2(logoX, cy), 26.0f, theme::kText);
  const float brandX = logoX + 19.0f;
  ImVec2 brandSize = fontTitle->CalcTextSizeA(17.5f, FLT_MAX, 0.0f, "VEXORA");
  dl->AddText(fontTitle, 17.5f, ImVec2(brandX, cy - brandSize.y * 0.5f - 0.5f), theme::kText,
              "VEXORA");
  ImVec2 tagSize = fontBold->CalcTextSizeA(8.5f, FLT_MAX, 0.0f, "EMULATOR");
  const float tagW = tagSize.x + 10.0f;
  const float tagH = 15.0f;
  const float tagX = brandX + brandSize.x + 7.0f;
  const float tagY = cy - tagH * 0.5f;
  dl->AddRectFilled(ImVec2(tagX, tagY), ImVec2(tagX + tagW, tagY + tagH), theme::kOrange, 3.0f);
  dl->AddText(fontBold, 8.5f,
              ImVec2(tagX + (tagW - tagSize.x) * 0.5f, tagY + (tagH - tagSize.y) * 0.5f),
              IM_COL32(255, 255, 255, 255), "EMULATOR");

  float x = tagX + tagW + 12.0f;
  dl->AddLine(ImVec2(x, 12.0f), ImVec2(x, H - 12.0f), theme::kBorder, 1.0f);
  x += 12.0f;

  // ---- Instance selector pill (AVD name + chevron -> popup with guest::ListAvds()).
  const float tabW = 178.0f;
  const float tabH = 30.0f;
  const float tabX = x;
  const float tabY = cy - tabH * 0.5f;
  ImGui::SetCursorScreenPos(ImVec2(tabX, tabY));
  ImGui::PushID(100);
  bool tabClicked = ImGui::InvisibleButton("##avdtab", ImVec2(tabW, tabH));
  ImGui::PopID();
  bool tabHovered = ImGui::IsItemHovered();

  dl->AddRectFilled(ImVec2(tabX, tabY), ImVec2(tabX + tabW, tabY + tabH),
                    tabHovered ? theme::kHover : theme::kPanelAlt, 7.0f);
  dl->AddRect(ImVec2(tabX, tabY), ImVec2(tabX + tabW, tabY + tabH),
              tabHovered ? theme::WithAlpha(theme::kTextDim, 130) : theme::WithAlpha(theme::kBorder, 210),
              7.0f, 0, 1.0f);
  dl->AddLine(ImVec2(tabX + 8.0f, tabY + 1.0f), ImVec2(tabX + tabW - 8.0f, tabY + 1.0f),
              IM_COL32(255, 255, 255, 14), 1.0f);
  dl->AddRectFilled(ImVec2(tabX + 12.0f, tabY + tabH - 2.5f),
                    ImVec2(tabX + tabW - 12.0f, tabY + tabH - 0.5f),
                    tabHovered ? theme::kOrange : theme::WithAlpha(theme::kOrange, 190), 1.0f);

  ImU32 dot = theme::kTextFaint;
  if (st == EmulatorHost::State::Running) dot = theme::kGreen;
  else if (st == EmulatorHost::State::Launching || st == EmulatorHost::State::Booting) dot = theme::kOrange;
  else if (st == EmulatorHost::State::Failed) dot = theme::kRed;
  dl->AddCircle(ImVec2(tabX + 15.0f, cy), 6.5f, theme::WithAlpha(dot, 70), 16, 1.4f);
  dl->AddCircleFilled(ImVec2(tabX + 15.0f, cy), 4.0f, dot, 14);

  // AVD name clipped to fit before the chevron.
  const float avdMaxW = tabW - 26.0f - 26.0f;
  const std::string avdFull = app.config.avdName;
  std::string avdShown = avdFull;
  if (fontBold->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, avdFull.c_str()).x > avdMaxW) {
    const size_t chars =
        std::max<size_t>(4, static_cast<size_t>(avdMaxW / (13.5f * 0.60f)));
    if (chars < avdFull.size() && chars >= 4) avdShown = avdFull.substr(0, chars - 2) + "..";
  }
  ImVec2 avdSize = fontBold->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, avdShown.c_str());
  dl->AddText(fontBold, 13.5f, ImVec2(tabX + 26.0f, cy - avdSize.y * 0.5f), theme::kText,
              avdShown.c_str());
  theme::DrawIcon(dl, theme::Icon::ChevronDown, ImVec2(tabX + tabW - 15.0f, cy), 11.0f,
                  tabHovered ? theme::kText : theme::kTextDim, 1.6f);
  if (tabHovered) {
    std::string tip = avdFull + "  -  Android 9 (AOSP), click to switch instance";
    DrawTooltip(tip.c_str());
  }

  if (tabClicked) ImGui::OpenPopup("##avdpick");
  ImGui::SetNextWindowPos(ImVec2(tabX, tabY + tabH + 6.0f), ImGuiCond_Appearing);
  ImGui::SetNextWindowSize(ImVec2(tabW, 0.0f), ImGuiCond_Appearing);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5.0f, 5.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(theme::kPanel, 0.99f));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(theme::kBorder));
  if (ImGui::BeginPopup("##avdpick")) {
    dl->AddText(fontBold, 10.0f, ImVec2(ImGui::GetCursorScreenPos().x + 4.0f,
                                        ImGui::GetCursorScreenPos().y + 4.0f),
                theme::kTextFaint, "INSTANCES");
    ImGui::Dummy(ImVec2(1.0f, 16.0f));
    std::vector<std::string> avds = guest::ListAvds();
    if (avds.empty()) avds.push_back(app.config.avdName);
    for (size_t i = 0; i < avds.size(); ++i) {
      const bool sel = (avds[i] == app.config.avdName);
      ImGui::PushID(static_cast<int>(i));
      ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(sel ? theme::kOrange : theme::kText));
      if (ImGui::Selectable(avds[i].c_str(), sel, 0, ImVec2(tabW - 20.0f, 28.0f))) {
        if (avds[i] != app.config.avdName) {
          app.config.avdName = avds[i];
          app.draftConfig.avdName = avds[i];
          app.SaveConfig();
          app.Log("instance selected: " + avds[i]);
          if (app.emu.IsRunning()) {
            app.PostToast(avds[i] + " selected - Restart engine to apply", 2);
          } else {
            app.PostToast("Instance: " + avds[i], 1);
          }
        }
        ImGui::CloseCurrentPopup();
      }
      ImGui::PopStyleColor();
      ImGui::PopID();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(2);

  x = tabX + tabW + 10.0f;
  dl->AddLine(ImVec2(x, 13.0f), ImVec2(x, H - 13.0f), theme::WithAlpha(theme::kBorder, 170), 1.0f);
  x += 10.0f;

  // ---- Application tabs: Home + foreground apps observed while running.
  const bool showChips = chipsLeftX > x + 150.0f;
  const float tabsMaxX = (showChips ? chipsLeftX : fsX) - 14.0f;
  float tx = x;
  const float appTabH = 28.0f;
  const float appTabY = cy - appTabH * 0.5f;

  auto tabWidth = [&](const char* label, bool hasIcon) {
    ImVec2 ls = fontBold->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, label);
    return 12.0f + (hasIcon ? 15.0f : 0.0f) + ls.x + 12.0f;
  };
  auto drawTab = [&](const char* id, const char* label, bool hasIcon, bool active,
                     bool enabled) -> bool {
    ImVec2 ls = fontBold->CalcTextSizeA(12.5f, FLT_MAX, 0.0f, label);
    const float w = tabWidth(label, hasIcon);
    ImGui::SetCursorScreenPos(ImVec2(tx, appTabY));
    ImGui::PushID(id);
    if (!enabled) ImGui::BeginDisabled();
    bool clicked = ImGui::InvisibleButton("##tb", ImVec2(w, appTabH));
    if (!enabled) ImGui::EndDisabled();
    ImGui::PopID();
    bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    if (hov && enabled) {
      dl->AddRectFilled(ImVec2(tx, appTabY), ImVec2(tx + w, appTabY + appTabH),
                        theme::WithAlpha(theme::kHover, 200), 6.0f);
    }
    ImU32 col = active ? theme::kText : ((hov && enabled) ? theme::kText : theme::kTextDim);
    float cx0 = tx + 12.0f;
    if (hasIcon) {
      theme::DrawIcon(dl, theme::Icon::Home, ImVec2(cx0 + 6.0f, cy), 13.0f,
                      active ? theme::kOrange : col, 1.5f);
      cx0 += 15.0f;
    }
    dl->AddText(fontBold, 12.5f, ImVec2(cx0, cy - ls.y * 0.5f), col, label);
    if (active) {
      dl->AddRectFilled(ImVec2(tx + 8.0f, appTabY + appTabH - 2.0f),
                        ImVec2(tx + w - 8.0f, appTabY + appTabH), theme::kOrange, 1.0f);
    }
    tx += w;
    return clicked && enabled;
  };

  {
    const char* homeLabel = "Home";
    const float wHome = tabWidth(homeLabel, true);
    if (tx + wHome <= tabsMaxX) {
      if (drawTab("##tabhome", homeLabel, true, app.activeAppTab == 0, true)) {
        guest::LaunchHome();
      }
    }
    for (size_t i = 0; i < app.appTabs.size(); ++i) {
      const std::string label = app.appTabs[i].label;
      const float w = tabWidth(label.c_str(), false);
      if (tx + w > tabsMaxX) break;
      const std::string id = "##tab" + std::to_string(i);
      if (drawTab(id.c_str(), label.c_str(), false,
                  app.activeAppTab == static_cast<int>(i) + 1, true)) {
        guest::BringAppToFront(app.appTabs[i].package);
      }
    }
  }

  // ---- Live FPS / RAM chips (right of the tab strip).
  if (showChips) {
    const float targetFps = app.config.fpsCap > 0 ? static_cast<float>(app.config.fpsCap) : 20.0f;
    ImU32 fpsDot = theme::kGreen;
    if (app.fps < targetFps * 0.55f) fpsDot = theme::kRed;
    else if (app.fps < targetFps * 0.9f) fpsDot = theme::kWarn;
    auto drawChip = [&](float cx, float cw, const std::string& text, ImU32 dotCol) {
      dl->AddRectFilled(ImVec2(cx, chipY), ImVec2(cx + cw, chipY + chipH), kChipBg, 6.0f);
      dl->AddRect(ImVec2(cx, chipY), ImVec2(cx + cw, chipY + chipH),
                  theme::WithAlpha(theme::kBorder, 170), 6.0f, 0, 1.0f);
      dl->AddCircleFilled(ImVec2(cx + chipPad + 2.5f, cy), 2.5f, dotCol, 12);
      ImVec2 ts = fontBold->CalcTextSizeA(chipFont, FLT_MAX, 0.0f, text.c_str());
      dl->AddText(fontBold, chipFont, ImVec2(cx + chipPad + chipDot, cy - ts.y * 0.5f),
                  theme::WithAlpha(theme::kTextDim, 235), text.c_str());
    };
    if (showFpsChip) drawChip(fpsX, wFps, fpsText, fpsDot);
    drawChip(ramX, wRam, ramText, guestRam ? theme::kBlue : theme::kTextFaint);

    if (showFpsChip) {
      ImGui::SetCursorScreenPos(ImVec2(fpsX, chipY));
      ImGui::PushID(140);
      ImGui::InvisibleButton("##fpschip", ImVec2(wFps, chipH));
      ImGui::PopID();
      if (ImGui::IsItemHovered()) {
        const std::string tip = FormatString(
            "%.1f FPS  |  %.2f ms frame\nFrame cap: %d  |  high frame rate: %s", app.fps, app.frameMs,
            app.config.fpsCap, app.config.highFrameRate ? "on" : "off");
        DrawTooltip(tip.c_str());
      }
    }
    ImGui::SetCursorScreenPos(ImVec2(ramX, chipY));
    ImGui::PushID(141);
    ImGui::InvisibleButton("##ramchip", ImVec2(wRam, chipH));
    ImGui::PopID();
    if (ImGui::IsItemHovered()) {
      std::string tip;
      if (guestRam && snap.online) {
        tip = FormatString("Guest RAM used: %.0f MB / %.0f MB\n(MemTotal - MemAvailable)\nFrontend working set: %.0f MB",
                           snap.ramUsedMb, snap.ramTotalMb, app.processRamMb);
      } else if (running) {
        tip = FormatString("Frontend working set: %.0f MB\nGuest RAM: waiting for adb poll", app.processRamMb);
      } else {
        tip = FormatString("Frontend working set: %.0f MB\nGuest RAM: engine stopped", app.processRamMb);
      }
      DrawTooltip(tip.c_str());
    }
  }

  // ---- Status line in the free gap between tabs and chips.
  {
    const float statusX = tx + 8.0f;
    const float statusMaxX = (showChips ? chipsLeftX : fsX) - 12.0f;
    if (statusMaxX - statusX > 60.0f) {
      const float fs = 11.5f;
      ImVec2 charSz = fontMono->CalcTextSizeA(fs, FLT_MAX, 0.0f, "M");
      const size_t maxChars = std::max<size_t>(
          4, static_cast<size_t>((statusMaxX - statusX) / std::max(1.0f, charSz.x)));
      std::string clipped = ClipMono(app.statusLine, maxChars);
      ImVec2 ts = fontMono->CalcTextSizeA(fs, FLT_MAX, 0.0f, clipped.c_str());
      dl->AddText(fontMono, fs, ImVec2(statusX, cy - ts.y * 0.5f),
                  theme::WithAlpha(theme::kTextDim, 200), clipped.c_str());
    }
  }

  // ---- Fullscreen toggle.
  ImGui::SetCursorScreenPos(ImVec2(fsX, fsY));
  ImGui::PushID(120);
  bool fsClicked = ImGui::InvisibleButton("##fullscreen", ImVec2(fsW, fsH));
  ImGui::PopID();
  bool fsHovered = ImGui::IsItemHovered();
  if (fsHovered) {
    dl->AddRectFilled(ImVec2(fsX, fsY), ImVec2(fsX + fsW, fsY + fsH),
                      ImGui::IsItemActive() ? IM_COL32(255, 255, 255, 30) : IM_COL32(255, 255, 255, 15),
                      6.0f);
  }
  theme::DrawIcon(dl, app.fullscreen ? theme::Icon::FullscreenExit : theme::Icon::Fullscreen,
                  ImVec2(fsX + fsW * 0.5f, cy), 14.0f, fsHovered ? theme::kText : theme::kTextDim, 1.5f);
  if (fsHovered) DrawTooltip(app.fullscreen ? "Exit fullscreen (F11)" : "Fullscreen (F11)");
  if (fsClicked) app.ToggleFullscreen();

  // ---- Window buttons: 44px wide hover blocks.
  auto winBtn = [&](int idx, theme::Icon icon, ImU32 hoverBg, ImU32 hoverIcon) -> bool {
    ImVec2 p(winBtnX + idx * winW, 0.0f);
    ImGui::SetCursorScreenPos(p);
    ImGui::PushID(500 + idx);
    bool clicked = ImGui::InvisibleButton("##wb", ImVec2(winW, H));
    ImGui::PopID();
    bool hov = ImGui::IsItemHovered();
    if (hov) dl->AddRectFilled(p, ImVec2(p.x + winW, H), hoverBg);
    theme::DrawIcon(dl, icon, ImVec2(p.x + winW * 0.5f, cy), 14.0f, hov ? hoverIcon : theme::kTextDim, 1.5f);
    return clicked;
  };
  const bool maxed = IsMaximized(app.hwnd);
  if (winBtn(0, theme::Icon::Minimize, IM_COL32(255, 255, 255, 16), theme::kText)) {
    ShowWindow(app.hwnd, SW_MINIMIZE);
  }
  if (winBtn(1, maxed ? theme::Icon::Restore : theme::Icon::Maximize, IM_COL32(255, 255, 255, 16),
             theme::kText)) {
    ToggleMaximize(app.hwnd);
  }
  if (winBtn(2, theme::Icon::Close, theme::kOrange, IM_COL32(255, 255, 255, 255))) {
    PostMessageW(app.hwnd, WM_CLOSE, 0, 0);
  }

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

// Anchored "Additional tools" flyout opened from the rail tools button.
void DrawToolsFlyout(App& app, ImVec2 r0, ImVec2 r1) {
  const float h = r1.y - r0.y;
  ImGui::SetNextWindowPos(r0);
  ImGui::SetNextWindowSize(ImVec2(r1.x - r0.x, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##toolsflyout", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(r0.x + 2.0f, r0.y + 5.0f), ImVec2(r1.x + 2.0f, r1.y + 5.0f),
                    IM_COL32(0, 0, 0, 90), 10.0f);
  dl->AddRectFilled(r0, r1, theme::kPanel, 10.0f);
  dl->AddRect(r0, r1, theme::kBorder, 10.0f, 0, 1.0f);

  ImFont* fontBold = theme::FontBold();
  ImFont* fontUi = theme::FontUi();
  const bool running = app.emu.IsRunning();
  dl->AddText(fontBold, 10.0f, ImVec2(r0.x + 14.0f, r0.y + 10.0f), theme::kTextFaint, "ADDITIONAL TOOLS");
  dl->AddLine(ImVec2(r0.x + 12.0f, r0.y + 26.0f), ImVec2(r1.x - 12.0f, r0.y + 26.0f),
              theme::WithAlpha(theme::kBorder, 170), 1.0f);

  const float rowH = 32.0f;
  float ry = r0.y + 30.0f;
  auto row = [&](const char* id, theme::Icon icon, const char* label, bool enabled, bool danger,
                 bool active) -> bool {
    ImVec2 a(r0.x + 8.0f, ry);
    ImVec2 b(r1.x - 8.0f, ry + rowH - 2.0f);
    ImGui::SetCursorScreenPos(a);
    ImGui::PushID(id);
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = ImGui::InvisibleButton("##tr", ImVec2(b.x - a.x, b.y - a.y));
    if (!enabled) ImGui::EndDisabled();
    ImGui::PopID();
    const bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    if (hov && enabled) dl->AddRectFilled(a, b, theme::WithAlpha(theme::kHover, 210), 6.0f);
    else if (active) dl->AddRectFilled(a, b, theme::kOrangeSoft, 6.0f);
    const float rcy = ry + (rowH - 2.0f) * 0.5f;
    ImU32 iconCol = !enabled ? theme::kTextFaint
                             : (danger ? theme::kRed : ((hov || active) ? theme::kText : theme::kTextDim));
    ImU32 textCol = !enabled ? theme::kTextFaint
                             : (danger ? theme::kRed : ((hov || active) ? theme::kText : theme::kText));
    theme::DrawIcon(dl, icon, ImVec2(a.x + 18.0f, rcy), 16.0f, iconCol, 1.5f);
    ImVec2 ts = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, label);
    dl->AddText(fontUi, 13.0f, ImVec2(a.x + 38.0f, rcy - ts.y * 0.5f), textCol, label);
    ry += rowH;
    return clicked && enabled;
  };

  if (row("##tshake", theme::Icon::Shake, "Shake", running, false, false)) {
    app.ShakeDevice();
    app.showToolsFlyout = false;
  } else if (row("##tlog", theme::Icon::Log, "Activity log", true, false, app.showLogs)) {
    app.showLogs = !app.showLogs;
    app.showToolsFlyout = false;
  } else if (row("##tsnap", theme::Icon::Snapshot, "Save fast-boot snapshot", running, false, false)) {
    app.SaveQuickbootSnapshot();
    app.showToolsFlyout = false;
  } else if (row("##tfold", theme::Icon::Folder, "Open screenshots folder", true, false, false)) {
    app.OpenScreenshotsFolder();
    app.showToolsFlyout = false;
  }

  // Separator before the engine lifecycle actions.
  dl->AddLine(ImVec2(r0.x + 12.0f, ry + 2.0f), ImVec2(r1.x - 12.0f, ry + 2.0f),
              theme::WithAlpha(theme::kBorder, 170), 1.0f);
  ry += 6.0f;

  if (row("##trestart", theme::Icon::Restart, "Restart engine", running, false, false)) {
    app.RestartEngine();
    app.showToolsFlyout = false;
  } else if (row("##tstop", theme::Icon::Stop, "Stop engine", running, true, false)) {
    app.StopEngine();
    app.showToolsFlyout = false;
  }

  ImGui::End();
  ImGui::PopStyleVar(2);
}

}  // namespace

void DrawSidebar(App& app) {
  const Layout& l = app.layout;
  if (app.fullscreen) {
    app.showVolumePanel = false;
    app.showToolsFlyout = false;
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
  dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), kRailBg);
  dl->AddLine(ImVec2(x + 0.5f, y), ImVec2(x + 0.5f, y + h), theme::kBorder, 1.0f);

  const bool running = app.emu.IsRunning();
  const bool overlay = app.km.OverlayActive();
  bool toggleVol = false;
  bool toggleTools = false;

  // ---- Geometry of the anchored panels (also used for click-away closing).
  const float volPanelW = 232.0f;
  const float volPanelH = 94.0f;
  const ImVec2 volSize(volPanelW, volPanelH);
  const float panelMinY = y + 8.0f;
  const float panelMaxY = y + h - 8.0f;
  const ImVec2 volR0 = ClampPanelPos(ImVec2(x - 10.0f - volPanelW, y + kRailVolY - 8.0f), volSize,
                                     panelMinY, panelMaxY),
               volR1(volR0.x + volPanelW, volR0.y + volPanelH);

  const float toolsPanelW = 226.0f;
  const float toolsPanelH = 240.0f;
  const ImVec2 toolsSize(toolsPanelW, toolsPanelH);
  const ImVec2 toolsR0 = ClampPanelPos(ImVec2(x - 10.0f - toolsPanelW, y + kRailToolsY - 8.0f), toolsSize,
                                       panelMinY, panelMaxY),
               toolsR1(toolsR0.x + toolsPanelW, toolsR0.y + toolsPanelH);

  // ---- Top rail: fullscreen, divider.
  float by = y + kRailPadTop;
  if (RailButton(dl, x, w, by, "##fs", app.fullscreen ? theme::Icon::FullscreenExit : theme::Icon::Fullscreen,
                 false, app.fullscreen ? "Exit fullscreen (F11)" : "Fullscreen (F11)", true)) {
    app.ToggleFullscreen();
  }
  by += kRailBtn + 4.0f;
  RailDivider(dl, x, w, by);
  by += 14.0f;

  // ---- Volume (opens the anchored panel).
  if (RailButton(dl, x, w, by, "##vol", theme::Icon::Volume, app.showVolumePanel,
                 "Volume (media level)", true)) {
    toggleVol = true;
  }
  by += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, by, "##rotate", theme::Icon::Rotate, false, "Rotate screen", running)) {
    app.RotateScreen();
  }
  by += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, by, "##shot", theme::Icon::Camera, false, "Take screenshot", running)) {
    app.TakeScreenshot();
  }
  by += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, by, "##apk", theme::Icon::Apk, false,
                 "Install APK (or drag & drop .apk)", running)) {
    app.InstallApkDialog();
  }
  by += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, by, "##overlay", theme::Icon::Keymap, overlay,
                 "Keymapping overlay (F1)", running)) {
    app.ToggleOverlay(!overlay);
  }
  by += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, by, "##settings", theme::Icon::Gear, app.showSettings,
                 "Performance settings", true)) {
    app.draftConfig = app.config;
    app.settingsTab = 0;  // Performance tab
    app.showSettings = true;
    app.showLogs = false;
  }
  by += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, by, "##tools", theme::Icon::Wrench, app.showToolsFlyout,
                 "Additional tools", true)) {
    toggleTools = true;
  }

  // ---- Bottom anchored Android navigation group (Back / Home / Recents).
  const float bottomH = 3.0f * 44.0f + 2.0f * 4.0f;
  float bottomY = y + h - 10.0f - bottomH;
  if (RailButton(dl, x, w, bottomY, "##back", theme::Icon::Back, false, "Back", running)) {
    app.SendKey(4);
  }
  bottomY += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, bottomY, "##home", theme::Icon::Home, false, "Home", running)) {
    app.SendKey(3);
  }
  bottomY += kRailBtn + 4.0f;
  if (RailButton(dl, x, w, bottomY, "##recents", theme::Icon::Recents, false, "Recent apps", running)) {
    app.SendKey(187);
  }

  ImGui::End();
  ImGui::PopStyleVar(2);

  // ---- Panel toggle + click-away close.
  if (toggleVol) {
    app.showVolumePanel = !app.showVolumePanel;
    if (app.showVolumePanel) app.showToolsFlyout = false;
  }
  if (toggleTools) {
    app.showToolsFlyout = !app.showToolsFlyout;
    if (app.showToolsFlyout) app.showVolumePanel = false;
  }
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                       ImGui::IsMouseClicked(ImGuiMouseButton_Right);
  if (!toggleVol && !toggleTools && clicked) {
    if (app.showVolumePanel && !PointInRect(mouse, volR0, volR1)) app.showVolumePanel = false;
    if (app.showToolsFlyout && !PointInRect(mouse, toolsR0, toolsR1)) app.showToolsFlyout = false;
  }
  if (app.showSettings) {
    app.showVolumePanel = false;
    app.showToolsFlyout = false;
  }
  if (app.showVolumePanel) DrawVolumePanel(app, volR0, volR1);
  if (app.showToolsFlyout) DrawToolsFlyout(app, toolsR0, toolsR1);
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
  dl->AddRectFilled(ImVec2(0.0f, y), ImVec2(l.width, y + l.statusBarH), kTopBarBg);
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
  dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + hdrH), kTopBarBg, 10.0f);
  dl->AddRectFilled(ImVec2(p0.x, p0.y + hdrH - 10.0f), ImVec2(p1.x, p0.y + hdrH), kTopBarBg, 0.0f);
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

      auto ToggleRow = [&](float& y, const char* id, const char* label, bool* value) {
        ImVec2 ls = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, label);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + (22.0f - ls.y) * 0.5f), kSetLabel, label);
        GraphiteToggle(id, ImVec2(paneX + paneW - 36.0f, y + 2.0f), value);
        y += 34.0f;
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
        InfoRow(y, "Android", "9 (AOSP) x86_64", kSetText);
        InfoRow(y, "GPU mode", app.config.gpuMode, kSetText);
        InfoRow(y, "Touch injection", touchMode.empty() ? "not started" : touchMode,
                touchMode.empty() ? kSetFaint : kSetText);
      } else if (app.settingsTab == 5) {
        float y = paneTop;
        InfoRow(y, "Config", "config.json", kSetText);
        InfoRow(y, "Keymaps", "profiles\\", kSetText);
        InfoRow(y, "Engine", "engine\\", kSetText);
        InfoRow(y, "AVD state", FormatString(".android\\avd\\%s.avd", app.config.avdName.c_str()),
                kSetText);
        y += 12.0f;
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
