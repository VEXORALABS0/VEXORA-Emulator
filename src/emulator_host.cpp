// VEXORA Emulator - launches the AOSP QEMU engine and reparents its Qt window
// into a child host window owned by the VEXORA main window.
#include "emulator_host.h"
#include "proc.h"

#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace vx {

namespace {

const wchar_t kHostClassName[] = L"VexoraViewportHost";

std::string TrimWs(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
  return s.substr(a, b - a);
}

bool RectEq(const RECT& a, const RECT& b) {
  return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

LRESULT CALLBACK ViewportHostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (msg == WM_ERASEBKGND) return 1;
  if (msg == WM_PAINT) {
    ValidateRect(hwnd, nullptr);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

struct ProcEntry {
  DWORD pid;
  DWORD ppid;
};

std::vector<ProcEntry> SnapshotProcesses() {
  std::vector<ProcEntry> out;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return out;
  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof(pe);
  if (Process32FirstW(snap, &pe)) {
    do {
      ProcEntry e;
      e.pid = pe.th32ProcessID;
      e.ppid = pe.th32ParentProcessID;
      out.push_back(e);
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return out;
}

std::set<DWORD> CollectPidSet(const std::vector<ProcEntry>& procs, DWORD root) {
  std::set<DWORD> pids;
  if (root == 0) return pids;
  pids.insert(root);
  for (int round = 0; round < 8; ++round) {
    bool added = false;
    for (const ProcEntry& e : procs) {
      if (e.pid == 0 || pids.count(e.pid)) continue;
      if (pids.count(e.ppid)) {
        pids.insert(e.pid);
        added = true;
      }
    }
    if (!added) break;
  }
  return pids;
}

// Repeated snapshot passes: the emulator wrapper can spawn qemu (and qemu its
// own helpers) between passes, so re-snapshot until a fresh pass finds no live
// descendant left. Each found process is terminated and waited on briefly.
void KillPidTree(DWORD root) {
  if (root == 0) return;
  const DWORD self = GetCurrentProcessId();
  for (int pass = 0; pass < 16; ++pass) {
    const std::vector<ProcEntry> procs = SnapshotProcesses();
    const std::set<DWORD> pids = CollectPidSet(procs, root);
    bool didWork = false;
    bool anyAlive = false;
    for (DWORD pid : pids) {
      if (pid == 0 || pid == self) continue;
      HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
      if (!h) {
        h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
        if (!h) continue;  // already gone (or not ours to kill)
        didWork = true;
        TerminateProcess(h, 1);
        CloseHandle(h);
        anyAlive = true;
        continue;
      }
      didWork = true;
      TerminateProcess(h, 1);
      if (WaitForSingleObject(h, 250) == WAIT_TIMEOUT) anyAlive = true;
      CloseHandle(h);
    }
    if (!didWork) break;  // fresh snapshot shows the tree is fully gone
    SleepMs(anyAlive ? 150 : 60);
  }
}

struct FindCtx {
  const std::set<DWORD>* pids = nullptr;
  std::string avdName;
  HWND best = nullptr;
  long long bestArea = 0;
  int bestTier = 0;
};

BOOL CALLBACK EnumWindowProc(HWND hwnd, LPARAM lParam) {
  FindCtx* ctx = reinterpret_cast<FindCtx*>(lParam);
  if (!IsWindow(hwnd) || !IsWindowVisible(hwnd)) return TRUE;
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (ctx->pids->find(pid) == ctx->pids->end()) return TRUE;

  wchar_t clsBuf[256]{};
  GetClassNameW(hwnd, clsBuf, 255);
  const std::string cls = Narrow(clsBuf);
  if (cls == "ConsoleWindowClass" || cls == "#32770" || cls == "IME" ||
      cls == "MSCTFIME UI" || cls == "Progman" || cls == "Shell_TrayWnd") {
    return TRUE;
  }
  // Skip the Qt tool-window chrome (side toolbar "Qt653QWindowToolSaveBits",
  // Extended Controls) so it can never be picked as the render surface.
  if (cls.find("Tool") != std::string::npos) return TRUE;

  wchar_t titleBuf[512]{};
  GetWindowTextW(hwnd, titleBuf, 511);
  const std::string title = Narrow(titleBuf);

  int tier = 0;
  if (title.find("Android Emulator") != std::string::npos ||
      (!ctx->avdName.empty() && title.find(ctx->avdName) != std::string::npos)) {
    tier = 2;
  } else if (cls.find("Qt") != std::string::npos) {
    tier = 1;
  }
  if (tier == 0) return TRUE;

  RECT r{};
  if (!GetWindowRect(hwnd, &r)) return TRUE;
  const long long w = static_cast<long long>(r.right) - r.left;
  const long long h = static_cast<long long>(r.bottom) - r.top;
  if (w <= 0 || h <= 0) return TRUE;
  const long long area = w * h;
  if (tier > ctx->bestTier || (tier == ctx->bestTier && area > ctx->bestArea)) {
    ctx->bestTier = tier;
    ctx->bestArea = area;
    ctx->best = hwnd;
  }
  return TRUE;
}

// The AOSP emulator ships its side toolbar ("power / volume / rotate ...") and
// the Extended Controls dialog as separate top-level Qt windows owned by the
// same qemu process. Reparenting only the main render window leaves that chrome
// floating on the desktop, so every visible Qt sibling gets hidden.
struct HideChromeCtx {
  HWND keep = nullptr;
  DWORD pid = 0;
};

BOOL CALLBACK HideQtSiblingProc(HWND hwnd, LPARAM lParam) {
  const HideChromeCtx* ctx = reinterpret_cast<const HideChromeCtx*>(lParam);
  if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || hwnd == ctx->keep) return TRUE;
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid != ctx->pid) return TRUE;
  wchar_t clsBuf[256]{};
  GetClassNameW(hwnd, clsBuf, 255);
  const std::string cls = Narrow(clsBuf);
  if (cls.find("Qt") == std::string::npos) return TRUE;
  ShowWindow(hwnd, SW_HIDE);
  return TRUE;
}

void HideEmulatorChrome(HWND emuHwnd, DWORD pid) {
  if (emuHwnd == nullptr || pid == 0) return;
  HideChromeCtx ctx;
  ctx.keep = emuHwnd;
  ctx.pid = pid;
  EnumWindows(HideQtSiblingProc, reinterpret_cast<LPARAM>(&ctx));
}

// ---------------------------------------------------------------------------
// Quick-boot snapshot helpers
// ---------------------------------------------------------------------------
const char kQuickbootName[] = "quickboot";
const DWORD kBootPollIntervalMs = 400;     // <= 500 ms boot polling cadence
const DWORD kBootPollTimeoutMs = 3000;     // bound single adb poll
const DWORD kInputProbeTimeoutMs = 4000;   // bound one input readiness probe
const uint64_t kWarmBootWatchdogMs = 45000;
const DWORD kSnapshotSaveTimeoutMs = 25000;

std::string AvdDirFor(const std::string& avdName) {
  const std::string cfgPath = AvdConfigPath(avdName);
  const size_t pos = cfgPath.find_last_of("\\/");
  return (pos == std::string::npos) ? std::string() : cfgPath.substr(0, pos);
}

// Signature of every AVD setting that must match the saved snapshot's hardware.ini.
std::string QuickbootSignature(const AppConfig& cfg) {
  return FormatString("avd=%s;ram=%d;cores=%d;res=%dx%d;gpu=%s", cfg.avdName.c_str(), cfg.ramMb,
                      cfg.cores, cfg.width, cfg.height, cfg.gpuMode.c_str());
}

std::string SnapshotDirFor(const std::string& avdName) {
  return JoinPath(JoinPath(AvdDirFor(avdName), "snapshots"), kQuickbootName);
}

std::string SnapshotPbPath(const std::string& avdName) {
  return JoinPath(SnapshotDirFor(avdName), "snapshot.pb");
}

std::string SnapshotSigPath(const std::string& avdName) {
  return JoinPath(AvdDirFor(avdName), "quickboot.sig");
}

bool SnapshotFilesExist(const std::string& avdName) {
  return FileExists(SnapshotPbPath(avdName));
}

bool SnapshotSignatureMatches(const std::string& avdName, const AppConfig& cfg) {
  std::string sig;
  if (!ReadTextFile(SnapshotSigPath(avdName), sig)) return false;
  return TrimWs(sig) == QuickbootSignature(cfg);
}

bool DeleteDirTree(const std::string& path) {
  const std::wstring wpath = Widen(path);
  WIN32_FIND_DATAW fd{};
  const std::wstring pattern = wpath + L"\\*";
  HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      const std::wstring name = fd.cFileName;
      if (name == L"." || name == L"..") continue;
      const std::wstring child = wpath + L"\\" + name;
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        DeleteDirTree(Narrow(child));
      } else {
        SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(child.c_str());
      }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  return RemoveDirectoryW(wpath.c_str()) != 0;
}

bool DeleteQuickbootFiles(const std::string& avdName) {
  bool ok = true;
  const std::string snapDir = SnapshotDirFor(avdName);
  if (DirExists(snapDir) && !DeleteDirTree(snapDir)) ok = false;
  const std::string sigPath = SnapshotSigPath(avdName);
  if (FileExists(sigPath)) {
    SetFileAttributesW(Widen(sigPath).c_str(), FILE_ATTRIBUTE_NORMAL);
    if (!DeleteFileW(Widen(sigPath).c_str())) ok = false;
  }
  return ok;
}

// Shared between the UI thread and the adb worker callbacks so a late callback
// never touches a destroyed EmulatorHost::Impl.
struct BootState {
  std::atomic<int> flag{0};             // sys.boot_completed == 1 observed
  std::atomic<bool> pending{false};     // one adb poll job in flight
  std::atomic<int> adbOnline{0};
  std::atomic<uint64_t> adbOnlineMs{0};
  std::atomic<uint64_t> bootCompletedMs{0};
  std::atomic<int> inputReady{0};
  std::atomic<uint64_t> inputReadyMs{0};
  std::atomic<bool> inputPending{false};
  std::atomic<int> inputAttempts{0};
};

// Async snapshot save state shared with the adb worker job.
struct SaveState {
  std::atomic<bool> inFlight{false};
  std::atomic<int> pendingResult{0};  // 0 none, 2 ok, 3 failed (consumed by Tick)
};

}  // namespace

struct EmulatorHost::Impl {
  HWND mainHwnd = nullptr;
  HWND hostHwnd = nullptr;
  HWND emuHwnd = nullptr;
  std::string engineDir;
  std::string emulatorExe;
  std::string avdName;
  AdbBridge* adb = nullptr;
  LogFn log;
  HANDLE process = nullptr;
  DWORD emuPid = 0;
  DWORD windowPid = 0;
  bool embedded = false;
  bool visible = true;
  bool lastVisibleApplied = true;
  bool emuPlaced = false;
  int cropRight = 0;
  int cropTop = 0;
  RECT lastHostRect{0, 0, 0, 0};
  uint64_t launchMs = 0;
  uint64_t lastFindMs = 0;
  uint64_t lastBootPollMs = 0;
  uint64_t lastInputProbeMs = 0;
  uint64_t lastChromeHideMs = 0;
  std::shared_ptr<BootState> boot = std::make_shared<BootState>();
  std::shared_ptr<SaveState> save = std::make_shared<SaveState>();
  AppConfig cfg;
  bool launchedWithSnapshot = false;
  bool snapshotValidAtStart = false;
  bool warmFallbackDone = false;
  bool autoSaveScheduled = false;
  bool adbOnlineLogged = false;
  bool bootCompletedLogged = false;
  bool inputReadyLogged = false;

