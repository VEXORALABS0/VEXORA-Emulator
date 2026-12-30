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

// Shared between the UI thread and the adb worker callback so a late callback
// never touches a destroyed EmulatorHost::Impl.
struct BootState {
  std::atomic<int> flag{0};
  std::atomic<bool> pending{false};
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
  uint64_t lastChromeHideMs = 0;
  std::shared_ptr<BootState> boot = std::make_shared<BootState>();
  AppConfig cfg;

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

bool EmulatorHost::Start(const AppConfig& cfg, std::string& err) {
  if (!impl_) {
    err = "emulator host not initialized";
    return false;
  }
  Impl& d = *impl_;
  if (state_ != State::Stopped) {
    err = "engine is already running";
    return false;
  }
  if (!FileExists(d.emulatorExe)) {
    err = "emulator.exe not found: " + d.emulatorExe;
    return false;
  }

  d.cfg = cfg;
  d.avdName = cfg.avdName;

  const std::vector<std::string> args = {
      "-avd", cfg.avdName,
      "-gpu", cfg.gpuMode,
      "-no-boot-anim",
      "-no-snapshot-load",
      "-no-snapshot-save",
      "-memory", std::to_string(cfg.ramMb),
      "-cores", std::to_string(cfg.cores),
      "-no-metrics",
      "-netdelay", "none",
      "-netspeed", "full",
  };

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
  d.boot->flag.store(0);
  d.boot->pending.store(false);
  d.launchMs = NowMs();
  d.lastFindMs = 0;
  d.lastBootPollMs = 0;
  d.lastChromeHideMs = 0;
  d.lastHostRect = RECT{0, 0, 0, 0};
  state_ = State::Launching;
  lastError_.clear();

  d.Log("engine: launching " + Narrow(cmd));
  return true;
}

void EmulatorHost::Stop() {
  if (!impl_) return;
  Impl& d = *impl_;
  const bool wasActive = (state_ != State::Stopped) || (d.process != nullptr) || embedded_ ||
                         (d.emuPid != 0) || (d.windowPid != 0) || (d.emuHwnd != nullptr);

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
  d.boot->flag.store(0);
  d.boot->pending.store(false);
  d.visible = true;
  d.lastVisibleApplied = true;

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

  bool forcePlace = false;

  // --- State machine ------------------------------------------------------
  if (state_ == State::Launching) {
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
    } else if (ranFind) {
      // Only test exit/timeout on the ticks where discovery ran.
      if (d.process && WaitForSingleObject(d.process, 0) == WAIT_OBJECT_0) {
        state_ = State::Failed;
        lastError_ = "emulator exited before opening its window";
        d.Log("engine: " + lastError_);
      } else if (now - d.launchMs > 120000) {
        state_ = State::Failed;
        lastError_ = "timed out waiting for emulator window";
        d.Log("engine: " + lastError_);
      }
    }
  } else if (state_ == State::Booting || state_ == State::Running) {
    if (embedded_ && d.emuHwnd && !IsWindow(d.emuHwnd)) {
      clearEmbedded("emulator exited");
    } else if (d.process && WaitForSingleObject(d.process, 0) == WAIT_OBJECT_0) {
      clearEmbedded("emulator exited");
    }
  }

  // --- Boot detection -----------------------------------------------------
  if (state_ == State::Booting) {
    if (d.boot->flag.load() == 1) {
      state_ = State::Running;
      d.Log("engine: Android boot completed");
    } else if (d.adb && !d.boot->pending.load() &&
               (d.lastBootPollMs == 0 || now - d.lastBootPollMs >= 1500)) {
      d.lastBootPollMs = now;
      d.boot->pending.store(true);
      std::shared_ptr<BootState> boot = d.boot;
      d.adb->Enqueue({"shell", "getprop", "sys.boot_completed"},
                     [boot](int /*exitCode*/, const std::string& out) {
                       boot->pending.store(false);
                       const std::string trimmed = TrimWs(out);
                       if (!trimmed.empty() && trimmed[0] == '1') {
                         boot->flag.store(1);
                       }
                     });
    }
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
