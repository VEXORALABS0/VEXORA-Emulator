// VEXORA Emulator - guest state bridge: throttled adb polling + AVD/launcher controls.
//
// Verified against AOSP 9.0.0_r8 (API 28) shell commands:
//   dumpsys window windows          -> mCurrentFocus=Window{... u0 pkg/cls} / mFocusedApp=ActivityRecord{...}
//   cat /proc/meminfo               -> MemTotal / MemAvailable (kB)
//   media volume --stream 3 --get   -> "[v] volume is <n> in range [0..15]"
//   media volume --stream 3 --set N -> AudioService.setStreamVolume(STREAM_MUSIC, N)
//   cmd package set-home-activity <component> -> "Success" (PackageManagerShellCommand, Pie)
//   cmd package query-activities --components -a MAIN -c HOME -> "<pkg>/<.Activity>" lines
#include "guest_ui.h"
#include "adb_bridge.h"
#include "common.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <utility>

namespace vx {
namespace guest {
namespace {

constexpr uint64_t kPollIntervalMs = 1500;
constexpr DWORD kWindowPollTimeoutMs = 6000;
constexpr DWORD kMemPollTimeoutMs = 3000;
constexpr DWORD kVolumePollTimeoutMs = 3000;
constexpr DWORD kQuickAdbTimeoutMs = 4000;
constexpr DWORD kInstallTimeoutMs = 90000;
constexpr int kMusicStream = 3;
constexpr int kMaxMusicVolume = 15;
constexpr const char* kHomePackage = "com.vexora.home";

std::string Trim(const std::string& s) {
  size_t a = 0;
  size_t b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
  return s.substr(a, b - a);
}

std::string LowerAscii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

std::string EnvUtf8(const wchar_t* name) {
  wchar_t small[512];
  const DWORD n =
      GetEnvironmentVariableW(name, small, static_cast<DWORD>(sizeof(small) / sizeof(small[0])));
  if (n == 0) return std::string();
  if (n < static_cast<DWORD>(sizeof(small) / sizeof(small[0]))) {
    return Narrow(std::wstring_view(small, n));
  }
  std::vector<wchar_t> big(static_cast<size_t>(n) + 1, L'\0');
  const DWORD m = GetEnvironmentVariableW(name, big.data(), static_cast<DWORD>(big.size()));
  if (m == 0 || m >= big.size()) return std::string();
  return Narrow(std::wstring_view(big.data(), m));
}

std::string AvdIniDir() {
  std::string base = EnvUtf8(L"ANDROID_AVD_HOME");
  if (!base.empty()) return base;
  std::string home = EnvUtf8(L"USERPROFILE");
  if (home.empty()) home = EnvUtf8(L"HOMEDRIVE") + EnvUtf8(L"HOMEPATH");
  if (home.empty()) return std::string();
  return JoinPath(home, ".android\\avd");
}

// ---------------------------------------------------------------------------
// Shared state
// ---------------------------------------------------------------------------

struct State {
  std::mutex mu;
  AdbBridge* adb = nullptr;
  LogFn logSink;
  std::string exeDir;
  std::string logPath;
  bool running = false;
  uint64_t lastPollMs = 0;
  uint64_t generation = 0;
  uint64_t pollSeq = 0;
  uint64_t activePollToken = 0;  // 0 = no poll job in flight
  Snapshot snap;
};

State& G() {
  static State state;
  return state;
}

void EmitLog(const std::string& line) {
  OutputDebugStringA(("[guest] " + line + "\n").c_str());
  LogFn sink;
  std::string logPath;
  {
    State& st = G();
    std::lock_guard<std::mutex> lock(st.mu);
    sink = st.logSink;
    logPath = st.logPath;
  }
  if (!logPath.empty()) {
    static std::mutex fileMu;
    std::lock_guard<std::mutex> flock(fileMu);
    std::ofstream f(logPath, std::ios::app);
    if (f) f << "[" << TimestampForFile() << "] [guest] " << line << "\n";
  }
  if (sink) {
    try {
      sink(line);
    } catch (...) {
    }
  }
}

// Returns the adb bridge when it exists and has a path configured.
AdbBridge* AdbOrNull() {
  State& st = G();
  std::lock_guard<std::mutex> lock(st.mu);
  return (st.adb && st.adb->Configured()) ? st.adb : nullptr;
}

// ---------------------------------------------------------------------------
// Parsers (pure, unit-testable)
// ---------------------------------------------------------------------------

// Finds "Key: <number>" in /proc/meminfo style text; returns the number in kB.
bool MeminfoValueKb(const std::string& text, const char* key, double& outKb) {
  const size_t keyLen = std::strlen(key);
  size_t start = 0;
  while (start < text.size()) {
    const size_t nl = text.find('\n', start);
    const size_t end = (nl == std::string::npos) ? text.size() : nl;
    std::string line = text.substr(start, end - start);
    start = (nl == std::string::npos) ? text.size() : nl + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.compare(0, keyLen, key) != 0) continue;
    size_t p = keyLen;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
    if (p >= line.size() || line[p] != ':') continue;
    ++p;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
    const char* num = line.c_str() + p;
    char* parseEnd = nullptr;
    const double v = std::strtod(num, &parseEnd);
    if (parseEnd == num) return false;
    outKb = v;
    return true;
  }
  return false;
}

bool ParseMeminfoMb(const std::string& text, float& usedMb, float& totalMb) {
  double totalKb = 0.0;
  if (!MeminfoValueKb(text, "MemTotal", totalKb) || totalKb <= 0.0) return false;
  double availKb = 0.0;
  if (!MeminfoValueKb(text, "MemAvailable", availKb)) {
    // Kernels older than 3.14 lack MemAvailable: approximate with free + buffers + cache.
    double freeKb = 0.0, buffersKb = 0.0, cachedKb = 0.0;
    MeminfoValueKb(text, "MemFree", freeKb);
    MeminfoValueKb(text, "Buffers", buffersKb);
    MeminfoValueKb(text, "Cached", cachedKb);
    availKb = freeKb + buffersKb + cachedKb;
  }
  if (availKb < 0.0) availKb = 0.0;
  if (availKb > totalKb) availKb = totalKb;
  totalMb = static_cast<float>(totalKb / 1024.0);
  usedMb = static_cast<float>((totalKb - availKb) / 1024.0);
  return true;
}

// Text between the first '{' at/after `from` up to '}', scanning for the first
// token that looks like a package/class component ("pkg/.Activity" or
// "pkg/pkg.Activity"). Returns "" when the window/dialog carries no component.
std::string ExtractComponentToken(const std::string& line, size_t from) {
  const size_t lb = line.find('{', from);
  if (lb == std::string::npos) return std::string();
  size_t i = lb + 1;
  while (i < line.size()) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    size_t j = i;
    while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '}') ++j;
    if (j > i) {
      const std::string token = line.substr(i, j - i);
      const size_t slash = token.find('/');
      if (slash != std::string::npos && slash > 0 && token.find('.') != std::string::npos) {
        return token;
      }
    }
    if (j >= line.size() || line[j] == '}') break;
    i = j;
  }
  return std::string();
}

