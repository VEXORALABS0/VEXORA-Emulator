# VEXORA Emulator — UI + Performance Upgrade Contract

This file is the coordination contract for the upgrade pass. Every worker reads it
before touching code. File ownership is exclusive: do not edit a file owned by
another worker. If you need a change in someone else's file, message the lead (the
Orchestrator) instead of editing it.

## Hard constraints

- Keep the existing stack: C++17, Win32, DirectX 11, Dear ImGui v1.91.9b, PowerShell 5.1
  compatible scripts, CMake, Android SDK emulator (AOSP API 28 x86_64, QEMU).
- No Electron, no .NET, no Qt, no WebView2, no new third-party libraries.
- No fake UI controls, no simulated Android screens, no invented offsets/constants,
  no claiming untested results.
- Branding: black / dark charcoal surfaces, white text, VEXORA red `#FF2D3F`,
  sparing cool-blue `#3B9EFF` highlight only where it aids state (keep the overlay
  D-pad/aim blue as established). Remove the leftover BlueStacks navy palette from
  the settings page.
- Original VEXORA assets live in `assets/` (generated from the operator-supplied
  `Futuristic Geometric V Emblem.png`):
  - `assets/vexora_logo.png` — 512px transparent white V emblem
  - `assets/vexora_logo_red.png` — red variant
  - `assets/vexora.ico` — multi-size app icon (16..256)
  - `assets/vexora_launcher_icon.png` — 512px Android launcher icon
  - `assets/vexora_wallpaper.png` — 1280x720 VEXORA home wallpaper
  - `src/logo_asset.h` — 128x128 straight-alpha RGBA `vx::asset::kLogoRgba`
    (white pixels, alpha = emblem coverage; tint at draw time)
  - `assets/vexora.rc` — Win32 resource script, icon id `101` (`IDI_APPICON`)
- New Android launcher APK (real Android app, installed inside the guest):
  `assets/vexora-home.apk` (source under `android/vexora-home/`).

## Toolchain (not on PATH by default)

- g++: `C:\vx-mingw64\bin\g++.exe` (add `C:\vx-mingw64\bin` to PATH in your shell)
- cmake: `C:\Users\This PC\AppData\Local\Temp\vexora-toolchain\cmake-4.5.2-windows-x86_64\bin\cmake.exe`
- Build dir: `build-mingw` (only QA and the lead run the full build)
- Syntax check command:
  `g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DUNICODE -D_UNICODE -DIMGUI_DEFINE_MATH_OPERATORS -DNOMINMAX -DWIN32_LEAN_AND_MEAN -fsyntax-only -Isrc -Ithird_party/imgui -Ithird_party/imgui/backends src/<file>.cpp`
- Engine tools: `engine\platform-tools\adb.exe`, `engine\emulator\emulator.exe`,
  `engine\cmdline-tools\latest\bin\sdkmanager.bat`.
- AVD: `C:\Users\This PC\.android\avd\Vexora_VM.avd` (Android 9 AOSP, 1280x720, 320dpi).
- Running emulator is serialized: only CryptFix, the Android launcher worker, QA and
  the lead may start/stop/install on the emulator. UI code workers must not kill or
  restart the emulator; coordinate through the lead.

## File ownership

| Worker | Exclusive writes |
|---|---|
| Ada (audit) | `docs/architecture-audit.md`, `docs/baseline-metrics.md`, `tools/measure_perf.ps1` |
| Builder 2 (UI) | `src/ui_theme.h`, `src/ui_theme.cpp`, `src/sidebar.cpp`, `src/ui_panels.h`, `src/app.h`, `src/app.cpp` |
| CryptFix (boot) | `src/emulator_host.h`, `src/emulator_host.cpp`, `setup_engine.ps1`, `tools/measure_boot.ps1`, `tools/debloat_guest.ps1`, `tools/create_quickboot.ps1`, `docs/boot-optimization.md` |
| Engine (graphics) | `src/main_window.h`, `src/main_window.cpp`, `tools/bench_graphics.ps1` |
| Input (toolbar/keymap/settings backends) | `src/guest_ui.h`, `src/guest_ui.cpp`, `src/config.h`, `src/config.cpp`, `src/keymapper.h`, `src/keymapper.cpp`, `src/overlay_ui.cpp`, `src/touch_injector.h`, `src/touch_injector.cpp`, `src/adb_bridge.h`, `src/adb_bridge.cpp`, `profiles/*` |
| QA (build/test/integration) | `CMakeLists.txt`, `tools/verify_*.ps1`, `tools/make_dist.ps1`, `.github/**`, `README.md`, `assets/vexora.rc` |
| Droid (Android launcher) | `android/vexora-home/**`, `tools/build_launcher.ps1`, `assets/vexora-home.apk` |