  void Log(const std::string& line) {
    if (log) log(line);
  }
};

EmulatorHost::EmulatorHost() : impl_(new Impl()) {}

EmulatorHost::~EmulatorHost() {
  Stop();
  if (impl_ && impl_->hostHwnd && IsWindow(impl_->hostHwnd)) {
    DestroyWindow(impl_->hostHwnd);
  }
  if (impl_) impl_->hostHwnd = nullptr;
  hostHwnd_ = nullptr;
}

bool EmulatorHost::Init(HWND mainHwnd, const std::string& engineDir, const std::string& emulatorExe,
                        AdbBridge* adb, LogFn log) {
  if (!impl_) return false;
  Impl& d = *impl_;
  d.mainHwnd = mainHwnd;
  d.engineDir = engineDir;
  d.emulatorExe = emulatorExe;
  d.adb = adb;
  d.log = std::move(log);

  HINSTANCE hinst = GetModuleHandleW(nullptr);
  static bool registered = false;
  if (!registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = ViewportHostProc;
    wc.hInstance = hinst;
    wc.lpszClassName = kHostClassName;
    RegisterClassW(&wc);
    registered = true;
  }

  HWND host = CreateWindowExW(0, kHostClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                              0, 0, 8, 8, mainHwnd, nullptr, hinst, nullptr);
  d.hostHwnd = host;
  hostHwnd_ = host;
  return host != nullptr;
}

bool EmulatorHost::LaunchProcess(bool useSnapshot, std::string& err) {
  Impl& d = *impl_;
  const AppConfig& cfg = d.cfg;

  std::vector<std::string> args = {
      "-avd", cfg.avdName,
      "-gpu", cfg.gpuMode,
      "-no-boot-anim",
  };
  if (useSnapshot) {
    // Load the saved quick-boot snapshot; -no-snapshot-save keeps a normal
    // emulator exit from re-saving behind our explicit bounded save.
    args.insert(args.end(), {"-snapshot", kQuickbootName, "-no-snapshot-save"});
  } else {
    args.insert(args.end(), {"-no-snapshot-load", "-no-snapshot-save"});
  }
  args.insert(args.end(), {
      "-memory", std::to_string(cfg.ramMb),
      "-cores", std::to_string(cfg.cores),
      "-no-metrics",
      "-netdelay", "none",
      "-netspeed", "full",
  });

  std::wstring cmd = QuoteArg(Widen(d.emulatorExe));
  for (const std::string& a : args) {
    cmd += L' ';
    cmd += QuoteArg(Widen(a));
  }

  const std::wstring wEngine = Widen(d.engineDir);
  SetEnvironmentVariableW(L"ANDROID_SDK_ROOT", wEngine.c_str());
  SetEnvironmentVariableW(L"ANDROID_HOME", wEngine.c_str());

  std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
  cmdBuf.push_back(L'\0');

  const uint64_t spawnStartMs = NowMs();
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = 0;
  PROCESS_INFORMATION pi{};
  const BOOL ok = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                 wEngine.empty() ? nullptr : wEngine.c_str(), &si, &pi);
  if (!ok) {
    const DWORD gle = GetLastError();
    err = "failed to launch emulator (Win32 error " + std::to_string(gle) + ")";
    lastError_ = err;
    d.Log("engine: " + err);
    return false;
  }
  const uint64_t spawnedMs = NowMs() - spawnStartMs;

