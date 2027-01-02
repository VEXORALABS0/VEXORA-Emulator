// VEXORA Emulator - BlueStacks-5-parity guest features.
// Location, video recorder, shared folder, multi-instance manager, input sync,
// and the operation recorder (macro) store.
#pragma once
#include "common.h"
#include "touch_injector.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vx {

class AdbBridge;

namespace bs {

struct InstanceInfo {
  std::string name;    // AVD name (from ~/.android/avd/*.ini)
  std::string serial;  // e.g. "emulator-5554" while running, "" when stopped
  bool running = false;
  bool primary = false;  // the AVD bound to this shell's AdbBridge
};

struct MacroInfo {
  std::string name;  // file base name, e.g. "macro_01"
  std::string path;  // full path to the .json file
  int events = 0;
  int durationMs = 0;
};

using LogFn = std::function<void(const std::string&)>;
using ToastFn = std::function<void(const std::string&, int)>;

// Binds the bridge, feedback callbacks and paths. exeDir hosts share\ and macros\.
void Init(AdbBridge* adb, LogFn log, ToastFn toast, const std::string& exeDir,
          const std::string& engineDir, const std::string& emulatorPath,
          const std::string& primaryAvd);

// ---- Location (adb emu geo fix <lon> <lat>) ----
void SetLocation(double lat, double lon);  // async on the adb worker; log + toast

// ---- Video recorder (adb shell screenrecord -> screenshots\*.mp4) ----
void StartVideoRecord(const std::string& outDir);
void StopVideoRecord(const std::string& outDir);
bool IsVideoRecording();

// ---- Shared folder (exeDir\share <-> /sdcard/Download/VEXORA Shared) ----
std::string SharedFolderPath();
void PushSharedFolder(const std::string& hostDir);  // host -> guest
void PullSharedFolder(const std::string& hostDir);  // guest -> host
void SyncSharedFolder(const std::string& hostDir);  // two-way: push then pull

// ---- Game boost / free RAM (kill background, trim cache, performance governor) ----
void FreeRam();

// ---- Root on/off (adb root / unroot + su availability) ----
void SetRootEnabled(bool enabled);
bool IsRootEnabled();

// ---- XAPK / split-APK install (extract in %TEMP%, install-multiple, push OBB) ----
void InstallXapk(const std::string& path);

// ---- Multi-instance manager ----
std::vector<InstanceInfo> ListInstances();
bool StartInstance(const std::string& avdName, std::string& err);  // spawns emulator on 5556+
void StopInstance(const std::string& serial);                      // adb -s <serial> emu kill
bool CreateInstance(const std::string& baseAvd, const std::string& newName, std::string& err);
void DeleteInstance(const std::string& avdName);
bool IsPrimaryAvd(const std::string& avdName);

// ---- Synchronize input across running instances ----
void BroadcastKey(int keyCode);  // sends keyevent to every online emulator serial

// ---- Operation recorder (macros) ----
void MacroRecordStart();
void MacroRecordStop();
bool MacroRecording();
bool MacroPlaying();
std::vector<MacroInfo> ListMacros();
void MacroPlay(const std::string& path);
void MacroStop();
void MacroDelete(const std::string& path);
int64_t RecordElapsedMs();

// Internal hook called by TouchInjector::Enqueue while a macro is recording.
void CaptureTouch(const TouchEvent& ev);
// Internal hook for key events (navigation keys) while a macro is recording.
void CaptureKey(int keyCode);

}  // namespace bs
}  // namespace vx
