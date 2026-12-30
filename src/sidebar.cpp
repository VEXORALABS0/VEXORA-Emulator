// VEXORA Emulator - MSI App Player 5 / BlueStacks 5 inspired chrome: graphite top bar,
// right icon rail, status bar fallback, activity log drawer and two-column settings modal.
#include "ui_panels.h"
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

// MSI App Player 5 graphite chrome surfaces (matches theme::kSidebar / kPanelAlt).
constexpr ImU32 kTopBarBg = IM_COL32(0x14, 0x17, 0x1D, 255);   // theme::kSidebar
constexpr ImU32 kRailBg = IM_COL32(0x11, 0x14, 0x1A, 255);     // rail sits one tone under the bar
constexpr ImU32 kChipBg = IM_COL32(0x1C, 0x21, 0x2B, 255);     // subtle graphite chip
constexpr ImU32 kModalRailBg = IM_COL32(0x10, 0x13, 0x19, 255);  // settings tab rail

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

bool ChoiceChip(const char* label, bool selected, float width = 0.0f) {
  ImFont* f = theme::FontUi();
  ImVec2 ts = f->CalcTextSizeA(15.0f, FLT_MAX, 0.0f, label);
  const float w = width > 0.0f ? width : ts.x + 30.0f;
  const float h = 34.0f;
  ImVec2 p = ImGui::GetCursorScreenPos();
  bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h));
  bool hov = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  ImU32 bg = selected ? theme::kOrangeSoft : (hov ? theme::kHover : theme::kPanelAlt);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bg, 7.0f);
  dl->AddRect(p, ImVec2(p.x + w, p.y + h), selected ? theme::kOrange : theme::kBorder, 7.0f, 0,
              selected ? 1.6f : 1.0f);
  dl->AddText(f, 15.0f, ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f),
              selected ? theme::kOrange : (hov ? theme::kText : theme::kTextDim), label);
  return clicked;
}

void SectionTitle(const char* title, const char* desc) {
  ImGui::PushFont(theme::FontBold());
  ImGui::TextUnformatted(title);
  ImGui::PopFont();
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(theme::kTextDim));
  ImGui::TextUnformatted(desc);
  ImGui::PopStyleColor();
}

std::string ClipMono(const std::string& s, size_t maxLen) {
  if (s.size() <= maxLen) return s;
  if (maxLen < 4) return s.substr(0, maxLen);
  return s.substr(0, maxLen - 3) + "...";
}