  CloseHandle(pi.hThread);
  d.process = pi.hProcess;
  d.emuPid = pi.dwProcessId;
  d.windowPid = 0;
  emuPid_ = pi.dwProcessId;

  embedded_ = false;
  d.embedded = false;
  emuHwnd_ = nullptr;
  d.emuHwnd = nullptr;
  d.emuPlaced = false;
  d.visible = true;
  d.lastVisibleApplied = true;
  d.boot = std::make_shared<BootState>();
  d.launchedWithSnapshot = useSnapshot;
  d.snapshotValidAtStart = useSnapshot;
  d.autoSaveScheduled = false;
  d.adbOnlineLogged = false;
  d.bootCompletedLogged = false;
  d.inputReadyLogged = false;
  d.launchMs = spawnStartMs;
  d.lastFindMs = 0;
  d.lastBootPollMs = 0;
  d.lastInputProbeMs = 0;
  d.lastChromeHideMs = 0;
  d.lastHostRect = RECT{0, 0, 0, 0};
  state_ = State::Launching;
  lastError_.clear();

  d.Log("engine: launching " + Narrow(cmd));
  d.Log(FormatString("engine: boot stage=spawned elapsedMs=%llu",
                     static_cast<unsigned long long>(spawnedMs)));
  return true;
}

