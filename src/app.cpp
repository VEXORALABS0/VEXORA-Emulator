// VEXORA Emulator - application core: state, actions, frame composition.
#include "app.h"
#include "bs_actions.h"
#include "guest_ui.h"
#include "main_window.h"
#include "ui_panels.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <commdlg.h>
#include <cstdio>
#include <fstream>
#include <psapi.h>
#include <shellapi.h>

namespace vx {

namespace {

const ImGuiWindowFlags kChromeFlags =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

std::string ClipText(const std::string& s, size_t maxLen) {
  if (s.size() <= maxLen) return s;
  if (maxLen < 4) return s.substr(0, maxLen);
  return s.substr(0, maxLen - 3) + "...";
}

std::string ParentDir(const std::string& path) {
  size_t pos = path.find_last_of("\\/");
  if (pos == std::string::npos || pos == 0) return {};
  return path.substr(0, pos);
}

ImU32 ToastAccent(int kind) {
  switch (kind) {
    case 1: return theme::kGreen;
    case 2: return theme::kWarn;
    case 3: return theme::kRed;
    default: return theme::kBlue;
  }
}

bool IsLauncherPackage(const std::string& pkg) {
  return pkg.empty() || pkg == "com.vexora.home" || pkg.rfind("com.android.launcher", 0) == 0;
}

// Nice label for the top bar app tabs; falls back to the package's last segment.
std::string AppLabelForPackage(const std::string& pkg) {
  static const struct {
    const char* pkg;
    const char* label;
  } kNice[] = {
      {"com.android.settings", "Settings"},   {"com.android.chrome", "Chrome"},
      {"com.android.deskclock", "Clock"},     {"com.android.calculator2", "Calculator"},
      {"com.android.calendar", "Calendar"},   {"com.android.gallery3d", "Gallery"},
      {"com.android.music", "Music"},         {"com.android.messaging", "Messages"},
      {"com.android.browser", "Browser"},     {"com.android.camera2", "Camera"},
      {"com.android.camera", "Camera"},       {"com.android.contacts", "Contacts"},
      {"com.android.dialer", "Phone"},        {"com.android.vending", "Play Store"},
      {"com.android.email", "Email"},         {"com.android.soundrecorder", "Recorder"},
      {"com.android.providers.downloads.ui", "Downloads"},
  };
  for (const auto& n : kNice) {
    if (pkg == n.pkg) return n.label;
  }
  size_t dot = pkg.find_last_of('.');
  std::string tail = (dot == std::string::npos) ? pkg : pkg.substr(dot + 1);
  if (tail.empty()) return pkg;
  tail[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(tail[0])));
  for (auto& ch : tail) {
    if (ch == '_') ch = ' ';
  }
  return tail;
}

void DrawStandby(App& app, ImVec2 v0, ImVec2 v1) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float vw = v1.x - v0.x;
  const float vh = v1.y - v0.y;
  if (vw < 300.0f || vh < 200.0f) return;
  const float cw = std::min(vw - 28.0f, 660.0f);
  const float ch = std::min(vh - 28.0f, 366.0f);
  const float cx = (v0.x + v1.x) * 0.5f;
  const float cy = (v0.y + v1.y) * 0.5f;
  ImVec2 p0(cx - cw * 0.5f, cy - ch * 0.5f);
  ImVec2 p1(cx + cw * 0.5f, cy + ch * 0.5f);

  // Soft drop shadow + graphite card.
  dl->AddRectFilled(ImVec2(p0.x + 3.0f, p0.y + 10.0f), ImVec2(p1.x + 3.0f, p1.y + 10.0f),
                    IM_COL32(0, 0, 0, 120), 18.0f);
  dl->AddRectFilled(p0, p1, theme::kPanel, 18.0f);
  dl->AddRect(p0, p1, theme::kBorder, 18.0f, 0, 1.0f);

  // Red top hairline: fades from the edges into VEXORA red at the center.
  {
    const float mid = (p0.x + p1.x) * 0.5f;
    const ImU32 clear = theme::WithAlpha(theme::kOrange, 0);
    dl->AddRectFilledMultiColor(ImVec2(p0.x + 30.0f, p0.y), ImVec2(mid, p0.y + 3.0f),
                                clear, theme::kOrange, theme::kOrange, clear);
    dl->AddRectFilledMultiColor(ImVec2(mid, p0.y), ImVec2(p1.x - 30.0f, p0.y + 3.0f),
                                theme::kOrange, clear, clear, theme::kOrange);
  }

  ImFont* fontUi = theme::FontUi();
  ImFont* fontBold = theme::FontBold();
  ImFont* fontTitle = theme::FontTitle();
  ImFont* fontMono = theme::FontMono();

  const float left = p0.x + 34.0f;
  const float right = p1.x - 34.0f;

  // Header: real VEXORA emblem (white, tinted), wordmark, red EMULATOR tag.
  const float headCy = p0.y + 58.0f;
  dl->AddCircleFilled(ImVec2(left + 34.0f, headCy), 40.0f, theme::WithAlpha(theme::kOrange, 16), 40);
  theme::DrawLogo(dl, ImVec2(left + 34.0f, headCy), 68.0f, theme::kText);
  ImVec2 wm = fontTitle->CalcTextSizeA(29.0f, FLT_MAX, 0.0f, "VEXORA");
  const float wmX = left + 84.0f;
  const float wmY = p0.y + 24.0f;
  dl->AddText(fontTitle, 29.0f, ImVec2(wmX, wmY), theme::kText, "VEXORA");
  // Red "EMULATOR" tag chip trailing the wordmark.
  {
    const char* tag = "EMULATOR";
    ImVec2 ts = fontBold->CalcTextSizeA(10.5f, FLT_MAX, 0.0f, tag);
    const float tagW = ts.x + 14.0f;
    const float tagH = 19.0f;
    const float tagX = wmX + wm.x + 9.0f;
    const float tagY = wmY + wm.y * 0.5f - tagH * 0.5f + 1.0f;
    dl->AddRectFilled(ImVec2(tagX, tagY), ImVec2(tagX + tagW, tagY + tagH), theme::kOrange, 4.0f);
    dl->AddText(fontBold, 10.5f,
                ImVec2(tagX + (tagW - ts.x) * 0.5f, tagY + (tagH - ts.y) * 0.5f),
                IM_COL32(255, 255, 255, 255), tag);
  }
  dl->AddText(fontUi, 13.5f, ImVec2(wmX + 1.0f, p0.y + 62.0f), theme::kTextDim,
              "Android 9 x86_64 emulator");

