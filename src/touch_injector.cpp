// VEXORA Emulator - low-latency touch injection into the Android guest.
// Path A ("sendevent"): persistent `adb shell` + evdev protocol B (multitouch) or
// single-touch ABS_X/ABS_Y. Path B ("input"): fallback `adb shell input tap|swipe`.
#include "touch_injector.h"
#include "bs_actions.h"
#include "proc.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace vx {

namespace {

constexpr size_t kQueueCap = 256;

std::string LowerAscii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

bool ContainsNoCase(const std::string& hay, const char* needleLower) {
  return LowerAscii(hay).find(needleLower) != std::string::npos;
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
    size_t nl = text.find('\n', start);
    if (nl == std::string::npos) {
      lines.push_back(text.substr(start));
      break;
    }
    lines.push_back(text.substr(start, nl - start));
    start = nl + 1;
  }
  return lines;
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

bool AdbUnavailable(const ProcResult& r) {
  if (!r.launched) return true;
  if (r.exitCode == 127 || r.exitCode == 126) return true;
  const std::string merged = r.out + r.err;
  if (merged.find("not found") != std::string::npos) return true;
  return false;
}

// Parses "Physical size: 1280x720" / "Override size: 1280x720".
bool ParseWmSize(const std::string& out, int& w, int& h) {
  auto parseLine = [&](const std::string& line, const char* tag, int& ow, int& oh) -> bool {
    size_t pos = line.find(tag);
    if (pos == std::string::npos) return false;
    int a = 0, b = 0;
    const char* p = line.c_str() + pos + std::strlen(tag);
    if (std::sscanf(p, " %dx%d", &a, &b) == 2 && a > 0 && b > 0) {
      ow = a;
      oh = b;
      return true;
    }
    return false;
  };
  int ow = 0, oh = 0, pw = 0, ph = 0;
  for (const std::string& raw : SplitLines(out)) {
    if (parseLine(raw, "Override size:", ow, oh)) {
      w = ow;
      h = oh;
      return true;
    }
    parseLine(raw, "Physical size:", pw, ph);
  }
  if (pw > 0 && ph > 0) {
    w = pw;
    h = ph;
    return true;
  }
  return false;
}

struct RawDevice {
  std::string path;
  std::string name;
  bool mtX = false, mtY = false;
  int mtMinX = 0, mtMaxX = 0, mtMinY = 0, mtMaxY = 0;
  bool sX = false, sY = false;
  int sMinX = 0, sMaxX = 0, sMinY = 0, sMaxY = 0;
};

void ParseAbsAxis(RawDevice& cur, const std::string& axis, const std::string& tail) {
  int mn = 0, mx = 0;
  const char* pmn = std::strstr(tail.c_str(), "min ");
  const char* pmx = std::strstr(tail.c_str(), "max ");
  if (pmn) std::sscanf(pmn, "min %d", &mn);
  if (pmx) std::sscanf(pmx, "max %d", &mx);

  if (axis == "ABS_MT_POSITION_X") {
    cur.mtX = true;
    cur.mtMinX = mn;
    cur.mtMaxX = mx;
  } else if (axis == "ABS_MT_POSITION_Y") {
    cur.mtY = true;
    cur.mtMinY = mn;
    cur.mtMaxY = mx;
  } else if (axis == "ABS_X") {
    cur.sX = true;
    cur.sMinX = mn;
    cur.sMaxX = mx;
  } else if (axis == "ABS_Y") {
    cur.sY = true;
    cur.sMinY = mn;
    cur.sMaxY = mx;
  }
}

// Parses `getevent -pl` into one block per "add device" line.
// getevent prints the type header ("ABS (0003):") only on the first axis of a
// type; every following axis of that type is a continuation line indented with
// spaces and starts directly with "ABS_...". Both forms must be parsed or the
// second touch axis (e.g. ABS_MT_POSITION_Y / ABS_Y) is silently lost.
std::vector<RawDevice> ParseGetEvent(const std::string& out) {
  std::vector<RawDevice> devices;
  RawDevice cur;
  bool haveCur = false;
  bool inAbs = false;

  for (const std::string& raw : SplitLines(out)) {
    std::string line = raw;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::string trimmed = Trim(line);

    if (trimmed.rfind("add device", 0) == 0) {
      if (haveCur && !cur.path.empty()) devices.push_back(cur);
      cur = RawDevice();
      haveCur = true;
      inAbs = false;
      size_t colon = trimmed.find(':');
      if (colon != std::string::npos) {
        cur.path = Trim(trimmed.substr(colon + 1));
      }
      continue;
    }
    if (!haveCur) continue;

    if (trimmed.rfind("name:", 0) == 0) {
      size_t q1 = trimmed.find('"');
      size_t q2 = trimmed.rfind('"');
      if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1) {
        cur.name = trimmed.substr(q1 + 1, q2 - q1 - 1);
      } else {
        cur.name = Trim(trimmed.substr(5));
      }
      inAbs = false;
      continue;
    }

    size_t absPos = line.find("ABS (0003):");
    if (absPos != std::string::npos) {
      inAbs = true;
      std::string rest = line.substr(absPos + std::strlen("ABS (0003):"));
      size_t colon = rest.find(':');
      if (colon != std::string::npos) {
        ParseAbsAxis(cur, Trim(rest.substr(0, colon)), rest.substr(colon + 1));
      }
      continue;
    }

    if (inAbs) {
      if (trimmed.rfind("ABS_", 0) == 0) {
        // Continuation line for another axis of the same ABS type.
        size_t colon = trimmed.find(':');
        if (colon != std::string::npos) {
          ParseAbsAxis(cur, Trim(trimmed.substr(0, colon)), trimmed.substr(colon + 1));
        }
        continue;
      }
      // Another event-type section header ("KEY (0001): ...") or footer ends ABS.
      if (line.find(" (") != std::string::npos && trimmed.find("):") != std::string::npos) {
        inAbs = false;
        continue;
      }
      if (trimmed.empty()) continue;
      if (trimmed.rfind("input props", 0) == 0 || trimmed.rfind("events:", 0) == 0) {
        inAbs = false;
      }
      continue;
    }
  }
  if (haveCur && !cur.path.empty()) devices.push_back(cur);
  return devices;
}

}  // namespace

