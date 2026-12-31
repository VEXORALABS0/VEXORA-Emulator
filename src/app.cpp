// VEXORA Emulator - application core: state, actions, frame composition.
#include "app.h"
#include "main_window.h"
#include "ui_panels.h"

#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <cstdio>
#include <fstream>
#include <psapi.h>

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

void DrawStandby(App& app, ImVec2 v0, ImVec2 v1) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float vw = v1.x - v0.x;
  const float vh = v1.y - v0.y;
  if (vw < 300.0f || vh < 200.0f) return;
  const float cw = std::min(vw - 28.0f, 640.0f);
  const float ch = std::min(vh - 28.0f, 330.0f);
  const float cx = (v0.x + v1.x) * 0.5f;
  const float cy = (v0.y + v1.y) * 0.5f;
  ImVec2 p0(cx - cw * 0.5f, cy - ch * 0.5f);
  ImVec2 p1(cx + cw * 0.5f, cy + ch * 0.5f);

  // Soft drop shadow + card.
  dl->AddRectFilled(ImVec2(p0.x + 3, p0.y + 10), ImVec2(p1.x + 3, p1.y + 10), IM_COL32(0, 0, 0, 110), 18.0f);
  dl->AddRectFilled(p0, p1, theme::kPanel, 18.0f);
  dl->AddRect(p0, p1, theme::kBorder, 18.0f, 0, 1.0f);
  dl->AddRectFilledMultiColor(ImVec2(p0.x + 18, p0.y), ImVec2(p1.x - 18, p0.y + 3),
                              theme::WithAlpha(theme::kOrange, 0), theme::kOrange,
                              theme::kBlue, theme::WithAlpha(theme::kBlue, 0));

  const float left = p0.x + 34.0f;
  theme::DrawLogo(dl, ImVec2(left + 22.0f, p0.y + 46.0f), 44.0f);
  dl->AddText(theme::FontTitle(), 23.0f, ImVec2(left + 56.0f, p0.y + 24.0f), theme::kText,
              "VEXORA Emulator");
  dl->AddText(theme::FontUi(), 13.0f, ImVec2(left + 57.0f, p0.y + 52.0f), theme::kTextDim,
              "MSI App Player / BlueStacks 5 style Android shell");

  // Instance info strip.
  const float stripY = p0.y + 86.0f;
  dl->AddRectFilled(ImVec2(left, stripY), ImVec2(p1.x - 34.0f, stripY + 32.0f), theme::kPanelAlt, 8.0f);
  std::string sub = app.config.avdName + "   |   Android 9 AOSP   |   " +
                    std::to_string(app.config.ramMb) + " MB RAM   |   " +
                    std::to_string(app.config.cores) + " cores   |   " +
                    std::to_string(app.config.width) + "x" + std::to_string(app.config.height);
  dl->AddText(theme::FontUi(), 13.0f, ImVec2(left + 14.0f, stripY + 7.0f), theme::kTextDim, sub.c_str());

  if (app.enginePresent) {
    ImGui::SetCursorScreenPos(ImVec2(left, stripY + 48.0f));
    if (theme::AccentButton("  START ENGINE", ImVec2(cw - 68.0f, 46.0f), theme::kOrange)) app.LaunchEngine();
    const char* l1 = "WASD d-pad  |  Right-Click aim  |  LMB fire  |  Space / Shift / R / 1-4 / Tab taps";
    const char* l2 = "F1 keymap editor  |  F11 fullscreen  |  drag & drop .apk to install";
    dl->AddText(theme::FontUi(), 13.5f, ImVec2(left, stripY + 114.0f), theme::kTextDim, l1);
    dl->AddText(theme::FontUi(), 13.0f, ImVec2(left, stripY + 136.0f), theme::kTextFaint, l2);
  } else {
    dl->AddText(theme::FontUi(), 15.5f, ImVec2(left, stripY + 48.0f), theme::kWarn,
                "Android engine not installed");
    dl->AddText(theme::FontUi(), 13.5f, ImVec2(left, stripY + 74.0f), theme::kTextDim,
                "Run  setup_engine.ps1  (PowerShell) once. It downloads the Android SDK");
    dl->AddText(theme::FontUi(), 13.5f, ImVec2(left, stripY + 94.0f), theme::kTextDim,
                "command-line tools, platform-tools, the AOSP engine, the Android 9 image,");
    dl->AddText(theme::FontUi(), 13.5f, ImVec2(left, stripY + 114.0f), theme::kTextDim,
                "creates the Vexora_VM AVD and fetches Dear ImGui.");
    ImGui::SetCursorScreenPos(ImVec2(left, stripY + 148.0f));
    if (theme::GhostButton("RE-CHECK ENGINE", ImVec2(200.0f, 38.0f))) app.RecheckEngine();
  }
}