  // Divider.
  dl->AddLine(ImVec2(left, p0.y + 104.0f), ImVec2(right, p0.y + 104.0f),
              theme::WithAlpha(theme::kBorder, 200), 1.0f);

  // Instance info strip.
  const float stripY = p0.y + 118.0f;
  dl->AddRectFilled(ImVec2(left, stripY), ImVec2(right, stripY + 32.0f), theme::kPanelAlt, 8.0f);
  dl->AddRect(ImVec2(left, stripY), ImVec2(right, stripY + 32.0f),
              theme::WithAlpha(theme::kBorder, 170), 8.0f, 0, 1.0f);
  std::string sub = app.config.avdName + "   |   " +
                    std::to_string(app.config.width) + "x" + std::to_string(app.config.height) +
                    "   |   " + std::to_string(app.config.ramMb) + " MB RAM   |   " +
                    std::to_string(app.config.cores) + " cores   |   " +
                    std::to_string(app.config.fpsCap) + " FPS   |   quick boot " +
                    (app.config.quickBoot ? "on" : "off");
  {
    const float fs = 12.5f;
    ImVec2 ts = fontUi->CalcTextSizeA(fs, FLT_MAX, 0.0f, sub.c_str());
    const float maxW = (right - left) - 24.0f;
    if (ts.x > maxW) {
      // Drop trailing quick boot note first when the strip is narrow.
      sub = ClipText(sub, static_cast<size_t>(std::max(12.0f, maxW / (fs * 0.55f))));
      ts = fontUi->CalcTextSizeA(fs, FLT_MAX, 0.0f, sub.c_str());
    }
    dl->AddText(fontUi, fs, ImVec2(left + 14.0f, stripY + (32.0f - ts.y) * 0.5f), theme::kTextDim,
                sub.c_str());
  }

  const float bodyY = stripY + 48.0f;
  const EmulatorHost::State st = app.emu.GetState();
  if (app.enginePresent) {
    ImGui::SetCursorScreenPos(ImVec2(left, bodyY));
    if (theme::AccentButton("  START ENGINE", ImVec2(right - left, 46.0f), theme::kOrange)) {
      app.LaunchEngine();
    }
    const char* l1 = "WASD d-pad  |  Right-Click aim  |  LMB fire  |  Space / Shift / R / 1-4 / Tab taps";
    const char* l2 = "F1 keymap editor  |  F11 fullscreen  |  drag & drop .apk to install";
    dl->AddText(fontUi, 13.0f, ImVec2(left, bodyY + 64.0f), theme::kTextDim, l1);
    dl->AddText(fontUi, 12.5f, ImVec2(left, bodyY + 85.0f), theme::kTextFaint, l2);
    if (st == EmulatorHost::State::Failed && !app.emu.LastError().empty()) {
      const std::string errLine = ClipText("last error: " + app.emu.LastError(), 96);
      dl->AddText(fontUi, 12.5f, ImVec2(left, bodyY + 108.0f), theme::kRed, errLine.c_str());
    }
    // Latest real activity line (whatever the engine last logged).
    if (!app.logs.empty()) {
      const std::string last = ClipText(app.logs.back(), 92);
      ImVec2 ls = fontMono->CalcTextSizeA(11.5f, FLT_MAX, 0.0f, last.c_str());
      dl->AddText(fontMono, 11.5f, ImVec2(left, p1.y - 26.0f - ls.y * 0.5f),
                  theme::kTextFaint, last.c_str());
    }
  } else {
    dl->AddText(fontBold, 15.5f, ImVec2(left, bodyY), theme::kWarn,
                "Android engine not installed");
    dl->AddText(fontUi, 13.0f, ImVec2(left, bodyY + 28.0f), theme::kTextDim,
                "Run  setup_engine.ps1  (PowerShell) once. It downloads the Android SDK");
    dl->AddText(fontUi, 13.0f, ImVec2(left, bodyY + 48.0f), theme::kTextDim,
                "command-line tools, platform-tools, the AOSP engine, the Android 9 image,");
    dl->AddText(fontUi, 13.0f, ImVec2(left, bodyY + 68.0f), theme::kTextDim,
                "creates the Vexora_VM AVD and fetches Dear ImGui.");
    ImGui::SetCursorScreenPos(ImVec2(left, bodyY + 102.0f));
    if (theme::GhostButton("RE-CHECK ENGINE", ImVec2(200.0f, 38.0f))) app.RecheckEngine();
  }
}