// Splits "pkg/.Activity" into package + fully-qualified "pkg/pkg.Activity".
void SplitComponent(const std::string& token, std::string& pkg, std::string& activity) {
  const size_t slash = token.find('/');
  if (slash == std::string::npos || slash == 0) return;
  pkg = token.substr(0, slash);
  std::string cls = token.substr(slash + 1);
  if (!cls.empty() && cls[0] == '.') cls = pkg + cls;
  activity = pkg + "/" + cls;
}

// Parses "dumpsys window windows": mCurrentFocus is the focused window (skip IME /
// title-only windows without a component); mFocusedApp is the focused activity.
void ParseFocus(const std::string& dump, std::string& pkg, std::string& activity) {
  pkg.clear();
  activity.clear();
  const char kCurrent[] = "mCurrentFocus=";
  const char kApp[] = "mFocusedApp=";
  std::string focusToken;
  std::string appToken;
  size_t start = 0;
  while (start < dump.size()) {
    const size_t nl = dump.find('\n', start);
    const size_t end = (nl == std::string::npos) ? dump.size() : nl;
    std::string line = dump.substr(start, end - start);
    start = (nl == std::string::npos) ? dump.size() : nl + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (focusToken.empty()) {
      const size_t p = line.find(kCurrent);
      if (p != std::string::npos) {
        focusToken = ExtractComponentToken(line, p + sizeof(kCurrent) - 1);
      }
    }
    if (appToken.empty()) {
      const size_t p = line.find(kApp);
      if (p != std::string::npos) {
        appToken = ExtractComponentToken(line, p + sizeof(kApp) - 1);
      }
    }
  }
  const std::string& chosen = !focusToken.empty() ? focusToken : appToken;
  if (chosen.empty()) return;
  SplitComponent(chosen, pkg, activity);
}

