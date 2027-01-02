// VEXORA Emulator - app settings, keymap profile model, AVD config.ini patcher.
#pragma once
#include <string>
#include <vector>

namespace vx {

struct KeymapControl {
  std::string id;      // unique id, e.g. "dpad", "space", "fire"
  std::string kind;    // "dpad" | "tap" | "fire" | "aim"
  std::string label;   // short overlay label, e.g. "WASD", "SPACE"
  int vk = 0;          // Windows virtual key (tap/fire controls)
  float x = 0.5f;      // normalized 0..1 across the Android viewport
  float y = 0.5f;
  float radius = 0.06f;  // tap/fire radius; unused for dpad/aim (fraction of viewport height)
};

struct KeymapProfile {
  std::string name = "default_fps";
  float dpadRadius = 0.105f;       // fraction of viewport height
  float mouseSensitivity = 1.0f;
  float aimAnchorX = 0.72f;        // look-area center (normalized)
  float aimAnchorY = 0.50f;
  float aimHalfWidth = 0.20f;      // half extents of the drag area (normalized)
  float aimHalfHeight = 0.26f;
  std::vector<KeymapControl> controls;

  static KeymapProfile Default();
  static bool Load(const std::string& path, KeymapProfile& out, std::string* err = nullptr);
  bool Save(const std::string& path) const;

  const KeymapControl* Find(const std::string& kind) const;
  KeymapControl* Find(const std::string& kind);
  const KeymapControl* FindById(const std::string& id) const;
  KeymapControl* FindById(const std::string& id);
};

struct AppConfig {
  int ramMb = 1536;          // 1024 | 1536 | 2048
  int cores = 2;             // 1 | 2 | 4
  int width = 1280;          // 960 | 1280
  int height = 720;          // 540 | 720
  int fpsCap = 60;           // 0 = uncapped, 30 | 60 | 120
  std::string avdName = "Vexora_VM";
  std::string gpuMode = "angle_indirect";
  std::string keymapProfile = "default_fps";
  int androidApi = 30;  // Android API level (28/29/30/31/32/33) for the system image
  int viewportCropRight = 0; // px of emulator chrome to clip on the right
  int viewportCropTop = 0;   // px of emulator chrome to clip on the top
  bool rootTouchInjection = true;
  bool vsync = true;
  bool showFps = true;
  bool highFrameRate = false;
  bool quickBoot = true;     // "quickBoot": use the saved quick-boot snapshot when present
  bool rootEnabled = true;   // "rootEnabled": adb root on boot, su available in guest

  static AppConfig Defaults();
  static bool Load(const std::string& path, AppConfig& out);
  bool Save(const std::string& path) const;
};

// %USERPROFILE%\.android\avd\<avd>.avd\config.ini (honours ANDROID_AVD_HOME / <avd>.ini path=).
std::string AvdConfigPath(const std::string& avdName);

// Apply RAM / cores / resolution to the AVD's config.ini (creates missing keys).
bool PatchAvdConfig(const std::string& avdName, const AppConfig& cfg, std::string* err = nullptr);

// Reads a single key out of the AVD config.ini.
bool ReadAvdConfigValue(const std::string& avdName, const std::string& key, std::string& out);

}  // namespace vx
