// VEXORA Emulator - app settings, keymap profile model, AVD config.ini patcher.
#include "config.h"
#include "common.h"
#include "json_min.h"

#include <utility>

namespace vx {
namespace {

std::string Trim(const std::string& s) {
  size_t a = 0;
  size_t b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
  return s.substr(a, b - a);
}

void EnsureParentDir(const std::string& path) {
  size_t pos = path.find_last_of("\\/");
  if (pos == std::string::npos) return;
  std::string dir = path.substr(0, pos);
  if (dir.empty()) return;
  if (dir.size() == 2 && dir[1] == ':') dir.push_back('\\');
  EnsureDir(dir);
}

std::string GetEnvUtf8(const wchar_t* name) {
  DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
  if (needed == 0) return std::string();
  std::wstring buf(needed, L'\0');
  DWORD got = GetEnvironmentVariableW(name, buf.data(), needed);
  if (got == 0) return std::string();
  buf.resize(got);
  return Narrow(buf);
}

}  // namespace

KeymapProfile KeymapProfile::Default() {
  KeymapProfile p;
  p.name = "default_fps";
  p.dpadRadius = 0.105f;
  p.mouseSensitivity = 1.0f;
  p.aimAnchorX = 0.72f;
  p.aimAnchorY = 0.50f;
  p.aimHalfWidth = 0.20f;
  p.aimHalfHeight = 0.26f;
  p.controls.clear();

  auto add = [&p](const char* id, const char* kind, const char* label, int vk, float x, float y,
                  float radius) {
    KeymapControl c;
    c.id = id;
    c.kind = kind;
    c.label = label;
    c.vk = vk;
    c.x = x;
    c.y = y;
    c.radius = radius;
    p.controls.push_back(std::move(c));
  };

  add("dpad", "dpad", "WASD", 0, 0.14f, 0.66f, 0.06f);
  add("aim", "aim", "AIM", 2, 0.72f, 0.50f, 0.06f);
  add("fire", "fire", "FIRE", 1, 0.88f, 0.80f, 0.055f);
  add("space", "tap", "SPACE", 0x20, 0.88f, 0.60f, 0.042f);
  add("shift", "tap", "SHIFT", 0xA0, 0.64f, 0.86f, 0.042f);
  add("r", "tap", "R", 0x52, 0.76f, 0.90f, 0.042f);
  add("tab", "tap", "TAB", 0x09, 0.30f, 0.10f, 0.042f);
  add("1", "tap", "1", 0x31, 0.78f, 0.10f, 0.042f);
  add("2", "tap", "2", 0x32, 0.83f, 0.10f, 0.042f);
  add("3", "tap", "3", 0x33, 0.88f, 0.10f, 0.042f);
  add("4", "tap", "4", 0x34, 0.93f, 0.10f, 0.042f);
  return p;
}

bool KeymapProfile::Load(const std::string& path, KeymapProfile& out, std::string* err) {
  std::string text;
  if (!ReadTextFile(path, text)) {
    if (err) *err = "cannot read profile: " + path;
    return false;
  }
  json::Value root;
  if (!json::Value::Parse(text, root) || !root.IsObject()) {
    if (err) *err = "invalid JSON in profile: " + path;
    return false;
  }

  KeymapProfile p = KeymapProfile::Default();
  p.name = root.Str("name", p.name);
  p.dpadRadius = static_cast<float>(root.Num("dpadRadius", static_cast<double>(p.dpadRadius)));
  p.mouseSensitivity =
      static_cast<float>(root.Num("mouseSensitivity", static_cast<double>(p.mouseSensitivity)));
  p.aimAnchorX = static_cast<float>(root.Num("aimAnchorX", static_cast<double>(p.aimAnchorX)));
  p.aimAnchorY = static_cast<float>(root.Num("aimAnchorY", static_cast<double>(p.aimAnchorY)));
  p.aimHalfWidth =
      static_cast<float>(root.Num("aimHalfWidth", static_cast<double>(p.aimHalfWidth)));
  p.aimHalfHeight =
      static_cast<float>(root.Num("aimHalfHeight", static_cast<double>(p.aimHalfHeight)));

  std::vector<KeymapControl> controls;
  const json::Value* arr = root.Find("controls");
  if (arr && arr->IsArray() && !arr->items.empty()) {
    for (size_t i = 0; i < arr->items.size(); ++i) {
      const json::Value& item = arr->items[i];
      if (!item.IsObject()) continue;
      KeymapControl c;
      c.id = item.Str("id", FormatString("control%u", static_cast<unsigned>(i)));
      c.kind = item.Str("kind", "tap");
      c.label = item.Str("label", c.id);
      c.vk = static_cast<int>(item.Num("vk", 0.0));
      c.x = static_cast<float>(item.Num("x", 0.5));
      c.y = static_cast<float>(item.Num("y", 0.5));
      const double defaultRadius = (c.kind == "fire") ? 0.055 : 0.06;
      c.radius = static_cast<float>(item.Num("radius", defaultRadius));
      controls.push_back(std::move(c));
    }
  }
  if (!controls.empty()) p.controls = std::move(controls);
  out = std::move(p);
  return true;
}

bool KeymapProfile::Save(const std::string& path) const {
  json::Value root = json::Value::MakeObject();
  root.Set("name", json::Value::MakeString(name));
  root.Set("dpadRadius", json::Value::MakeNumber(static_cast<double>(dpadRadius)));
  root.Set("mouseSensitivity", json::Value::MakeNumber(static_cast<double>(mouseSensitivity)));
  root.Set("aimAnchorX", json::Value::MakeNumber(static_cast<double>(aimAnchorX)));
  root.Set("aimAnchorY", json::Value::MakeNumber(static_cast<double>(aimAnchorY)));
  root.Set("aimHalfWidth", json::Value::MakeNumber(static_cast<double>(aimHalfWidth)));
  root.Set("aimHalfHeight", json::Value::MakeNumber(static_cast<double>(aimHalfHeight)));

  json::Value arr = json::Value::MakeArray();
  for (const KeymapControl& c : controls) {
    json::Value item = json::Value::MakeObject();
    item.Set("id", json::Value::MakeString(c.id));
    item.Set("kind", json::Value::MakeString(c.kind));
    item.Set("label", json::Value::MakeString(c.label));
    item.Set("vk", json::Value::MakeNumber(static_cast<double>(c.vk)));
    item.Set("x", json::Value::MakeNumber(static_cast<double>(c.x)));
    item.Set("y", json::Value::MakeNumber(static_cast<double>(c.y)));
    item.Set("radius", json::Value::MakeNumber(static_cast<double>(c.radius)));
    arr.Push(std::move(item));
  }
  root.Set("controls", std::move(arr));

  EnsureParentDir(path);
  return WriteTextFile(path, root.Dump());
}

const KeymapControl* KeymapProfile::Find(const std::string& kind) const {
  for (const KeymapControl& c : controls) {
    if (c.kind == kind) return &c;
  }
  return nullptr;
}

KeymapControl* KeymapProfile::Find(const std::string& kind) {
  for (KeymapControl& c : controls) {
    if (c.kind == kind) return &c;
  }
  return nullptr;
}

const KeymapControl* KeymapProfile::FindById(const std::string& id) const {
  for (const KeymapControl& c : controls) {
    if (c.id == id) return &c;
  }
  return nullptr;
}

KeymapControl* KeymapProfile::FindById(const std::string& id) {
  for (KeymapControl& c : controls) {
    if (c.id == id) return &c;
  }
  return nullptr;
}

AppConfig AppConfig::Defaults() {
  AppConfig c;
  c.ramMb = 1536;
  c.cores = 2;
  c.width = 1280;
  c.height = 720;
  c.fpsCap = 60;
  c.avdName = "Vexora_VM";
  c.gpuMode = "angle_indirect";
  c.keymapProfile = "default_fps";
  c.viewportCropRight = 0;
  c.viewportCropTop = 0;
  c.rootTouchInjection = true;
  c.vsync = true;
  c.showFps = true;
  c.highFrameRate = false;
  c.quickBoot = true;
  return c;
}

bool AppConfig::Load(const std::string& path, AppConfig& out) {
  std::string text;
  if (!ReadTextFile(path, text)) return false;
  json::Value root;
  if (!json::Value::Parse(text, root) || !root.IsObject()) return false;

  AppConfig c = AppConfig::Defaults();
  c.ramMb = static_cast<int>(root.Num("ramMb", static_cast<double>(c.ramMb)));
  c.cores = static_cast<int>(root.Num("cores", static_cast<double>(c.cores)));
  c.width = static_cast<int>(root.Num("width", static_cast<double>(c.width)));
  c.height = static_cast<int>(root.Num("height", static_cast<double>(c.height)));
  c.fpsCap = static_cast<int>(root.Num("fpsCap", static_cast<double>(c.fpsCap)));

  const std::string avdName = root.Str("avdName", c.avdName);
  if (!avdName.empty()) c.avdName = avdName;
  const std::string gpuMode = root.Str("gpuMode", c.gpuMode);
  if (!gpuMode.empty()) c.gpuMode = gpuMode;
  const std::string keymapProfile = root.Str("keymapProfile", c.keymapProfile);
  if (!keymapProfile.empty()) c.keymapProfile = keymapProfile;

  c.viewportCropRight =
      static_cast<int>(root.Num("viewportCropRight", static_cast<double>(c.viewportCropRight)));
  c.viewportCropTop =
      static_cast<int>(root.Num("viewportCropTop", static_cast<double>(c.viewportCropTop)));
  c.rootTouchInjection = root.Bool("rootTouchInjection", c.rootTouchInjection);
  c.vsync = root.Bool("vsync", c.vsync);
  c.showFps = root.Bool("showFps", c.showFps);
  c.highFrameRate = root.Bool("highFrameRate", c.highFrameRate);
  c.quickBoot = root.Bool("quickBoot", c.quickBoot);

  out = std::move(c);
  return true;
}

bool AppConfig::Save(const std::string& path) const {
  json::Value root = json::Value::MakeObject();
  root.Set("ramMb", json::Value::MakeNumber(static_cast<double>(ramMb)));
  root.Set("cores", json::Value::MakeNumber(static_cast<double>(cores)));
  root.Set("width", json::Value::MakeNumber(static_cast<double>(width)));
  root.Set("height", json::Value::MakeNumber(static_cast<double>(height)));
  root.Set("fpsCap", json::Value::MakeNumber(static_cast<double>(fpsCap)));
  root.Set("avdName", json::Value::MakeString(avdName));
  root.Set("gpuMode", json::Value::MakeString(gpuMode));
  root.Set("keymapProfile", json::Value::MakeString(keymapProfile));
  root.Set("viewportCropRight", json::Value::MakeNumber(static_cast<double>(viewportCropRight)));
  root.Set("viewportCropTop", json::Value::MakeNumber(static_cast<double>(viewportCropTop)));
  root.Set("rootTouchInjection", json::Value::MakeBool(rootTouchInjection));
  root.Set("vsync", json::Value::MakeBool(vsync));
  root.Set("showFps", json::Value::MakeBool(showFps));
  root.Set("highFrameRate", json::Value::MakeBool(highFrameRate));
  root.Set("quickBoot", json::Value::MakeBool(quickBoot));

  EnsureParentDir(path);
  return WriteTextFile(path, root.Dump());
}

std::string AvdConfigPath(const std::string& avdName) {
  const std::string name = avdName.empty() ? std::string("Vexora_VM") : avdName;

  std::string base = GetEnvUtf8(L"ANDROID_AVD_HOME");
  if (base.empty()) {
    std::string home = GetEnvUtf8(L"USERPROFILE");
    if (home.empty()) {
      home = GetEnvUtf8(L"HOMEDRIVE") + GetEnvUtf8(L"HOMEPATH");
    }
    base = JoinPath(home, ".android\\avd");
  }

  const std::string iniPath = JoinPath(base, name + ".ini");
  if (FileExists(iniPath)) {
    std::string iniText;
    if (ReadTextFile(iniPath, iniText)) {
      size_t start = 0;
      while (start < iniText.size()) {
        size_t nl = iniText.find('\n', start);
        std::string line;
        if (nl == std::string::npos) {
          line = iniText.substr(start);
          start = iniText.size();
        } else {
          line = iniText.substr(start, nl - start);
          start = nl + 1;
        }
        const std::string trimmed = Trim(line);
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        if (Trim(trimmed.substr(0, eq)) != "path") continue;
        std::string dir = Trim(trimmed.substr(eq + 1));
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"') {
          dir = dir.substr(1, dir.size() - 2);
        }
        if (dir.empty()) continue;
        for (char& ch : dir) {
          if (ch == '/') ch = '\\';
        }
        const bool absolute = (dir.size() >= 2 && dir[1] == ':') ||
                              (!dir.empty() && dir[0] == '\\');
        if (!absolute) dir = JoinPath(base, dir);
        return JoinPath(dir, "config.ini");
      }
    }
  }
  return JoinPath(JoinPath(base, name + ".avd"), "config.ini");
}