// Parses "[v] volume is 10 in range [0..15]".
bool ParseVolumeGet(const std::string& out, int& level) {
  const char kMarker[] = "volume is ";
  const size_t pos = out.find(kMarker);
  if (pos == std::string::npos) return false;
  const char* num = out.c_str() + pos + (sizeof(kMarker) - 1);
  char* end = nullptr;
  const long v = std::strtol(num, &end, 10);
  if (end == num) return false;
  if (v < 0) {
    level = 0;
  } else if (v > kMaxMusicVolume) {
    level = kMaxMusicVolume;
  } else {
    level = static_cast<int>(v);
  }
  return true;
}

bool HasExactPackageLine(const std::string& out, const std::string& pkg) {
  const std::string want = "package:" + pkg;
  size_t start = 0;
  while (start < out.size()) {
    const size_t nl = out.find('\n', start);
    const size_t end = (nl == std::string::npos) ? out.size() : nl;
    const std::string line = Trim(out.substr(start, end - start));
    if (line == want) return true;
    if (nl == std::string::npos) break;
    start = nl + 1;
  }
  return false;
}

// Resolves the HOME activity component of com.vexora.home. Primary: cmd package
// query-activities (API 28); fallback: parse the package's resolver table.
std::string FindHomeComponent(AdbBridge* adb) {
  const std::string pkgPrefix = std::string(kHomePackage) + "/";
  std::string out;
  const int code = adb->Run({"shell", "cmd", "package", "query-activities", "--components", "-a",
                             "android.intent.action.MAIN", "-c", "android.intent.category.HOME"},
                            &out, kQuickAdbTimeoutMs);
  if (code == 0) {
    size_t start = 0;
    while (start < out.size()) {
      const size_t nl = out.find('\n', start);
      const size_t end = (nl == std::string::npos) ? out.size() : nl;
      const std::string line = Trim(out.substr(start, end - start));
      start = (nl == std::string::npos) ? out.size() : nl + 1;
      if (line.compare(0, pkgPrefix.size(), pkgPrefix) == 0) return line;
    }
  }

  out.clear();
  const int dumpCode = adb->Run({"shell", "dumpsys", "package", kHomePackage}, &out,
                                kQuickAdbTimeoutMs);
  if (dumpCode != 0 || out.empty()) return std::string();
  std::string candidate;
  size_t start = 0;
  while (start < out.size()) {
    const size_t nl = out.find('\n', start);
    const size_t end = (nl == std::string::npos) ? out.size() : nl;
    std::string line = out.substr(start, end - start);
    start = (nl == std::string::npos) ? out.size() : nl + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t p = line.find(pkgPrefix);
    if (p != std::string::npos) {
      size_t e = p;
      while (e < line.size() && line[e] != ' ' && line[e] != '\t' && line[e] != '"' &&
             line[e] != '}') {
        ++e;
      }
      const std::string token = line.substr(p, e - p);
      if (token.find('/') != std::string::npos) candidate = token;
    }
    if (line.find("android.intent.category.HOME") != std::string::npos && !candidate.empty()) {
      return candidate;
    }
  }
  return std::string();
}