void DrawLaunching(App& app, ImVec2 v0, ImVec2 v1) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float cx = (v0.x + v1.x) * 0.5f;
  const float cy = (v0.y + v1.y) * 0.5f;
  const float vh = v1.y - v0.y;
  const float t = static_cast<float>(ImGui::GetTime());
  ImFont* fontTitle = theme::FontTitle();
  ImFont* fontBold = theme::FontBold();
  ImFont* fontUi = theme::FontUi();
  ImFont* fontMono = theme::FontMono();

  // VEXORA emblem with a soft red halo.
  const float logoY = cy - std::min(112.0f, vh * 0.22f);
  dl->AddCircleFilled(ImVec2(cx, logoY), 62.0f, theme::WithAlpha(theme::kOrange, 18), 48);
  dl->AddCircle(ImVec2(cx, logoY), 62.0f, theme::WithAlpha(theme::kOrange, 60), 48, 1.5f);
  theme::DrawLogo(dl, ImVec2(cx, logoY), 92.0f, theme::kText);

  // Wordmark + red EMULATOR tag.
  ImVec2 wm = fontTitle->CalcTextSizeA(21.0f, FLT_MAX, 0.0f, "VEXORA");
  ImVec2 tg = fontBold->CalcTextSizeA(10.0f, FLT_MAX, 0.0f, "EMULATOR");
  const float wmY = logoY + 74.0f;
  const float totalW = wm.x + 8.0f + tg.x + 10.0f;
  const float wmX = cx - totalW * 0.5f;
  dl->AddText(fontTitle, 21.0f, ImVec2(wmX, wmY), theme::kText, "VEXORA");
  dl->AddText(fontBold, 10.0f, ImVec2(wmX + wm.x + 10.0f, wmY + wm.y - tg.y - 2.0f),
              theme::kOrange, "EMULATOR");

  // Title: real AVD name being started.
  const std::string title = "Starting " + app.config.avdName;
  ImVec2 ts = fontBold->CalcTextSizeA(18.0f, FLT_MAX, 0.0f, title.c_str());
  dl->AddText(fontBold, 18.0f, ImVec2(cx - ts.x * 0.5f, wmY + 34.0f), theme::kText, title.c_str());

  // Spinner + live status line (real engine stage / stage log text).
  const float spinY = wmY + 86.0f;
  dl->AddCircle(ImVec2(cx, spinY), 13.0f, theme::WithAlpha(theme::kBorder, 180), 32, 3.0f);
  dl->PathArcTo(ImVec2(cx, spinY), 13.0f, t * 4.2f, t * 4.2f + 3.4f, 24);
  dl->PathStroke(theme::kOrange, 0, 3.0f);

  const std::string status = ClipText(app.statusLine, 72);
  ImVec2 ss = fontUi->CalcTextSizeA(13.5f, FLT_MAX, 0.0f, status.c_str());
  dl->AddText(fontUi, 13.5f, ImVec2(cx - ss.x * 0.5f, spinY + 24.0f), theme::kTextDim,
              status.c_str());

  // Last real log lines (never fabricated progress).
  const float logTop = spinY + 52.0f;
  const float logBottom = cy + 120.0f;
  const int maxLines = std::max(0, static_cast<int>((logBottom - logTop) / 17.0f));
  const int show = std::min<int>(maxLines, 4);
  const int total = static_cast<int>(app.logs.size());
  const int first = std::max(0, total - show);
  dl->PushClipRect(ImVec2(v0.x + 20.0f, logTop - 2.0f), ImVec2(v1.x - 20.0f, logBottom), true);
  float ly = logTop;
  for (int i = first; i < total; ++i) {
    const std::string line = ClipText(app.logs[static_cast<size_t>(i)], 92);
    ImVec2 ls = fontMono->CalcTextSizeA(12.0f, FLT_MAX, 0.0f, line.c_str());
    const bool newest = (i == total - 1);
    dl->AddText(fontMono, 12.0f, ImVec2(cx - ls.x * 0.5f, ly), newest ? theme::kTextDim : theme::kTextFaint,
                line.c_str());
    ly += 17.0f;
  }
  dl->PopClipRect();

  ImGui::SetCursorScreenPos(ImVec2(cx - 60.0f, std::min(logBottom + 10.0f, v1.y - 44.0f)));
  if (theme::GhostButton("STOP", ImVec2(120.0f, 34.0f))) app.StopEngine();
}

}  // namespace

App::App() = default;

bool App::Init(HWND window, HINSTANCE inst) {
  hwnd = window;
  instance = inst;
  exeDir = ExeDir();
  configPath = JoinPath(exeDir, "config.json");
  profilesDir = JoinPath(exeDir, "profiles");
  screenshotsDir = JoinPath(exeDir, "screenshots");
  EnsureDir(profilesDir);
  EnsureDir(screenshotsDir);
  EnsureDir(JoinPath(exeDir, "logs"));

  config = AppConfig::Defaults();
  AppConfig::Load(configPath, config);
  if (!config.highFrameRate && config.fpsCap > 60) config.fpsCap = 60;
  if (config.fpsCap < 1) config.fpsCap = 60;
  if (config.fpsCap > 120) config.fpsCap = 120;
  draftConfig = config;

  std::string profilePath = JoinPath(profilesDir, config.keymapProfile + ".json");
  if (!KeymapProfile::Load(profilePath, profile, nullptr)) {
    profile = KeymapProfile::Default();
    profile.name = config.keymapProfile;
    profile.Save(profilePath);
  }

  ResolveEnginePaths();

  theme::LoadFonts(1.0f);
  theme::LoadAssets();  // DX11 ImGui backend is already up; falls back to vector if not.

  km.SetProfile(profile);
  km.SetInjector(&injector);
  km.Init(hwnd);
  km.SetOverlayToggleCallback([this](bool on) {
    overlayDirty = false;
    dragControl = -1;
    Log(on ? "keymap overlay opened - drag controls, F1 to close"
           : "keymap overlay closed");
  });
  km.SetEnabled(false);

  if (!adbPath.empty() && FileExists(adbPath)) {
    adb.Start(adbPath, "emulator-5554", [this](const std::string& line) { Log(line); });
    adb.Enqueue({"start-server"}, [this](int code, const std::string&) {
      Log(code == 0 ? "adb server ready" : "adb start-server failed");
    });
  }
  emu.Init(hwnd, engineDir, emulatorPath, &adb, [this](const std::string& line) { Log(line); });
  guest::Init(&adb, exeDir);
  bs::Init(&adb, [this](const std::string& line) { Log(line); },
           [this](const std::string& text, int kind) { PostToast(text, kind); }, exeDir, engineDir,
           emulatorPath, config.avdName);

  Log("VEXORA Emulator started");
  Log(theme::LogoReady() ? "brand: VEXORA emblem texture loaded"
                         : "brand: VEXORA emblem vector fallback active");
  Log("exe dir: " + exeDir);
  Log(enginePresent ? ("engine: " + engineDir) : std::string("engine not found - run setup_engine.ps1"));
  statusLine = enginePresent ? ("engine standby - " + config.avdName) : "engine not installed";
  return true;
}

