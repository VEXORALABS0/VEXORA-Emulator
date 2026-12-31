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
  // Uses the quick-boot snapshot when cfg.quickBoot is on and a compatible
  // snapshot exists; otherwise cold boots and saves one after boot completes.
  bool Start(const AppConfig& cfg, std::string& err);
  // Kills the engine (adb emu kill + terminate fallback) and resets state.
  // When cfg.quickBoot is on and Android finished booting, the quick-boot
  // snapshot is persisted first (bounded timeout) so user data survives.
  void Stop();

  // Saves the running emulator's quick-boot snapshot synchronously (bounded timeout).
  bool SaveQuickbootSnapshot();
  // True when the quick-boot snapshot exists for the AVD and matches the config signature.
  bool HasQuickbootSnapshot() const;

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
  bool LaunchProcess(bool useSnapshot, std::string& err);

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