Read any file you need; write only your own. Do not run `git commit`/`git reset`.
Do not delete other workers' files.

## Shared API contracts (do not rename without telling the lead)

### 1. `src/main_window.h` (Engine) — texture + window helpers

```cpp
#include "imgui.h"   // add this include

// Uploads a straight-alpha RGBA8 buffer as a D3D11 texture and returns it as an
// ImTextureID for ImDrawList::AddImage. Requires the DX11 ImGui backend to be
// initialized (after ImGui_ImplDX11_Init). Returns nullptr on failure.
ImTextureID CreateTextureRGBA(const unsigned char* rgba, int w, int h);
void DestroyTexture(ImTextureID tex);
```

Window class uses resource icon id `101` when compiled with the resource linked
(`LoadIconW(instance, MAKEINTRESOURCEW(101))`, both big and small icon).

### 2. `src/ui_theme.h` (Builder 2) — logo + icons

- `void LoadAssets();` — creates the logo texture from `vx::asset::kLogoRgba` via
  `CreateTextureRGBA`; safe to call before/after any backend init (if it fails, the
  vector fallback stays active).
- `void DrawLogo(ImDrawList* dl, ImVec2 center, float size, ImU32 tint = IM_COL32(255,255,255,255));`
  — draws the real emblem texture when available, else the existing vector hexagon/V.
- Additional icons may be added to `enum class Icon` as needed by the new top bar and
  right rail (e.g. `More`, `Power`, `Restart`, `Volume`, `ChevronUp`, `Minimize` etc.).
  Keep all existing enumerators and their meanings.

### 3. `src/config.h` (Input) — new fields

Add to `AppConfig` (with Load/Save defaults, preserving all existing keys):

```cpp
bool quickBoot = true;   // "quickBoot": use the saved quick-boot snapshot when present
```

`PatchAvdConfig` stays compatible with the existing behaviour.

### 4. `src/guest_ui.h` (Input) — guest/AVD bridge used by the UI

```cpp
#pragma once
#include <string>
#include <vector>

namespace vx {
class AdbBridge;

namespace guest {

struct Snapshot {
  std::string foregroundPackage;   // package of the focused window, empty if unknown
  std::string foregroundActivity;  // full component if available
  float ramUsedMb = 0.0f;          // guest MemTotal - MemAvailable
  float ramTotalMb = 0.0f;
  int mediaVolume = -1;            // 0..15, -1 unknown
  bool online = false;             // last adb poll succeeded
};

void Init(AdbBridge* adb, const std::string& exeDir);
void SetRunning(bool engineRunning);   // App::Frame calls this every frame
void Tick();                           // App::Frame calls every frame; internal throttle ~1.5 s
Snapshot Get();                        // thread-safe copy
std::vector<std::string> ListAvds();   // AVD names discovered under the AVD home
void BringAppToFront(const std::string& package);  // async; "" or "home" => KEYCODE_HOME
void LaunchHome();                                 // async KEYCODE_HOME
void SetMediaVolume(int level);                    // async, clamp 0..15
void EnsureLauncher();                             // async: install assets/vexora-home.apk if
                                                   // com.vexora.home missing, set default home
void SetAnimatorScale(bool enabled);               // async animator duration scale 1.0 / 0.0
void Invalidate();                                 // clear snapshot when engine stops

}  // namespace guest
}  // namespace vx
```

- `Tick()` only enqueues lightweight adb jobs when the engine is running and the
  previous poll finished. Never block the UI thread.
- `EnsureLauncher()` must be safe to call repeatedly and must log what it does
  through its own stdout-free path (use adb output; the App logs are optional).
- `BringAppToFront("com.android.settings")` works with
  `monkey -p <pkg> -c android.intent.category.LAUNCHER 1` or equivalent.
- `ListAvds()` reads `%USERPROFILE%\.android\avd\*.ini` (and honours `ANDROID_AVD_HOME`
  if set), returning the `.ini` base names.

### 5. `src/emulator_host.h` (CryptFix) — quick-boot API

```cpp
// Saves the running emulator's quick-boot snapshot synchronously (bounded timeout).
bool SaveQuickbootSnapshot();
// True when the quick-boot snapshot exists for the AVD.
bool HasQuickbootSnapshot() const;
```

