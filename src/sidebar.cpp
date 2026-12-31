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
  const bool showFpsChip = app.config.showFps;
  const float wFps = chipWidth(fpsText);
  const float wRam = chipWidth(ramText);
  const float chipGap = 6.0f;
  const float chipsRight = fsX - 12.0f;
  const float ramX = chipsRight - wRam;
  const float fpsX = showFpsChip ? (ramX - chipGap - wFps) : ramX;
  const float chipY = cy - chipH * 0.5f;
  const float targetFps = app.config.fpsCap > 0 ? static_cast<float>(app.config.fpsCap) : 20.0f;
  const ImU32 fpsDot = app.fps >= targetFps - 4.0f ? theme::kGreen : theme::kWarn;
  const float chipsLeftX = showFpsChip ? fpsX : ramX;
  const bool showChips = chipsLeftX > tabX + tabW + 28.0f;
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
    if (showFpsChip) drawChip(fpsX, wFps, fpsText, fpsDot);
    drawChip(ramX, wRam, ramText, theme::WithAlpha(theme::kBlue, 220));
  }

  // Status line, clipped between the tab and the right-side controls.
  const float statusX = tabX + tabW + 12.0f;
  const float statusMaxX = (showChips ? chipsLeftX : fsX) - 14.0f;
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

namespace {

// BlueStacks 5 Settings page palette: flat navy backdrop, muted labels, blue accents.
constexpr ImU32 kNavyBg = IM_COL32(0x1E, 0x22, 0x35, 255);
constexpr ImU32 kNavyField = IM_COL32(0x1A, 0x1F, 0x35, 255);
constexpr ImU32 kNavyFieldHover = IM_COL32(0x23, 0x29, 0x46, 255);
constexpr ImU32 kNavyBorder = IM_COL32(0x3A, 0x45, 0x68, 255);
constexpr ImU32 kNavyLine = IM_COL32(0x2B, 0x33, 0x52, 255);
constexpr ImU32 kNavyText = IM_COL32(0xEC, 0xEF, 0xF7, 255);
constexpr ImU32 kNavyLabel = IM_COL32(0xD5, 0xDB, 0xEE, 255);
constexpr ImU32 kNavyDim = IM_COL32(0x9A, 0xA3, 0xBE, 255);
constexpr ImU32 kNavyFaint = IM_COL32(0x76, 0x80, 0xA2, 255);
constexpr ImU32 kNavyBlue = IM_COL32(0x2F, 0x8F, 0xFF, 255);
constexpr ImU32 kNavyTrackOff = IM_COL32(0x3A, 0x45, 0x68, 255);
constexpr ImU32 kNavyButton = IM_COL32(0x1F, 0x6F, 0xE0, 255);
constexpr ImU32 kNavyButtonHover = IM_COL32(0x2F, 0x80, 0xED, 255);
constexpr ImU32 kNavyButtonActive = IM_COL32(0x1A, 0x5F, 0xC4, 255);
constexpr ImU32 kNavyToggleOff = IM_COL32(0x2A, 0x30, 0x50, 255);

bool NavyDropdown(const char* id, ImVec2 pos, float w, float h, const char* current,
                  const char* const* items, int count, int* index) {
  ImGui::SetCursorScreenPos(pos);
  ImGui::PushID(id);
  const bool clicked = ImGui::InvisibleButton("##dd", ImVec2(w, h));
  const bool hov = ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), hov ? kNavyFieldHover : kNavyField, 4.0f);
  dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), hov ? kNavyBlue : kNavyBorder, 4.0f, 0, 1.0f);
  ImFont* f = theme::FontUi();
  ImVec2 ts = f->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, current);
  dl->AddText(f, 13.0f, ImVec2(pos.x + 12.0f, pos.y + (h - ts.y) * 0.5f), kNavyText, current);
  theme::DrawIcon(dl, theme::Icon::ChevronDown, ImVec2(pos.x + w - 16.0f, pos.y + h * 0.5f), 10.0f,
                  kNavyDim, 1.5f);
  if (clicked) ImGui::OpenPopup("##ddpop");
  bool changed = false;
  ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y + h + 4.0f));
  ImGui::SetNextWindowSize(ImVec2(w, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 4.0f);
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(kNavyField));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(kNavyBorder));
  ImGui::PushStyleColor(ImGuiCol_Header, theme::ToVec4(IM_COL32(0x2A, 0x35, 0x5A, 255)));
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, theme::ToVec4(IM_COL32(0x2F, 0x4A, 0x7A, 255)));
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, theme::ToVec4(IM_COL32(0x2F, 0x5F, 0xA8, 255)));
  ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kNavyText));
  if (ImGui::BeginPopup("##ddpop")) {
    for (int i = 0; i < count; ++i) {
      const bool sel = (i == *index);
      ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(sel ? kNavyBlue : kNavyText));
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

bool NavyToggle(const char* id, ImVec2 pos, bool* value) {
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
  const ImU32 track = on ? (hov ? IM_COL32(0x4A, 0xA2, 0xFF, 255) : kNavyBlue)
                         : (hov ? IM_COL32(0x36, 0x3E, 0x66, 255) : kNavyToggleOff);
  dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), track, h * 0.5f);
  const float kx = on ? (pos.x + w - 9.0f) : (pos.x + 9.0f);
  dl->AddCircleFilled(ImVec2(kx, pos.y + h * 0.5f), 6.5f,
                      on ? IM_COL32(255, 255, 255, 255) : IM_COL32(0xC2, 0xC9, 0xDE, 255), 20);
  return clicked;
}

}  // namespace

