// VEXORA Emulator - launches the AOSP QEMU engine and embeds its window in the shell.
#pragma once
#include "common.h"
#include "adb_bridge.h"
#include "config.h"
#include <functional>
#include <memory>

namespace vx {

class EmulatorHost {
 public:
  enum class State { Stopped, Launching, Booting, Running, Failed };
  using LogFn = std::function<void(const std::string&)>;

  EmulatorHost();
  ~EmulatorHost();
  EmulatorHost(const EmulatorHost&) = delete;
  EmulatorHost& operator=(const EmulatorHost&) = delete;

  // Creates the hidden viewport host window inside mainHwnd.
  bool Init(HWND mainHwnd, const std::string& engineDir, const std::string& emulatorExe,
            AdbBridge* adb, LogFn log);

  // Spawns emulator.exe for cfg.avdName with the AVD tuned by cfg.
  bool Start(const AppConfig& cfg, std::string& err);
  // Kills the engine (adb emu kill + terminate fallback) and resets state.
  void Stop();

  // Call every frame: discovers the Qt window, reparents it into the host window,
  // keeps it fitted to canvasPx, and advances boot detection.
  void Tick(RECT canvasPx);

  // Hides/shows the embedded engine while keeping the host layout (overlay editing).
  void SetEmulatorVisible(bool visible);
  void SetCrop(int cropRightPx, int cropTopPx);

  State GetState() const { return state_; }
  bool IsRunning() const {
    return state_ == State::Launching || state_ == State::Booting || state_ == State::Running;
  }
  bool IsEmbedded() const { return embedded_; }
  HWND EmulatorWindow() const { return emuHwnd_; }
  HWND HostWindow() const { return hostHwnd_; }
  const std::string& LastError() const { return lastError_; }
  DWORD ProcessId() const { return emuPid_; }

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  State state_ = State::Stopped;
  bool embedded_ = false;
  HWND hostHwnd_ = nullptr;
  HWND emuHwnd_ = nullptr;
  DWORD emuPid_ = 0;
  std::string lastError_;
};

}  // namespace vx
