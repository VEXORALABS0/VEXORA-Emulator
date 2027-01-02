// VEXORA Emulator - BlueStacks-5-parity guest feature backends.
// Location fix, video recorder, shared folder sync, multi-instance manager,
// synchronized input broadcast and the operation recorder (macro) store.
#include "bs_actions.h"

#include "adb_bridge.h"
#include "guest_ui.h"
#include "json_min.h"
#include "proc.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace vx {
namespace bs {

namespace {

// ---- small string helpers -------------------------------------------------

std::string LowerAscii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

bool EqualsNoCase(const std::string& a, const std::string& b) {
  return LowerAscii(a) == LowerAscii(b);
}

std::string Trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
  return s.substr(a, b - a);
}

std::vector<std::string> SplitLines(const std::string& text) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t nl = text.find('\n', start);
    if (nl == std::string::npos) {
      lines.push_back(text.substr(start));
      break;
    }
    std::string line = text.substr(start, nl - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.push_back(line);
    start = nl + 1;
  }
  return lines;
}

std::string BaseName(const std::string& path) {
  const size_t slash = path.find_last_of("\\/");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string StripExtJson(const std::string& name) {
  if (name.size() > 5 && EqualsNoCase(name.substr(name.size() - 5), ".json")) {
    return name.substr(0, name.size() - 5);
  }
  return name;
}

bool EndsWithNoCase(const std::string& s, const std::string& suffix) {
  if (s.size() < suffix.size()) return false;
  return EqualsNoCase(s.substr(s.size() - suffix.size()), suffix);
}

std::wstring BuildAdbCmd(const std::string& adbPath, const std::string& serial,
                         const std::vector<std::string>& args) {
  std::wstring cmd = QuoteArg(Widen(adbPath));
  if (!serial.empty()) {
    cmd += L" -s ";
    cmd += QuoteArg(Widen(serial));
  }
  for (const std::string& a : args) {
    cmd += L' ';
    cmd += QuoteArg(Widen(a));
  }
  return cmd;
}

std::string GetEnvA(const char* name) {
  char buf[2048];
  const DWORD n = GetEnvironmentVariableA(name, buf, static_cast<DWORD>(sizeof(buf)));
  if (n == 0 || n >= sizeof(buf)) return std::string();
  return std::string(buf, n);
}

// ---- filesystem helpers ---------------------------------------------------

bool RemoveDirRecursiveW(const std::wstring& dir) {
  WIN32_FIND_DATAW fd{};
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      const std::wstring name(fd.cFileName);
      if (name == L"." || name == L"..") continue;
      const std::wstring child = dir + L"\\" + name;
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        RemoveDirRecursiveW(child);
      } else {
        SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(child.c_str());
      }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
  return RemoveDirectoryW(dir.c_str()) != 0;
}

// Counts regular files under dir (recursive) for the shared-folder push summary.
int CountFilesRecursiveW(const std::wstring& dir) {
  int count = 0;
  WIN32_FIND_DATAW fd{};
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    const std::wstring name(fd.cFileName);
    if (name == L"." || name == L"..") continue;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      count += CountFilesRecursiveW(dir + L"\\" + name);
    } else {
      ++count;
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return count;
}