void DrawSettingsModal(App& app) {
  static int activeTab = 0;
  if (app.showSettings && !ImGui::IsPopupOpen("Settings##vx")) {
    app.draftConfig = app.config;
    activeTab = 0;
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
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(kNavyBg));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::ToVec4(kNavyBg));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(kNavyBorder));
  ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kNavyText));

  if (ImGui::BeginPopupModal("Settings##vx", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse)) {
    if (!app.showSettings) {
      // Esc (or the top bar) closed the page.
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    } else {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const ImVec2 wp = ImGui::GetWindowPos();
      const ImVec2 ws = ImGui::GetWindowSize();
      dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), kNavyBg);

      ImFont* fontTitle = theme::FontTitle();
      ImFont* fontBold = theme::FontBold();
      ImFont* fontUi = theme::FontUi();

      // Centered content column like the BlueStacks 5 settings page.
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
          dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 36.0f, by + 36.0f), theme::kRed, 6.0f);
        }
        theme::DrawIcon(dl, theme::Icon::Close, ImVec2(bx + 18.0f, by + 18.0f), 13.0f,
                        closeHovered ? IM_COL32(255, 255, 255, 255) : kNavyDim, 1.6f);
        if (closeClicked) {
          app.showSettings = false;
          ImGui::CloseCurrentPopup();
        }
      }

      // Heading.
      dl->AddText(fontTitle, 22.0f, ImVec2(contentX, contentTop), kNavyText, "Settings");

      // Left tab list: plain text, active white.
      static const char* kTabLabels[7] = {"Performance", "Display", "Graphics", "Preferences",
                                          "Device settings", "Advanced", "About"};
      const float tabsTop = contentTop + 52.0f;
      for (int i = 0; i < 7; ++i) {
        const float ty = tabsTop + i * 32.0f;
        ImGui::SetCursorScreenPos(ImVec2(contentX, ty));
        ImGui::PushID(710 + i);
        const bool clicked = ImGui::InvisibleButton("##tab", ImVec2(leftW - 20.0f, 28.0f));
        ImGui::PopID();
        const bool hov = ImGui::IsItemHovered();
        const bool sel = (activeTab == i);
        const ImU32 col = sel ? kNavyText : (hov ? kNavyLabel : kNavyDim);
        ImVec2 lsz = fontUi->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, kTabLabels[i]);
        dl->AddText(fontUi, 13.5f, ImVec2(contentX, ty + (28.0f - lsz.y) * 0.5f), col, kTabLabels[i]);
        if (clicked) activeTab = i;
      }

      AppConfig& d = app.draftConfig;
      const float labelW = 128.0f;
      const float fieldW = std::min(240.0f, paneW - labelW);
      const float rowH = 34.0f;
      const float paneTop = contentTop + 52.0f;

      auto RowLabel = [&](float y, const char* text) {
        ImVec2 ls = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, text);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + (rowH - ls.y) * 0.5f), kNavyDim, text);
      };

      auto InfoRow = [&](float& y, const char* label, const std::string& value, ImU32 valueCol) {
        ImVec2 ls = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, label);
        ImVec2 vs = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, value.c_str());
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + (rowH - ls.y) * 0.5f), kNavyDim, label);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX + paneW - vs.x, y + (rowH - vs.y) * 0.5f), valueCol,
                    value.c_str());
        dl->AddLine(ImVec2(paneX, y + rowH - 0.5f), ImVec2(paneX + paneW, y + rowH - 0.5f), kNavyLine,
                    1.0f);
        y += rowH + 4.0f;
      };

      auto ToggleRow = [&](float& y, const char* id, const char* label, bool* value) {
        ImVec2 ls = fontUi->CalcTextSizeA(13.0f, FLT_MAX, 0.0f, label);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y + (22.0f - ls.y) * 0.5f), kNavyLabel, label);
        NavyToggle(id, ImVec2(paneX + paneW - 36.0f, y + 2.0f), value);
        y += 34.0f;
      };

      if (activeTab == 0) {
        float y = paneTop;
        // CPU allocation dropdown.
        RowLabel(y, "CPU allocation");
        static const char* kCpuLabels[3] = {"Low (1 Core)", "Medium (2 Cores)", "High (4 Cores)"};
        static const int kCpuValues[3] = {1, 2, 4};
        int cpuIdx = 0;
        for (int i = 0; i < 3; ++i) {
          if (kCpuValues[i] == d.cores) cpuIdx = i;
        }
        if (NavyDropdown("cpu", ImVec2(paneX + labelW, y), fieldW, rowH, kCpuLabels[cpuIdx], kCpuLabels,
                         3, &cpuIdx)) {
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
        if (NavyDropdown("mem", ImVec2(paneX + labelW, y), fieldW, rowH, kMemLabels[memIdx], kMemLabels,
                         3, &memIdx)) {
          d.ramMb = kMemValues[memIdx];
        }
        y += 56.0f;

        // Frame rate slider (1..60, or up to 120 with high frame rate enabled).
        const int maxFps = d.highFrameRate ? 120 : 60;
        if (d.fpsCap < 1) d.fpsCap = 60;
        if (d.fpsCap > maxFps) d.fpsCap = maxFps;
        const std::string frLabel = FormatString("Frame rate : %d", d.fpsCap);
        dl->AddText(fontUi, 13.0f, ImVec2(paneX, y), kNavyDim, frLabel.c_str());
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
                          kNavyTrackOff, 1.5f);
        dl->AddRectFilled(ImVec2(paneX, trackY - 1.5f), ImVec2(knobX, trackY + 1.5f), kNavyBlue, 1.5f);
        dl->AddCircleFilled(ImVec2(knobX, trackY), (sliderHover || sliderActive) ? 8.0f : 7.0f,
                            kNavyBlue, 24);
        dl->AddText(fontUi, 11.0f, ImVec2(paneX, trackY + 14.0f), kNavyFaint, "1");
        const std::string curLabel = FormatString("%d", d.fpsCap);
        ImVec2 cus = fontUi->CalcTextSizeA(11.0f, FLT_MAX, 0.0f, curLabel.c_str());
        dl->AddText(fontUi, 11.0f, ImVec2(paneX + sliderW - cus.x, trackY + 14.0f), kNavyDim,
                    curLabel.c_str());
        y += 78.0f;

        // Recommended FPS helper text.
        dl->AddText(fontBold, 12.0f, ImVec2(paneX, y), kNavyDim, "Recommended FPS");
        y += 22.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kNavyFaint));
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
      } else if (activeTab == 1) {
        float y = paneTop;
        RowLabel(y, "Resolution");
        static const char* kResLabels[2] = {"960 x 540", "1280 x 720"};
        int resIdx = (d.width == 960 && d.height == 540) ? 0 : 1;
        if (NavyDropdown("res", ImVec2(paneX + labelW, y), fieldW, rowH, kResLabels[resIdx], kResLabels,
                         2, &resIdx)) {
          if (resIdx == 0) {
            d.width = 960;
            d.height = 540;
          } else {
            d.width = 1280;
            d.height = 720;
          }
        }
        y += 52.0f;
        InfoRow(y, "Target", FormatString("%d x %d landscape", d.width, d.height), kNavyText);
        InfoRow(y, "Graphics", "ANGLE / DirectX", kNavyText);
        InfoRow(y, "Writeback", "AVD config.ini + config.json", kNavyDim);
      } else if (activeTab == 2) {
        float y = paneTop;
        InfoRow(y, "Graphics", "ANGLE / DirectX", kNavyText);
        InfoRow(y, "hw.gpu.mode", app.config.gpuMode, kNavyBlue);
        InfoRow(y, "Target", FormatString("%d x %d landscape", d.width, d.height), kNavyText);
        InfoRow(y, "Writeback", "AVD config.ini + config.json", kNavyDim);
        InfoRow(y, "GPU translation", "OpenGL ES -> DirectX 11 (ANGLE)", kNavyDim);
      } else if (activeTab == 3) {
        const KeymapProfile& prof = app.km.Profile();
        float y = paneTop;
        InfoRow(y, "Profile", prof.name, kNavyText);
        InfoRow(y, "Mouse sensitivity", FormatString("%.2f", prof.mouseSensitivity), kNavyText);
        InfoRow(y, "D-pad radius", FormatString("%.3f (of height)", prof.dpadRadius), kNavyText);
        InfoRow(y, "Aim anchor / extents",
                FormatString("%.2f, %.2f  /  %.2f, %.2f", prof.aimAnchorX, prof.aimAnchorY,
                             prof.aimHalfWidth, prof.aimHalfHeight),
                kNavyText);
        InfoRow(y, "Controls bound", FormatString("%d", static_cast<int>(prof.controls.size())),
                kNavyText);
        y += 12.0f;
        ToggleRow(y, "roottouch", "Root touch injection (sendevent)", &d.rootTouchInjection);
        y += 6.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kNavyFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped("F1 opens the keymap overlay. Edit profiles\\%s.json for finer tuning.",
                           app.config.keymapProfile.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
      } else if (activeTab == 4) {
        const EmulatorHost::State st = app.emu.GetState();
        const char* stateText = "Stopped";
        ImU32 stateCol = kNavyDim;
        if (st == EmulatorHost::State::Running) {
          stateText = "Running";
          stateCol = theme::kGreen;
        } else if (st == EmulatorHost::State::Launching) {
          stateText = "Launching";
          stateCol = kNavyBlue;
        } else if (st == EmulatorHost::State::Booting) {
          stateText = "Booting";
          stateCol = kNavyBlue;
        } else if (st == EmulatorHost::State::Failed) {
          stateText = "Failed";
          stateCol = theme::kRed;
        }
        const std::string touchMode = app.injector.Mode();
        float y = paneTop;
        InfoRow(y, "Engine state", stateText, stateCol);
        InfoRow(y, "AVD name", app.config.avdName, kNavyText);
        InfoRow(y, "Android", "9 (AOSP) x86_64", kNavyText);
        InfoRow(y, "GPU mode", app.config.gpuMode, kNavyText);
        InfoRow(y, "Touch injection", touchMode.empty() ? "not started" : touchMode,
                touchMode.empty() ? kNavyFaint : kNavyText);
      } else if (activeTab == 5) {
        float y = paneTop;
        InfoRow(y, "Config", "config.json", kNavyText);
        InfoRow(y, "Keymaps", "profiles\\", kNavyText);
        InfoRow(y, "Engine", "engine\\", kNavyText);
        InfoRow(y, "AVD state", FormatString(".android\\avd\\%s.avd", app.config.avdName.c_str()),
                kNavyText);
        y += 12.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kNavyFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped(
            "Changes to CPU, memory, resolution and GPU are written to the AVD config.ini and apply "
            "on the next engine start. F11 toggles fullscreen, Esc exits fullscreen or closes "
            "Settings, F1 opens the keymap overlay.");
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
      } else {
        float y = paneTop;
        InfoRow(y, "Shell", "MSI App Player 5 / BlueStacks 5 style Android shell", kNavyText);
        InfoRow(y, "Version", "VEXORA 1.0", kNavyText);
        InfoRow(y, "Engine", "Android 9 (AOSP) x86_64", kNavyText);
        InfoRow(y, "Renderer", "DirectX 11 + Dear ImGui", kNavyText);
        InfoRow(y, "AVD", app.config.avdName, kNavyText);
        y += 12.0f;
        ImGui::SetCursorScreenPos(ImVec2(paneX, y));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::ToVec4(kNavyFaint));
        ImGui::PushTextWrapPos(paneX + paneW);
        ImGui::TextWrapped(
            "No cloud calls during play. Engine in engine\\, AVD state in .android\\avd\\%s.avd, "
            "settings in config.json, keymaps in profiles\\.",
            app.config.avdName.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
      }

      // Footer: info note left, blue Save changes right.
      const float footY = wp.y + ws.y - 66.0f;
      theme::DrawIcon(dl, theme::Icon::Info, ImVec2(contentX + 8.0f, footY + 17.0f), 14.0f, kNavyDim,
                      1.3f);
      ImVec2 ns =
          fontUi->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, "Some changes will apply on next launch");
      dl->AddText(fontUi, 12.0f, ImVec2(contentX + 24.0f, footY + 17.0f - ns.y * 0.5f), kNavyFaint,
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
      const ImU32 saveBg = saveActive ? kNavyButtonActive : (saveHover ? kNavyButtonHover : kNavyButton);
      dl->AddRectFilled(ImVec2(saveX, saveY), ImVec2(saveX + saveW, saveY + saveH), saveBg, 4.0f);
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
