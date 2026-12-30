// VEXORA Emulator - BlueStacks-style chrome: top bar, right sidebar, status bar,
// activity log drawer and settings modal.
#include "ui_panels.h"
#include "main_window.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vx::ui {

namespace {

const ImGuiWindowFlags kChromeFlags =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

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

}  // namespace

void DrawTopBar(App& app) {
  const Layout& l = app.layout;
  if (l.width < 64.0f) return;
  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(l.width, l.topBarH));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##topbar", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float W = l.width;
  const float H = l.topBarH;
  const float cy = H * 0.5f;

  dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), theme::kSidebar);
  dl->AddRectFilledMultiColor(ImVec2(0.0f, H - 2.0f), ImVec2(W, H), theme::kOrange, theme::kBlue,
                              theme::kBlue, theme::kOrange);

  // Brand block.
  theme::DrawLogo(dl, ImVec2(28.0f, cy), 28.0f);
  ImVec2 tSize = theme::FontTitle()->CalcTextSizeA(19.0f, FLT_MAX, 0.0f, "VEXORA");
  dl->AddText(theme::FontTitle(), 19.0f, ImVec2(50.0f, cy - tSize.y * 0.5f), theme::kText, "VEXORA");
  float x = 50.0f + tSize.x + 8.0f;
  ImVec2 eSize = theme::FontBold()->CalcTextSizeA(11.0f, FLT_MAX, 0.0f, "EMULATOR");
  dl->AddText(theme::FontBold(), 11.0f, ImVec2(x, cy - eSize.y * 0.5f + 1.0f), theme::kOrange, "EMULATOR");
  x += eSize.x + 16.0f;
  dl->AddLine(ImVec2(x, 12.0f), ImVec2(x, H - 12.0f), theme::kBorder, 1.0f);
  x += 16.0f;

  // AVD + engine state pills.
  const EmulatorHost::State st = app.emu.GetState();
  ImU32 dot = theme::kTextFaint;
  const char* stText = "STANDBY";
  if (st == EmulatorHost::State::Running) { dot = theme::kGreen; stText = "RUNNING"; }
  else if (st == EmulatorHost::State::Booting) { dot = theme::kOrange; stText = "BOOTING"; }
  else if (st == EmulatorHost::State::Launching) { dot = theme::kOrange; stText = "LAUNCHING"; }
  else if (st == EmulatorHost::State::Failed) { dot = theme::kRed; stText = "FAILED"; }

  ImFont* fBold = theme::FontBold();
  const float py = cy - 12.0f;
  const float btnW = 46.0f;
  const float btnsX = W - btnW * 3.0f;
  if (x < W - 320.0f) {
    x += theme::DrawPill(dl, ImVec2(x, py), app.config.avdName.c_str(), dot, theme::kText, fBold) + 8.0f;
    if (x < W - 270.0f) x += theme::DrawPill(dl, ImVec2(x, py), stText, 0, dot, fBold) + 8.0f;
  }

  // Live FPS / RAM pills, right-aligned before the window buttons.
  const std::string fpsText = FormatString("%.0f FPS", app.fps);
  const std::string ramText = FormatString("RAM %.0f MB", app.processRamMb);
  auto pillW = [&](const std::string& t) {
    return 10.0f + 11.0f + fBold->CalcTextSizeA(fBold->FontSize, FLT_MAX, 0.0f, t.c_str()).x + 10.0f;
  };
  const float wFps = pillW(fpsText);
  const float wRam = pillW(ramText);
  const float pillsRight = btnsX - 16.0f;
  const float px = pillsRight - wRam - 8.0f - wFps;
  if (px > x + 4.0f) {
    const float target = app.config.fpsCap > 0 ? static_cast<float>(app.config.fpsCap) : 20.0f;
    theme::DrawPill(dl, ImVec2(px, py), fpsText.c_str(),
                    app.fps >= target - 4.0f ? theme::kGreen : theme::kWarn, theme::kText, fBold);
    theme::DrawPill(dl, ImVec2(px + wFps + 8.0f, py), ramText.c_str(), theme::kBlue, theme::kText, fBold);
  }

  // Window buttons.
  auto winBtn = [&](int idx, theme::Icon icon, ImU32 hoverBg, ImU32 hoverIcon) -> bool {
    ImVec2 p(btnsX + idx * btnW, 0.0f);
    ImGui::SetCursorScreenPos(p);
    ImGui::PushID(500 + idx);
    bool clicked = ImGui::InvisibleButton("##wb", ImVec2(btnW, H));
    ImGui::PopID();
    bool hov = ImGui::IsItemHovered();
    if (hov) dl->AddRectFilled(p, ImVec2(p.x + btnW, H), hoverBg);
    theme::DrawIcon(dl, icon, ImVec2(p.x + btnW * 0.5f, cy), 15.0f, hov ? hoverIcon : theme::kTextDim, 1.5f);
    return clicked;
  };
  const bool maxed = IsMaximized(app.hwnd);
  if (winBtn(0, theme::Icon::Minimize, theme::kHover, theme::kText)) ShowWindow(app.hwnd, SW_MINIMIZE);
  if (winBtn(1, maxed ? theme::Icon::Restore : theme::Icon::Maximize, theme::kHover, theme::kText)) {
    ToggleMaximize(app.hwnd);
  }
  if (winBtn(2, theme::Icon::Close, theme::kRed, IM_COL32(255, 255, 255, 255))) {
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
  ImGui::PopStyleVar();
}