void App::ResolveEnginePaths() {
  auto tryBase = [](const std::string& base) -> std::string {
    if (base.empty()) return {};
    std::string e = JoinPath(base, "engine");
    if (DirExists(e)) return e;
    return {};
  };
  std::string found = tryBase(exeDir);
  std::string parent = ParentDir(exeDir);
  if (found.empty()) found = tryBase(parent);
  if (found.empty()) found = tryBase(ParentDir(parent));
  if (found.empty()) {
    wchar_t cwd[MAX_PATH] = {0};
    if (GetCurrentDirectoryW(MAX_PATH, cwd)) found = tryBase(Narrow(cwd));
  }
  if (!found.empty()) engineDir = found;
  adbPath = engineDir.empty() ? std::string() : JoinPath(engineDir, "platform-tools\\adb.exe");
  emulatorPath = engineDir.empty() ? std::string() : JoinPath(engineDir, "emulator\\emulator.exe");
  if (!adbPath.empty() && !FileExists(adbPath)) adbPath.clear();
  enginePresent = !adbPath.empty() && FileExists(emulatorPath);
}

void App::RecheckEngine() {
  ResolveEnginePaths();
  if (!enginePresent) {
    PostToast("Engine still missing - run setup_engine.ps1", 3);
    return;
  }
  Log("engine found: " + engineDir);
  if (!adb.Configured()) {
    adb.Start(adbPath, "emulator-5554", [this](const std::string& line) { Log(line); });
    adb.Enqueue({"start-server"}, [this](int code, const std::string&) {
      Log(code == 0 ? "adb server ready" : "adb start-server failed");
    });
  }
  emu.Init(hwnd, engineDir, emulatorPath, &adb, [this](const std::string& line) { Log(line); });
  bs::Init(&adb, [this](const std::string& line) { Log(line); },
           [this](const std::string& text, int kind) { PostToast(text, kind); }, exeDir, engineDir,
           emulatorPath, config.avdName);
  statusLine = "engine standby - " + config.avdName;
  PostToast("Engine found", 1);
}

void App::Shutdown() {
  km.SetEnabled(false);
  km.Shutdown();
  guest::Invalidate();
  emu.Stop();
  adb.Stop();
  injector.Stop();
  config.Save(configPath);
  Log("VEXORA Emulator exiting");
}

void App::Log(const std::string& line) {
  std::lock_guard<std::mutex> lock(queueMutex_);
  pendingLogs_.push_back(line);
  if (!exeDir.empty()) {
    std::ofstream f(JoinPath(exeDir, "logs\\vexora.log"), std::ios::app);
    if (f) f << "[" << TimestampForFile() << "] " << line << "\n";
  }
}

void App::PostToast(const std::string& text, int kind) {
  std::lock_guard<std::mutex> lock(queueMutex_);
  Toast t;
  t.text = text;
  t.kind = kind;
  t.expireAt = NowMs() + 3200;
  pendingToasts_.push_back(t);
}

void App::PostJob(std::function<void()> job) {
  if (!job) return;
  std::lock_guard<std::mutex> lock(queueMutex_);
  pendingJobs_.push_back(std::move(job));
}

void App::ComputeLayout() {
  ImVec2 ds = ImGui::GetIO().DisplaySize;
  layout.width = ds.x;
  layout.height = ds.y;
  if (fullscreen) {
    layout.topBarH = 0.0f;
    layout.sideBarW = 0.0f;
    layout.statusBarH = 0.0f;
  } else {
    layout.topBarH = 34.0f;
    layout.sideBarW = railCollapsed ? 0.0f : 52.0f;
    layout.statusBarH = 0.0f;
  }
  layout.canvasMin = ImVec2(0.0f, layout.topBarH);
  layout.canvasMax = ImVec2(ds.x - layout.sideBarW, ds.y - layout.statusBarH);
  const float cw = layout.canvasMax.x - layout.canvasMin.x;
  const float ch = layout.canvasMax.y - layout.canvasMin.y;
  layout.viewportValid = false;
  if (cw < 80.0f || ch < 80.0f || config.width < 16 || config.height < 16) return;

  const float aspect = static_cast<float>(config.width) / static_cast<float>(config.height);
  const float margin = fullscreen ? 0.0f : 12.0f;
  const float maxW = cw - margin * 2.0f;
  const float maxH = ch - margin * 2.0f;
  if (maxW < 80.0f || maxH < 80.0f) return;
  float w = maxW;
  float h = w / aspect;
  if (h > maxH) {
    h = maxH;
    w = h * aspect;
  }
  const float x0 = layout.canvasMin.x + (cw - w) * 0.5f;
  const float y0 = layout.canvasMin.y + (ch - h) * 0.5f;
  layout.viewportMin = ImVec2(x0, y0);
  layout.viewportMax = ImVec2(x0 + w, y0 + h);
  layout.viewportPx.left = static_cast<LONG>(std::lround(x0));
  layout.viewportPx.top = static_cast<LONG>(std::lround(y0));
  layout.viewportPx.right = static_cast<LONG>(std::lround(x0 + w));
  layout.viewportPx.bottom = static_cast<LONG>(std::lround(y0 + h));
  layout.viewportValid = true;
}