// Best-effort recursive directory copy; skips live-emulator *.lock files.
bool CopyDirRecursiveW(const std::wstring& src, const std::wstring& dst) {
  if (!CreateDirectoryW(dst.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
    return false;
  }
  WIN32_FIND_DATAW fd{};
  HANDLE h = FindFirstFileW((src + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return true;
  do {
    const std::wstring name(fd.cFileName);
    if (name == L"." || name == L"..") continue;
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      CopyDirRecursiveW(src + L"\\" + name, dst + L"\\" + name);
    } else {
      if (EndsWithNoCase(Narrow(name), ".lock")) continue;
      const std::wstring from = src + L"\\" + name;
      const std::wstring to = dst + L"\\" + name;
      SetFileAttributesW(to.c_str(), FILE_ATTRIBUTE_NORMAL);
      CopyFileW(from.c_str(), to.c_str(), FALSE);
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return true;
}

// Replaces "key = value" (or appends it) in a flat AVD ini file.
std::string SetIniValue(const std::string& text, const std::string& key, const std::string& value) {
  std::vector<std::string> lines = SplitLines(text);
  bool replaced = false;
  for (std::string& line : lines) {
    const std::string t = Trim(line);
    if (t.empty() || t[0] == '#' || t[0] == '[') continue;
    const size_t eq = t.find('=');
    if (eq == std::string::npos) continue;
    if (Trim(t.substr(0, eq)) == key) {
      line = key + "=" + value;
      replaced = true;
    }
  }
  std::string out;
  for (size_t i = 0; i < lines.size(); ++i) {
    if (i == 0 && lines[i].empty()) continue;
    out += lines[i];
    out += '\n';
  }
  if (!replaced) out += key + "=" + value + "\n";
  return out;
}

std::string AvdHome() {
  const std::string env = Trim(GetEnvA("ANDROID_AVD_HOME"));
  if (!env.empty()) return env;
  const std::string home = Trim(GetEnvA("USERPROFILE"));
  if (home.empty()) return std::string();
  return JoinPath(JoinPath(home, ".android"), "avd");
}

bool IsSafeAvdName(const std::string& name) {
  if (name.empty() || name.size() > 48) return false;
  if (name[0] == '.' || name[0] == ' ') return false;
  for (char c : name) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (!(std::isalnum(u) || c == '_' || c == '-' || c == '.')) return false;
  }
  return true;
}

// ---- shared state ---------------------------------------------------------

struct MacroOp {
  enum class Type { Tap, Swipe, Key };
  Type type = Type::Tap;
  int t = 0;  // ms since recording start
  float x = 0.0f, y = 0.0f;
  float x2 = 0.0f, y2 = 0.0f;
  int durationMs = 0;
  int key = 0;
};

struct PendingGesture {
  bool active = false;
  float x0 = 0.0f, y0 = 0.0f;
  float lastX = 0.0f, lastY = 0.0f;
  int t0 = 0;
};

struct State {
  std::mutex mu;
  AdbBridge* adb = nullptr;
  LogFn log;
  ToastFn toast;
  std::string exeDir;
  std::string engineDir;
  std::string emulatorPath;
  std::string primaryAvd;
  std::string adbExe;
  std::string primarySerial;

  // Macro recorder.
  std::atomic<bool> recording{false};
  std::atomic<bool> playing{false};
  std::atomic<bool> stopPlayback{false};
  std::atomic<uint64_t> recStartMs{0};
  std::mutex macroMu;
  std::vector<MacroOp> recOps;
  std::array<PendingGesture, 16> pending{};
  std::string playingName;
  int wmW = 0, wmH = 0;  // cached `adb shell wm size` for macro playback

  // Video recorder.
  std::atomic<bool> videoRecording{false};
  std::mutex videoMu;
  std::string videoOutDir;
};

State& S() {
  static State state;
  return state;
}

std::string AdbExePath() {
  State& st = S();
  std::lock_guard<std::mutex> lock(st.mu);
  if (!st.adbExe.empty()) return st.adbExe;
  if (st.adb && st.adb->Configured()) {
    const std::string p = st.adb->AdbPath();
    if (!p.empty()) {
      st.adbExe = p;
      return p;
    }
  }
  if (!st.engineDir.empty()) {
    const std::string p = JoinPath(JoinPath(st.engineDir, "platform-tools"), "adb.exe");
    if (FileExists(p)) {
      st.adbExe = p;
      return p;
    }
  }
  return "adb";
}

// Runs adb against an explicit serial (not the primary bridge).
int RunAdbSerial(const std::string& serial, const std::vector<std::string>& args, std::string* out,
                 DWORD timeoutMs) {
  const ProcResult r = RunProcess(BuildAdbCmd(AdbExePath(), serial, args), {}, timeoutMs);
  if (out) *out = r.out + r.err;
  return r.launched ? r.exitCode : -1;
}

void PostLog(const std::string& line) {
  LogFn fn;
  {
    State& st = S();
    std::lock_guard<std::mutex> lock(st.mu);
    fn = st.log;
  }
  if (fn) {
    try {
      fn(line);
    } catch (...) {
    }
  }
}

void PostToast(const std::string& text, int kind) {
  ToastFn fn;
  {
    State& st = S();
    std::lock_guard<std::mutex> lock(st.mu);
    fn = st.toast;
  }
  if (fn) {
    try {
      fn(text, kind);
    } catch (...) {
    }
  }
}

// Returns the bound bridge only when it is configured; logs otherwise.
AdbBridge* RequireAdb() {
  State& st = S();
  AdbBridge* adb = nullptr;
  {
    std::lock_guard<std::mutex> lock(st.mu);
    adb = st.adb;
  }
  if (!adb || !adb->Configured()) {
    PostLog("bs: adb bridge not configured");
    PostToast("Engine is not running", 2);
    return nullptr;
  }
  return adb;
}

// ---- macro file helpers ---------------------------------------------------

std::string MacroDir() {
  std::string exe;
  {
    State& st = S();
    std::lock_guard<std::mutex> lock(st.mu);
    exe = st.exeDir;
  }
  const std::string dir = (exe.empty() ? std::string("macros") : JoinPath(exe, "macros"));
  EnsureDir(dir);
  return dir;
}

bool PathInsideMacroDir(const std::string& path) {
  const std::string dir = LowerAscii(MacroDir());
  const std::string p = LowerAscii(path);
  if (p.size() <= dir.size()) return false;
  if (p.compare(0, dir.size(), dir) != 0) return false;
  if (p[dir.size()] != '\\' && p[dir.size()] != '/') return false;
  if (p.find("..") != std::string::npos) return false;
  return EndsWithNoCase(p, ".json");
}

bool WriteMacroFile(const std::string& path, const std::string& name, const std::string& created,
                    int durationMs, const std::vector<MacroOp>& ops) {
  json::Value root = json::Value::MakeObject();
  root.Set("version", json::Value::MakeNumber(1));
  root.Set("name", json::Value::MakeString(name));
  root.Set("created", json::Value::MakeString(created));
  root.Set("durationMs", json::Value::MakeNumber(durationMs));
  json::Value events = json::Value::MakeArray();
  for (const MacroOp& op : ops) {
    json::Value e = json::Value::MakeObject();
    e.Set("t", json::Value::MakeNumber(op.t));
    if (op.type == MacroOp::Type::Tap) {
      e.Set("kind", json::Value::MakeString("tap"));
      e.Set("x", json::Value::MakeNumber(op.x));
      e.Set("y", json::Value::MakeNumber(op.y));
    } else if (op.type == MacroOp::Type::Swipe) {
      e.Set("kind", json::Value::MakeString("swipe"));
      e.Set("x", json::Value::MakeNumber(op.x));
      e.Set("y", json::Value::MakeNumber(op.y));
      e.Set("x2", json::Value::MakeNumber(op.x2));
      e.Set("y2", json::Value::MakeNumber(op.y2));
      e.Set("durationMs", json::Value::MakeNumber(op.durationMs));
    } else {
      e.Set("kind", json::Value::MakeString("key"));
      e.Set("key", json::Value::MakeNumber(op.key));
    }
    events.Push(std::move(e));
  }
  root.Set("events", std::move(events));
  return WriteTextFile(path, root.Dump());
}

bool LoadMacroFile(const std::string& path, std::vector<MacroOp>& ops, int& durationMs) {
  ops.clear();
  durationMs = 0;
  std::string text;
  if (!ReadTextFile(path, text)) return false;
  json::Value root;
  if (!json::Value::Parse(text, root) || !root.IsObject()) return false;
  durationMs = static_cast<int>(root.Num("durationMs", 0.0));
  const json::Value* events = root.Find("events");
  if (!events || !events->IsArray()) return false;
  int maxT = 0;
  for (const json::Value& e : events->items) {
    if (!e.IsObject()) continue;
    MacroOp op;
    op.t = static_cast<int>(e.Num("t", 0.0));
    std::string type = e.Str("kind");
    if (type.empty()) type = e.Str("type");  // accept the earlier schema spelling
    if (type == "tap") {
      op.type = MacroOp::Type::Tap;
      op.x = static_cast<float>(e.Num("x", 0.0));
      op.y = static_cast<float>(e.Num("y", 0.0));
    } else if (type == "swipe") {
      op.type = MacroOp::Type::Swipe;
      op.x = static_cast<float>(e.Num("x", 0.0));
      op.y = static_cast<float>(e.Num("y", 0.0));
      op.x2 = static_cast<float>(e.Num("x2", 0.0));
      op.y2 = static_cast<float>(e.Num("y2", 0.0));
      op.durationMs = static_cast<int>(e.Num("durationMs", 200.0));
    } else if (type == "key") {
      op.type = MacroOp::Type::Key;
      op.key = static_cast<int>(e.Num("key", 0.0));
    } else {
      continue;
    }
    if (op.t > maxT) maxT = op.t;
    ops.push_back(op);
  }
  if (durationMs < maxT) durationMs = maxT;
  return true;
}

// ---- screen size (for macro playback) -------------------------------------

bool ParseWmSize(const std::string& out, int& w, int& h) {
  int pw = 0, ph = 0;
  for (const std::string& line : SplitLines(out)) {
    const size_t pos = line.find("size:");
    if (pos == std::string::npos) continue;
    int a = 0, b = 0;
    if (std::sscanf(line.c_str() + pos + 5, " %dx%d", &a, &b) == 2 && a > 0 && b > 0) {
      if (line.find("Override") != std::string::npos) {
        w = a;
        h = b;
        return true;
      }
      pw = a;
      ph = b;
    }
  }
  if (pw > 0 && ph > 0) {
    w = pw;
    h = ph;
    return true;
  }
  return false;
}

int ToPxX(float nx, int w) {
  long long r = std::llround(static_cast<double>(nx) * static_cast<double>(w));
  if (r < 0) r = 0;
  if (r > w - 1) r = w - 1;
  return static_cast<int>(r);
}

int ToPxY(float ny, int h) {
  long long r = std::llround(static_cast<double>(ny) * static_cast<double>(h));
  if (r < 0) r = 0;
  if (r > h - 1) r = h - 1;
  return static_cast<int>(r);
}

// ---- adb device list ------------------------------------------------------

struct DeviceEntry {
  std::string serial;
  std::string state;
};

std::vector<DeviceEntry> AdbDevices() {
  std::vector<DeviceEntry> out;
  std::string text;
  RunAdbSerial("", {"devices"}, &text, 5000);
  for (const std::string& line : SplitLines(text)) {
    const std::string t = Trim(line);
    if (t.empty() || t.rfind("List of devices", 0) == 0 || t[0] == '*') continue;
    const size_t tab = t.find('\t');
    if (tab == std::string::npos) continue;
    DeviceEntry d;
    d.serial = t.substr(0, tab);
    d.state = Trim(t.substr(tab + 1));
    out.push_back(d);
  }
  return out;
}

std::string EmulatorAvdName(const std::string& serial) {
  std::string out;
  RunAdbSerial(serial, {"emu", "avd", "name"}, &out, 5000);
  for (const std::string& line : SplitLines(out)) {
    const std::string t = Trim(line);
    if (t.empty()) continue;
    if (t == "OK" || t == "KO" || t.rfind("error", 0) == 0) continue;
    return t;
  }
  return std::string();
}

bool EmulatorPortInUse(int port) {
  const std::string serial = "emulator-" + std::to_string(port);
  for (const DeviceEntry& d : AdbDevices()) {
    if (EqualsNoCase(d.serial, serial)) return true;
  }
  return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// Init
// ---------------------------------------------------------------------------

void Init(AdbBridge* adb, LogFn log, ToastFn toast, const std::string& exeDir,
          const std::string& engineDir, const std::string& emulatorPath,
          const std::string& primaryAvd) {
  State& st = S();
  std::string adbExe;
  std::string serial;
  if (adb) {
    if (adb->Configured()) adbExe = adb->AdbPath();
    serial = adb->Serial();
  }
  if (adbExe.empty() && !engineDir.empty()) {
    const std::string candidate = JoinPath(JoinPath(engineDir, "platform-tools"), "adb.exe");
    if (FileExists(candidate)) adbExe = candidate;
  }
  std::lock_guard<std::mutex> lock(st.mu);
  st.adb = adb;
  st.log = std::move(log);
  st.toast = std::move(toast);
  st.exeDir = exeDir;
  st.engineDir = engineDir;
  st.emulatorPath = emulatorPath;
  st.primaryAvd = primaryAvd;
  st.adbExe = adbExe;
  st.primarySerial = serial;
  if (!exeDir.empty()) {
    EnsureDir(JoinPath(exeDir, "share"));
    EnsureDir(JoinPath(exeDir, "macros"));
  }
}

// ---------------------------------------------------------------------------
// Location
// ---------------------------------------------------------------------------

void SetLocation(double lat, double lon) {
  if (!std::isfinite(lat) || !std::isfinite(lon) || lat < -90.0 || lat > 90.0 || lon < -180.0 ||
      lon > 180.0) {
    PostLog(FormatString("location: rejected out-of-range lat=%.6f lon=%.6f", lat, lon));
    PostToast("Invalid coordinates (lat -90..90, lon -180..180)", 3);
    return;
  }
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  const std::string lonStr = FormatString("%.6f", lon);
  const std::string latStr = FormatString("%.6f", lat);
  adb->EnqueueJob([adb, lat, lon, lonStr, latStr]() {
    std::string out;
    const int code = adb->Run({"emu", "geo", "fix", lonStr, latStr}, &out, 8000);
    const std::string reply = Trim(out);
    const bool ok = (code == 0) && reply.find("KO") == std::string::npos;
    if (ok) {
      PostLog("location set: " + latStr + "," + lonStr);
      PostToast("Location set: " + latStr + ", " + lonStr, 1);
    } else {
      PostLog(FormatString("location set failed (exit %d): %s", code, reply.c_str()));
      PostToast("Location update failed", 3);
    }
  });
}

// ---------------------------------------------------------------------------
// Video recorder
// ---------------------------------------------------------------------------

namespace {
const char kVideoRemote[] = "/sdcard/vexora_rec.mp4";
}

bool IsVideoRecording() {
  return S().videoRecording.load();
}

void StartVideoRecord(const std::string& outDir) {
  State& st = S();
  if (st.videoRecording.exchange(true)) return;  // already recording
  if (outDir.empty()) {
    st.videoRecording.store(false);
    PostLog("screen recording failed: output directory not set");
    PostToast("Recording folder not available", 3);
    return;
  }
  AdbBridge* adb = RequireAdb();
  if (!adb) {
    st.videoRecording.store(false);
    return;
  }
  EnsureDir(outDir);
  {
    std::lock_guard<std::mutex> lock(st.videoMu);
    st.videoOutDir = outDir;
  }
  adb->EnqueueJob([adb]() {
    State& s = S();
    std::string out;
    // Remove any leftover recording from an interrupted session.
    adb->Run({"shell", "rm", "-f", kVideoRemote}, nullptr, 5000);
    // Background screenrecord on the guest so the adb shell returns at once.
    const int code = adb->Run(
        {"shell", "screenrecord --time-limit 180 /sdcard/vexora_rec.mp4 >/dev/null 2>&1 &"}, &out,
        8000);
    SleepMs(700);  // let the recorder exit early if it cannot start
    std::string pidOut;
    const int pidCode = adb->Run({"shell", "pidof", "screenrecord"}, &pidOut, 5000);
    const std::string pids = Trim(pidOut);
    const std::string pidLower = LowerAscii(pidOut);
    const bool pidMissingTool = pidLower.find("not found") != std::string::npos;
    const bool pidAlive = (pidCode == 0) && !pids.empty();
    if (code == 0 && (pidAlive || pidMissingTool)) {
      PostLog("screen recording started");
      PostToast("Screen recording started", 1);
    } else {
      adb->Run({"shell", "rm", "-f", kVideoRemote}, nullptr, 5000);
      s.videoRecording.store(false);
      PostLog("screen recording failed to start: " + Trim(out + " " + pidOut));
      PostToast("Screen recording failed to start", 3);
    }
  });
}

void StopVideoRecord(const std::string& outDir) {
  State& st = S();
  if (!st.videoRecording.exchange(false)) return;  // not recording
  std::string dir;
  {
    std::lock_guard<std::mutex> lock(st.videoMu);
    dir = outDir.empty() ? st.videoOutDir : outDir;
  }
  if (dir.empty()) dir = ".";
  EnsureDir(dir);
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  adb->EnqueueJob([adb, dir]() {
    // SIGINT lets screenrecord finalize the MP4 muxer before pulling.
    adb->Run({"shell", "pkill -INT screenrecord || kill -2 $(pidof screenrecord)"}, nullptr, 8000);
    SleepMs(800);
    const std::string dest = JoinPath(dir, "vexora_rec_" + TimestampForFile() + ".mp4");
    std::string out;
    const int pullCode = adb->Run({"pull", kVideoRemote, dest}, &out, 30000);
    const bool ok = (pullCode == 0) && FileExists(dest);
    adb->Run({"shell", "rm", "-f", kVideoRemote}, nullptr, 5000);
    if (ok) {
      PostLog("screen recording saved: " + dest);
      PostToast("Recording saved: " + BaseName(dest), 1);
    } else {
      PostLog(FormatString("screen recording failed to save (exit %d): %s", pullCode,
                           Trim(out).c_str()));
      PostToast("Recording could not be saved", 3);
    }
  });
}

// ---------------------------------------------------------------------------
// Shared folder
// ---------------------------------------------------------------------------

namespace {
const char kShareRemote[] = "/sdcard/Download/VEXORA Shared";
}

std::string SharedFolderPath() {
  std::string exe;
  {
    State& st = S();
    std::lock_guard<std::mutex> lock(st.mu);
    exe = st.exeDir;
  }
  const std::string dir = exe.empty() ? std::string("share") : JoinPath(exe, "share");
  EnsureDir(dir);
  return dir;
}

void PushSharedFolder(const std::string& hostDir) {
  const std::string src = hostDir.empty() ? SharedFolderPath() : hostDir;
  if (!DirExists(src)) {
    PostLog("shared folder push failed: host folder missing: " + src);
    PostToast("Shared folder not found", 3);
    return;
  }
  const int fileCount = CountFilesRecursiveW(Widen(src));
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  adb->EnqueueJob([adb, src, fileCount]() {
    std::string out;
    const std::string mkdirCmd = std::string("mkdir -p \"") + kShareRemote + "\"";
    adb->Run({"shell", mkdirCmd}, nullptr, 5000);
    const int code = adb->Run({"push", src + "/.", std::string(kShareRemote) + "/"}, &out,
                              120000);
    const std::string reply = Trim(out);
    const bool ok = (code == 0) && LowerAscii(reply).find("error") == std::string::npos &&
                    LowerAscii(reply).find("failed") == std::string::npos;
    if (ok) {
      PostLog(FormatString("shared folder pushed: %d file(s)", fileCount));
      PostToast("Shared folder pushed to guest", 1);
    } else {
      PostLog(FormatString("shared folder push failed (exit %d): %s", code, reply.c_str()));
      PostToast("Shared folder push failed", 3);
    }
  });
}

void PullSharedFolder(const std::string& hostDir) {
  const std::string dst = hostDir.empty() ? SharedFolderPath() : hostDir;
  EnsureDir(dst);
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  adb->EnqueueJob([adb, dst]() {
    std::string out;
    const int code = adb->Run({"pull", std::string(kShareRemote) + "/.", dst}, &out, 120000);
    const std::string reply = Trim(out);
    const std::string lower = LowerAscii(reply);
    const bool ok = (code == 0) && lower.find("error") == std::string::npos &&
                    reply.find("does not exist") == std::string::npos;
    if (ok) {
      PostLog("shared folder pulled: " + dst);
      PostToast("Shared folder pulled to PC", 1);
    } else {
      PostLog(FormatString("shared folder pull failed (exit %d): %s", code, reply.c_str()));
      PostToast("Shared folder pull failed", 3);
    }
  });
}

void SyncSharedFolder(const std::string& hostDir) {
  const std::string dir = hostDir.empty() ? SharedFolderPath() : hostDir;
  EnsureDir(dir);
  PushSharedFolder(dir);
  PullSharedFolder(dir);
}

void FreeRam() {
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  adb->EnqueueJob([adb]() {
    std::string out;
    adb->Run({"shell", "am", "kill-all"}, nullptr, 5000);
    adb->Run({"shell", "pm", "trim-caches", "9999999999"}, &out, 10000);
    adb->Run({"shell", "sh", "-c",
             "for f in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do "
             "echo performance > $f 2>/dev/null; done"}, nullptr, 5000);
    PostLog("game boost: background apps killed, caches trimmed, performance governor requested");
    PostToast("Game Boost applied", 2);
  });
}

// ---- Root on/off -----------------------------------------------------------

void SetRootEnabled(bool enabled) {
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  adb->EnqueueJob([adb, enabled]() {
    std::string out;
    if (enabled) {
      const int code = adb->Run({"root"}, &out, 8000);
      PostLog(FormatString("root: adb root (exit %d): %s", code, Trim(out).c_str()));
      PostToast(code == 0 ? "Root enabled (adb root)" : "Root enable failed", code == 0 ? 1 : 3);
    } else {
      const int code = adb->Run({"unroot"}, &out, 8000);
      PostLog(FormatString("root: adb unroot (exit %d): %s", code, Trim(out).c_str()));
      PostToast(code == 0 ? "Root disabled (adb unroot)" : "Root disable failed", code == 0 ? 1 : 3);
    }
  });
}

bool IsRootEnabled() {
  AdbBridge* adb = RequireAdb();
  if (!adb) return false;
  std::string out;
  const int code = adb->Run({"shell", "id"}, &out, 5000);
  return code == 0 && out.find("uid=0") != std::string::npos;
}

// ---- XAPK / split-APK install --------------------------------------------

void InstallXapk(const std::string& path) {
  if (path.empty() || !FileExists(path)) {
    PostLog("xapk: file not found: " + path);
    PostToast("XAPK file not found", 3);
    return;
  }
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  const std::string tmpDir = JoinPath(GetEnvA("TEMP").empty() ? std::string("C:\\Temp") : GetEnvA("TEMP"),
                                      "vexora_xapk");
  RemoveDirRecursiveW(Widen(tmpDir));
  EnsureDir(tmpDir);

  // Extract via PowerShell Expand-Archive.
  const std::wstring psCmd = L"powershell -NoProfile -Command \"Expand-Archive -LiteralPath '" +
                             Widen(path) + L"' -DestinationPath '" + Widen(tmpDir) + L"' -Force\"";
  const ProcResult ext = RunProcess(psCmd, "", 120000);
  if (!ext.launched || ext.exitCode != 0) {
    PostLog("xapk: extract failed: " + Trim(ext.err));
    PostToast("XAPK extract failed", 3);
    return;
  }

  // Collect split APKs + OBB dir.
  std::vector<std::string> apks;
  std::string obbSrc;
  WIN32_FIND_DATAW fd{};
  HANDLE h = FindFirstFileW(Widen(JoinPath(tmpDir, "*.apk")).c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      apks.push_back(JoinPath(tmpDir, Narrow(fd.cFileName)));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  // Also search one level deep for split apks.
  WIN32_FIND_DATAW dd{};
  HANDLE hd = FindFirstFileW(Widen(JoinPath(tmpDir, "*")).c_str(), &dd);
  if (hd != INVALID_HANDLE_VALUE) {
    do {
      if (!(dd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
      const std::string name = Narrow(dd.cFileName);
      if (name == "." || name == "..") continue;
      const std::string sub = JoinPath(tmpDir, name);
      WIN32_FIND_DATAW fd2{};
      HANDLE h2 = FindFirstFileW(Widen(JoinPath(sub, "*.apk")).c_str(), &fd2);
      if (h2 != INVALID_HANDLE_VALUE) {
        do {
          apks.push_back(JoinPath(sub, Narrow(fd2.cFileName)));
        } while (FindNextFileW(h2, &fd2));
        FindClose(h2);
      }
      // OBB folder?
      if (LowerAscii(name) == "android" || LowerAscii(name) == "obb") {
        obbSrc = sub;
      }
      // deeper: Android/obb/<pkg>
      const std::string obbCandidate = JoinPath(JoinPath(sub, "obb"), "");
      if (DirExists(obbCandidate)) obbSrc = obbCandidate;
    } while (FindNextFileW(hd, &dd));
    FindClose(hd);
  }

  if (apks.empty()) {
    PostLog("xapk: no APKs found in bundle");
    PostToast("No APKs in XAPK", 3);
    return;
  }

  adb->EnqueueJob([adb, apks, obbSrc, tmpDir]() {
    // Build install-multiple command.
    std::vector<std::string> args = {"install-multiple", "-r"};
    for (const std::string& a : apks) args.push_back(a);
    std::string out;
    const int code = adb->Run(args, &out, 300000);
    const bool ok = (code == 0);
    PostLog(FormatString("xapk: install-multiple (exit %d): %s", code, Trim(out).c_str()));
    PostToast(ok ? "XAPK installed" : "XAPK install failed", ok ? 1 : 3);

    // Push OBB if present.
    if (!obbSrc.empty() && DirExists(obbSrc)) {
      std::string o;
      adb->Run({"push", obbSrc + "/.", "/sdcard/Android/obb/"}, &o, 300000);
      PostLog("xapk: OBB pushed from " + obbSrc);
    }
    // Cleanup temp.
    RemoveDirRecursiveW(Widen(tmpDir));
  });
}

// ---------------------------------------------------------------------------
// Multi-instance manager
// ---------------------------------------------------------------------------

bool IsPrimaryAvd(const std::string& avdName) {
  std::string primary;
  {
    State& st = S();
    std::lock_guard<std::mutex> lock(st.mu);
    primary = st.primaryAvd;
  }
  return !primary.empty() && EqualsNoCase(avdName, primary);
}

std::vector<InstanceInfo> ListInstances() {
  std::vector<InstanceInfo> result;
  const std::vector<std::string> names = guest::ListAvds();
  // Running emulators: resolve each `emulator-*` device's AVD name via `emu avd name`.
  std::vector<std::pair<std::string, std::string>> resolved;  // (avdName, serial)
  std::vector<std::string> unresolved;                        // serials whose AVD name did not resolve
  for (const DeviceEntry& d : AdbDevices()) {
    if (d.state != "device") continue;
    if (d.serial.rfind("emulator-", 0) != 0) continue;
    const std::string avd = EmulatorAvdName(d.serial);
    if (!avd.empty()) {
      resolved.emplace_back(avd, d.serial);
    } else {
      unresolved.push_back(d.serial);
    }
  }
  for (const std::string& name : names) {
    InstanceInfo info;
    info.name = name;
    for (const auto& r : resolved) {
      if (EqualsNoCase(r.first, name)) {
        info.serial = r.second;
        break;
      }
    }
    info.running = !info.serial.empty();
    info.primary = IsPrimaryAvd(name);
    result.push_back(info);
  }
  // Running AVDs without an ini entry still show up.
  for (const auto& r : resolved) {
    bool found = false;
    for (const InstanceInfo& info : result) {
      if (EqualsNoCase(info.name, r.first)) {
        found = true;
        break;
      }
    }
    if (!found) {
      InstanceInfo info;
      info.name = r.first;
      info.serial = r.second;
      info.running = true;
      info.primary = IsPrimaryAvd(r.first);
      result.push_back(info);
    }
  }
  // Serial whose AVD name could not be read: still expose the running slot.
  for (const std::string& serial : unresolved) {
    InstanceInfo info;
    info.name = "<unknown>";
    info.serial = serial;
    info.running = true;
    info.primary = false;
    result.push_back(info);
  }
  std::stable_sort(result.begin(), result.end(), [](const InstanceInfo& a, const InstanceInfo& b) {
    if (a.primary != b.primary) return a.primary;
    const std::string la = LowerAscii(a.name);
    const std::string lb = LowerAscii(b.name);
    if (la != lb) return la < lb;
    return a.serial < b.serial;
  });
  return result;
}

bool StartInstance(const std::string& avdName, std::string& err) {
  err.clear();
  const std::string avd = Trim(avdName);
  if (!IsSafeAvdName(avd)) {
    err = "invalid AVD name";
    return false;
  }
  std::string avdHome, emuExe, engineDir;
  {
    State& st = S();
    std::lock_guard<std::mutex> lock(st.mu);
    emuExe = st.emulatorPath;
    engineDir = st.engineDir;
  }
  avdHome = AvdHome();
  if (avdHome.empty() || !FileExists(JoinPath(avdHome, avd + ".ini"))) {
    err = "AVD not found: " + avd;
    return false;
  }
  if (emuExe.empty() && !engineDir.empty()) {
    emuExe = JoinPath(JoinPath(engineDir, "emulator"), "emulator.exe");
  }
  if (emuExe.empty() || !FileExists(emuExe)) {
    err = "emulator.exe not found";
    return false;
  }

  // Pick the first free even console port from 5556 upward (5554 is the primary).
  int port = 5556;
  for (; port <= 5584; port += 2) {
    if (!EmulatorPortInUse(port)) break;
  }
  if (port > 5584) {
    err = "no free emulator port (5556..5584)";
    return false;
  }

  std::vector<std::string> args = {
      "-avd", avd,
      "-port", std::to_string(port),
      "-gpu", "angle_indirect",
      "-no-snapshot-save",
      "-no-metrics",
      "-netdelay", "none",
      "-netspeed", "full",
  };

  std::wstring cmd = QuoteArg(Widen(emuExe));
  for (const std::string& a : args) {
    cmd += L' ';
    cmd += QuoteArg(Widen(a));
  }
  const std::wstring wEngine = Widen(engineDir);
  if (!wEngine.empty()) {
    SetEnvironmentVariableW(L"ANDROID_SDK_ROOT", wEngine.c_str());
    SetEnvironmentVariableW(L"ANDROID_HOME", wEngine.c_str());
  }
  std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
  cmdBuf.push_back(L'\0');
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  // Detached own process group so the secondary instance outlives this shell
  // and never attaches to its console.
  const BOOL ok = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                                 DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr,
                                 wEngine.empty() ? nullptr : wEngine.c_str(), &si, &pi);
  if (!ok) {
    const DWORD gle = GetLastError();
    err = FormatString("failed to launch emulator (Win32 error %lu)", gle);
    PostLog("multi: " + err);
    PostToast("Failed to start instance " + avd, 3);
    return false;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  PostLog(FormatString("instance started: %s on emulator-%d", avd.c_str(), port));
  PostToast("Starting " + avd + " on emulator-" + std::to_string(port), 1);
  return true;
}

void StopInstance(const std::string& serial) {
  const std::string s = Trim(serial);
  if (s.empty()) return;
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  adb->EnqueueJob([s]() {
    // Failures are ignored: the instance may already be gone.
    RunAdbSerial(s, {"emu", "kill"}, nullptr, 8000);
    PostLog("instance stopped: " + s);
    PostToast("Stopped " + s, 1);
  });
}

bool CreateInstance(const std::string& baseAvd, const std::string& newName, std::string& err) {
  err.clear();
  const std::string base = Trim(baseAvd);
  const std::string name = Trim(newName);
  if (!IsSafeAvdName(name)) {
    err = "invalid new AVD name";
    return false;
  }
  std::string engineDir;
  {
    State& st = S();
    std::lock_guard<std::mutex> lock(st.mu);
    engineDir = st.engineDir;
  }
  const std::string avdHome = AvdHome();
  if (avdHome.empty()) {
    err = "cannot resolve AVD home";
    return false;
  }
  const std::string newIniPath = JoinPath(avdHome, name + ".ini");
  const std::string newDir = JoinPath(avdHome, name + ".avd");
  if (FileExists(newIniPath) || DirExists(newDir)) {
    err = "AVD already exists: " + name;
    return false;
  }

  // Preferred: avdmanager.bat from the Android command-line tools.
  if (!engineDir.empty()) {
    const std::string bat =
        JoinPath(engineDir, "cmdline-tools\\latest\\bin\\avdmanager.bat");
    if (FileExists(bat)) {
      const std::wstring cmd = L"cmd.exe /c call " + QuoteArg(Widen(bat)) + L" create avd -n " +
                               QuoteArg(Widen(name)) + L" -k " +
                               QuoteArg(L"system-images;android-28;default;x86_64") +
                               L" -d pixel --force";
      const ProcResult r = RunProcess(cmd, "no\n", 60000, Widen(engineDir));
      if (r.launched && r.exitCode == 0 && FileExists(newIniPath)) {
        PostLog("instance created (avdmanager): " + name);
        PostToast("Instance created: " + name, 1);
        return true;
      }
      PostLog(FormatString("avdmanager create failed (exit %d), cloning base instead: %s",
                           r.exitCode, Trim(r.err).c_str()));
      // Clear any partial output before the clone fallback.
      if (FileExists(newIniPath)) {
        SetFileAttributesW(Widen(newIniPath).c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(Widen(newIniPath).c_str());
      }
      if (DirExists(newDir)) RemoveDirRecursiveW(Widen(newDir));
    }
  }

  // Fallback: recursive copy of the base .ini + .avd tree, names rewritten.
  const std::string baseIniPath = JoinPath(avdHome, base + ".ini");
  const std::string baseDir = JoinPath(avdHome, base + ".avd");
  if (!FileExists(baseIniPath) || !DirExists(baseDir)) {
    err = "base AVD not found: " + base;
    return false;
  }
  if (!CopyDirRecursiveW(Widen(baseDir), Widen(newDir))) {
    RemoveDirRecursiveW(Widen(newDir));
    err = "cannot copy base AVD directory";
    return false;
  }
  std::string baseIni;
  std::string baseConfig;
  if (!ReadTextFile(baseIniPath, baseIni) ||
      !ReadTextFile(JoinPath(newDir, "config.ini"), baseConfig)) {
    RemoveDirRecursiveW(Widen(newDir));
    err = "cannot read base AVD files";
    return false;
  }
  std::string newIni = SetIniValue(baseIni, "path", newDir);
  newIni = SetIniValue(newIni, "path.rel", "avd\\" + name + ".avd");
  std::string newConfig = SetIniValue(baseConfig, "avd.name", name);
  newConfig = SetIniValue(newConfig, "avd.id", name);
  newConfig = SetIniValue(newConfig, "avd.ini.displayname", name);
  if (!WriteTextFile(newIniPath, newIni) ||
      !WriteTextFile(JoinPath(newDir, "config.ini"), newConfig)) {
    RemoveDirRecursiveW(Widen(newDir));
    DeleteFileW(Widen(newIniPath).c_str());
    err = "cannot write cloned AVD files";
    return false;
  }
  if (!FileExists(newIniPath)) {
    RemoveDirRecursiveW(Widen(newDir));
    err = "failed to create " + name + ".ini";
    return false;
  }
  PostLog("instance created (clone): " + name + " <- " + base);
  PostToast("Instance created: " + name, 1);
  return true;
}

void DeleteInstance(const std::string& avdName) {
  const std::string name = Trim(avdName);
  if (!IsSafeAvdName(name)) {
    PostLog("multi: delete rejected (invalid name)");
    PostToast("Invalid AVD name", 3);
    return;
  }
  if (IsPrimaryAvd(name)) {
    PostLog("multi: refusing to delete primary AVD " + name);
    PostToast("Cannot delete the primary AVD", 2);
    return;
  }
  // Refuse when the instance is currently running.
  for (const InstanceInfo& info : ListInstances()) {
    if (EqualsNoCase(info.name, name) && info.running) {
      PostLog("multi: refusing to delete running AVD " + name);
      PostToast("Stop " + name + " before deleting it", 2);
      return;
    }
  }
  const std::string avdHome = AvdHome();
  if (avdHome.empty()) return;
  const std::string iniPath = JoinPath(avdHome, name + ".ini");
  const std::string dirPath = JoinPath(avdHome, name + ".avd");
  if (!FileExists(iniPath) && !DirExists(dirPath)) {
    PostLog("multi: AVD not found for delete: " + name);
    PostToast("AVD not found: " + name, 3);
    return;
  }
  if (FileExists(iniPath)) {
    SetFileAttributesW(Widen(iniPath).c_str(), FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Widen(iniPath).c_str());
  }
  if (DirExists(dirPath)) RemoveDirRecursiveW(Widen(dirPath));
  PostLog("multi: deleted AVD " + name);
  PostToast("Instance deleted: " + name, 1);
}

// ---------------------------------------------------------------------------
// Synchronize input across running instances
// ---------------------------------------------------------------------------

void BroadcastKey(int keyCode) {
  AdbBridge* adb = RequireAdb();
  if (!adb) return;
  adb->EnqueueJob([keyCode]() {
    int sent = 0;
    for (const DeviceEntry& d : AdbDevices()) {
      if (d.state != "device") continue;
      if (d.serial.rfind("emulator-", 0) != 0) continue;
      const int code = RunAdbSerial(
          d.serial, {"shell", "input", "keyevent", std::to_string(keyCode)}, nullptr, 4000);
      if (code == 0) ++sent;
    }
    PostLog(FormatString("sync keyevent %d -> %d device(s)", keyCode, sent));
  });
}

// ---------------------------------------------------------------------------
// Operation recorder (macros)
// ---------------------------------------------------------------------------

namespace {
constexpr size_t kMaxMacroEvents = 5000;
}

void CaptureTouch(const TouchEvent& ev) {
  State& st = S();
  if (!st.recording.load() || st.playing.load()) return;
  std::lock_guard<std::mutex> lock(st.macroMu);
  if (!st.recording.load() || st.playing.load()) return;
  auto append = [&](const MacroOp& op) {
    if (st.recOps.size() < kMaxMacroEvents) st.recOps.push_back(op);
  };
  const int t = static_cast<int>(NowMs() - st.recStartMs.load());
  int slot = ev.slot;
  if (slot < 0) slot = 0;
  if (slot > 15) slot = 15;
  switch (ev.kind) {
    case TouchEvent::Kind::Down: {
      PendingGesture& p = st.pending[static_cast<size_t>(slot)];
      p.active = true;
      p.x0 = ev.x;
      p.y0 = ev.y;
      p.lastX = ev.x;
      p.lastY = ev.y;
      p.t0 = t;
      break;
    }
    case TouchEvent::Kind::Move: {
      PendingGesture& p = st.pending[static_cast<size_t>(slot)];
      if (p.active) {
        p.lastX = ev.x;
        p.lastY = ev.y;
      }
      break;
    }
    case TouchEvent::Kind::Up: {
      PendingGesture& p = st.pending[static_cast<size_t>(slot)];
      if (!p.active) break;
      p.active = false;
      const float dx = p.lastX - p.x0;
      const float dy = p.lastY - p.y0;
      const float dist = std::sqrt(dx * dx + dy * dy);
      MacroOp op;
      op.t = t;
      if (dist >= 0.004f) {
        op.type = MacroOp::Type::Swipe;
        op.x = p.x0;
        op.y = p.y0;
        op.x2 = p.lastX;
        op.y2 = p.lastY;
        int dur = t - p.t0;
        if (dur < 40) dur = 40;
        if (dur > 60000) dur = 60000;
        op.durationMs = dur;
        append(op);
      } else {
        op.type = MacroOp::Type::Tap;
        op.x = p.x0;
        op.y = p.y0;
        append(op);
      }
      break;
    }
    case TouchEvent::Kind::Tap: {
      MacroOp op;
      op.t = t;
      op.type = MacroOp::Type::Tap;
      op.x = ev.x;
      op.y = ev.y;
      append(op);
      break;
    }
    case TouchEvent::Kind::Swipe: {
      MacroOp op;
      op.t = t;
      op.type = MacroOp::Type::Swipe;
      op.x = ev.x;
      op.y = ev.y;
      op.x2 = ev.x2;
      op.y2 = ev.y2;
      int dur = ev.durationMs;
      if (dur < 40) dur = 40;
      if (dur > 60000) dur = 60000;
      op.durationMs = dur;
      append(op);
      break;
    }
  }
}

void CaptureKey(int keyCode) {
  State& st = S();
  if (!st.recording.load() || st.playing.load()) return;
  std::lock_guard<std::mutex> lock(st.macroMu);
  if (!st.recording.load() || st.playing.load()) return;
  if (st.recOps.size() >= kMaxMacroEvents) return;
  MacroOp op;
  op.t = static_cast<int>(NowMs() - st.recStartMs.load());
  op.type = MacroOp::Type::Key;
  op.key = keyCode;
  st.recOps.push_back(op);
}

void MacroRecordStart() {
  State& st = S();
  if (st.playing.load()) {
    PostLog("macro: cannot record while playing");
    PostToast("Stop macro playback first", 2);
    return;
  }
  if (st.recording.exchange(true)) return;  // already recording
  {
    std::lock_guard<std::mutex> lock(st.macroMu);
    st.recOps.clear();
    for (PendingGesture& p : st.pending) p = PendingGesture();
    st.recStartMs.store(NowMs());
  }
  PostLog("macro recording started");
  PostToast("Recording macro - press Stop when done", 0);
}

void MacroRecordStop() {
  State& st = S();
  if (!st.recording.exchange(false)) return;
  std::vector<MacroOp> ops;
  int elapsed = 0;
  {
    std::lock_guard<std::mutex> lock(st.macroMu);
    ops = st.recOps;
    st.recOps.clear();
    for (PendingGesture& p : st.pending) p = PendingGesture();
    elapsed = static_cast<int>(NowMs() - st.recStartMs.load());
  }
  if (ops.empty()) {
    PostLog("macro: stopped with no recorded events");
    PostToast("Nothing recorded", 2);
    return;
  }
  const std::string dir = MacroDir();
  int nextIndex = 1;
  {
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW(Widen(JoinPath(dir, "macro_*.json")).c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
      do {
        const std::string fn = Narrow(fd.cFileName);
        const std::string stem = StripExtJson(fn);
        if (stem.rfind("macro_", 0) == 0) {
          const int n = std::atoi(stem.c_str() + 6);
          if (n >= nextIndex) nextIndex = n + 1;
        }
      } while (FindNextFileW(find, &fd));
      FindClose(find);
    }
  }
  char nameBuf[32];
  std::snprintf(nameBuf, sizeof(nameBuf), "macro_%02d", nextIndex);
  const std::string name = nameBuf;
  const std::string path = JoinPath(dir, name + ".json");
  int durationMs = ops.back().t;
  if (elapsed > durationMs) durationMs = elapsed;
  if (!WriteMacroFile(path, name, TimestampForFile(), durationMs, ops)) {
    PostLog("macro: failed to write " + path);
    PostToast("Failed to save macro", 3);
    return;
  }
  PostLog(FormatString("macro saved: %s (%d events, %dms)", name.c_str(),
                       static_cast<int>(ops.size()), durationMs));
  PostToast("Macro saved: " + name + " (" + std::to_string(ops.size()) + " events)", 1);
}

bool MacroRecording() {
  return S().recording.load();
}

bool MacroPlaying() {
  return S().playing.load();
}

int64_t RecordElapsedMs() {
  State& st = S();
  if (!st.recording.load()) return 0;
  const uint64_t start = st.recStartMs.load();
  if (start == 0) return 0;
  const uint64_t now = NowMs();
  return now >= start ? static_cast<int64_t>(now - start) : 0;
}

std::vector<MacroInfo> ListMacros() {
  std::vector<MacroInfo> out;
  const std::string dir = MacroDir();
  WIN32_FIND_DATAW fd{};
  HANDLE find = FindFirstFileW(Widen(JoinPath(dir, "*.json")).c_str(), &fd);
  if (find == INVALID_HANDLE_VALUE) return out;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    const std::string fn = Narrow(fd.cFileName);
    if (!EndsWithNoCase(fn, ".json")) continue;
    MacroInfo info;
    info.name = StripExtJson(fn);
    info.path = JoinPath(dir, fn);
    std::vector<MacroOp> ops;
    int durationMs = 0;
    if (LoadMacroFile(info.path, ops, durationMs)) {
      info.events = static_cast<int>(ops.size());
      info.durationMs = durationMs;
    }
    out.push_back(info);
  } while (FindNextFileW(find, &fd));
  FindClose(find);
  std::sort(out.begin(), out.end(), [](const MacroInfo& a, const MacroInfo& b) {
    const std::string la = LowerAscii(a.name);
    const std::string lb = LowerAscii(b.name);
    if (la != lb) return la < lb;
    return a.name < b.name;
  });
  return out;
}

void MacroPlay(const std::string& path) {
  State& st = S();
  std::vector<MacroOp> ops;
  int durationMs = 0;
  if (path.empty() || !FileExists(path)) {
    PostLog("macro playback failed: file not found: " + path);
    PostToast("Macro not found", 3);
    return;
  }
  if (!LoadMacroFile(path, ops, durationMs)) {
    PostLog("macro playback failed: cannot parse " + path);
    PostToast("Macro file is invalid", 3);
    return;
  }
  if (ops.empty()) {
    PostLog("macro playback failed: no events in " + path);
    PostToast("Macro has no events", 2);
    return;
  }
  bool expected = false;
  if (!st.playing.compare_exchange_strong(expected, true)) {
    PostLog("macro playback already running");
    return;
  }
  const std::string name = StripExtJson(BaseName(path));
  {
    std::lock_guard<std::mutex> lock(st.macroMu);
    st.playingName = name;
  }
  AdbBridge* adb = RequireAdb();
  if (!adb) {
    st.playing.store(false);
    return;
  }
  st.stopPlayback.store(false);
  adb->EnqueueJob([adb, ops, name]() {
    State& s = S();
    // Screen size for normalized -> pixel conversion, cached across plays.
    int screenW = 0, screenH = 0;
    {
      std::lock_guard<std::mutex> lock(s.mu);
      screenW = s.wmW;
      screenH = s.wmH;
    }
    if (screenW <= 0 || screenH <= 0) {
      std::string out;
      const int wmCode = adb->Run({"shell", "wm", "size"}, &out, 5000);
      if (wmCode == 0 && ParseWmSize(out, screenW, screenH)) {
        std::lock_guard<std::mutex> lock(s.mu);
        s.wmW = screenW;
        s.wmH = screenH;
      } else {
        screenW = 1280;
        screenH = 720;
      }
    }
    PostLog("macro playback started: " + name);
    PostToast("Playing macro " + name, 0);
    const uint64_t start = NowMs();
    for (const MacroOp& op : ops) {
      const uint64_t target = static_cast<uint64_t>(op.t < 0 ? 0 : op.t);
      for (;;) {
        if (s.stopPlayback.load()) break;
        const uint64_t elapsed = NowMs() - start;
        if (elapsed >= target) break;
        const uint64_t remain = target - elapsed;
        SleepMs(static_cast<int>(remain < 10 ? remain : 10));
      }
      if (s.stopPlayback.load()) break;
      if (op.type == MacroOp::Type::Tap) {
        const int px = ToPxX(op.x, screenW);
        const int py = ToPxY(op.y, screenH);
        adb->Run({"shell", "input", "tap", std::to_string(px), std::to_string(py)}, nullptr, 8000);
      } else if (op.type == MacroOp::Type::Swipe) {
        const int x1 = ToPxX(op.x, screenW);
        const int y1 = ToPxY(op.y, screenH);
        const int x2 = ToPxX(op.x2, screenW);
        const int y2 = ToPxY(op.y2, screenH);
        int dur = op.durationMs;
        if (dur < 40) dur = 40;
        if (dur > 60000) dur = 60000;
        adb->Run({"shell", "input", "swipe", std::to_string(x1), std::to_string(y1),
                  std::to_string(x2), std::to_string(y2), std::to_string(dur)},
                 nullptr, 15000);
      } else {
        adb->Run({"shell", "input", "keyevent", std::to_string(op.key)}, nullptr, 8000);
      }
    }
    const bool stopped = s.stopPlayback.load();
    s.stopPlayback.store(false);
    s.playing.store(false);
    {
      std::lock_guard<std::mutex> lock(s.macroMu);
      s.playingName.clear();
    }
    if (!stopped) PostLog("macro playback finished: " + name);
    PostToast(stopped ? ("Macro stopped: " + name) : ("Macro finished: " + name), stopped ? 2 : 1);
  });
}

void MacroStop() {
  State& st = S();
  if (!st.playing.exchange(false)) return;
  st.stopPlayback.store(true);
  std::string name;
  {
    std::lock_guard<std::mutex> lock(st.macroMu);
    name = st.playingName;
  }
  PostLog(name.empty() ? std::string("macro playback stopped")
                       : ("macro playback stopped: " + name));
}

void MacroDelete(const std::string& path) {
  if (!PathInsideMacroDir(path)) {
    PostLog("macro: delete rejected (outside macros dir): " + path);
    PostToast("Invalid macro path", 3);
    return;
  }
  if (!FileExists(path)) {
    PostLog("macro: delete skipped, missing: " + path);
    PostToast("Macro not found", 3);
    return;
  }
  SetFileAttributesW(Widen(path).c_str(), FILE_ATTRIBUTE_NORMAL);
  if (!DeleteFileW(Widen(path).c_str())) {
    PostLog("macro: failed to delete " + path);
    PostToast("Failed to delete macro", 3);
    return;
  }
  PostLog("macro: deleted " + path);
  PostToast("Macro deleted: " + StripExtJson(BaseName(path)), 1);
}

}  // namespace bs
}  // namespace vx