bool EmulatorHost::Start(const AppConfig& cfg, std::string& err) {
  if (!impl_) {
    err = "emulator host not initialized";
    return false;
  }
  Impl& d = *impl_;
  if (state_ != State::Stopped) {
    // Recover from a stale/orphaned engine state: reset and fall through to launch.
    state_ = State::Stopped;
  }
  if (!FileExists(d.emulatorExe)) {
    err = "emulator.exe not found: " + d.emulatorExe;
    return false;
  }

  d.cfg = cfg;
  d.avdName = cfg.avdName;
  d.warmFallbackDone = false;
  d.save->pendingResult.store(0);

  bool useSnapshot = false;
  if (cfg.quickBoot) {
    if (SnapshotFilesExist(cfg.avdName)) {
      if (SnapshotSignatureMatches(cfg.avdName, cfg)) {
        useSnapshot = true;
      } else {
        d.Log("engine: quickboot snapshot invalidated (config signature changed)");
        DeleteQuickbootFiles(cfg.avdName);
      }
    }
  }
  if (useSnapshot) {
    d.Log("engine: quickboot snapshot found - loading " + std::string(kQuickbootName));
  }
  if (!LaunchProcess(useSnapshot, err)) return false;
  return true;
}

bool EmulatorHost::SaveQuickbootSnapshot() {
  if (!impl_) return false;
  Impl& d = *impl_;
  if (state_ != State::Running) {
    d.Log("engine: quickboot snapshot save skipped (engine not running)");
    return false;
  }
  if (!d.adb || !d.adb->Configured() || d.adb->Serial().empty()) {
    d.Log("engine: quickboot snapshot save skipped (adb not configured)");
    return false;
  }
  bool expected = false;
  if (!d.save->inFlight.compare_exchange_strong(expected, true)) {
    d.Log("engine: quickboot snapshot save already in progress");
    return false;
  }
  std::string out;
  const int code = d.adb->Run({"emu", "avd", "snapshot", "save", kQuickbootName}, &out,
                              kSnapshotSaveTimeoutMs);
  const bool ok = (code == 0 && out.find("OK") != std::string::npos);
  if (ok) {
    WriteTextFile(SnapshotSigPath(d.cfg.avdName), QuickbootSignature(d.cfg));
  }
  d.save->inFlight.store(false);
  d.Log(ok ? "engine: quickboot snapshot saved" : "engine: quickboot snapshot save failed");
  return ok;
}

bool EmulatorHost::HasQuickbootSnapshot() const {
  if (!impl_) return false;
  const Impl& d = *impl_;
  const AppConfig cfg = d.cfg.avdName.empty() ? AppConfig::Defaults() : d.cfg;
  return SnapshotFilesExist(cfg.avdName) && SnapshotSignatureMatches(cfg.avdName, cfg);
}