void DrawSidebar(App& app) {
  const Layout& l = app.layout;
  const float x = l.width - l.sideBarW;
  const float y = l.topBarH;
  const float w = l.sideBarW;
  const float h = l.canvasMax.y - l.topBarH;
  if (w < 16.0f || h < 60.0f) return;

  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 10.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
  ImGui::Begin("##sidebar", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), theme::kSidebar);
  dl->AddLine(ImVec2(x + 0.5f, y), ImVec2(x + 0.5f, y + h), theme::kBorder, 1.0f);

  const bool running = app.emu.IsRunning();
  const bool overlay = app.km.OverlayActive();

  if (theme::SidebarButton("##overlay", theme::Icon::Keymap, overlay, "Keymapping overlay (F1)")) {
    app.ToggleOverlay(!overlay);
  }
  if (theme::SidebarButton("##apk", theme::Icon::Apk, false, "Install APK (adb install -r)", running)) {
    app.InstallApkDialog();
  }
  if (theme::SidebarButton("##shot", theme::Icon::Camera, false, "Screenshot -> screenshots\\", running)) {
    app.TakeScreenshot();
  }
  // Divider.
  {
    ImVec2 p = ImGui::GetCursorScreenPos();
    dl->AddLine(ImVec2(p.x + 8.0f, p.y + 2.0f), ImVec2(p.x + 32.0f, p.y + 2.0f), theme::kBorder, 1.0f);
    ImGui::Dummy(ImVec2(40.0f, 5.0f));
  }
  if (theme::SidebarButton("##volup", theme::Icon::VolumeUp, false, "Volume Up (keyevent 24)", running)) {
    app.SendKey(24);
  }
  if (theme::SidebarButton("##voldown", theme::Icon::VolumeDown, false, "Volume Down (keyevent 25)", running)) {
    app.SendKey(25);
  }
  if (theme::SidebarButton("##rotate", theme::Icon::Rotate, false, "Rotate screen 90 deg", running)) {
    app.RotateScreen();
  }
  if (theme::SidebarButton("##shake", theme::Icon::Shake, false, "Shake device", running)) {
    app.ShakeDevice();
  }
  if (theme::SidebarButton("##logs", theme::Icon::Log, app.showLogs, "Activity log")) {
    app.showLogs = !app.showLogs;
  }
  if (theme::SidebarButton("##settings", theme::Icon::Gear, app.showSettings,
                           "Settings: RAM, CPU cores, resolution, FPS cap")) {
    app.draftConfig = app.config;
    app.showSettings = true;
  }

  // Bottom group: Android navigation.
  const float groupH = 3.0f * 40.0f + 2.0f * 6.0f;
  ImGui::SetCursorPos(ImVec2(6.0f, h - 12.0f - groupH - 10.0f));
  if (theme::SidebarButton("##back", theme::Icon::Back, false, "Back (keyevent 4)", running)) app.SendKey(4);
  if (theme::SidebarButton("##home", theme::Icon::Home, false, "Home (keyevent 3)", running)) app.SendKey(3);
  if (theme::SidebarButton("##recents", theme::Icon::Recents, false, "Recent apps (keyevent 187)", running)) {
    app.SendKey(187);
  }

  ImGui::End();
  ImGui::PopStyleVar(2);
}