struct TouchInjector::Impl {
  std::string adbPath;
  std::string serial;
  int screenW = 0;
  int screenH = 0;

  std::string devPath;
  std::string devName;
  bool multitouch = false;
  int minX = 0, maxX = 0, minY = 0, maxY = 0;

  std::string mode;  // "sendevent" | "input" | ""
  PipeProcess shell;

  std::thread worker;
  std::mutex mu;
  std::condition_variable cv;
  std::deque<TouchEvent> queue;
  bool stop = false;
  bool running = false;

  std::atomic<bool> ready{false};
  std::atomic<uint64_t> dropped{0};
  LogFn log;

  // sendevent state.
  int nextTrackId = 100;
  std::array<int, 16> slotTrack{};
  bool writeFailLogged = false;

  // input-fallback state.
  struct Pending {
    bool active = false;
    float x0 = 0.0f, y0 = 0.0f;
    float lastX = 0.0f, lastY = 0.0f;
    uint64_t t0 = 0;
  };
  std::array<Pending, 16> pending{};

  Impl() { slotTrack.fill(-1); }

  void Log(const std::string& line) {
    if (log) log(line);
  }

  int ClampSlot(int s) const {
    if (s < 0) return 0;
    if (s > 15) return 15;
    return s;
  }

  int ToDevX(float nx) const {
    double v = static_cast<double>(minX) + static_cast<double>(nx) * static_cast<double>(maxX - minX);
    long long r = std::llround(v);
    if (r < minX) r = minX;
    if (r > maxX) r = maxX;
    return static_cast<int>(r);
  }

  int ToDevY(float ny) const {
    double v = static_cast<double>(minY) + static_cast<double>(ny) * static_cast<double>(maxY - minY);
    long long r = std::llround(v);
    if (r < minY) r = minY;
    if (r > maxY) r = maxY;
    return static_cast<int>(r);
  }

  int ToPxX(float nx) const {
    int w = screenW > 0 ? screenW : 1;
    long long r = std::llround(static_cast<double>(nx) * static_cast<double>(w));
    if (r < 0) r = 0;
    if (r > w - 1) r = w - 1;
    return static_cast<int>(r);
  }