void EmulatorHost::Stop() {
  if (!impl_) return;
  Impl& d = *impl_;
  const bool wasActive = (state_ != State::Stopped) || (d.process != nullptr) || embedded_ ||
                         (d.emuPid != 0) || (d.windowPid != 0) || (d.emuHwnd != nullptr);

  // If an async snapshot save is in flight, let it finish (bounded) before we
  // terminate the emulator so the saved snapshot is never torn mid-write.
  if (d.save->inFlight.load()) {
    const uint64_t waitStart = NowMs();
    while (d.save->inFlight.load() && NowMs() - waitStart < kSnapshotSaveTimeoutMs) {
      SleepMs(100);
    }
    if (d.save->inFlight.load()) {
      // Stuck save: the snapshot files can no longer be trusted.
      DeleteQuickbootFiles(d.cfg.avdName);
      d.Log("engine: quickboot snapshot save timed out - snapshot invalidated");
    }
  }

  // Persist the running guest state (user apps/data) before killing the engine,
  // but never snapshot a half-booted guest.
  if (d.cfg.quickBoot && state_ == State::Running && d.adb && d.adb->Configured() &&
      !d.adb->Serial().empty()) {
    bool expected = false;
    if (d.save->inFlight.compare_exchange_strong(expected, true)) {
      std::string out;
      const int code = d.adb->Run({"emu", "avd", "snapshot", "save", kQuickbootName}, &out,
                                  kSnapshotSaveTimeoutMs);
      const bool ok = (code == 0 && out.find("OK") != std::string::npos);
      if (ok) {
        WriteTextFile(SnapshotSigPath(d.cfg.avdName), QuickbootSignature(d.cfg));
        d.Log("engine: quickboot snapshot persisted on stop");
      } else {
        d.Log("engine: quickboot snapshot save on stop failed");
      }
      d.save->inFlight.store(false);
      d.save->pendingResult.store(0);
    }
  }

  // Synchronous process-tree termination is the primary stop path (async adb
  // `emu kill` is only best-effort and never runs if the app is exiting).
  if (d.process) {
    if (WaitForSingleObject(d.process, 0) != WAIT_OBJECT_0) {
      TerminateProcess(d.process, 1);
      WaitForSingleObject(d.process, 300);
    }
  }
  if (d.emuPid != 0) KillPidTree(d.emuPid);
  if (d.windowPid != 0 && d.windowPid != d.emuPid) KillPidTree(d.windowPid);

  if (d.process) {
    CloseHandle(d.process);
    d.process = nullptr;
  }

  if (d.adb && !d.adb->Serial().empty()) {
    d.adb->Enqueue({"emu", "kill"});
  }

  if (d.hostHwnd && IsWindow(d.hostHwnd)) {
    ShowWindow(d.hostHwnd, SW_HIDE);
  }

  state_ = State::Stopped;
  embedded_ = false;
  emuHwnd_ = nullptr;
  emuPid_ = 0;
  d.embedded = false;
  d.emuHwnd = nullptr;
  d.emuPid = 0;
  d.windowPid = 0;
  d.emuPlaced = false;
  d.lastHostRect = RECT{0, 0, 0, 0};
  d.boot = std::make_shared<BootState>();
  d.visible = true;
  d.lastVisibleApplied = true;
  d.launchedWithSnapshot = false;

  if (wasActive) d.Log("engine: stopped");
}