// Syncs the guest timezone (persist.sys.timezone) with the Windows host timezone.
// Best-effort: maps common Windows timezone keys to IANA; if unknown, logs and skips.
void SyncGuestTimezone(AdbBridge* adb) {
  if (!adb) return;
  TIME_ZONE_INFORMATION tz{};
  const DWORD r = GetTimeZoneInformation(&tz);
  std::wstring key = (r == TIME_ZONE_ID_DAYLIGHT) ? tz.DaylightName : tz.StandardName;
  // Some Windows builds append a trailing NUL; trim.
  std::string name;
  for (wchar_t c : key) { if (c == 0) break; name.push_back(static_cast<char>(c)); }
  // Trim trailing spaces.
  while (!name.empty() && name.back() == ' ') name.pop_back();

  static const std::map<std::string, std::string> kMap = {
      {"Pacific Standard Time", "America/Los_Angeles"},
      {"Mountain Standard Time", "America/Denver"},
      {"Central Standard Time", "America/Chicago"},
      {"Eastern Standard Time", "America/New_York"},
      {"GMT Standard Time", "Europe/London"},
      {"Central European Standard Time", "Europe/Berlin"},
      {"India Standard Time", "Asia/Kolkata"},
      {"China Standard Time", "Asia/Shanghai"},
      {"Japan Standard Time", "Asia/Tokyo"},
      {"Korea Standard Time", "Asia/Seoul"},
      {"Australia Eastern Standard Time", "Australia/Sydney"},
  };
  auto it = kMap.find(name);
  if (it == kMap.end()) {
    EmitLog("timezone sync: unmapped host zone '" + name + "', guest tz unchanged");
    return;
  }
  const std::string iana = it->second;
  std::string out;
  adb->Run({"shell", "setprop", "persist.sys.timezone", iana}, &out, 5000);
  adb->Run({"shell", "settings", "put", "system", "time_zone", iana}, &out, 5000);
  adb->Run({"shell", "am", "broadcast", "-a", "android.intent.action.TIMEZONE_CHANGED"}, &out, 5000);
  EmitLog("timezone synced: host '" + name + "' -> guest " + iana);
}

// ---------------------------------------------------------------------------
// Background jobs
// ---------------------------------------------------------------------------

void PollOnce(AdbBridge* adb, uint64_t gen, uint64_t token) {
  std::string winOut;
  const int winCode =
      adb->Run({"shell", "dumpsys", "window", "windows"}, &winOut, kWindowPollTimeoutMs);
  std::string memOut;
  const int memCode = adb->Run({"shell", "cat", "/proc/meminfo"}, &memOut, kMemPollTimeoutMs);
  std::string volOut;
  const int volCode = adb->Run({"shell", "media", "volume", "--stream",
                                std::to_string(kMusicStream), "--get"},
                               &volOut, kVolumePollTimeoutMs);

  std::string fgPkg;
  std::string fgActivity;
  bool hasFocus = false;
  if (winCode == 0 && !winOut.empty()) {
    ParseFocus(winOut, fgPkg, fgActivity);
    hasFocus = !fgPkg.empty();
  }
  float usedMb = 0.0f;
  float totalMb = 0.0f;
  const bool hasMem = (memCode == 0) && ParseMeminfoMb(memOut, usedMb, totalMb);
  int volume = -1;
  const bool hasVol = (volCode == 0) && ParseVolumeGet(volOut, volume);
  const bool online = hasFocus || hasMem || hasVol;

  State& st = G();
  std::lock_guard<std::mutex> lock(st.mu);
  if (gen == st.generation && st.running && st.adb == adb) {
    if (!online) {
      st.snap = Snapshot();
    } else {
      st.snap.online = true;
      if (hasFocus) {
        st.snap.foregroundPackage = fgPkg;
        st.snap.foregroundActivity = fgActivity;
      }
      if (hasMem) {
        st.snap.ramUsedMb = usedMb;
        st.snap.ramTotalMb = totalMb;
      }
      if (hasVol) st.snap.mediaVolume = volume;
    }
  }
  if (st.activePollToken == token) st.activePollToken = 0;
}

std::atomic<bool> gLauncherInFlight{false};