bool PatchAvdConfig(const std::string& avdName, const AppConfig& cfg, std::string* err) {
  const std::string path = AvdConfigPath(avdName);
  if (!FileExists(path)) {
    if (err) *err = "AVD config.ini not found: " + path;
    return false;
  }
  std::string text;
  if (!ReadTextFile(path, text)) {
    if (err) *err = "cannot read AVD config: " + path;
    return false;
  }

  const int density = (cfg.height >= 720) ? 320 : 240;
  const std::string gpuMode =
      cfg.gpuMode.empty() ? std::string("angle_indirect") : cfg.gpuMode;

  std::vector<std::pair<std::string, std::string>> updates;
  updates.emplace_back("hw.ramSize", FormatString("%d", cfg.ramMb));
  updates.emplace_back("hw.cpu.ncore", FormatString("%d", cfg.cores));
  updates.emplace_back("hw.lcd.width", FormatString("%d", cfg.width));
  updates.emplace_back("hw.lcd.height", FormatString("%d", cfg.height));
  updates.emplace_back("hw.lcd.density", FormatString("%d", density));
  updates.emplace_back("hw.gpu.enabled", "yes");
  updates.emplace_back("hw.gpu.mode", gpuMode);
  updates.emplace_back("hw.keyboard", "yes");
  updates.emplace_back("hw.mainKeys", "yes");
  updates.emplace_back("showDeviceFrame", "no");
  updates.emplace_back("skin.dynamic", "yes");
  updates.emplace_back("skin.name", FormatString("%dx%d", cfg.width, cfg.height));
  updates.emplace_back("hw.audioInput", "no");
  updates.emplace_back("hw.camera.back", "none");
  updates.emplace_back("hw.camera.front", "none");

  std::vector<bool> seen(updates.size(), false);
  std::vector<std::string> outLines;
  bool hasDataSize = false;

  size_t start = 0;
  while (start < text.size()) {
    size_t nl = text.find('\n', start);
    std::string line;
    if (nl == std::string::npos) {
      line = text.substr(start);
      start = text.size();
    } else {
      line = text.substr(start, nl - start);
      start = nl + 1;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();

    const size_t eq = line.find('=');
    if (eq == std::string::npos) {
      outLines.push_back(line);
      continue;
    }
    const std::string key = Trim(line.substr(0, eq));
    if (key == "skin.path") continue;  // remove legacy skin.path entries
    // "<temp>" points the data partition at a throwaway path; paired with a
    // persistent encryptionkey.img it produces Android's "Encryption
    // unsuccessful" screen on the next boot. Keep userdata in the AVD folder.
    if (key == "disk.dataPartition.path") continue;

    // Never shrink or resize an existing data partition on launch: the emulator
    // normalizes the size itself on first boot, and rewriting this key on every
    // start risks breaking the encrypted userdata pairing. Only seed 4096M when
    // the key is absent or empty.
    if (key == "disk.dataPartition.size") {
      const std::string value = Trim(line.substr(eq + 1));
      if (value.empty()) {
        outLines.push_back("disk.dataPartition.size=4096M");
      } else {
        outLines.push_back(line);
      }
      hasDataSize = true;
      continue;
    }

    bool replaced = false;
    for (size_t i = 0; i < updates.size(); ++i) {
      if (updates[i].first == key) {
        outLines.push_back(updates[i].first + "=" + updates[i].second);
        seen[i] = true;
        replaced = true;
        break;
      }
    }
    if (!replaced) outLines.push_back(line);
  }

  for (size_t i = 0; i < updates.size(); ++i) {
    if (!seen[i]) outLines.push_back(updates[i].first + "=" + updates[i].second);
  }
  if (!hasDataSize) outLines.push_back("disk.dataPartition.size=4096M");

  std::string out;
  out.reserve(text.size() + 512);
  for (const std::string& line : outLines) {
    out += line;
    out.push_back('\n');
  }

  if (!WriteTextFile(path, out)) {
    if (err) *err = "cannot write AVD config: " + path;
    return false;
  }
  return true;
}

bool ReadAvdConfigValue(const std::string& avdName, const std::string& key, std::string& out) {
  std::string text;
  if (!ReadTextFile(AvdConfigPath(avdName), text)) return false;

  size_t start = 0;
  while (start < text.size()) {
    size_t nl = text.find('\n', start);
    std::string line;
    if (nl == std::string::npos) {
      line = text.substr(start);
      start = text.size();
    } else {
      line = text.substr(start, nl - start);
      start = nl + 1;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    if (Trim(line.substr(0, eq)) == key) {
      out = Trim(line.substr(eq + 1));
      return true;
    }
  }
  return false;
}

}  // namespace vx