void App::UpdateMetrics(float dt) {
  fpsAccum_ += dt;
  fpsFrames_ += 1;
  metricTimer_ += dt;
  if (metricTimer_ >= 0.5f && fpsAccum_ > 0.0f) {
    fps = static_cast<float>(fpsFrames_) / fpsAccum_;
    frameMs = fpsAccum_ * 1000.0f / static_cast<float>(fpsFrames_);
    fpsAccum_ = 0.0f;
    fpsFrames_ = 0;
    metricTimer_ = 0.0f;
  }
  ramTimer_ += dt;
  if (ramTimer_ >= 1.0f) {
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
      processRamMb = static_cast<float>(pmc.WorkingSetSize) / (1024.0f * 1024.0f);
    }
    ramTimer_ = 0.0f;
  }
}

void App::DrainQueues() {
  std::vector<std::string> logsIn;
  std::vector<Toast> toastsIn;
  std::vector<std::function<void()>> jobsIn;
  {
    std::lock_guard<std::mutex> lock(queueMutex_);
    logsIn.swap(pendingLogs_);
    toastsIn.swap(pendingToasts_);
    jobsIn.swap(pendingJobs_);
  }
  for (auto& job : jobsIn) {
    if (job) job();
  }
  for (auto& line : logsIn) {
    logs.push_back(line);
    if (logs.size() > 500) logs.erase(logs.begin(), logs.begin() + static_cast<long>(logs.size() - 500));
    statusLine = ClipText(line, 116);
  }
  for (auto& t : toastsIn) {
    t.expireAt = NowMs() + 3400;
    toasts.push_back(t);
    statusLine = ClipText(t.text, 116);
  }
  while (toasts.size() > 6) toasts.erase(toasts.begin());
}

void App::StartInputBridge() {
  bool expected = false;
  if (!inputBridgeStarting.compare_exchange_strong(expected, true)) return;
  if (injector.Ready()) {
    inputBridgeStarting = false;
    return;
  }
  const std::string adbFile = adbPath;
  const std::string serial = adb.Serial();
  const int sw = config.width;
  const int sh = config.height;
  const bool tryRoot = config.rootTouchInjection;
  adb.EnqueueJob([this, adbFile, serial, sw, sh, tryRoot]() {
    injector.Start(adbFile, serial, sw, sh, tryRoot, [this](const std::string& s) { Log(s); });
    if (injector.Ready()) {
      Log("touch injection ready: " + injector.Mode());
      PostToast("Touch injection ready (" + injector.Mode() + ")", 1);
    } else {
      Log("touch injection unavailable - keymapping disabled");
      PostToast("Touch injection unavailable", 2);
    }
    inputBridgeStarted = true;
    inputBridgeStarting = false;
  });
}

void App::LaunchEngine() {
  if (emu.IsRunning()) return;
  if (!enginePresent) {
    PostToast("Engine missing - run setup_engine.ps1 first", 3);
    return;
  }
  std::string err;
  if (!PatchAvdConfig(config.avdName, config, &err)) Log("avd config warning: " + err);
  // Re-bind the BlueStacks-parity backends to the selected primary AVD before launch.
  bs::Init(&adb, [this](const std::string& line) { Log(line); },
           [this](const std::string& text, int kind) { PostToast(text, kind); }, exeDir, engineDir,
           emulatorPath, config.avdName);
  if (!emu.Start(config, err)) {
    PostToast("Launch failed: " + err, 3);
    Log("launch failed: " + err);
    return;
  }
  PostToast("Starting " + config.avdName + " ...", 0);
  // Apply root preference shortly after boot (adb root needs the device up).
  if (config.rootEnabled) {
    std::thread([this]() {
      SleepMs(15000);
      bs::SetRootEnabled(true);
    }).detach();
  }
}

void App::StopEngine() {
  restartAt = 0;
  km.SetEnabled(false);
  // End guest-side recorder sessions before the emulator dies under them.
  if (bs::IsVideoRecording()) bs::StopVideoRecord(screenshotsDir);
  if (bs::MacroRecording()) bs::MacroRecordStop();
  if (bs::MacroPlaying()) bs::MacroStop();
  guest::Invalidate();
  emu.Stop();
  injector.Stop();
  inputBridgeStarted = false;
  inputBridgeStarting = false;
  appTabs.clear();
  foregroundPackage.clear();
  activeAppTab = 0;
  railPanel = RailPanel::None;
  syncInput = false;
  launcherEnsured = false;
}

void App::RestartEngine() {
  StopEngine();
  restartAt = NowMs() + 1500;
  PostToast("Restarting engine ...", 0);
}

void App::ApplySettings(bool restart) {
  if (!draftConfig.highFrameRate && draftConfig.fpsCap > 60) draftConfig.fpsCap = 60;
  if (draftConfig.fpsCap < 1) draftConfig.fpsCap = 60;
  if (draftConfig.fpsCap > 120) draftConfig.fpsCap = 120;
  config = draftConfig;
  SaveConfig();
  std::string err;
  if (PatchAvdConfig(config.avdName, config, &err)) {
    Log("avd config updated: ram=" + std::to_string(config.ramMb) + " cores=" + std::to_string(config.cores) +
        " res=" + std::to_string(config.width) + "x" + std::to_string(config.height));
  } else {
    Log("avd config patch failed: " + err);
  }
  profile = km.Profile();
  if (restart) {
    if (emu.IsRunning()) {
      RestartEngine();
    } else {
      showSettings = false;
      LaunchEngine();
    }
  }
  showSettings = false;
  PostToast("Settings applied", 1);
}

void App::ToggleOverlay(bool on) {
  km.SetOverlay(on);
}

void App::SaveConfig() {
  if (!config.Save(configPath)) Log("failed to write config.json");
}

void App::SaveProfile() {
  profile = km.Profile();
  std::string path = JoinPath(profilesDir, config.keymapProfile + ".json");
  if (profile.Save(path)) {
    overlayDirty = false;
    Log("keymap saved: " + path);
    PostToast("Keymap saved -> profiles\\" + config.keymapProfile + ".json", 1);
  } else {
    PostToast("Failed to save keymap", 3);
  }
}