void EnsureLauncherJob(AdbBridge* adb, const std::string& apkPath) {
  struct ResetFlag {
    ~ResetFlag() { gLauncherInFlight.store(false); }
  } resetFlag;

  std::string out;
  const int listCode = adb->Run({"shell", "pm", "list", "packages", kHomePackage}, &out,
                                kQuickAdbTimeoutMs);
  bool installed = (listCode == 0) && HasExactPackageLine(out, kHomePackage);
  if (!installed) {
    if (!FileExists(apkPath)) {
      EmitLog("launcher apk not found: " + apkPath);
      return;
    }
    std::string installOut;
    const int ic = adb->Run({"install", "-r", "-d", apkPath}, &installOut, kInstallTimeoutMs);
    if (installOut.find("Success") == std::string::npos) {
      EmitLog("install failed (exit " + std::to_string(ic) + "): " + Trim(installOut));
      return;
    }
    EmitLog("installed " + std::string(kHomePackage) + " from " + apkPath);
    installed = true;
  }
  if (!installed) return;

  const std::string component = FindHomeComponent(adb);
  if (component.empty()) {
    EmitLog("no HOME activity found for " + std::string(kHomePackage));
    return;
  }

  // API 28 note (observed on emulator-5554, android-9.0.0_r8): immediately after
  // sys.boot_completed=1 the command can transiently reject with
  // "Component ... cannot be home on user 0" while the home-activity list settles;
  // the same call returns "Success" a moment later. Retry on the worker thread.
  bool set = false;
  std::string lastSetOut;
  for (int attempt = 1; attempt <= 3 && !set; ++attempt) {
    std::string setOut;
    const int setCode = adb->Run({"shell", "cmd", "package", "set-home-activity", component},
                                 &setOut, kQuickAdbTimeoutMs);
    set = (setCode == 0) && (setOut.find("Success") != std::string::npos);
    lastSetOut = Trim(setOut);
    if (!set) {
      // Older builds route the same command through `pm`; harmless if unsupported.
      std::string pmOut;
      adb->Run({"shell", "pm", "set-home-activity", component}, &pmOut, kQuickAdbTimeoutMs);
      set = pmOut.find("Success") != std::string::npos;
      if (set) {
        lastSetOut += "; pm fallback ok";
      } else {
        lastSetOut += "; pm fallback: " + Trim(pmOut);
      }
    }
    if (!set && attempt < 3) SleepMs(400);
  }
  if (!set) {
    EmitLog("set-home-activity failed for " + component + " (" + lastSetOut + ")");
    return;
  }
  EmitLog("default home set to " + component + (lastSetOut.empty() ? "" : " [" + lastSetOut + "]"));
  // The OEM launcher (launcher3/quickstep) is what used to come up with a splash and
  // sit in front of VEXORA Home even after this was set as default. Disable it so
  // VEXORA Home is the only home, then bring it to the foreground.
  std::string launcherOut;
  adb->Run({"shell", "pm", "disable-user", "--user", "0", "com.android.launcher3"},
           &launcherOut, kQuickAdbTimeoutMs);
  adb->Run({"shell", "am", "force-stop", "com.android.launcher3"}, nullptr, kQuickAdbTimeoutMs);
  SyncGuestTimezone(adb);
  adb->Run({"shell", "input", "keyevent", "KEYCODE_HOME"}, nullptr, kQuickAdbTimeoutMs);
}

void EnqueueSimple(std::vector<std::string> args) {
  AdbBridge* adb = AdbOrNull();
  if (!adb) return;
  adb->Enqueue(std::move(args), nullptr);
}

}  // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void Init(AdbBridge* adb, const std::string& exeDir) {
  std::string logPath;
  if (!exeDir.empty()) {
    EnsureDir(JoinPath(exeDir, "logs"));
    logPath = JoinPath(exeDir, "logs\\guest.log");
  }
  State& st = G();
  std::lock_guard<std::mutex> lock(st.mu);
  st.adb = adb;
  st.exeDir = exeDir;
  st.logPath = logPath;
  st.running = false;
  st.lastPollMs = 0;
  st.activePollToken = 0;
  ++st.generation;
  st.snap = Snapshot();
}

void SetLogSink(LogFn sink) {
  State& st = G();
  std::lock_guard<std::mutex> lock(st.mu);
  st.logSink = std::move(sink);
}

void SetRunning(bool engineRunning) {
  State& st = G();
  std::lock_guard<std::mutex> lock(st.mu);
  if (st.running == engineRunning) return;
  st.running = engineRunning;
  // Orphan any in-flight poll; a cancelled/queued job cleared by AdbBridge::Stop()
  // must never leave the poll gate stuck closed across engine restarts.
  st.activePollToken = 0;
  if (engineRunning) {
    st.lastPollMs = 0;
  } else {
    // Engine stopped: nothing is online until the next running session polls.
    st.snap = Snapshot();
  }
}