  int ToPxY(float ny) const {
    int h = screenH > 0 ? screenH : 1;
    long long r = std::llround(static_cast<double>(ny) * static_cast<double>(h));
    if (r < 0) r = 0;
    if (r > h - 1) r = h - 1;
    return static_cast<int>(r);
  }

  static void AppendEvent(std::string& block, const std::string& path, int type, int code, int value) {
    block += "sendevent ";
    block += path;
    block += ' ';
    block += std::to_string(type);
    block += ' ';
    block += std::to_string(code);
    block += ' ';
    block += std::to_string(value);
    block += '\n';
  }

  void EmitMtDown(std::string& b, int slot, int x, int y) {
    const int id = nextTrackId;
    slotTrack[static_cast<size_t>(slot)] = id;
    ++nextTrackId;
    if (nextTrackId >= 0x7fffffff) nextTrackId = 1;
    AppendEvent(b, devPath, 3, 47, slot);      // ABS_MT_SLOT
    AppendEvent(b, devPath, 3, 57, id);        // ABS_MT_TRACKING_ID
    AppendEvent(b, devPath, 3, 53, x);         // ABS_MT_POSITION_X
    AppendEvent(b, devPath, 3, 54, y);         // ABS_MT_POSITION_Y
    AppendEvent(b, devPath, 1, 330, 1);        // BTN_TOUCH
    AppendEvent(b, devPath, 0, 0, 0);          // SYN_REPORT
  }

  void EmitMtMove(std::string& b, int slot, int x, int y) {
    AppendEvent(b, devPath, 3, 47, slot);
    AppendEvent(b, devPath, 3, 53, x);
    AppendEvent(b, devPath, 3, 54, y);
    AppendEvent(b, devPath, 0, 0, 0);
  }

  void EmitMtUp(std::string& b, int slot) {
    slotTrack[static_cast<size_t>(slot)] = -1;
    AppendEvent(b, devPath, 3, 47, slot);
    AppendEvent(b, devPath, 3, 57, -1);
    AppendEvent(b, devPath, 0, 0, 0);
  }

  void EmitStDown(std::string& b, int x, int y) {
    AppendEvent(b, devPath, 3, 0, x);          // ABS_X
    AppendEvent(b, devPath, 3, 1, y);          // ABS_Y
    AppendEvent(b, devPath, 1, 330, 1);        // BTN_TOUCH
    AppendEvent(b, devPath, 0, 0, 0);
  }

  void EmitStMove(std::string& b, int x, int y) {
    AppendEvent(b, devPath, 3, 0, x);
    AppendEvent(b, devPath, 3, 1, y);
    AppendEvent(b, devPath, 0, 0, 0);
  }

  void EmitStUp(std::string& b) {
    AppendEvent(b, devPath, 1, 330, 0);
    AppendEvent(b, devPath, 0, 0, 0);
  }

  void FlushBlock(const std::string& block) {
    if (block.empty()) return;
    if (!shell.WriteAll(block)) {
      if (!writeFailLogged) {
        writeFailLogged = true;
        Log("touch injector: sendevent write failed, continuing");
      }
    }
  }

  void RunInput(const std::vector<std::string>& args) {
    RunProcess(BuildAdbCmd(adbPath, serial, args), {}, 15000);
  }