void App::InstallApkDialog() {
  if (!emu.IsRunning()) {
    PostToast("Start the engine before installing an APK", 2);
    return;
  }
  wchar_t file[MAX_PATH] = {0};
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = hwnd;
  ofn.lpstrFilter = L"Android packages (*.apk;*.xapk;*.apks;*.zip)\0*.apk;*.xapk;*.apks;*.zip\0All files (*.*)\0*.*\0";
  ofn.lpstrFile = file;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrTitle = L"Install APK into Vexora_VM";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (!GetOpenFileNameW(&ofn)) return;
  InstallApkFile(Narrow(file));
}

void App::InstallApkFile(const std::string& apkPath) {
  if (apkPath.empty()) return;
  if (!emu.IsRunning()) {
    PostToast("Start the engine before installing an APK", 2);
    return;
  }
  // XAPK / split-APK bundles: extract in %TEMP%, install-multiple, push OBB.
  // lower-case copy for extension check
  std::string lower = apkPath;
  for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  auto endsWith = [](const std::string& s, const char* suf) {
    const size_t n = strlen(suf);
    if (s.size() < n) return false;
    return s.compare(s.size() - n, n, suf) == 0;
  };
  const bool isBundle = endsWith(lower, ".xapk") || endsWith(lower, ".apks") ||
                        endsWith(lower, ".zip");
  if (isBundle) {
    Log("installing bundle (xapk/apks/zip): " + apkPath);
    PostToast("Installing bundle ...", 0);
    bs::InstallXapk(apkPath);
    return;
  }
  Log("installing APK: " + apkPath);
  PostToast("Installing APK ...", 0);
  adb.Enqueue({"install", "-r", apkPath}, [this, apkPath](int code, const std::string& out) {
    if (code == 0) {
      Log("APK installed: " + apkPath);
      PostToast("APK installed", 1);
    } else {
      Log("APK install failed (" + std::to_string(code) + "): " + ClipText(out, 160));
      PostToast("APK install failed - see logs", 3);
    }
  });
}

void App::ToggleFullscreen() {
  fullscreen = !fullscreen;
  // Rail popups never survive a fullscreen switch.
  railPanel = RailPanel::None;
  if (fullscreen) {
    if (km.OverlayActive()) ToggleOverlay(false);
    if (showSettings) showSettings = false;
    showLogs = false;
  }
  vx::SetWindowFullscreen(hwnd, fullscreen);
  Log(fullscreen ? "fullscreen on (F11 / Esc to exit)" : "fullscreen off");
  PostToast(fullscreen ? "Fullscreen - press F11 or Esc to exit" : "Windowed mode", 0);
}

void App::TakeScreenshot() {
  if (!emu.IsRunning()) {
    PostToast("Engine is not running", 2);
    return;
  }
  if (NowMs() - lastScreenshotAt < 800) return;
  lastScreenshotAt = NowMs();
  adb.EnqueueJob([this]() {
    const std::string remote = "/sdcard/vexora_shot.png";
    const std::string name = "vexora_" + TimestampForFile() + ".png";
    const std::string local = JoinPath(screenshotsDir, name);
    int rc = adb.Run({"shell", "screencap", "-p", remote}, nullptr, 10000);
    if (rc == 0) rc = adb.Run({"pull", remote, local}, nullptr, 20000);
    adb.Run({"shell", "rm", "-f", remote}, nullptr, 5000);
    if (rc == 0) {
      Log("screenshot saved: " + local);
      PostToast("Screenshot saved -> screenshots\\" + name, 1);
    } else {
      Log("screenshot failed");
      PostToast("Screenshot failed", 3);
    }
  });
}

void App::SaveQuickbootSnapshot() {
  if (!emu.IsRunning()) {
    PostToast("Start the engine before saving a fast-boot snapshot", 2);
    return;
  }
  Log("saving fast-boot snapshot ...");
  PostToast("Saving fast-boot snapshot ...", 0);
  adb.EnqueueJob([this]() {
    const bool ok = emu.SaveQuickbootSnapshot();
    if (ok) {
      Log("fast-boot snapshot saved");
      PostToast("Fast-boot snapshot saved", 1);
    } else {
      Log("fast-boot snapshot save failed");
      PostToast("Fast-boot snapshot failed - see logs", 3);
    }
  });
}

void App::OpenScreenshotsFolder() {
  EnsureDir(screenshotsDir);
  const std::wstring dir = Widen(screenshotsDir);
  HINSTANCE r = ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  if (reinterpret_cast<intptr_t>(r) <= 32) {
    Log("could not open screenshots folder: " + screenshotsDir);
    PostToast("Could not open screenshots folder", 3);
  }
}

void App::SendKey(int keyCode) {
  if (!emu.IsRunning()) {
    PostToast("Engine is not running", 2);
    return;
  }
  if (syncInput) {
    bs::BroadcastKey(keyCode);
    return;
  }
  adb.Enqueue({"shell", "input", "keyevent", std::to_string(keyCode)},
              [this, keyCode](int code, const std::string& out) {
                if (code != 0) Log("keyevent " + std::to_string(keyCode) + " failed: " + ClipText(out, 120));
              });
}

void App::RotateScreen() {
  if (!emu.IsRunning()) {
    PostToast("Engine is not running", 2);
    return;
  }
  rotateState = (rotateState + 1) % 4;
  const int rot = rotateState;
  adb.EnqueueJob([this, rot]() {
    adb.Run({"shell", "content", "insert", "--uri", "content://settings/system",
             "--bind", "name:s:accelerometer_rotation", "--bind", "value:i:0"},
            nullptr, 5000);
    int rc = adb.Run({"shell", "content", "insert", "--uri", "content://settings/system",
                      "--bind", "name:s:user_rotation", "--bind", "value:i:" + std::to_string(rot)},
                     nullptr, 5000);
    if (rc == 0) {
      Log("screen rotation -> " + std::to_string(rot * 90) + " deg");
    } else {
      Log("screen rotation failed");
    }
  });
}