void DrawLaunching(App& app, ImVec2 v0, ImVec2 v1) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float cx = (v0.x + v1.x) * 0.5f;
  const float cy = (v0.y + v1.y) * 0.5f;
  const float t = static_cast<float>(ImGui::GetTime());
  dl->AddCircle(ImVec2(cx, cy - 44.0f), 26.0f, theme::WithAlpha(theme::kBorder, 180), 40, 4.0f);
  dl->PathArcTo(ImVec2(cx, cy - 44.0f), 26.0f, t * 4.2f, t * 4.2f + 4.2f, 28);
  dl->PathStroke(theme::kOrange, 0, 4.0f);
  const char* title = "Starting Vexora_VM";
  ImVec2 ts = theme::FontBold()->CalcTextSizeA(19.0f, FLT_MAX, 0.0f, title);
  dl->AddText(theme::FontBold(), 19.0f, ImVec2(cx - ts.x * 0.5f, cy + 8.0f), theme::kText, title);
  const char* sub = "Initializing Android 9 engine ...";
  ImVec2 ss = theme::FontUi()->CalcTextSizeA(14.0f, FLT_MAX, 0.0f, sub);
  dl->AddText(theme::FontUi(), 14.0f, ImVec2(cx - ss.x * 0.5f, cy + 36.0f), theme::kTextFaint, sub);
  ImGui::SetCursorScreenPos(ImVec2(cx - 60.0f, cy + 72.0f));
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

  Log("VEXORA Emulator started");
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
  statusLine = "engine standby - " + config.avdName;
  PostToast("Engine found", 1);
}

void App::Shutdown() {
  km.SetEnabled(false);
  km.Shutdown();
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
    layout.topBarH = 42.0f;
    layout.sideBarW = 56.0f;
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
  if (!emu.Start(config, err)) {
    PostToast("Launch failed: " + err, 3);
    Log("launch failed: " + err);
    return;
  }
  PostToast("Starting " + config.avdName + " ...", 0);
}

void App::StopEngine() {
  restartAt = 0;
  km.SetEnabled(false);
  emu.Stop();
  injector.Stop();
  inputBridgeStarted = false;
  inputBridgeStarting = false;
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
  ofn.lpstrFilter = L"Android packages (*.apk)\0*.apk\0All files (*.*)\0*.*\0";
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

void App::SendKey(int keyCode) {
  if (!emu.IsRunning()) {
    PostToast("Engine is not running", 2);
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
    } else if (st == EmulatorHost::State::Failed) {
      km.SetEnabled(false);
      PostToast("Engine failed: " + emu.LastError(), 3);
      Log("engine failed: " + emu.LastError());
      statusLine = "engine failed";
    } else if (st == EmulatorHost::State::Stopped) {
      km.SetEnabled(false);
      if (lastEngineState_ != EmulatorHost::State::Stopped) Log("engine stopped");
      inputBridgeStarted = false;
      inputBridgeStarting = false;
      statusLine = "engine standby - " + config.avdName;
    } else if (st == EmulatorHost::State::Launching) {
      km.SetEnabled(false);
      statusLine = "engine launching ...";
    }
  }
  if (st == EmulatorHost::State::Running && !km.OverlayActive() && !km.Enabled() && injector.Ready()) {
    km.SetEnabled(true);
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

  if (km.OverlayActive()) ui::DrawKeymapOverlay(*this);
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