  void ProcessSendevent(const TouchEvent& ev) {
    std::string block;
    switch (ev.kind) {
      case TouchEvent::Kind::Down: {
        const int slot = ClampSlot(ev.slot);
        if (multitouch) {
          EmitMtDown(block, slot, ToDevX(ev.x), ToDevY(ev.y));
        } else {
          EmitStDown(block, ToDevX(ev.x), ToDevY(ev.y));
        }
        break;
      }
      case TouchEvent::Kind::Move: {
        const int slot = ClampSlot(ev.slot);
        if (multitouch) {
          EmitMtMove(block, slot, ToDevX(ev.x), ToDevY(ev.y));
        } else {
          EmitStMove(block, ToDevX(ev.x), ToDevY(ev.y));
        }
        break;
      }
      case TouchEvent::Kind::Up: {
        const int slot = ClampSlot(ev.slot);
        if (multitouch) {
          EmitMtUp(block, slot);
        } else {
          EmitStUp(block);
        }
        break;
      }
      case TouchEvent::Kind::Tap: {
        const int slot = multitouch ? 9 : 0;
        const int x = ToDevX(ev.x), y = ToDevY(ev.y);
        if (multitouch) {
          EmitMtDown(block, slot, x, y);
          EmitMtUp(block, slot);
        } else {
          EmitStDown(block, x, y);
          EmitStUp(block);
        }
        break;
      }
      case TouchEvent::Kind::Swipe: {
        // Protocol-B swipe: down at start, interpolated moves over durationMs, up at end.
        const int slot = multitouch ? 9 : 0;
        const int x0 = ToDevX(ev.x), y0 = ToDevY(ev.y);
        const int x1 = ToDevX(ev.x2), y1 = ToDevY(ev.y2);
        int dur = ev.durationMs;
        if (dur < 1) dur = 1;
        if (dur > 2000) dur = 2000;
        const int steps = std::max(1, std::min(30, dur / 10));
        if (multitouch) {
          EmitMtDown(block, slot, x0, y0);
        } else {
          EmitStDown(block, x0, y0);
        }
        for (int i = 1; i <= steps; ++i) {
          const float t = static_cast<float>(i) / static_cast<float>(steps);
          const int xi = x0 + static_cast<int>(std::lround(static_cast<double>(x1 - x0) * t));
          const int yi = y0 + static_cast<int>(std::lround(static_cast<double>(y1 - y0) * t));
          if (multitouch) {
            EmitMtMove(block, slot, xi, yi);
          } else {
            EmitStMove(block, xi, yi);
          }
          FlushBlock(block);
          block.clear();
          SleepMs(dur / steps);
        }
        if (multitouch) {
          EmitMtUp(block, slot);
        } else {
          EmitStUp(block);
        }
        break;
      }
    }
    FlushBlock(block);
  }

  void ProcessInputMode(const TouchEvent& ev) {
    switch (ev.kind) {
      case TouchEvent::Kind::Down: {
        const int slot = ClampSlot(ev.slot);
        Pending& p = pending[static_cast<size_t>(slot)];
        p.active = true;
        p.x0 = ev.x;
        p.y0 = ev.y;
        p.lastX = ev.x;
        p.lastY = ev.y;
        p.t0 = NowMs();
        break;
      }
      case TouchEvent::Kind::Move: {
        const int slot = ClampSlot(ev.slot);
        Pending& p = pending[static_cast<size_t>(slot)];
        if (p.active) {
          p.lastX = ev.x;
          p.lastY = ev.y;
        }
        break;
      }
      case TouchEvent::Kind::Up: {
        const int slot = ClampSlot(ev.slot);
        Pending& p = pending[static_cast<size_t>(slot)];
        if (!p.active) break;
        p.active = false;
        const float dx = p.lastX - p.x0;
        const float dy = p.lastY - p.y0;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist >= 0.004f) {
          int dur = static_cast<int>(NowMs() - p.t0);
          if (dur < 60) dur = 60;
          RunInput({"shell", "input", "swipe",
                    std::to_string(ToPxX(p.x0)), std::to_string(ToPxY(p.y0)),
                    std::to_string(ToPxX(p.lastX)), std::to_string(ToPxY(p.lastY)),
                    std::to_string(dur)});
        } else if (slot != 1) {
          // Slot 1 is the RMB aim touch; a held-but-still aim must not become an
          // accidental tap at the anchor when released in input-fallback mode.
          RunInput({"shell", "input", "tap",
                    std::to_string(ToPxX(p.x0)), std::to_string(ToPxY(p.y0))});
        }
        break;
      }
      case TouchEvent::Kind::Tap: {
        RunInput({"shell", "input", "tap",
                  std::to_string(ToPxX(ev.x)), std::to_string(ToPxY(ev.y))});
        break;
      }
      case TouchEvent::Kind::Swipe: {
        int dur = ev.durationMs;
        if (dur < 1) dur = 1;
        RunInput({"shell", "input", "swipe",
                  std::to_string(ToPxX(ev.x)), std::to_string(ToPxY(ev.y)),
                  std::to_string(ToPxX(ev.x2)), std::to_string(ToPxY(ev.y2)),
                  std::to_string(dur)});
        break;
      }
    }
  }

  void ProcessEvent(const TouchEvent& ev) {
    if (mode == "sendevent") {
      ProcessSendevent(ev);
    } else if (mode == "input") {
      ProcessInputMode(ev);
    }
  }

  void WorkerLoop() {
    for (;;) {
      TouchEvent ev;
      {
        std::unique_lock<std::mutex> lk(mu);
        cv.wait(lk, [this] { return stop || !queue.empty(); });
        if (stop) return;  // drain nothing on stop
        ev = queue.front();
        queue.pop_front();
      }
      ProcessEvent(ev);
    }
  }
};