void App::ShakeDevice() {
  if (!emu.IsRunning()) {
    PostToast("Engine is not running", 2);
    return;
  }
  adb.EnqueueJob([this]() {
    const char* seq[] = {"20:0:9.8", "0:20:9.8", "-20:0:9.8", "0:0:9.8"};
    for (int i = 0; i < 4; ++i) {
      adb.Run({"emu", "sensor", "set", "acceleration", seq[i]}, nullptr, 4000);
      SleepMs(70);
    }
    Log("shake sent to accelerometer");
  });
}

void App::UpdateAppTabs() {
  // Tabs mirror the guest's real foreground package (guest::Get() is a cached,
  // thread-safe snapshot refreshed by guest::Tick() roughly every 1.5 s).
  const guest::Snapshot snap = guest::Get();
  const std::string pkg = snap.foregroundPackage;
  if (pkg == foregroundPackage) return;
  foregroundPackage = pkg;
  if (IsLauncherPackage(pkg)) {
    activeAppTab = 0;
    return;
  }
  // Per-app keymap profile auto-switch: load profiles/<pkg>.json when it exists,
  // otherwise fall back to default_fps.json. Keeps the editor HUD aligned with
  // whatever game is in the foreground.
  {
    std::string profPath = JoinPath(profilesDir, pkg + ".json");
    std::string err;
    vx::KeymapProfile loaded;
    if (vx::KeymapProfile::Load(profPath, loaded, &err)) {
      km.SetProfile(loaded);
      config.keymapProfile = pkg;
      Log("keymap auto-switched to " + pkg);
    } else {
      std::string defPath = JoinPath(profilesDir, "default_fps.json");
      if (vx::KeymapProfile::Load(defPath, loaded, &err)) {
        km.SetProfile(loaded);
        config.keymapProfile = "default_fps";
      }
    }
  }
  auto it = std::find_if(appTabs.begin(), appTabs.end(),
                         [&](const AppTab& t) { return t.package == pkg; });
  AppTab tab;
  if (it != appTabs.end()) {
    tab = *it;
    appTabs.erase(it);
  } else {
    tab.package = pkg;
    tab.label = AppLabelForPackage(pkg);
  }
  appTabs.insert(appTabs.begin(), tab);
  if (appTabs.size() > 4) appTabs.resize(4);
  activeAppTab = 1;
}