void DrawStatusBar(App& app) {
  const Layout& l = app.layout;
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
  const float fs = 12.5f;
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

  dl->AddRectFilled(ImVec2(p0.x + 2.0f, p0.y + 6.0f), ImVec2(p1.x + 2.0f, p1.y + 6.0f), IM_COL32(0, 0, 0, 90), 12.0f);
  dl->AddRectFilled(p0, p1, theme::WithAlpha(theme::kPanel, 248), 12.0f);
  dl->AddRect(p0, p1, theme::kBorder, 12.0f, 0, 1.0f);

  dl->AddText(theme::FontBold(), 13.0f, ImVec2(p0.x + 16.0f, p0.y + 10.0f), theme::kText, "ACTIVITY LOG");
  dl->AddLine(ImVec2(p0.x + 12.0f, p0.y + 34.0f), ImVec2(p1.x - 12.0f, p0.y + 34.0f), theme::kBorder, 1.0f);

  ImGui::SetCursorScreenPos(ImVec2(p1.x - 36.0f, p0.y + 6.0f));
  ImGui::PushID(900);
  bool closeClicked = ImGui::InvisibleButton("##logclose", ImVec2(26.0f, 24.0f));
  ImGui::PopID();
  bool closeHovered = ImGui::IsItemHovered();
  if (closeHovered) dl->AddRectFilled(ImVec2(p1.x - 36.0f, p0.y + 6.0f), ImVec2(p1.x - 10.0f, p0.y + 30.0f), theme::kHover, 5.0f);
  theme::DrawIcon(dl, theme::Icon::Close, ImVec2(p1.x - 23.0f, p0.y + 18.0f), 11.0f, closeHovered ? theme::kText : theme::kTextDim, 1.4f);
  if (closeClicked) app.showLogs = false;

  ImFont* fm = theme::FontMono();
  const float fs = 12.5f;
  const float lh = 17.0f;
  const int maxLines = static_cast<int>((panelH - 46.0f) / lh);
  const int total = static_cast<int>(app.logs.size());
  const int first = std::max(0, total - maxLines);
  const float maxTextW = panelW - 32.0f;
  const size_t maxChars = static_cast<size_t>(std::max(24.0f, maxTextW / (fs * 0.56f)));

  dl->PushClipRect(ImVec2(p0.x + 14.0f, p0.y + 38.0f), ImVec2(p1.x - 10.0f, p1.y - 6.0f), true);
  float ty = p0.y + 40.0f;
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
  static bool s_openRequested = false;
  (void)s_openRequested;
  if (app.showSettings && !ImGui::IsPopupOpen("Settings##vx")) {
    app.draftConfig = app.config;
    ImGui::OpenPopup("Settings##vx");
  }
  ImVec2 center(app.layout.width * 0.5f, app.layout.height * 0.5f);
  ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(620.0f, 0.0f), ImGuiCond_Appearing);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 8.0f));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::ToVec4(theme::kPanel));
  ImGui::PushStyleColor(ImGuiCol_Border, theme::ToVec4(theme::kBorder));

  if (ImGui::BeginPopupModal("Settings##vx", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos();
    ImVec2 ws = ImGui::GetWindowSize();

    // Header band.
    dl->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + 62.0f), theme::kSidebar);
    dl->AddRectFilledMultiColor(ImVec2(wp.x, wp.y + 60.0f), ImVec2(wp.x + ws.x, wp.y + 62.0f),
                                theme::kOrange, theme::kBlue, theme::kBlue, theme::kOrange);
    dl->AddRectFilled(ImVec2(wp.x + 20.0f, wp.y + 18.0f), ImVec2(wp.x + 24.0f, wp.y + 42.0f), theme::kOrange, 2.0f);
    dl->AddText(theme::FontTitle(), 19.0f, ImVec2(wp.x + 36.0f, wp.y + 13.0f), theme::kText,
                "EMULATOR SETTINGS");
    dl->AddText(theme::FontUi(), 13.0f, ImVec2(wp.x + 36.0f, wp.y + 37.0f), theme::kTextDim,
                "Vexora_VM  -  written to the AVD config.ini and applied on the next engine start");

    ImGui::SetCursorScreenPos(ImVec2(wp.x + ws.x - 46.0f, wp.y + 15.0f));
    ImGui::PushID(700);
    bool closeClicked = ImGui::InvisibleButton("##setclose", ImVec2(32.0f, 32.0f));
    ImGui::PopID();
    bool closeHovered = ImGui::IsItemHovered();
    if (closeHovered) dl->AddRectFilled(ImVec2(wp.x + ws.x - 46.0f, wp.y + 15.0f), ImVec2(wp.x + ws.x - 14.0f, wp.y + 47.0f), theme::kHover, 6.0f);
    theme::DrawIcon(dl, theme::Icon::Close, ImVec2(wp.x + ws.x - 30.0f, wp.y + 31.0f), 14.0f,
                    closeHovered ? theme::kText : theme::kTextDim, 1.6f);
    if (closeClicked) {
      app.showSettings = false;
      ImGui::CloseCurrentPopup();
    }

    AppConfig& d = app.draftConfig;
    ImGui::SetCursorPos(ImVec2(0.0f, 78.0f));
    ImGui::Indent(26.0f);

    SectionTitle("MEMORY", "guest RAM (MB) - the biggest lever on a 3-4 GB host");
    if (ChoiceChip("1 GB", d.ramMb == 1024)) d.ramMb = 1024;
    ImGui::SameLine();
    if (ChoiceChip("1.5 GB", d.ramMb == 1536)) d.ramMb = 1536;
    ImGui::SameLine();
    if (ChoiceChip("2 GB", d.ramMb == 2048)) d.ramMb = 2048;
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    SectionTitle("CPU CORES", "virtual cores handed to QEMU");
    if (ChoiceChip("1 core", d.cores == 1)) d.cores = 1;
    ImGui::SameLine();
    if (ChoiceChip("2 cores", d.cores == 2)) d.cores = 2;
    ImGui::SameLine();
    if (ChoiceChip("4 cores", d.cores == 4)) d.cores = 4;
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    SectionTitle("RESOLUTION", "guest display size in landscape");
    if (ChoiceChip("960 x 540", d.width == 960 && d.height == 540)) { d.width = 960; d.height = 540; }
    ImGui::SameLine();
    if (ChoiceChip("1280 x 720", d.width == 1280 && d.height == 720)) { d.width = 1280; d.height = 720; }
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    SectionTitle("FPS CAP", "frame pacing of the VEXORA shell render loop");
    if (ChoiceChip("30", d.fpsCap == 30)) d.fpsCap = 30;
    ImGui::SameLine();
    if (ChoiceChip("60", d.fpsCap == 60)) d.fpsCap = 60;
    ImGui::SameLine();
    if (ChoiceChip("120", d.fpsCap == 120)) d.fpsCap = 120;
    ImGui::SameLine();
    if (ChoiceChip("Uncapped", d.fpsCap == 0)) d.fpsCap = 0;
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    SectionTitle("VIEWPORT CROP", "clip emulator chrome (px): right / top");
    ImGui::SetNextItemWidth(110.0f);
    ImGui::InputInt("##cropr", &d.viewportCropRight, 1, 8);
    if (d.viewportCropRight < 0) d.viewportCropRight = 0;
    if (d.viewportCropRight > 400) d.viewportCropRight = 400;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.0f);
    ImGui::InputInt("##cropt", &d.viewportCropTop, 1, 8);
    if (d.viewportCropTop < 0) d.viewportCropTop = 0;
    if (d.viewportCropTop > 400) d.viewportCropTop = 400;
    ImGui::SameLine();
    ImGui::Checkbox("Root touch injection (sendevent)", &d.rootTouchInjection);
    ImGui::Dummy(ImVec2(0.0f, 4.0f));

    ImGui::Unindent(26.0f);
    ImGui::Separator();
    ImGui::SetCursorPosX(26.0f);
    ImGui::Dummy(ImVec2(0.0f, 2.0f));
    ImGui::SetCursorPosX(26.0f);
    if (theme::GhostButton("CANCEL", ImVec2(108.0f, 38.0f))) {
      app.showSettings = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (theme::GhostButton("SAVE", ImVec2(112.0f, 38.0f))) {
      app.ApplySettings(false);
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (theme::AccentButton("SAVE & RESTART ENGINE", ImVec2(238.0f, 38.0f), theme::kOrange)) {
      app.ApplySettings(true);
      ImGui::CloseCurrentPopup();
    }
    ImGui::Dummy(ImVec2(0.0f, 10.0f));

    ImGui::EndPopup();
  }

  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(2);
}

}  // namespace vx::ui