- `Start(cfg, err)` launches with snapshot fast-boot when `cfg.quickBoot` and a valid
  snapshot exist, otherwise cold-boots. If snapshot loading fails/hangs past the boot
  watchdog, fall back to cold boot automatically (log the fallback).
- AVD config changes (RAM/cores/resolution) invalidate the snapshot; the
  implementation owns that invalidation (snapshot signature file or delete).
- Boot stage timings are logged: `engine: boot stage=<name> elapsedMs=<n>` for
  `spawned`, `embedded`, `adb-online`, `boot_completed`, `input_ready`.
- `Stop()` tries to persist the quick-boot snapshot when `cfg.quickBoot` is on, then
  kills the emulator.

### 6. `src/app.h` / `src/app.cpp` (Builder 2)

- Top bar: real VEXORA emblem + wordmark, instance selector (popup listing
  `guest::ListAvds()`, selection updates `config.avdName` and saves), application tabs
  (`Home` + tabs for foreground apps seen while running; clicking calls
  `guest::BringAppToFront`), live FPS chip, live RAM chip (guest RAM from
  `guest::Get()` when running, else shell working set), fullscreen button, minimize,
  maximize/restore and close.
- Right rail: fullscreen, volume (expandable volume panel with -/+ and 0..15 slider
  wired to `guest::SetMediaVolume`), rotate, screenshot, APK install, keymapping,
  performance settings (opens Settings on the Performance tab), expandable
  "additional tools" flyout (shake, activity log, save snapshot ("Save fast-boot
  snapshot" via `emu.SaveQuickbootSnapshot()` on the adb worker), restart engine, stop
  engine), and back / home / recents pinned at the bottom. Every button functional
  with icon + tooltip.
- Android app tabs call `guest::Init(&adb, exeDir)` in `App::Init`, `guest::SetRunning`
  + `guest::Tick` in `App::Frame`, `guest::Invalidate()` on stop, and
  `guest::EnsureLauncher()` once when the engine first reaches `Running`.
- Standby/launching screen restyled with the VEXORA emblem, no fake Android UI.
- Settings page moved off the old navy palette to VEXORA graphite/red, includes the
  new "Fast boot (quickBoot)" toggle in Performance, keeps every existing setting and
  the Save changes / Esc / restart-aware flow.

### 7. `CMakeLists.txt` (QA)

- Add `src/guest_ui.cpp` to `VEXORA_SOURCES`.
- Add `assets/vexora.rc` to the sources (RC language) with `assets` on the RC include
  path; verify MinGW windres builds it.
- POST_BUILD stages `assets/` next to the exe (so `assets/vexora-home.apk` is found at
  `<exeDir>/assets/vexora-home.apk`) plus existing profiles/screenshots/logs staging.
- Keep static linking flags; no new third-party libraries.

## New files summary

- `src/logo_asset.h` (lead, done)
- `assets/*` images + `assets/vexora.rc` (lead + QA)
- `src/guest_ui.h/.cpp` (Input)
- `android/vexora-home/**` + `assets/vexora-home.apk` + `tools/build_launcher.ps1` (Droid)
- `tools/measure_boot.ps1`, `tools/debloat_guest.ps1`, `tools/create_quickboot.ps1` (CryptFix)
- `tools/measure_perf.ps1` (Ada), `tools/bench_graphics.ps1` (Engine)
- updated `tools/verify_*.ps1` for the new layout (QA)
- `docs/architecture-audit.md`, `docs/baseline-metrics.md`, `docs/boot-optimization.md`

## Boot-time goals (CryptFix owns the real numbers)

- Warm boot (quick-boot snapshot): target under 30 s wall clock from Vexora launch to
  launcher visible; measure actual.
- Cold boot: as fast as achievable (measure actual before/after: guest boot_progress
  events, debloat effect, launch flags).
- Never fabricate or simulate progress; log real stage timings.

## Verification (QA owns final pass, done after lead says integration is ready)

- Build `build-mingw\Vexora.exe` clean (zero warnings from our sources).
- Update `tools/verify_shell.ps1`, `verify_settings.ps1`, `verify_input.ps1`,
  `verify_fullscreen.ps1` to the new coordinates/flow and make them pass.
- New `tools/verify_upgrade.ps1`: launcher home visible in guest, top bar/toolbar
  clicks, settings toggle save, quick-boot measurement, frontend memory numbers.
- Save screenshots under `screenshots/` and measurements in `docs/baseline-metrics.md`
  (after section) / `README.md`.