TouchInjector::TouchInjector() : impl_(new Impl()) {}

TouchInjector::~TouchInjector() { Stop(); }

void TouchInjector::Start(const std::string& adbPath, const std::string& serial, int screenW,
                          int screenH, bool tryRoot, LogFn log) {
  if (impl_->worker.joinable()) Stop();
  Impl& d = *impl_;
  d.adbPath = adbPath;
  d.serial = serial;
  d.screenW = screenW;
  d.screenH = screenH;
  d.log = log;
  d.ready.store(false);
  d.mode.clear();
  d.devPath.clear();
  d.devName.clear();
  d.multitouch = false;
  d.writeFailLogged = false;
  d.slotTrack.fill(-1);
  d.nextTrackId = 100;
  for (auto& p : d.pending) p = Impl::Pending();
  {
    std::lock_guard<std::mutex> lk(d.mu);
    d.stop = false;
    d.running = true;
    d.queue.clear();
  }

  bool adbOk = !adbPath.empty();

  // 1. Optional root + wait-for-device.
  if (adbOk && tryRoot) {
    ProcResult rr = RunProcess(BuildAdbCmd(adbPath, serial, {"root"}), {}, 8000);
    // Non-root images (google_apis_playstore user builds) reject `adb root` with
    // "adbd cannot run as root in production builds". Don't stall or kill adb:
    // keep adbOk true and fall through to the fast `adb shell input` path.
    const bool rootOk = rr.launched && rr.exitCode == 0 &&
                       LowerAscii(rr.out + rr.err).find("cannot run as root") == std::string::npos;
    if (!rootOk) {
      // Not a fatal error on user builds; adb shell still works.
      SleepMs(200);
    } else {
      SleepMs(700);
      ProcResult rw = RunProcess(BuildAdbCmd(adbPath, serial, {"wait-for-device"}), {}, 15000);
      if (!rw.launched) adbOk = false;
    }
  }

  // 2. Real screen size from `wm size`.
  if (adbOk) {
    ProcResult rs = RunProcess(BuildAdbCmd(adbPath, serial, {"shell", "wm", "size"}), {}, 10000);
    if (AdbUnavailable(rs)) {
      adbOk = false;
    } else if (rs.launched && rs.exitCode == 0) {
      int w = 0, h = 0;
      if (ParseWmSize(rs.out, w, h)) {
        d.screenW = w;
        d.screenH = h;
      }
    }
  }

  // 3. Detect touchscreen from `getevent -pl`.
  RawDevice chosen;
  bool haveDevice = false;
  if (adbOk) {
    ProcResult rg = RunProcess(BuildAdbCmd(adbPath, serial, {"shell", "getevent", "-pl"}), {}, 10000);
    if (AdbUnavailable(rg)) {
      adbOk = false;
    } else if (rg.launched && rg.exitCode == 0) {
      std::vector<RawDevice> devices = ParseGetEvent(rg.out);

      // Prefer a multitouch device with both MT axes.
      int bestMtScore = -1;
      for (const RawDevice& dv : devices) {
        if (!(dv.mtX && dv.mtY)) continue;
        int score = 0;
        if (ContainsNoCase(dv.name, "touch")) score += 4;
        if (ContainsNoCase(dv.name, "virtio")) score += 2;
        if (score > bestMtScore) {
          bestMtScore = score;
          chosen = dv;
          haveDevice = true;
        }
      }
      if (haveDevice) {
        d.multitouch = true;
        d.minX = chosen.mtMinX;
        d.maxX = chosen.mtMaxX;
        d.minY = chosen.mtMinY;
        d.maxY = chosen.mtMaxY;
      } else {
        // Fall back to a single-touch device (ABS_X + ABS_Y).
        bestMtScore = -1;
        for (const RawDevice& dv : devices) {
          if (!(dv.sX && dv.sY)) continue;
          if (ContainsNoCase(dv.name, "keyboard") || ContainsNoCase(dv.name, "rotary") ||
              ContainsNoCase(dv.name, "gpio") || ContainsNoCase(dv.name, "qwerty")) {
            continue;
          }
          int score = 0;
          if (ContainsNoCase(dv.name, "touch")) score += 4;
          if (score > bestMtScore) {
            bestMtScore = score;
            chosen = dv;
            haveDevice = true;
          }
        }
        if (haveDevice) {
          d.multitouch = false;
          d.minX = chosen.sMinX;
          d.maxX = chosen.sMaxX;
          d.minY = chosen.sMinY;
          d.maxY = chosen.sMaxY;
        }
      }
    }
  }

  if (haveDevice) {
    d.devPath = chosen.path;
    d.devName = chosen.name;

    auto deviceWritable = [&]() -> bool {
      ProcResult rt = RunProcess(BuildAdbCmd(adbPath, serial, {"shell", "test", "-w", chosen.path}),
                                 {}, 5000);
      return rt.launched && rt.exitCode == 0;
    };

    bool writable = false;
    if (adbOk) {
      writable = deviceWritable();
      // adb root may be unavailable (production build / adbd not restarted yet):
      // grant write access via chmod, first directly (root adbd), then through su.
      if (!writable) {
        RunProcess(BuildAdbCmd(adbPath, serial, {"shell", "chmod", "666", chosen.path}), {}, 5000);
        writable = deviceWritable();
      }
      if (!writable) {
        RunProcess(BuildAdbCmd(adbPath, serial, {"shell", "su", "0", "chmod", "666", chosen.path}), {},
                   5000);
        writable = deviceWritable();
      }
      if (writable) {
        d.Log("touch injector: device writable " + chosen.name + " " + chosen.path);
      }
    }

    if (writable) {
      if (d.shell.Start(BuildAdbCmd(adbPath, serial, {"shell"}), L"") && d.shell.Running()) {
        d.mode = "sendevent";
      } else {
        d.mode = "input";
      }
    } else if (adbOk) {
      d.mode = "input";
    }
  } else if (adbOk) {
    d.mode = "input";
  }

  if (d.mode.empty()) {
    d.ready.store(false);
  } else {
    d.ready.store(true);
  }

  d.worker = std::thread([&d] { d.WorkerLoop(); });

  if (d.mode.empty()) {
    d.Log("touch injector: unavailable");
  } else {
    d.Log("touch injector: " + d.mode + " " + d.devName + " " + d.devPath);
  }
}