// 44x44 rail button: rounded hover, left orange active bar, tooltip.
bool RailButton(ImDrawList* dl, float railX, float railW, float y, const char* id, theme::Icon icon,
                bool active, const char* tooltip, bool enabled) {
  const float sz = 44.0f;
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

  // Flat dark bar with a single bottom border (no gradient strip).
  dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), kTopBarBg);
  dl->AddLine(ImVec2(0.0f, H - 0.5f), ImVec2(W, H - 0.5f), theme::kBorder, 1.0f);

  ImFont* fontUi = theme::FontUi();
  ImFont* fontBold = theme::FontBold();
  ImFont* fontTitle = theme::FontTitle();
  ImFont* fontMono = theme::FontMono();

  // Brand: 24px hex logo, stacked "VEXORA" / small red "EMULATOR".
  const float logoX = 26.0f;
  theme::DrawLogo(dl, ImVec2(logoX, cy), 24.0f);
  const float brandX = logoX + 18.0f;
  ImVec2 brandSize = fontTitle->CalcTextSizeA(17.0f, FLT_MAX, 0.0f, "VEXORA");
  ImVec2 tagSize = fontBold->CalcTextSizeA(8.5f, FLT_MAX, 0.0f, "EMULATOR");
  const float brandStackH = brandSize.y + 1.0f + tagSize.y;
  const float brandTop = cy - brandStackH * 0.5f;
  dl->AddText(fontTitle, 17.0f, ImVec2(brandX, brandTop), theme::kText, "VEXORA");
  dl->AddText(fontBold, 8.5f, ImVec2(brandX + 1.0f, brandTop + brandSize.y + 1.0f), theme::kOrange,
              "EMULATOR");

  float x = brandX + std::max(brandSize.x, tagSize.x) + 14.0f;
  dl->AddLine(ImVec2(x, 10.0f), ImVec2(x, H - 10.0f), theme::kBorder, 1.0f);
  x += 12.0f;

  // Instance tab pill.
  const float tabW = 200.0f;
  const float tabH = 30.0f;
  const float tabX = x;
  const float tabY = cy - tabH * 0.5f;
  ImGui::SetCursorScreenPos(ImVec2(tabX, tabY));
  ImGui::PushID(100);
  bool tabClicked = ImGui::InvisibleButton("##avdtab", ImVec2(tabW, tabH));
  ImGui::PopID();
  (void)tabClicked;
  bool tabHovered = ImGui::IsItemHovered();

  dl->AddRectFilled(ImVec2(tabX, tabY), ImVec2(tabX + tabW, tabY + tabH),
                    tabHovered ? theme::kHover : theme::kPanelAlt, 7.0f);
  dl->AddRect(ImVec2(tabX, tabY), ImVec2(tabX + tabW, tabY + tabH),
              tabHovered ? theme::WithAlpha(theme::kTextDim, 120) : theme::WithAlpha(theme::kBorder, 210),
              7.0f, 0, 1.0f);
  // Faint top highlight keeps the pill readable on very dark displays.
  dl->AddLine(ImVec2(tabX + 8.0f, tabY + 1.0f), ImVec2(tabX + tabW - 8.0f, tabY + 1.0f),
              IM_COL32(255, 255, 255, 14), 1.0f);
  // Thin MSI red underline marks this as the active instance tab.
  dl->AddRectFilled(ImVec2(tabX + 12.0f, tabY + tabH - 2.5f),
                    ImVec2(tabX + tabW - 12.0f, tabY + tabH - 0.5f),
                    tabHovered ? theme::kOrange : theme::WithAlpha(theme::kOrange, 190), 1.0f);

  const EmulatorHost::State st = app.emu.GetState();
  ImU32 dot = theme::kTextFaint;
  if (st == EmulatorHost::State::Running) dot = theme::kGreen;
  else if (st == EmulatorHost::State::Launching || st == EmulatorHost::State::Booting) dot = theme::kOrange;
  else if (st == EmulatorHost::State::Failed) dot = theme::kRed;
  dl->AddCircle(ImVec2(tabX + 15.0f, cy), 6.5f, theme::WithAlpha(dot, 70), 16, 1.4f);
  dl->AddCircleFilled(ImVec2(tabX + 15.0f, cy), 4.0f, dot, 14);

  const char* avdText = app.config.avdName.c_str();
  ImVec2 avdSize = fontBold->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, avdText);
  dl->AddText(fontBold, 14.0f, ImVec2(tabX + 27.0f, cy - avdSize.y * 0.5f), theme::kText, avdText);
  ImVec2 andSize = fontUi->CalcTextSizeA(11.5f, FLT_MAX, 0.0f, "Android 9");
  const float andX = tabX + 27.0f + avdSize.x + 8.0f;
  dl->AddText(fontUi, 11.5f, ImVec2(andX, cy - andSize.y * 0.5f + 0.5f), theme::kTextDim, "Android 9");
  theme::DrawIcon(dl, theme::Icon::ChevronDown, ImVec2(tabX + tabW - 16.0f, cy), 11.0f,
                  tabHovered ? theme::kText : theme::kTextDim, 1.6f);
  if (tabHovered) {
    std::string tip = std::string(avdText) + "  -  Android 9 (AOSP)";
    DrawTooltip(tip.c_str());
  }

  // Right side layout: [FPS chip][RAM chip] [fullscreen] [min][max][close].
  const float winW = 44.0f;
  const float winBtnX = W - winW * 3.0f;
  const float fsW = 34.0f;
  const float fsH = 30.0f;
  const float fsX = winBtnX - 8.0f - fsW;
  const float fsY = cy - fsH * 0.5f;

  // Compact FPS / RAM chips.
  const std::string fpsText = FormatString("%.0f FPS", app.fps);
  const std::string ramText = FormatString("RAM %.0f MB", app.processRamMb);
  const float chipH = 24.0f;
  const float chipFont = 11.5f;
  const float chipPad = 8.0f;
  const float chipDot = 7.0f;
  auto chipWidth = [&](const std::string& t) {
    ImVec2 ts = fontBold->CalcTextSizeA(chipFont, FLT_MAX, 0.0f, t.c_str());
    return chipPad + chipDot + ts.x + chipPad;
  };
  const float wFps = chipWidth(fpsText);
  const float wRam = chipWidth(ramText);
  const float chipGap = 6.0f;
  const float chipsRight = fsX - 12.0f;
  const float ramX = chipsRight - wRam;
  const float fpsX = ramX - chipGap - wFps;
  const float chipY = cy - chipH * 0.5f;
  const float targetFps = app.config.fpsCap > 0 ? static_cast<float>(app.config.fpsCap) : 20.0f;
  const ImU32 fpsDot = app.fps >= targetFps - 4.0f ? theme::kGreen : theme::kWarn;
  const bool showChips = fpsX > tabX + tabW + 28.0f;
  if (showChips) {
    auto drawChip = [&](float cx, float cw, const std::string& text, ImU32 dotCol) {
      dl->AddRectFilled(ImVec2(cx, chipY), ImVec2(cx + cw, chipY + chipH), kChipBg, 6.0f);
      dl->AddRect(ImVec2(cx, chipY), ImVec2(cx + cw, chipY + chipH),
                  theme::WithAlpha(theme::kBorder, 170), 6.0f, 0, 1.0f);
      dl->AddCircleFilled(ImVec2(cx + chipPad + 2.5f, cy), 2.5f, dotCol, 12);
      ImVec2 ts = fontBold->CalcTextSizeA(chipFont, FLT_MAX, 0.0f, text.c_str());
      dl->AddText(fontBold, chipFont, ImVec2(cx + chipPad + chipDot, cy - ts.y * 0.5f),
                  theme::WithAlpha(theme::kTextDim, 235), text.c_str());
    };
    drawChip(fpsX, wFps, fpsText, fpsDot);
    drawChip(ramX, wRam, ramText, theme::WithAlpha(theme::kBlue, 220));
  }

  // Status line, clipped between the tab and the right-side controls.
  const float statusX = tabX + tabW + 12.0f;
  const float statusMaxX = (showChips ? fpsX : fsX) - 14.0f;
  if (statusMaxX - statusX > 40.0f) {
    const float fs = 11.5f;
    ImVec2 charSz = fontMono->CalcTextSizeA(fs, FLT_MAX, 0.0f, "M");
    const size_t maxChars = std::max<size_t>(
        4, static_cast<size_t>((statusMaxX - statusX) / std::max(1.0f, charSz.x)));
    std::string clipped = ClipMono(app.statusLine, maxChars);
    ImVec2 ts = fontMono->CalcTextSizeA(fs, FLT_MAX, 0.0f, clipped.c_str());
    dl->AddText(fontMono, fs, ImVec2(statusX, cy - ts.y * 0.5f),
                theme::WithAlpha(theme::kTextDim, 220), clipped.c_str());
  }

  // Fullscreen toggle.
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
  if (fsHovered) DrawTooltip(app.fullscreen ? "Exit fullscreen" : "Fullscreen");
  if (fsClicked) app.ToggleFullscreen();

  // Window buttons: 44px wide hover blocks.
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

