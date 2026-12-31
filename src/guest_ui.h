// VEXORA Emulator - guest state bridge: throttled adb polling + AVD/launcher controls.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace vx {

class AdbBridge;

namespace guest {

// Cached view of the Android guest, refreshed by a background adb poll roughly
// every 1.5 s while the engine is running. Every field is safe to read from the
// UI thread through Get() (returns a copy under the bridge mutex).
struct Snapshot {
  std::string foregroundPackage;   // focused window package, "" when unknown/offline
  std::string foregroundActivity;  // full component, e.g. "com.android.settings/com.android.settings.Settings"
  float ramUsedMb = 0.0f;          // (MemTotal - MemAvailable) / 1024, MB
  float ramTotalMb = 0.0f;         // MemTotal / 1024, MB
  int mediaVolume = -1;            // STREAM_MUSIC index 0..15, -1 when unknown
  bool online = false;             // last poll reached a booted device
};

using LogFn = std::function<void(const std::string&)>;

// Binds the bridge to the app's AdbBridge and exe directory (for assets/vexora-home.apk).
void Init(AdbBridge* adb, const std::string& exeDir);

// Optional sink for stdout-free diagnostic lines (install/set-home results).
void SetLogSink(LogFn sink);

// Engine running flag. SetRunning(true) schedules an immediate poll on the next Tick();
// SetRunning(false) stops polling without touching the last snapshot (use Invalidate()).
void SetRunning(bool engineRunning);

// Call every frame on the UI thread. Never blocks: at most one adb poll job is in
// flight and a new one is enqueued only after kPollIntervalMs (1500 ms).
void Tick();

// Thread-safe copy of the latest snapshot.
Snapshot Get();

// Reads %USERPROFILE%\.android\avd\*.ini (or %ANDROID_AVD_HOME%\*.ini) and returns
// the .ini base names, sorted case-insensitively.
std::vector<std::string> ListAvds();

// Async adb actions (executed on the AdbBridge worker thread).
// package "" or "home" sends the HOME key; anything else launches its launcher activity.
void BringAppToFront(const std::string& package);
void LaunchHome();
void SetMediaVolume(int level);                 // STREAM_MUSIC 0..15
void EnsureLauncher();                          // install VEXORA Home if missing + set default home
void SetAnimatorScale(bool enabled);            // window/transition/animator scales 1.0 or 0.0

// Clears the cached snapshot and causes any in-flight poll result to be dropped.
void Invalidate();

}  // namespace guest
}  // namespace vx