void App::Frame(float dt) {
  DrainQueues();
  UpdateMetrics(dt);
  ComputeLayout();

  // Like BlueStacks, open straight into the Android instance when the engine is present.
  if (autoLaunchPending) {
    autoLaunchPending = false;
    if (enginePresent) LaunchEngine();
  }

  // Native child windows paint above the D3D11 shell, so anything that draws a
  // panel over the viewport (keymap editor, settings modal, activity log) hides
  // the emulator child while open.
  const bool shellCoversViewport = km.OverlayActive() || showSettings || showLogs;
  emu.SetEmulatorVisible(!shellCoversViewport);
  RECT vp = layout.viewportValid ? layout.viewportPx : RECT{0, 0, 0, 0};
  emu.Tick(vp);

  EmulatorHost::State st = emu.GetState();
  if (st != lastEngineState_) {
    lastEngineState_ = st;
    if (st == EmulatorHost::State::Booting) {
      StartInputBridge();
      statusLine = "engine booting Android 9 ...";
    } else if (st == EmulatorHost::State::Running) {
      km.SetEnabled(true);
      PostToast("Android is ready - F1 opens keymapping", 1);
      Log("Android boot completed");
      statusLine = "engine running";
      if (!launcherEnsured) {
        launcherEnsured = true;
        Log("guest launcher: ensuring VEXORA Home is the default home");
        guest::EnsureLauncher();
      }
    } else if (st == EmulatorHost::State::Failed) {
      km.SetEnabled(false);
      if (bs::IsVideoRecording()) bs::StopVideoRecord(screenshotsDir);
      if (bs::MacroRecording()) bs::MacroRecordStop();
      if (bs::MacroPlaying()) bs::MacroStop();
      guest::Invalidate();
      PostToast("Engine failed: " + emu.LastError(), 3);
      Log("engine failed: " + emu.LastError());
      statusLine = "engine failed";
      appTabs.clear();
      foregroundPackage.clear();
      activeAppTab = 0;
      railPanel = RailPanel::None;
      syncInput = false;
    } else if (st == EmulatorHost::State::Stopped) {
      km.SetEnabled(false);
      if (bs::IsVideoRecording()) bs::StopVideoRecord(screenshotsDir);
      if (bs::MacroRecording()) bs::MacroRecordStop();
      if (bs::MacroPlaying()) bs::MacroStop();
      guest::Invalidate();
      if (lastEngineState_ != EmulatorHost::State::Stopped) Log("engine stopped");
      inputBridgeStarted = false;
      inputBridgeStarting = false;
      appTabs.clear();
      foregroundPackage.clear();
      activeAppTab = 0;
      railPanel = RailPanel::None;
      syncInput = false;
      launcherEnsured = false;
      statusLine = "engine standby - " + config.avdName;
    } else if (st == EmulatorHost::State::Launching) {
      km.SetEnabled(false);
      statusLine = "engine launching ...";
    }
  }
  if (st == EmulatorHost::State::Running && !km.OverlayActive() && !km.Enabled() && injector.Ready()) {
    km.SetEnabled(true);
  }

  // Guest bridge: running flag + throttled adb polling, then app tabs from snapshot.
  guest::SetRunning(emu.IsRunning());
  guest::Tick();
  if (emu.IsRunning()) UpdateAppTabs();
  if (!theme::LogoReady()) {
    static int assetRetry = 0;
    if ((++assetRetry % 120) == 1) theme::LoadAssets();
  }

  if (restartAt != 0 && NowMs() >= restartAt) {
    restartAt = 0;
    LaunchEngine();
  }

  km.SetViewportPx(layout.viewportPx);
  km.Update(dt);

  const uint64_t now = NowMs();
  toasts.erase(std::remove_if(toasts.begin(), toasts.end(),
                              [now](const Toast& t) { return t.expireAt <= now; }),
               toasts.end());

  const float W = layout.width;
  const float H = layout.height;
  if (W < 8.0f || H < 8.0f) return;

  ImGui::PushFont(theme::FontUi());

  ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(W, H));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::Begin("##root", nullptr, kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
  ImDrawList* dl = ImGui::GetWindowDrawList();

  dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), theme::kBgDeep);
  if (!fullscreen && layout.canvasMax.x > layout.canvasMin.x && layout.canvasMax.y > layout.canvasMin.y) {
    ImVec2 cm = layout.canvasMin;
    ImVec2 cx = layout.canvasMax;
    dl->AddRectFilled(cm, cx, theme::kBg);
    // Subtle left-to-right vignette like BlueStacks' dark stage.
    const ImU32 shade = IM_COL32(0, 0, 0, 54);
    const ImU32 clear = IM_COL32(0, 0, 0, 0);
    dl->AddRectFilledMultiColor(cm, ImVec2(cm.x + (cx.x - cm.x) * 0.35f, cx.y), shade, clear, clear, shade);
    dl->AddRectFilledMultiColor(ImVec2(cx.x - (cx.x - cm.x) * 0.35f, cm.y), cx, clear, shade, shade, clear);
  }

  if (layout.viewportValid) {
    const ImVec2 v0 = layout.viewportMin;
    const ImVec2 v1 = layout.viewportMax;
    const bool live = (st == EmulatorHost::State::Running || st == EmulatorHost::State::Booting);
    if (!fullscreen) {
      // BlueStacks-style stage frame: 8px outer plate + hairline border.
      dl->AddRectFilled(ImVec2(v0.x - 6.0f, v0.y - 6.0f), ImVec2(v1.x + 6.0f, v1.y + 6.0f),
                        theme::WithAlpha(theme::kPanelAlt, 150), 10.0f);
      const ImU32 frameCol = live ? theme::WithAlpha(theme::kOrange, 150)
                                  : theme::WithAlpha(theme::kBorder, 200);
      dl->AddRect(ImVec2(v0.x - 6.0f, v0.y - 6.0f), ImVec2(v1.x + 6.0f, v1.y + 6.0f), frameCol, 10.0f, 0, 1.4f);
    } else {
      dl->AddRect(ImVec2(0.5f, 0.5f), ImVec2(W - 0.5f, H - 0.5f),
                  theme::WithAlpha(theme::kBgDeep, 255), 0.0f, 0, 1.0f);
    }
    if (st == EmulatorHost::State::Stopped || st == EmulatorHost::State::Failed) {
      DrawStandby(*this, v0, v1);
    } else if (st == EmulatorHost::State::Launching) {
      DrawLaunching(*this, v0, v1);
    }
  }

  if (showLogs) ui::DrawLogDrawer(*this);

  // Toasts (bottom-right of the canvas; skipped while the native emulator child
  // covers the viewport - the top bar status line carries the message instead).
  if (!emu.IsEmbedded()) {
    float right = layout.canvasMax.x - 16.0f;
    float bottom = layout.canvasMax.y - 14.0f;
    ImFont* f = theme::FontUi();
    for (int i = static_cast<int>(toasts.size()) - 1; i >= 0; --i) {
      const Toast& t = toasts[i];
      const int64_t remain = static_cast<int64_t>(t.expireAt) - static_cast<int64_t>(now);
      const float alpha = remain < 420 ? std::max(0.0f, static_cast<float>(remain) / 420.0f) : 1.0f;
      const int a255 = static_cast<int>(alpha * 255.0f);
      std::string txt = ClipText(t.text, 84);
      const float fs = 15.0f;
      ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, txt.c_str());
      const float tw = std::min(ts.x, 440.0f) + 64.0f;
      const float th = 40.0f;
      ImVec2 b1(right, bottom);
      ImVec2 b0(right - tw, bottom - th);
      const ImU32 accent = ToastAccent(t.kind);
      dl->AddRectFilled(ImVec2(b0.x, b0.y + 4.0f), ImVec2(b1.x, b1.y + 4.0f), IM_COL32(0, 0, 0, static_cast<int>(90 * alpha)), 10.0f);
      dl->AddRectFilled(b0, b1, theme::WithAlpha(theme::kPanelAlt, static_cast<int>(246 * alpha)), 10.0f);
      dl->AddRect(b0, b1, theme::WithAlpha(theme::kBorder, a255), 10.0f, 0, 1.0f);
      dl->AddRectFilled(ImVec2(b0.x, b0.y + 8.0f), ImVec2(b0.x + 4.0f, b1.y - 8.0f),
                        theme::WithAlpha(accent, a255), 2.0f);
      const theme::Icon ic = (t.kind == 1) ? theme::Icon::Check
                             : (t.kind == 2 || t.kind == 3) ? theme::Icon::Warning
                                                            : theme::Icon::Info;
      theme::DrawIcon(dl, ic, ImVec2(b0.x + 27.0f, b0.y + th * 0.5f), 17.0f, theme::WithAlpha(accent, a255));
      dl->AddText(f, fs, ImVec2(b0.x + 48.0f, b0.y + (th - ts.y) * 0.5f),
                  theme::WithAlpha(theme::kText, a255), txt.c_str());
      bottom -= th + 8.0f;
    }
  }

  // Drawn into the root draw list while ##root is active (see DrawKeymapOverlay).
  if (km.OverlayActive()) ui::DrawKeymapOverlay(*this);

  ImGui::End();
  ImGui::PopStyleVar();

  if (!fullscreen) {
    ui::DrawTopBar(*this);
    ui::DrawSidebar(*this);
  }
  ui::DrawSettingsModal(*this);

  ImGui::PopFont();
}

}  // namespace vx
