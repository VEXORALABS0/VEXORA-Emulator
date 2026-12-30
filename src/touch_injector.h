// VEXORA Emulator - low-latency touch injection into the Android guest.
// Path A ("sendevent"): persistent `adb shell` + evdev multitouch protocol B.
// Path B ("input"): fallback using `adb shell input tap|swipe`.
#pragma once
#include "common.h"
#include <atomic>
#include <functional>
#include <memory>

namespace vx {

struct TouchEvent {
  enum class Kind { Down, Move, Up, Tap, Swipe };
  Kind kind = Kind::Tap;
  int slot = 0;                 // 0..9 virtual finger
  float x = 0.0f, y = 0.0f;     // normalized 0..1 (screen space)
  float x2 = 0.0f, y2 = 0.0f;   // swipe end
  int durationMs = 0;           // swipe duration
};

class TouchInjector {
 public:
  using LogFn = std::function<void(const std::string&)>;

  TouchInjector();
  ~TouchInjector();
  TouchInjector(const TouchInjector&) = delete;
  TouchInjector& operator=(const TouchInjector&) = delete;

  // Blocking setup (run on a worker thread): tries `adb root`, detects the touchscreen
  // device from `getevent -pl`, starts the persistent shell. Falls back to `input`.
  // After Start() returns, Ready() reports whether either path is usable.
  void Start(const std::string& adbPath, const std::string& serial, int screenW, int screenH,
             bool tryRoot, LogFn log);
  void Stop();

  // Non-blocking, thread-safe; callable from the UI thread. Drops when the queue is full.
  void Enqueue(const TouchEvent& ev);

  bool Ready() const;
  std::string Mode() const;        // "sendevent" | "input" | ""
  std::string DeviceName() const;
  std::string DevicePath() const;
  uint64_t Dropped() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace vx