void Tick() {
  AdbBridge* adb = nullptr;
  uint64_t gen = 0;
  uint64_t token = 0;
  {
    State& st = G();
    std::lock_guard<std::mutex> lock(st.mu);
    if (!st.running || !st.adb || !st.adb->Configured()) return;
    if (st.activePollToken != 0) return;
    const uint64_t now = NowMs();
    if (st.lastPollMs != 0 && now - st.lastPollMs < kPollIntervalMs) return;
    token = ++st.pollSeq;
    st.activePollToken = token;
    st.lastPollMs = now;
    adb = st.adb;
    gen = st.generation;
  }
  adb->EnqueueJob([adb, gen, token]() { PollOnce(adb, gen, token); });
}

Snapshot Get() {
  State& st = G();
  std::lock_guard<std::mutex> lock(st.mu);
  return st.snap;
}

void Invalidate() {
  State& st = G();
  std::lock_guard<std::mutex> lock(st.mu);
  ++st.generation;
  st.activePollToken = 0;
  st.snap = Snapshot();
  st.lastPollMs = 0;
}

std::vector<std::string> ListAvds() {
  std::vector<std::string> names;
  const std::string base = AvdIniDir();
  if (base.empty()) return names;
  WIN32_FIND_DATAW fd{};
  HANDLE find = FindFirstFileW(Widen(JoinPath(base, "*.ini")).c_str(), &fd);
  if (find == INVALID_HANDLE_VALUE) return names;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    const std::wstring wname(fd.cFileName);
    if (wname.size() <= 4) continue;
    const std::string fileName = Narrow(std::wstring_view(wname.data(), wname.size()));
    const std::string lower = LowerAscii(fileName);
    if (lower.size() <= 4 || lower.compare(lower.size() - 4, 4, ".ini") != 0) continue;
    names.push_back(fileName.substr(0, fileName.size() - 4));
  } while (FindNextFileW(find, &fd));
  FindClose(find);
  std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
    const std::string la = LowerAscii(a);
    const std::string lb = LowerAscii(b);
    const bool aVexora = (la == "vexora_vm");
    const bool bVexora = (lb == "vexora_vm");
    if (aVexora != bVexora) return aVexora;  // Vexora_VM first
    if (la != lb) return la < lb;
    return a < b;
  });
  return names;
}

void BringAppToFront(const std::string& package) {
  const std::string pkg = Trim(package);
  if (pkg.empty() || LowerAscii(pkg) == "home") {
    LaunchHome();
    return;
  }
  EnqueueSimple({"shell", "monkey", "-p", pkg, "-c", "android.intent.category.LAUNCHER", "1"});
}

void LaunchHome() {
  EnqueueSimple({"shell", "input", "keyevent", "KEYCODE_HOME"});
}

void SetMediaVolume(int level) {
  if (level < 0) level = 0;
  if (level > kMaxMusicVolume) level = kMaxMusicVolume;
  {
    State& st = G();
    std::lock_guard<std::mutex> lock(st.mu);
    if (st.snap.online) st.snap.mediaVolume = level;
    st.lastPollMs = 0;  // refresh on the next Tick instead of waiting out the interval
  }
  EnqueueSimple({"shell", "media", "volume", "--stream", std::to_string(kMusicStream), "--set",
                 std::to_string(level)});
}

void SetAnimatorScale(bool enabled) {
  AdbBridge* adb = AdbOrNull();
  if (!adb) return;
  const std::string value = enabled ? "1.0" : "0.0";
  adb->EnqueueJob([adb, value]() {
    static const char* const kKeys[] = {"window_animation_scale", "transition_animation_scale",
                                        "animator_duration_scale"};
    for (const char* key : kKeys) {
      adb->Run({"shell", "settings", "put", "global", key, value}, nullptr, 3000);
    }
    EmitLog("animation scales set to " + value);
  });
}

void EnsureLauncher() {
  bool expected = false;
  if (!gLauncherInFlight.compare_exchange_strong(expected, true)) return;
  AdbBridge* adb = AdbOrNull();
  if (!adb) {
    gLauncherInFlight.store(false);
    return;
  }
  std::string exeDir;
  {
    State& st = G();
    std::lock_guard<std::mutex> lock(st.mu);
    exeDir = st.exeDir;
  }
  if (exeDir.empty()) exeDir = ExeDir();
  const std::string apkPath = JoinPath(exeDir, "assets\\vexora-home.apk");
  adb->EnqueueJob([adb, apkPath]() { EnsureLauncherJob(adb, apkPath); });
}

}  // namespace guest
}  // namespace vx