void DrawSidebar(App& app) {
  const Layout& l = app.layout;
  if (app.fullscreen) return;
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

  float by = y + 10.0f;
  if (RailButton(dl, x, w, by, "##fs", app.fullscreen ? theme::Icon::FullscreenExit : theme::Icon::Fullscreen,
                 false, app.fullscreen ? "Exit fullscreen" : "Fullscreen", true)) {
    app.ToggleFullscreen();
  }
  by += 48.0f;
  RailDivider(dl, x, w, by);
  by += 16.0f;

  if (RailButton(dl, x, w, by, "##volup", theme::Icon::VolumeUp, false, "Volume Up", running)) {
    app.SendKey(24);
  }
  by += 48.0f;
  if (RailButton(dl, x, w, by, "##voldown", theme::Icon::VolumeDown, false, "Volume Down", running)) {
    app.SendKey(25);
  }
  by += 48.0f;
  if (RailButton(dl, x, w, by, "##rotate", theme::Icon::Rotate, false, "Rotate screen", running)) {
    app.RotateScreen();
  }
  by += 48.0f;
  if (RailButton(dl, x, w, by, "##shake", theme::Icon::Shake, false, "Shake device", running)) {
    app.ShakeDevice();
  }
  by += 48.0f;

  RailDivider(dl, x, w, by);
  by += 16.0f;

  if (RailButton(dl, x, w, by, "##shot", theme::Icon::Camera, false, "Screenshot", running)) {
    app.TakeScreenshot();
  }
  by += 48.0f;
  if (RailButton(dl, x, w, by, "##apk", theme::Icon::Apk, false,
                 "Install APK (or drag & drop .apk)", running)) {
    app.InstallApkDialog();
  }
  by += 48.0f;
  if (RailButton(dl, x, w, by, "##overlay", theme::Icon::Keymap, overlay,
                 "Keymapping overlay (F1)", running)) {
    app.ToggleOverlay(!overlay);
  }
  by += 48.0f;
  if (RailButton(dl, x, w, by, "##logs", theme::Icon::Log, app.showLogs, "Activity log", true)) {
    app.showLogs = !app.showLogs;
  }
  by += 48.0f;
  if (RailButton(dl, x, w, by, "##settings", theme::Icon::Gear, app.showSettings, "Settings", true)) {
    app.draftConfig = app.config;
    app.showSettings = true;
  }

  // Bottom anchored Android navigation group.
  const float bottomH = 3.0f * 44.0f + 2.0f * 4.0f;
  float bottomY = y + h - 10.0f - bottomH;
  if (RailButton(dl, x, w, bottomY, "##back", theme::Icon::Back, false, "Back", running)) {
    app.SendKey(4);
  }
  bottomY += 48.0f;
  if (RailButton(dl, x, w, bottomY, "##home", theme::Icon::Home, false, "Home", running)) {
    app.SendKey(3);
  }
  bottomY += 48.0f;
  if (RailButton(dl, x, w, bottomY, "##recents", theme::Icon::Recents, false, "Recent apps", running)) {
    app.SendKey(187);
  }

  ImGui::End();
  ImGui::PopStyleVar(2);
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

void DrawSettingsModal(App& app) {
  static int activeTab = 0;
  if (app.showSettings && !ImGui::IsPopupOpen("Settings##vx")) {
    app.draftConfig = app.config;
    activeTab = 0;
    ImGui::OpenPopup("Settings##vx");
  }
  ImVec2 center(app.layout.width * 0.5f, app.layout.height * 0.5f);
  ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(660.0f, 460.0f), ImGuiCond_Appearing);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 8.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 12.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(theme::kPanel));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::ToVec4(theme::kPanel));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(theme::kBorder));

  if (ImGui::BeginPopupModal("Settings##vx", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    const float hdrH = 58.0f;
    const float railW = 154.0f;
    const float footH = 62.0f;
    const float bodyTop = wp.y + hdrH;
    const float bodyH = ws.y - hdrH - footH;
    const float paneX = wp.x + railW + 22.0f;
    const float paneRight = wp.x + ws.x - 24.0f;
    const float paneW = paneRight - paneX;

    // Soft drop shadow behind the dialog.
    ImDrawList* shadow = ImGui::GetBackgroundDrawList();
    shadow->AddRectFilled(ImVec2(wp.x - 4.0f, wp.y - 2.0f), ImVec2(wp.x + ws.x + 4.0f, wp.y + ws.y + 8.0f),
                          IM_COL32(0, 0, 0, 70), 16.0f);
    shadow->AddRectFilled(ImVec2(wp.x + 2.0f, wp.y + 8.0f), ImVec2(wp.x + ws.x + 2.0f, wp.y + ws.y + 16.0f),
                          IM_COL32(0, 0, 0, 120), 15.0f);

    // Flat header.
    dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + hdrH), kTopBarBg, 12.0f);
    dl->AddRectFilled(ImVec2(wp.x, bodyTop - 12.0f), ImVec2(wp.x + ws.x, bodyTop), kTopBarBg, 0.0f);
    dl->AddLine(ImVec2(wp.x + 1.0f, bodyTop + 0.5f), ImVec2(wp.x + ws.x - 1.0f, bodyTop + 0.5f),
                theme::kBorder, 1.0f);

    ImFont* fontTitle = theme::FontTitle();
    ImFont* fontBold = theme::FontBold();
    ImFont* fontUi = theme::FontUi();
    {
      ImVec2 tsz = fontTitle->CalcTextSizeA(18.0f, FLT_MAX, 0.0f, "SETTINGS");
      dl->AddRectFilled(ImVec2(wp.x + 22.0f, wp.y + (hdrH - 16.0f) * 0.5f),
                        ImVec2(wp.x + 25.0f, wp.y + (hdrH + 16.0f) * 0.5f), theme::kOrange, 1.5f);
      dl->AddText(fontTitle, 18.0f, ImVec2(wp.x + 36.0f, wp.y + (hdrH - tsz.y) * 0.5f), theme::kText,
                  "SETTINGS");
      const std::string sub = app.config.avdName + "  -  Android 9 (AOSP)";
      ImVec2 ssz = fontUi->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, sub.c_str());
      dl->AddText(fontUi, 12.0f, ImVec2(wp.x + ws.x - 54.0f - ssz.x, wp.y + (hdrH - ssz.y) * 0.5f),
                  theme::kTextDim, sub.c_str());
    }

    ImGui::SetCursorScreenPos(ImVec2(wp.x + ws.x - 44.0f, wp.y + (hdrH - 28.0f) * 0.5f));
    ImGui::PushID(700);
    bool closeClicked = ImGui::InvisibleButton("##setclose", ImVec2(28.0f, 28.0f));
    ImGui::PopID();
    bool closeHovered = ImGui::IsItemHovered();
    if (closeHovered) {
      dl->AddRectFilled(ImVec2(wp.x + ws.x - 44.0f, wp.y + (hdrH - 28.0f) * 0.5f),
                        ImVec2(wp.x + ws.x - 16.0f, wp.y + (hdrH + 28.0f) * 0.5f), theme::kRed, 6.0f);
    }
    theme::DrawIcon(dl, theme::Icon::Close, ImVec2(wp.x + ws.x - 30.0f, wp.y + hdrH * 0.5f), 12.0f,
                    closeHovered ? IM_COL32(255, 255, 255, 255) : theme::kTextDim, 1.6f);
    if (closeClicked) {
      app.showSettings = false;
      ImGui::CloseCurrentPopup();
    }

    // Left category rail.
    dl->AddRectFilled(ImVec2(wp.x + 1.0f, bodyTop + 1.0f), ImVec2(wp.x + railW, bodyTop + bodyH - 1.0f),
                      kModalRailBg, 0.0f, ImDrawFlags_RoundCornersBottomLeft);
    dl->AddLine(ImVec2(wp.x + railW + 0.5f, bodyTop), ImVec2(wp.x + railW + 0.5f, bodyTop + bodyH),
                theme::kBorder, 1.0f);

    struct TabDef {
      const char* label;
      theme::Icon icon;
    };
    const TabDef tabs[4] = {
        {"Performance", theme::Icon::Bolt},
        {"Display", theme::Icon::Monitor},
        {"Controls", theme::Icon::Keymap},
        {"About", theme::Icon::Info},
    };
    for (int i = 0; i < 4; ++i) {
      const float ty = bodyTop + 12.0f + i * 42.0f;
      ImGui::SetCursorScreenPos(ImVec2(wp.x + 6.0f, ty));
      ImGui::PushID(710 + i);
      bool clicked = ImGui::InvisibleButton("##tab", ImVec2(railW - 12.0f, 38.0f));
      ImGui::PopID();
      const bool hov = ImGui::IsItemHovered();
      const bool sel = (activeTab == i);
      if (sel) {
        dl->AddRectFilled(ImVec2(wp.x + 8.0f, ty), ImVec2(wp.x + railW - 6.0f, ty + 38.0f),
                          theme::WithAlpha(theme::kPanelAlt, 235), 7.0f);
        dl->AddRect(ImVec2(wp.x + 8.0f, ty), ImVec2(wp.x + railW - 6.0f, ty + 38.0f),
                    theme::WithAlpha(theme::kOrange, 90), 7.0f, 0, 1.0f);
        dl->AddRectFilled(ImVec2(wp.x + 8.0f, ty + 8.0f), ImVec2(wp.x + 11.0f, ty + 30.0f),
                          theme::kOrange, 1.5f);
      } else if (hov) {
        dl->AddRectFilled(ImVec2(wp.x + 8.0f, ty), ImVec2(wp.x + railW - 6.0f, ty + 38.0f),
                          theme::WithAlpha(theme::kHover, 150), 7.0f);
      }
      const ImU32 col = sel ? theme::kText : (hov ? theme::kText : theme::kTextDim);
      theme::DrawIcon(dl, tabs[i].icon, ImVec2(wp.x + 28.0f, ty + 19.0f), 16.0f,
                      sel ? theme::kOrange : col, 1.6f);
      ImVec2 lsz = fontBold->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, tabs[i].label);
      dl->AddText(fontBold, 13.5f, ImVec2(wp.x + 46.0f, ty + (38.0f - lsz.y) * 0.5f), col,
                  tabs[i].label);
      if (clicked) activeTab = i;
    }

    // Small version stamp at the bottom of the rail.
    {
      const char* ver = "VEXORA 1.0";
      ImVec2 vsz = fontUi->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, ver);
      dl->AddText(fontUi, 10.5f, ImVec2(wp.x + 24.0f, bodyTop + bodyH - 24.0f),
                  theme::kTextFaint, ver);
      (void)vsz;
    }

    AppConfig& d = app.draftConfig;
    const float bodyStart = bodyTop + 14.0f;
    float rowW = paneW;

    // Clean graphite card with a subtle MSI red rail on the left edge.
    auto CardFrame = [&](ImVec2 p, float h) {
      dl->AddRectFilled(p, ImVec2(p.x + paneW, p.y + h), theme::WithAlpha(theme::kPanelAlt, 155), 9.0f);
      dl->AddRect(p, ImVec2(p.x + paneW, p.y + h), theme::WithAlpha(theme::kBorder, 195), 9.0f, 0, 1.0f);
      dl->AddRectFilled(ImVec2(p.x + 1.0f, p.y + 12.0f), ImVec2(p.x + 3.5f, p.y + h - 12.0f),
                        theme::kOrange, 1.2f);
    };

    auto InfoRow = [&](const char* label, const std::string& value, ImU32 valueCol) {
      const float rowH = 30.0f;
      ImVec2 p = ImGui::GetCursorScreenPos();
      dl->AddLine(ImVec2(p.x + 2.0f, p.y + rowH - 0.5f), ImVec2(p.x + rowW - 2.0f, p.y + rowH - 0.5f),
                  theme::WithAlpha(theme::kBorder, 130), 1.0f);
      ImVec2 ls = fontUi->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, label);
      ImVec2 vs = fontUi->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, value.c_str());
      dl->AddText(fontUi, 13.5f, ImVec2(p.x + 6.0f, p.y + (rowH - ls.y) * 0.5f), theme::kTextDim, label);
      dl->AddText(fontUi, 13.5f, ImVec2(p.x + rowW - vs.x - 6.0f, p.y + (rowH - vs.y) * 0.5f),
                  valueCol, value.c_str());
      ImGui::Dummy(ImVec2(rowW, rowH));
    };

    if (activeTab == 0) {
      const float cardH = 86.0f;
      float y = bodyStart;
      // MEMORY card.
      {
        ImVec2 cp(paneX, y);
        CardFrame(cp, cardH);
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 13.0f));
        SectionTitle("MEMORY", "guest RAM in MB");
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 42.0f));
        if (ChoiceChip("1 GB", d.ramMb == 1024)) d.ramMb = 1024;
        ImGui::SameLine();
        if (ChoiceChip("1.5 GB", d.ramMb == 1536)) d.ramMb = 1536;
        ImGui::SameLine();
        if (ChoiceChip("2 GB", d.ramMb == 2048)) d.ramMb = 2048;
      }
      y += cardH + 10.0f;
      // CPU CORES card.
      {
        ImVec2 cp(paneX, y);
        CardFrame(cp, cardH);
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 13.0f));
        SectionTitle("CPU CORES", "virtual cores handed to the engine");
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 42.0f));
        if (ChoiceChip("1", d.cores == 1)) d.cores = 1;
        ImGui::SameLine();
        if (ChoiceChip("2", d.cores == 2)) d.cores = 2;
        ImGui::SameLine();
        if (ChoiceChip("4", d.cores == 4)) d.cores = 4;
      }
      y += cardH + 10.0f;
      // FPS CAP card.
      {
        ImVec2 cp(paneX, y);
        CardFrame(cp, cardH);
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 13.0f));
        SectionTitle("FPS CAP", "shell render loop pacing");
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 42.0f));
        if (ChoiceChip("20", d.fpsCap == 20)) d.fpsCap = 20;
        ImGui::SameLine();
        if (ChoiceChip("30", d.fpsCap == 30)) d.fpsCap = 30;
        ImGui::SameLine();
        if (ChoiceChip("60", d.fpsCap == 60)) d.fpsCap = 60;
      }
      y += cardH + 8.0f;
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, y));
      ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(theme::kTextDim));
      ImGui::TextUnformatted("Applied on the next engine start and written to the AVD config.ini.");
      ImGui::PopStyleColor();
    } else if (activeTab == 1) {
      const float cardH = 86.0f;
      float y = bodyStart;
      // RESOLUTION card.
      {
        ImVec2 cp(paneX, y);
        CardFrame(cp, cardH);
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 13.0f));
        SectionTitle("RESOLUTION", "guest display size in landscape");
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 42.0f));
        if (ChoiceChip("960 x 540", d.width == 960 && d.height == 540)) { d.width = 960; d.height = 540; }
        ImGui::SameLine();
        if (ChoiceChip("1280 x 720", d.width == 1280 && d.height == 720)) { d.width = 1280; d.height = 720; }
      }
      y += cardH + 14.0f;
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, y));
      SectionTitle("GRAPHICS", "GPU translation path");
      y += 26.0f;
      {
        ImVec2 cp(paneX, y);
        const float rowsH = 8.0f + 4.0f * 30.0f + 8.0f;
        CardFrame(cp, rowsH);
        rowW = paneW - 20.0f;
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 10.0f, cp.y + 8.0f));
        InfoRow("Graphics", "ANGLE / DirectX", theme::kText);
        InfoRow("hw.gpu.mode", app.config.gpuMode, theme::kBlue);
        InfoRow("Target", FormatString("%d x %d landscape", d.width, d.height), theme::kText);
        InfoRow("Writeback", "AVD config.ini + config.json", theme::kTextDim);
        rowW = paneW;
      }
    } else if (activeTab == 2) {
      const KeymapProfile& prof = app.km.Profile();
      const std::string sub = FormatString("%d controls bound", static_cast<int>(prof.controls.size()));
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, bodyStart));
      SectionTitle("KEYMAPPING", sub.c_str());
      float y = bodyStart + 26.0f;
      {
        ImVec2 cp(paneX, y);
        const float rowsH = 8.0f + 4.0f * 30.0f + 8.0f;
        CardFrame(cp, rowsH);
        rowW = paneW - 20.0f;
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 10.0f, cp.y + 8.0f));
        InfoRow("Profile", prof.name, theme::kText);
        InfoRow("Mouse sensitivity", FormatString("%.2f", prof.mouseSensitivity), theme::kText);
        InfoRow("D-pad radius", FormatString("%.3f (of height)", prof.dpadRadius), theme::kText);
        InfoRow("Aim anchor / extents",
                FormatString("%.2f, %.2f  /  %.2f, %.2f", prof.aimAnchorX, prof.aimAnchorY,
                             prof.aimHalfWidth, prof.aimHalfHeight),
                theme::kText);
        rowW = paneW;
      }
      y += 8.0f + 4.0f * 30.0f + 8.0f + 12.0f;
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, y));
      SectionTitle("TOUCH INJECTION", "Android input backend");
      y += 26.0f;
      {
        ImVec2 cp(paneX, y);
        const float cardH = 8.0f + 30.0f + 30.0f + 8.0f;
        CardFrame(cp, cardH);
        rowW = paneW - 20.0f;
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 10.0f, cp.y + 8.0f));
        const std::string mode = app.injector.Mode();
        InfoRow("Backend", mode.empty() ? "not started" : mode,
                mode.empty() ? theme::kTextFaint : theme::kGreen);
        rowW = paneW;
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 16.0f, cp.y + 8.0f + 30.0f + 4.0f));
        ImGui::Checkbox("Root touch injection (sendevent)", &d.rootTouchInjection);
        y += cardH + 8.0f;
      }
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, y));
      ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(theme::kTextDim));
      ImGui::PushTextWrapPos(paneX + paneW);
      ImGui::TextWrapped("F1 opens the keymap overlay. Edit profiles\\%s.json for finer tuning.",
                         app.config.keymapProfile.c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopStyleColor();
    } else {
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, bodyStart));
      SectionTitle("ENGINE", "current runtime facts");
      float y = bodyStart + 26.0f;
      {
        ImVec2 cp(paneX, y);
        const float rowsH = 8.0f + 5.0f * 30.0f + 8.0f;
        CardFrame(cp, rowsH);
        rowW = paneW - 20.0f;
        ImGui::SetCursorScreenPos(ImVec2(cp.x + 10.0f, cp.y + 8.0f));
        const EmulatorHost::State st = app.emu.GetState();
        const char* stateText = "Stopped";
        ImU32 stateCol = theme::kTextFaint;
        if (st == EmulatorHost::State::Running) { stateText = "Running"; stateCol = theme::kGreen; }
        else if (st == EmulatorHost::State::Launching) { stateText = "Launching"; stateCol = theme::kOrange; }
        else if (st == EmulatorHost::State::Booting) { stateText = "Booting"; stateCol = theme::kOrange; }
        else if (st == EmulatorHost::State::Failed) { stateText = "Failed"; stateCol = theme::kRed; }
        const std::string touchMode = app.injector.Mode();
        InfoRow("Engine state", stateText, stateCol);
        InfoRow("AVD name", app.config.avdName, theme::kText);
        InfoRow("Android", "9 (AOSP) x86_64", theme::kText);
        InfoRow("GPU mode", app.config.gpuMode, theme::kText);
        InfoRow("Touch injection", touchMode.empty() ? "not started" : touchMode, theme::kText);
        rowW = paneW;
        y += rowsH + 14.0f;
      }
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, y));
      SectionTitle("FOOTPRINT", "what VEXORA keeps on disk");
      y += 26.0f;
      ImGui::SetCursorScreenPos(ImVec2(paneX + 4.0f, y));
      ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(theme::kTextDim));
      ImGui::PushTextWrapPos(paneX + paneW);
      ImGui::TextWrapped(
          "Engine in engine\\, AVD state in .android\\avd\\%s.avd, settings in config.json, "
          "keymaps in profiles\\. No cloud calls during play.",
          app.config.avdName.c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopStyleColor();
    }

    // Footer.
    const float footY = wp.y + ws.y - footH;
    dl->AddLine(ImVec2(wp.x + 1.0f, footY + 0.5f), ImVec2(wp.x + ws.x - 1.0f, footY + 0.5f),
                theme::kBorder, 1.0f);

    const float closeW = 96.0f;
    const float saveW = 96.0f;
    const float restartW = 210.0f;
    const float gap = 10.0f;
    const float margin = 24.0f;
    const float totalW = closeW + gap + saveW + gap + restartW;
    const float startX = std::max(wp.x + railW + 22.0f, wp.x + ws.x - margin - totalW);
    const float btnY = footY + (footH - 36.0f) * 0.5f;

    ImGui::SetCursorScreenPos(ImVec2(startX, btnY));
    if (theme::GhostButton("CLOSE", ImVec2(closeW, 36.0f))) {
      app.showSettings = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SetCursorScreenPos(ImVec2(startX + closeW + gap, btnY));
    if (theme::GhostButton("SAVE", ImVec2(saveW, 36.0f))) {
      app.ApplySettings(false);
      ImGui::CloseCurrentPopup();
    }
    ImGui::SetCursorScreenPos(ImVec2(startX + closeW + gap + saveW + gap, btnY));
    if (theme::AccentButton("SAVE & RESTART ENGINE", ImVec2(restartW, 36.0f), theme::kOrange)) {
      app.ApplySettings(true);
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
  }

  ImGui::PopStyleColor(3);
  ImGui::PopStyleVar(6);
}

}  // namespace vx::ui