void EmulatorHost::Tick(RECT canvasPx) {
  if (!impl_) return;
  Impl& d = *impl_;
  const uint64_t now = NowMs();

  const int canvasW = canvasPx.right - canvasPx.left;
  const int canvasH = canvasPx.bottom - canvasPx.top;
  const bool sizeOk = (canvasW >= 16 && canvasH >= 16);

  // --- Host window layout -------------------------------------------------
  bool rectChanged = false;
  if (d.hostHwnd && IsWindow(d.hostHwnd)) {
    const bool wantHost = sizeOk && embedded_ && d.visible;
    if (wantHost) {
      if (!RectEq(canvasPx, d.lastHostRect)) {
        MoveWindow(d.hostHwnd, canvasPx.left, canvasPx.top, canvasW, canvasH, TRUE);
        d.lastHostRect = canvasPx;
        rectChanged = true;
      }
      if (!IsWindowVisible(d.hostHwnd)) ShowWindow(d.hostHwnd, SW_SHOW);
    } else {
      if (IsWindowVisible(d.hostHwnd)) ShowWindow(d.hostHwnd, SW_HIDE);
    }
  }

  auto clearEmbedded = [this, &d](const char* reason) {
    if (d.process) {
      if (WaitForSingleObject(d.process, 0) != WAIT_OBJECT_0) TerminateProcess(d.process, 1);
      CloseHandle(d.process);
      d.process = nullptr;
    }
    if (d.hostHwnd && IsWindow(d.hostHwnd)) ShowWindow(d.hostHwnd, SW_HIDE);
    d.embedded = false;
    d.emuHwnd = nullptr;
    d.emuPlaced = false;
    d.emuPid = 0;
    d.windowPid = 0;
    d.boot->flag.store(0);
    d.boot->pending.store(false);
    d.lastHostRect = RECT{0, 0, 0, 0};
    embedded_ = false;
    emuHwnd_ = nullptr;
    emuPid_ = 0;
    state_ = State::Stopped;
    if (reason) d.Log(std::string("engine: ") + reason);
  };

  // Warm-launch failure path: drop the unusable snapshot, kill whatever is
  // left, and relaunch cold with the same config.
  auto fallbackToCold = [this, &d](const std::string& reason) {
    d.Log("engine: quickboot load failed (" + reason + "); falling back to cold boot");
    DeleteQuickbootFiles(d.cfg.avdName);
    if (d.process) {
      if (WaitForSingleObject(d.process, 0) != WAIT_OBJECT_0) TerminateProcess(d.process, 1);
      WaitForSingleObject(d.process, 300);
      CloseHandle(d.process);
      d.process = nullptr;
    }
    if (d.emuPid != 0) KillPidTree(d.emuPid);
    if (d.windowPid != 0 && d.windowPid != d.emuPid) KillPidTree(d.windowPid);
    if (d.hostHwnd && IsWindow(d.hostHwnd)) ShowWindow(d.hostHwnd, SW_HIDE);
    d.embedded = false;
    d.emuHwnd = nullptr;
    d.emuPlaced = false;
    d.emuPid = 0;
    d.windowPid = 0;
    d.lastHostRect = RECT{0, 0, 0, 0};
    embedded_ = false;
    emuHwnd_ = nullptr;
    emuPid_ = 0;
    d.warmFallbackDone = true;
    d.launchedWithSnapshot = false;
    std::string launchErr;
    if (!LaunchProcess(false, launchErr)) {
      state_ = State::Failed;
      lastError_ = launchErr;
      d.Log("engine: cold boot fallback failed: " + launchErr);
    }
  };

  // --- Stage / async-save logging (values recorded on the adb worker) ----
  if (!d.adbOnlineLogged && d.boot->adbOnline.load() == 1) {
    d.adbOnlineLogged = true;
    d.Log(FormatString("engine: boot stage=adb-online elapsedMs=%llu",
                       static_cast<unsigned long long>(d.boot->adbOnlineMs.load())));
  }
  if (!d.inputReadyLogged && d.boot->inputReady.load() == 1) {
    d.inputReadyLogged = true;
    d.Log(FormatString("engine: boot stage=input_ready elapsedMs=%llu",
                       static_cast<unsigned long long>(d.boot->inputReadyMs.load())));
  }
  const int saveResult = d.save->pendingResult.exchange(0);
  if (saveResult == 2) {
    d.Log("engine: quickboot snapshot saved");
  } else if (saveResult == 3) {
    d.Log("engine: quickboot snapshot save failed");
  }

  bool forcePlace = false;

  // --- State machine ------------------------------------------------------
  if (state_ == State::Launching) {
    if (d.launchedWithSnapshot && !d.warmFallbackDone && d.boot->bootCompletedMs.load() == 0 &&
        now - d.launchMs > kWarmBootWatchdogMs) {
      fallbackToCold("watchdog expired waiting for emulator window");
      return;
    }
    HWND discovered = nullptr;
    bool ranFind = false;
    if (d.lastFindMs == 0 || now - d.lastFindMs >= 500) {
      ranFind = true;
      d.lastFindMs = now;
      if (d.emuPid != 0) {
        const std::vector<ProcEntry> procs = SnapshotProcesses();
        const std::set<DWORD> pids = CollectPidSet(procs, d.emuPid);
        FindCtx ctx;
        ctx.pids = &pids;
        ctx.avdName = d.avdName;
        EnumWindows(EnumWindowProc, reinterpret_cast<LPARAM>(&ctx));
        discovered = ctx.best;
      }
    }

    if (discovered && IsWindow(discovered) && d.hostHwnd && IsWindow(d.hostHwnd)) {
      LONG_PTR style = GetWindowLongPtrW(discovered, GWL_STYLE);
      style &= ~static_cast<LONG_PTR>(WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                                      WS_SYSMENU | WS_VISIBLE | WS_BORDER | WS_DLGFRAME);
      style |= static_cast<LONG_PTR>(WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
      SetWindowLongPtrW(discovered, GWL_STYLE, style);

      LONG_PTR ex = GetWindowLongPtrW(discovered, GWL_EXSTYLE);
      ex &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME);
      SetWindowLongPtrW(discovered, GWL_EXSTYLE, ex);

      DWORD ownerPid = 0;
      GetWindowThreadProcessId(discovered, &ownerPid);
      HideEmulatorChrome(discovered, ownerPid);

      SetParent(discovered, d.hostHwnd);
      ShowWindow(discovered, SW_SHOW);

      d.emuHwnd = discovered;
      emuHwnd_ = discovered;
      d.embedded = true;
      embedded_ = true;
      d.windowPid = ownerPid;
      d.emuPlaced = false;
      d.lastHostRect = RECT{0, 0, 0, 0};
      d.lastChromeHideMs = NowMs();
      state_ = State::Booting;
      lastError_.clear();
      d.lastBootPollMs = 0;
      forcePlace = true;
      d.Log("engine: embedded emulator window");
      d.Log(FormatString("engine: boot stage=embedded elapsedMs=%llu",
                         static_cast<unsigned long long>(now > d.launchMs ? now - d.launchMs : 0)));
    } else if (ranFind) {
      // Only test exit/timeout on the ticks where discovery ran.
      if (d.process && WaitForSingleObject(d.process, 0) == WAIT_OBJECT_0) {
        if (d.launchedWithSnapshot && !d.warmFallbackDone && d.boot->bootCompletedMs.load() == 0) {
          fallbackToCold("emulator exited before opening its window");
          return;
        }
        state_ = State::Failed;
        lastError_ = "emulator exited before opening its window";
        d.Log("engine: " + lastError_);
      } else if (now - d.launchMs > 120000) {
        if (d.launchedWithSnapshot && !d.warmFallbackDone && d.boot->bootCompletedMs.load() == 0) {
          fallbackToCold("timed out waiting for emulator window");
          return;
        }
        state_ = State::Failed;
        lastError_ = "timed out waiting for emulator window";
        d.Log("engine: " + lastError_);
      }
    }
  } else if (state_ == State::Booting || state_ == State::Running) {
    if (embedded_ && d.emuHwnd && !IsWindow(d.emuHwnd)) {
      if (d.launchedWithSnapshot && !d.warmFallbackDone && d.boot->bootCompletedMs.load() == 0) {
        fallbackToCold("emulator exited during snapshot resume");
        return;
      }
      clearEmbedded("emulator exited");
    } else if (d.process && WaitForSingleObject(d.process, 0) == WAIT_OBJECT_0) {
      if (d.launchedWithSnapshot && !d.warmFallbackDone && d.boot->bootCompletedMs.load() == 0) {
        fallbackToCold("emulator exited during snapshot resume");
        return;
      }
      clearEmbedded("emulator exited");
    }
    if (state_ == State::Booting && d.launchedWithSnapshot && !d.warmFallbackDone &&
        d.boot->bootCompletedMs.load() == 0 && now - d.launchMs > kWarmBootWatchdogMs) {
      fallbackToCold("watchdog 45000 ms exceeded without boot_completed");
      return;
    }
  }

  // --- Boot detection & adb polling (<= 500 ms cadence) -------------------
  const bool pollingActive = (state_ == State::Launching || state_ == State::Booting);
  if (pollingActive && d.adb && d.adb->Configured() && !d.boot->pending.load() &&
      (d.lastBootPollMs == 0 || now - d.lastBootPollMs >= kBootPollIntervalMs)) {
    d.lastBootPollMs = now;
    d.boot->pending.store(true);
    std::shared_ptr<BootState> boot = d.boot;
    const uint64_t startMs = d.launchMs;
    AdbBridge* adb = d.adb;
    adb->EnqueueJob([adb, boot, startMs]() {
      std::string out;
      bool device = (boot->adbOnline.load() != 0);
      if (!device) {
        const int code = adb->Run({"get-state"}, &out, kBootPollTimeoutMs);
        if (code == 0 && TrimWs(out) == "device") {
          boot->adbOnlineMs.store(NowMs() - startMs);
          boot->adbOnline.store(1);
          device = true;
        }
      }
      if (device && boot->bootCompletedMs.load() == 0) {
        out.clear();
        const int code = adb->Run({"shell", "getprop", "sys.boot_completed"}, &out, kBootPollTimeoutMs);
        const std::string trimmed = TrimWs(out);
        if (code == 0 && !trimmed.empty() && trimmed[0] == '1') {
          boot->bootCompletedMs.store(NowMs() - startMs);
          boot->flag.store(1);
        }
      }
      boot->pending.store(false);
    });
  }

  if (state_ == State::Booting && d.boot->flag.load() == 1) {
    if (!d.bootCompletedLogged) {
      d.bootCompletedLogged = true;
      d.Log(FormatString("engine: boot stage=boot_completed elapsedMs=%llu",
                         static_cast<unsigned long long>(d.boot->bootCompletedMs.load())));
      d.Log("engine: Android boot completed");
    }
    state_ = State::Running;
    // First cold boot or invalidated snapshot: capture a fresh quick-boot
    // snapshot asynchronously once Android is fully up.
    if (d.cfg.quickBoot && !d.snapshotValidAtStart && !d.autoSaveScheduled && d.adb &&
        d.adb->Configured() && !d.adb->Serial().empty()) {
      d.autoSaveScheduled = true;
      bool expected = false;
      if (d.save->inFlight.compare_exchange_strong(expected, true)) {
        std::shared_ptr<SaveState> save = d.save;
        const std::string avdName = d.cfg.avdName;
        const std::string sig = QuickbootSignature(d.cfg);
        AdbBridge* adb = d.adb;
        adb->EnqueueJob([adb, save, avdName, sig]() {
          std::string out;
          const int code = adb->Run({"emu", "avd", "snapshot", "save", kQuickbootName}, &out,
                                    kSnapshotSaveTimeoutMs);
          const bool ok = (code == 0 && out.find("OK") != std::string::npos);
          if (ok) WriteTextFile(SnapshotSigPath(avdName), sig);
          save->pendingResult.store(ok ? 2 : 3);
          save->inFlight.store(false);
        });
      }
    }
  }

  // Input readiness probe: once Android reports boot_completed, a successful
  // `input keyevent 0` proves the input service answers adb injection.
  if (d.bootCompletedLogged && !d.inputReadyLogged && d.boot->inputReady.load() == 0 &&
      d.adb && d.adb->Configured() && !d.adb->Serial().empty() &&
      !d.boot->inputPending.load() && d.boot->inputAttempts.load() < 12 &&
      (d.lastInputProbeMs == 0 || now - d.lastInputProbeMs >= kBootPollIntervalMs)) {
    d.lastInputProbeMs = now;
    d.boot->inputPending.store(true);
    d.boot->inputAttempts.fetch_add(1);
    std::shared_ptr<BootState> boot = d.boot;
    const uint64_t startMs = d.launchMs;
    AdbBridge* adb = d.adb;
    adb->EnqueueJob([adb, boot, startMs]() {
      std::string out;
      const int code = adb->Run({"shell", "input", "keyevent", "0"}, &out, kInputProbeTimeoutMs);
      if (code == 0) {
        boot->inputReadyMs.store(NowMs() - startMs);
        boot->inputReady.store(1);
      }
      boot->inputPending.store(false);
    });
  }

  // --- Emulator child placement -------------------------------------------
  if (embedded_ && d.emuHwnd && IsWindow(d.emuHwnd) && d.hostHwnd && IsWindow(d.hostHwnd)) {
    if (GetParent(d.emuHwnd) != d.hostHwnd) {
      SetParent(d.emuHwnd, d.hostHwnd);
      d.emuPlaced = false;
      forcePlace = true;
    }
    if (sizeOk && d.visible) {
      // Qt can resize/position itself after SetParent; keep the render window
      // locked to the host client area on every tick.
      if (d.emuPlaced) {
        RECT wr{};
        POINT org{0, 0};
        ClientToScreen(d.hostHwnd, &org);
        if (!GetWindowRect(d.emuHwnd, &wr) || wr.left != org.x || wr.top != org.y ||
            (wr.right - wr.left) != canvasW || (wr.bottom - wr.top) != canvasH) {
          d.emuPlaced = false;
        }
      }
      if (rectChanged || forcePlace || !d.emuPlaced) {
        SetWindowPos(d.emuHwnd, HWND_TOP, 0, 0, canvasW, canvasH,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
        d.emuPlaced = true;
        d.lastChromeHideMs = 0;
      }
    }
    if (d.visible && (d.lastChromeHideMs == 0 || now - d.lastChromeHideMs >= 400)) {
      d.lastChromeHideMs = now;
      HideEmulatorChrome(d.emuHwnd, d.windowPid);
    }
    if (d.lastVisibleApplied != d.visible) {
      d.lastVisibleApplied = d.visible;
      ShowWindow(d.emuHwnd, d.visible ? SW_SHOW : SW_HIDE);
    }
  }
}

void EmulatorHost::SetEmulatorVisible(bool visible) {
  if (!impl_) return;
  Impl& d = *impl_;
  d.visible = visible;
  d.lastVisibleApplied = visible;
  if (d.emuHwnd && IsWindow(d.emuHwnd)) {
    ShowWindow(d.emuHwnd, visible ? SW_SHOW : SW_HIDE);
  }
}

void EmulatorHost::SetCrop(int cropRightPx, int cropTopPx) {
  if (!impl_) return;
  Impl& d = *impl_;
  d.cropRight = cropRightPx;
  d.cropTop = cropTopPx;
  d.lastHostRect = RECT{0, 0, 0, 0};
  d.emuPlaced = false;
}

}  // namespace vx