void TouchInjector::Stop() {
  if (!impl_) return;
  Impl& d = *impl_;
  {
    std::lock_guard<std::mutex> lk(d.mu);
    d.stop = true;
    d.running = false;
  }
  d.cv.notify_all();
  if (d.worker.joinable()) d.worker.join();
  d.shell.Close();
  d.ready.store(false);
}

void TouchInjector::Enqueue(const TouchEvent& ev) {
  if (!impl_) return;
  Impl& d = *impl_;
  {
    std::lock_guard<std::mutex> lk(d.mu);
    if (d.stop) return;
    if (d.queue.size() >= kQueueCap) {
      d.dropped.fetch_add(1);
      return;
    }
    // Operation recorder: capture accepted touch events before they are queued.
    if (bs::MacroRecording()) bs::CaptureTouch(ev);
    d.queue.push_back(ev);
  }
  d.cv.notify_one();
}

bool TouchInjector::Ready() const {
  return impl_ && impl_->ready.load();
}

std::string TouchInjector::Mode() const {
  if (!impl_) return std::string();
  return impl_->mode;
}

std::string TouchInjector::DeviceName() const {
  if (!impl_) return std::string();
  return impl_->devName;
}

std::string TouchInjector::DevicePath() const {
  if (!impl_) return std::string();
  return impl_->devPath;
}

uint64_t TouchInjector::Dropped() const {
  if (!impl_) return 0;
  return impl_->dropped.load();
}

}  // namespace vx
