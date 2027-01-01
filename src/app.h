// VEXORA Emulator - central application state shared by the UI modules.
#pragma once
#include "common.h"
#include "config.h"
#include "adb_bridge.h"
#include "touch_injector.h"
#include "emulator_host.h"
#include "keymapper.h"
#include "ui_theme.h"
#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace vx {

struct Layout {
  float width = 0.0f, height = 0.0f;
  float topBarH = 34.0f;
  float sideBarW = 38.0f;
  float statusBarH = 0.0f;
  ImVec2 canvasMin{0, 0}, canvasMax{0, 0};      // ImGui screen coords (y-down)
  ImVec2 viewportMin{0, 0}, viewportMax{0, 0};  // fitted Android viewport, screen coords
  RECT viewportPx{0, 0, 0, 0};                  // same rect in client pixels
  bool viewportValid = false;
};

struct Toast {
  std::string text;
  int kind = 0;  // 0 info, 1 ok, 2 warn, 3 error
  uint64_t expireAt = 0;
};

// One observed foreground Android app in the top bar tab strip.
struct AppTab {
  std::string package;
  std::string label;
};

// Anchored popups opened from the BlueStacks 5 right rail (one at a time).
enum class RailPanel {
  None = 0,
  Volume,
  Macro,
  Instances,
  Video,
  SharedFolder,
  Location
};

class App {
 public:
  App();

  bool Init(HWND hwnd, HINSTANCE instance);
  void Frame(float dt);
  void Shutdown();

  // Thread-safe feedback (callable from adb / injector worker threads).
  void Log(const std::string& line);
  void PostToast(const std::string& text, int kind = 0);
  void PostJob(std::function<void()> job);

  // Actions (UI thread).
  void LaunchEngine();
  void StopEngine();
  void RestartEngine();
  void ApplySettings(bool restart);
  void ToggleOverlay(bool on);
  void InstallApkDialog();
  void TakeScreenshot();
  void SendKey(int keyCode);
  void RotateScreen();
  void ShakeDevice();
  void SaveProfile();
  void SaveConfig();
  void RecheckEngine();
  void ToggleFullscreen();
  void InstallApkFile(const std::string& apkPath);
  // Rail "Additional tools": saves the quick-boot snapshot on the adb worker
  // (emu.SaveQuickbootSnapshot) with log + toast feedback.
  void SaveQuickbootSnapshot();
  // Rail "Additional tools": opens the screenshots folder in Explorer.
  void OpenScreenshotsFolder();

  HWND hwnd = nullptr;
  HINSTANCE instance = nullptr;
  std::string exeDir;
  std::string engineDir;
  std::string adbPath;
  std::string emulatorPath;
  bool enginePresent = false;

  AppConfig config;
  KeymapProfile profile;
  std::string configPath;
  std::string profilesDir;
  std::string screenshotsDir;

  AdbBridge adb;
  TouchInjector injector;
  EmulatorHost emu;
  Keymapper km;

  Layout layout;

  // Live UI metrics.
  float fps = 60.0f;
  float frameMs = 16.6f;
  float processRamMb = 0.0f;

  // UI / modal state.
  bool fullscreen = false;
  bool railCollapsed = false;        // right rail hidden (top bar collapse chevron)
  bool showSettings = false;
  bool showLogs = false;
  AppConfig draftConfig;
  bool settingsRestartArmed = false;
  bool overlayDirty = false;
  int dragControl = -1;
  int rotateState = 0;
  uint64_t lastScreenshotAt = 0;
  uint64_t restartAt = 0;
  bool autoLaunchPending = true;
  std::atomic<bool> inputBridgeStarting{false};
  std::atomic<bool> inputBridgeStarted{false};

  // VEXORA shell state: app tabs derived from the guest snapshot, rail popups.
  std::vector<AppTab> appTabs;
  std::string foregroundPackage;
  int activeAppTab = 0;              // 0 = Home, 1..N = appTabs[index - 1]
  RailPanel railPanel = RailPanel::None;  // right-rail popup (one at a time)
  bool syncInput = false;            // rail "Synchronize input" toggle across instances
  int settingsTab = 0;               // Settings page tab requested by the rail
  int volumeUiLevel = -1;            // optimistic media volume while a set is in flight
  uint64_t volumeUiAt = 0;
  bool launcherEnsured = false;      // guest::EnsureLauncher fired once for this run

  // Rail panel input buffers (locations default: San Francisco).
  char locationLatBuf[32] = "37.7749";
  char locationLonBuf[32] = "-122.4194";
  char newInstanceBuf[48] = "";

  std::vector<Toast> toasts;
  std::vector<std::string> logs;
  std::string statusLine = "engine standby";

 private:
  void ComputeLayout();
  void DrainQueues();
  void UpdateMetrics(float dt);
  void StartInputBridge();
  void ResolveEnginePaths();
  void UpdateAppTabs();

  EmulatorHost::State lastEngineState_ = EmulatorHost::State::Stopped;

  std::mutex queueMutex_;
  std::vector<std::string> pendingLogs_;
  std::vector<Toast> pendingToasts_;
  std::vector<std::function<void()>> pendingJobs_;

  float fpsAccum_ = 0.0f;
  int fpsFrames_ = 0;
  float metricTimer_ = 0.0f;
  float ramTimer_ = 0.0f;
};

}  // namespace vx
