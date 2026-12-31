# VEXORA Emulator — Architecture Audit (BEFORE baseline)

Date: 2026-12-31. Scope: repository state at audit time (baseline `build-mingw\Vexora.exe`, SHA-256
`116ACA28FB96F315922E62C3067351E8C14F900E209E54606331F80FD4709AA4`). Read-only audit; no
source, engine, or build files were modified. Owner: Ada (task `df52aa9b`).

## 1. Repository map

Top-level: `src/` C++17 frontend (26 files, ~403 KB source), `third_party/imgui/` vendored Dear
ImGui v1.91.9b, `engine/` Android SDK + emulator, `profiles/`, `tools/`, `docs/`, `assets/`,
`screenshots/`, `build-mingw/` (MinGW build tree), `dist/`, `CMakeLists.txt`, `setup_engine.ps1`,
`README.md`.

### 1.1 `src/` modules

| File | Purpose / key functions | Ownership boundary |
|---|---|---|
| `main.cpp` | `wWinMain` entry: constructs `vx::App`, calls `vx::RunMainWindow`. | shared entry |
| `main_window.h/.cpp` | Win32 borderless window (`VexoraMainWindow`, 1286x640 client on this host), DXGI/D3D11 device + swapchain (`CreateDeviceD3D`, `CreateRenderTarget`), message pump (`VexoraWndProc`: F1 overload, F11 fullscreen, Esc exits fullscreen / closes settings, WM_CLOSE, WM_DROPFILES, WM_INPUT forward to keymapper), `ToggleMaximize`, `IsMaximized`, `SetWindowFullscreen` (borderless monitor rect, keeps `WS_CLIPCHILDREN`), `RunMainWindow` main loop (ImGui DX11/Win32 new frame → `app.Frame(dt)` → `Render` → `Clear` → `ImGui_ImplDX11_RenderDrawData` → `Present(vsync, 0)` → fpsCap sleep pacing). No flip-model swapchain yet. | Engine (graphics, contract §4) |
| `app.h/.cpp` | `App` central state and orchestration: `Init` (config load + fpsCap clamp, keymap profile load, engine path resolve, fonts, keymapper init, adb start, emulator host init), `Frame` (drain queues, metrics, layout, auto-launch, emulator visibility/tick, state machine transitions, restart timer, keymapper update, toasts, root draw, top bar/sidebar/settings), `ComputeLayout` (top bar 46 px, rail 52 px, status bar 24 px, fitted 16:9 viewport rect), `UpdateMetrics` (FPS, frame ms, process RAM), action methods `LaunchEngine`, `StopEngine`, `RestartEngine`, `ApplySettings`, `ToggleOverlay`, `InstallApkDialog/File`, `ToggleFullscreen`, `TakeScreenshot`, `SendKey`, `RotateScreen`, `ShakeDevice`, `SaveConfig`, `SaveProfile`, `RecheckEngine`, `StartInputBridge` (starts `TouchInjector` on adb worker). Also `Layout`, `Toast` structs, thread-safe `Log`/`PostToast`/`PostJob` queues. | Builder 2 (UI, contract §6) |
| `config.h/.cpp` | `AppConfig` (load/save `config.json`), `KeymapProfile`/`KeymapControl` JSON model, `AppConfig::Defaults/Load/Save`, `AvdConfigPath` (honours `ANDROID_AVD_HOME` / `.ini` path=), `PatchAvdConfig` (writes `hw.ramSize`, `hw.cpu.ncore`, `hw.lcd.width/height`, skin), `ReadAvdConfigValue`. | Input (contract §3 for new fields; file listed Input-owned) |
| `common.h/.cpp` | Path/string helpers: `Narrow/Widen` UTF-8, `ExeDir`, `JoinPath`, `ParentDir`, `FileExists/DirExists/EnsureDir`, `ReadTextFile/WriteTextFile`, `FormatString`, `NowMs`, `SleepMs`, `TimestampForFile`, `ResolveExecutable`. | shared foundation (Ada, done) |
| `proc.h/.cpp` | Process/pipe wrappers: `QuoteArg`, `RunProcess` (CreateProcessW + `CREATE_NO_WINDOW`, pipes, timeout), `PipeProcess` (persistent stdin/stdout for `adb shell`). | shared foundation (Ada, done) |
| `adb_bridge.h/.cpp` | `AdbBridge`: background worker thread + job queue; `Start/Stop/SetSerial`, `BuildCmdLine` (`adb -s <serial>`), blocking `Run/RunBinary`, queued `Enqueue(args, cb)` and `EnqueueJob`, `Busy/PendingCount`. Serial default `emulator-5554`. | Input (contract ownership table) |
| `touch_injector.h/.cpp` | `TouchInjector` (`Impl` pimpl): `Start` on worker — tries `adb root`, parses `getevent -pl`, opens persistent `adb shell` and evdev Protocol B / single-touch `sendevent` (Path A), falls back to `adb shell input tap|swipe` (Path B, `Mode()=="input"`); `Enqueue(TouchEvent)` non-blocking bounded queue; `Ready/Mode/DeviceName/DevicePath/Dropped`. Current baseline logs show `touch injection ready: input` (fallback path). | Input |
| `keymapper.h/.cpp` | `Keymapper`: background raw input (`WM_INPUT` → `HandleRawInput`), WASD d-pad vector, RMB aim capture (`TickAim`, cursor clip/hide), tap/fire keys, keymap editor overlay mode (`SetOverlay`, `OverlayActive`), `Update(dt)`, `ReleaseAll/OnFocusLost`. | Input |
| `emulator_host.h/.cpp` | `EmulatorHost` (pimpl): hidden `VexoraViewportHost` child host window; `Start(cfg)` spawns `engine\emulator\emulator.exe` with fixed args (`-avd`, `-gpu`, `-no-boot-anim`, `-no-snapshot-load`, `-no-snapshot-save`, `-memory`, `-cores`, `-no-metrics`, `-netdelay none`, `-netspeed full`), sets `ANDROID_SDK_ROOT/HOME`; `Tick(canvasPx)` finds Qt window by pid/avd every 500 ms, strips frame styles, hides toolbar/chrome siblings (`HideEmulatorChrome`), `SetParent` into host, locks geometry every frame, polls `adb shell getprop sys.boot_completed` every 1500 ms, state machine Stopped/Launching/Booting/Running/Failed; `Stop` kills process tree synchronously + queues `adb emu kill`; `SetEmulatorVisible`, `SetCrop`, accessors. | CryptFix (contract §5) |
| `sidebar.cpp` | ImGui shell chrome: `DrawTopBar` (enum logo + VEXORA/EMULATOR wordmark, inert instance pill with status dot, FPS chip, process-RAM chip, status line, fullscreen/min/max/close buttons, drag/double-click maximize), `DrawSidebar` (fullscreen, volume+/-, rotate, shake, screenshot, APK, keymap, logs, settings, bottom back/home/recents), `DrawStatusBar`, `DrawLogDrawer`, `DrawSettingsModal` (7 tabs: Performance, Display, Graphics, Preferences, Device settings, Advanced, About; `NavyDropdown`, `NavyToggle`; Save changes flow), navy palette block `kNavyBg...kNavyToggleOff` at lines 501-516. | Builder 2 |
| `ui_panels.h` | Declarations for `vx::ui::DrawTopBar/DrawSidebar/DrawStatusBar/DrawLogDrawer/DrawSettingsModal/DrawKeymapOverlay`. | Builder 2 |
| `overlay_ui.cpp` | Keymap editor overlay: hit testing (`HitTestControl`), D-pad/aim/tap draw (`DrawDpadZone`, `DrawAimZone`, `DrawTapControl`), floating toolbar, tooltips, `DrawKeymapOverlay` (drag controls, save, F1 close). | Input |
| `ui_theme.h/.cpp` | Palette constants (`kBg`, `kSidebar`, `kPanel`, `kOrange = #FF2D3F`, `kBlue = #3B9EFF`, etc.), `ApplyStyle`, `LoadFonts` (Segoe UI/Consolas), `DrawLogo` (vector hexagon + V — no texture), `DrawIcon` (enum `Icon`: Keymap, Apk, Camera, VolumeUp/Down, Rotate, Shake, Gear, Back, Home, Recents, Play, Stop, Minimize, Maximize, Restore, Close, Check, Warning, Info, Log, Engine, Save, Target, Aim, Dpad, Tap, Trash, ChevronDown, Cpu, Memory, Monitor, Bolt, Fullscreen, FullscreenExit), `AccentButton`, `GhostButton`, `DangerButton`, `SidebarButton`, `DrawPill`. No `LoadAssets`/`CreateTextureRGBA` yet. | Builder 2 |
| `json_min.h` | Minimal JSON tokenizer/parser helpers used by config/profile code. | shared |
| `logo_asset.h` | Lead-generated 128x128 straight-alpha RGBA `vx::asset::kLogoRgba` (white pixels, alpha = emblem coverage), currently **unreferenced** by any source. | lead (done) |
| `main_window.h` / build integration | CMake lists 13 `VEXORA_SOURCES`; `guest_ui.cpp` not present yet. | QA CMake |

### 1.2 Build system (`CMakeLists.txt`)

- CMake ≥ 3.20, project `VexoraEmulator` v1.0.0, C++17, default Release, WIN32 GUI executable `Vexora`.
- ImGui sources vendored under `third_party/imgui` (v1.91.9b; FetchContent fallback).
- Links: `d3d11 dxgi d3dcompiler dwmapi psapi comdlg32 shell32 ole32 advapi32 user32 gdi32`.
- Defines: `UNICODE _UNICODE IMGUI_DEFINE_MATH_OPERATORS NOMINMAX WIN32_LEAN_AND_MEAN`.
- MinGW: `-municode -static -static-libgcc -static-libstdc++`; warnings `-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers`.
- MSVC branch: `/utf-8 /W3 /permissive- /MP`, static CRT.
- POST_BUILD stages `profiles/` → exe dir, creates `screenshots/` and `logs/`. No `assets/` staging, no `.rc` source, no `guest_ui.cpp` yet (contract §7 is QA work).
- Toolchain used on this machine: `C:\vx-mingw64\bin\g++.exe`, CMake at `C:\Users\This PC\AppData\Local\Temp\vexora-toolchain\cmake-4.5.2-windows-x86_64\bin\cmake.exe`.

### 1.3 Engine bootstrap (`setup_engine.ps1`)

PowerShell 5.1 script, params `-SkipSdk`, `-SkipImGui`, `-FactoryReset`; cached downloads with 3
attempts and TLS 1.2; `$TempDir` long-path fix. Steps:
1. Download/extract `commandlinetools-win-17093898_latest.zip` → `engine\cmdline-tools\latest\bin\sdkmanager.bat` (plus `avdmanager.bat`).
2. Accept licenses, install `platform-tools`, `emulator`, `system-images;android-28;default;x86_64` into `engine\`.
3. Create AVD `Vexora_VM` (`-k system-images;android-28;default;x86_64 -d pixel --force`), patch `config.ini` (Set-IniKey; disable vendor force-encrypt), optional AVD warmup (`-avd Vexora_VM -gpu angle_indirect -no-boot-anim ...`), `Remove-AvdUserdata` for factory reset.
4. Download/extract Dear ImGui v1.91.9b → `third_party\imgui`.
Log: `engine\setup.log` (executed, exit 0; see related task `bb2f63be`).

Verified engine layout:
- `engine\emulator\emulator.exe` — Android Emulator 37.3.10 (BuildId 16970787, `source.properties`).
- `engine\platform-tools\adb.exe`.
- `engine\cmdline-tools\latest\bin\sdkmanager.bat`, `avdmanager.bat`.
- `engine\system-images\android-28\default\x86_64\` — AOSP API 28 x86_64 (`system.img` ~2.69 GB, `vendor.img`, `ramdisk.img`, `kernel-ranchu`, `userdata.img`, `build.prop`, `package.xml`).
- AVD: `C:\Users\This PC\.android\avd\Vexora_VM.avd` (`Vexora_VM.ini` → path, target=android-28). Key `config.ini`: `hw.cpu.ncore=2`, `hw.ramSize=1536`, `hw.lcd.width=1280`, `hw.lcd.height=720`, `hw.lcd.density=320`, `hw.gpu.enabled=yes`, `hw.gpu.mode=angle_indirect`, `skin.name=1280x720`, `disk.dataPartition.size=6442450944` (~6 GiB), `fastboot.forceFastBoot=yes`, `fastboot.forceColdBoot=no`, `image.sysdir.1=system-images\android-28\default\x86_64\`.
- `snapshots\default_boot\ram.img` (~1.61 GB) exists and `quickbootChoice.ini` exists, but the launcher always passes `-no-snapshot-load -no-snapshot-save`, so snapshots are never loaded or saved.

### 1.4 Scripts (`tools/`)

| Script | Purpose |
|---|---|
| `verify_shell.ps1` | Smoke-checks launch, main window, `VexoraViewportHost` child + reparented Qt emulator window geometry/visibility, no stray Qt toolbar; optional adb sanity + screenshot. |
| `verify_settings.ps1` | Clicks gear, asserts embedded Qt child hides (settings open), PrintWindow non-blank, X closes and Qt child visible again; WM_CLOSE exit 0. Never clicks Save. |
| `verify_input.ps1` | Shell/input regression: main window, Esc windowed no-op, F11 fullscreen rect/style, Esc restore, F1 overlay open/close with PrintWindow evidence, WM_CLOSE exit 0. |
| `verify_fullscreen.ps1` | F11 fullscreen geometry/style (`WS_CLIPCHILDREN` kept), host/Qt fill, no stray toolbar, Esc restores windowed rect; WM_CLOSE exit 0. |
| `make_dist.ps1` | Builds (unless `-SkipBuild`) and stages `dist\` with exe, profiles, assets, config; writes `SHA256SUMS.txt`. |

### 1.5 Runtime data

- `profiles\default_fps.json`: keymap profile `default_fps`, `dpadRadius 0.105`, `mouseSensitivity 1.0`, aim anchor (0.72, 0.5), aim half extents (0.2, 0.26); controls: `dpad` (WASD), `aim` (vk 2), `fire` (vk 1), taps SPACE(32), SHIFT(160), R(82), TAB(9), 1-4 (49-52), with normalized positions/radii.
- `config.json` (baseline `build-mingw\config.json`, keys): `ramMb=1536`, `cores=2`, `width=1280`, `height=720`, `fpsCap=60`, `avdName="Vexora_VM"`, `gpuMode="angle_indirect"`, `keymapProfile="default_fps"`, `viewportCropRight=0`, `viewportCropTop=0`, `rootTouchInjection=true`, `vsync=true`, `showFps=true`, `highFrameRate=false`.
- Logs: `build-mingw\logs\vexora.log` (app log, `[YYYYMMDD_HHMMSS]` prefix). `logs\` in repo root holds only `.gitkeep`.

## 2. Runtime call flow

```
wWinMain (src/main.cpp)
  └─ vx::RunMainWindow(instance, app) [main_window.cpp]
       ├─ SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)
       ├─ RegisterClass(WndProc=VexoraWndProc) + CreateWindowEx(WS_POPUP|THICKFRAME|...|WS_CLIPCHILDREN)
       ├─ CreateDeviceD3D(hwnd)  (DXGI swapchain DISCARD, D3D11 device, RTV)
       ├─ ImGui CreateContext + ImGui_ImplWin32_Init + ImGui_ImplDX11_Init + theme::ApplyStyle
       ├─ app.Init(hwnd, instance)
       │    ├─ AppConfig::Load(config.json), clamp fpsCap, KeymapProfile::Load(profiles\<name>.json)
       │    ├─ ResolveEnginePaths → engineDir (exeDir / parent / grandparent / cwd), adb.exe, emulator.exe
       │    ├─ theme::LoadFonts(1.0)
       │    ├─ km.Init(hwnd) raw input, km.SetInjector(&injector)
       │    ├─ adb.Start(adb.exe, "emulator-5554", Log), Enqueue("start-server")
       │    └─ emu.Init(hwnd, engineDir, emulator.exe, &adb, Log) → hidden VexoraViewportHost child
       ├─ ShowWindow / SetForegroundWindow
       └─ loop while g_running:
            ├─ PeekMessage/DispatchMessage (F1/F11/Esc/WM_CLOSE/WM_DROPFILES/WM_INPUT)
            ├─ IsIconic → Sleep 16 ms, skip frame
            ├─ ImGui_ImplDX11_NewFrame + Win32_NewFrame + ImGui::NewFrame
            ├─ app.Frame(dt)
            │    ├─ DrainQueues (logs/toasts/jobs from worker threads)
            │    ├─ UpdateMetrics (fps/frameMs; process RAM every ~1 s via GetProcessMemoryInfo)
            │    ├─ ComputeLayout → topBar 46, rail 52, status 24, canvasMin/Max, fitted viewportMin/Max + viewportPx
            │    ├─ first frame → LaunchEngine() [if engine present]
            │    │    ├─ PatchAvdConfig(avdName, config) writes AVD config.ini
            │    │    └─ emu.Start(config) CreateProcessW emulator.exe with fixed args
            │    ├─ emu.SetEmulatorVisible(!(overlay || showSettings || showLogs))
            │    ├─ emu.Tick(viewportPx)
            │    │    ├─ Launching: find Qt window (500 ms poll) → strip styles, hide chrome, SetParent(host), → Booting
            │    │    ├─ Booting: adb shell getprop sys.boot_completed every 1500 ms → Running
            │    │    ├─ Running/placement: lock Qt child to host client each tick, periodic HideEmulatorChrome (400 ms)
            │    │    └─ Running transition → km.SetEnabled(true); Booting transition → StartInputBridge()
            │    │         └─ adb worker: TouchInjector::Start → adb root? → getevent -pl → sendevent shell or input fallback
            │    ├─ km.Update(dt): WASD d-pad → TouchEvent; RMB aim → TouchEvent; tap keys; cursor clip
            │    ├─ ImGui root window (chrome flags) draw background, stage frame, DrawStandby/DrawLaunching, overlay, log drawer, toasts
            │    ├─ ui::DrawTopBar / DrawSidebar (canvas, ImGui + DrawList) / DrawSettingsModal
            │    └─ Input actions enqueue adb jobs (SendKey, RotateScreen, ShakeDevice, TakeScreenshot, APK install) or open Win32 dialogs
            ├─ ImGui::Render
            ├─ Clear RTV → ImGui_ImplDX11_RenderDrawData
            ├─ g_swap->Present(app.config.vsync ? 1 : 0, 0)
            └─ fpsCap pacing sleep
       └─ app.Shutdown(): km.Shutdown, emu.Stop (kill tree + adb emu kill), adb.Stop, injector.Stop, config.Save, log exit
```

Threads: UI thread (Win32 loop + ImGui + `App::Frame`), `AdbBridge` worker thread (serialized `adb`
jobs, blocking up to timeouts), `TouchInjector` worker thread (persistent `adb shell` pipe),
process-finder poll inside `emu.Tick` on the UI thread (every 500 ms during Launching only).

## 3. Gap analysis vs upgrade brief (`docs\UPGRADE_CONTRACT.md`)

### 3.1 Top bar
Present: vector hexagon/V logo, stacked wordmark, instance pill (`Vexora_VM Android 9` + status dot),
`FPS` chip, `RAM` chip (process RAM only, not guest), status text, fullscreen toggle, minimize,
maximize/restore, close, drag-to-move, double-click maximize.
Missing / mismatched:
- Real VEXORA emblem texture (`src/logo_asset.h` unreferenced; `theme::LoadAssets` absent; `DrawLogo` is vector-only).
- Instance selector popup listing `guest::ListAvds()`; pill click is discarded (`(void)tabClicked`) and selection does not update `config.avdName`.
- Application tabs (`Home` + foreground app tabs from guest); `src/guest_ui.h/.cpp` do not exist yet.
- Guest RAM chip while running (currently process working set/private metrics only).
- Window class icon uses `IDI_APPLICATION`; `assets\vexora.rc` exists but is not in CMake.

### 3.2 Right rail
Present: fullscreen, volume up, volume down, rotate, shake, screenshot, APK install, keymapping,
activity log drawer, settings; bottom-anchored Back/Home/Recents.
Missing / mismatched:
- Volume is two discrete keyevent buttons (24/25); no expandable panel with -/+ and 0..15 slider wired to `guest::SetMediaVolume`.
- No expandable "additional tools" flyout (save fast-boot snapshot, activity log grouping, restart engine, stop engine); shake is a top-level button rather than inside the flyout.
- No performance-settings shortcut that opens Settings on the Performance tab (gear opens with whatever tab is active; `activeTab` is a static reset to 0 on open at present, but there is no dedicated rail button).
- No restart engine / stop engine dedicated controls in the rail.
- Tooltips exist for every button and use `DrawTooltip`.

### 3.3 Palette / settings page
- `src/sidebar.cpp` lines 501-516 define `kNavyBg/#1E2235`, `kNavyField`, `kNavyBorder/#3A4568`,
  `kNavyBlue/#2F8FFF`, `kNavyButton/#1F6FE0`, `kNavyTrackOff`, etc. `DrawSettingsModal`,
  `NavyDropdown`, `NavyToggle` use them; settings page is still BlueStacks navy/blue.
- Other comments/strings still say "BlueStacks 5" / "MSI App Player" (e.g. settings "Centered content
  column like the BlueStacks 5 settings page", standby "MSI App Player / BlueStacks 5 style Android shell") — cosmetic.
- `ui_theme.h` palette itself is already graphite with `#FF2D3F` red and `#3B9EFF` blue.

### 3.4 Android home screen
- Bare AOSP Launcher3 on API 28 x86_64; no `android\vexora-home\`, no `assets\vexora-home.apk`,
  no `ensureLauncher`/`com.vexora.home` install path. `assets/` currently only holds lead-provided
  branding files (`vexora_logo*.png`, `vexora.ico`, `vexora_launcher_icon.png`, `vexora_wallpaper.png`, `vexora.rc`).

### 3.5 Boot time causes (evidence)
Verified facts:
- `build-mingw\logs\vexora.log`: `[20261231_081949] VEXORA Emulator started`; launch line same
  second; `adb server ready` 08:19:51; `engine: embedded emulator window` 08:19:53; `touch injector: input` and
  `touch injection ready: input` 08:20:10; `engine: Android boot completed` / `Android boot completed` 08:20:52.
  Wall clock launch → boot completed = 63 s; launch → embedded = 4 s.
- Emulator launch line: `-avd Vexora_VM -gpu angle_indirect -no-boot-anim -no-snapshot-load -no-snapshot-save -memory 1536 -cores 2 -no-metrics -netdelay none -netspeed full`.
- Causes found in code:
  1. `EmulatorHost::Start` hardcodes `-no-snapshot-load -no-snapshot-save` (`src/emulator_host.cpp` args block), forcing a full cold boot on every launch. AVD `snapshots\default_boot\ram.img` (~1.61 GB) and `quickbootChoice.ini` exist but are unused.
  2. Guest is assigned only 2 vCPUs and 1536 MB (`config.json`, `hw.cpu.ncore=2`, `hw.ramSize=1536`); host is a 4-core/8-thread low-power i5-8265U at 1.6 GHz, GPU rendered through ANGLE indirect (UHD 620).
  3. Boot detection polls `adb shell getprop sys.boot_completed` every 1500 ms and window discovery polls every 500 ms, adding up to ~2 s detection lag after boot.
  4. Touch injector starts during early boot (`StartInputBridge` on Launching→Booting), runs `adb root`/`getevent -pl`, and falls back to `input` mode (baseline logs), which spawns a shell per tap/swipe; `sendevent` path was not established.
  5. No debloat / animation scale changes; stock AOSP API 28 launcher boot.
- Guest logcat event timestamps cited in the kickoff brief: `boot_progress_start 08:20:07` →
  `enable_screen 08:20:33`. Note: those two timestamps span 26 s, not 35 s; the raw logcat capture
  was not persisted in the repository (temp `vx_logcat.txt` is from a 2026-12-30 run and contains no
  matching boot_progress lines), so treat guest-stage timing as reported-not-revalidated and let
  CryptFix re-measure with fresh `adb logcat -b events`.

### 3.6 Frontend performance opportunities
- Swapchain is `DXGI_SWAP_EFFECT_DISCARD` with `Present(vsync,0)` plus manual `Sleep` pacing; a
  flip-model swapchain (`FLIP_DISCARD`, `ALLOW_TEARING` when supported, waitable object) removes the
  extra blur-copy present and lets the GPU pace frames.
- Every frame redraws the full shell (background, stage frame, top bar, rail, all ImGui draw commands)
  even when idle; baseline standalone CPU is already low (0.21%), but a flip-model present + idle
  frame coalescing (e.g., skip re-render when nothing changed and no emulator child is embedded) can
  cut wakeups and GPU present copies.
- `Sidebar`/`App::Frame` use `FormatString` allocations per frame for FPS/RAM chip labels; minor.
- Emulator child placement checks `GetWindowRect` every tick and re-enumerates windows every 400 ms in
  `HideEmulatorChrome`, which is a recurring CPU cost while embedded.
- Window class does not load `vexora.ico` (`IDI_APPLICATION` fallback).

### 3.7 Cross-worker risks
- **Shared structs**: Input owns `src/config.h/.cpp` and will add `quickBoot`; Builder 2 (`app.cpp`)
  and CryptFix (`emulator_host.cpp`) must compile against the new field. `src/guest_ui.h/.cpp` does not
  exist yet, so `app.cpp` cannot call `guest::*` until Input lands it; coordinate the exact header
  before Builder 2 wires calls.
- **Texture API dependency**: Builder 2's `theme::LoadAssets` depends on Engine's
  `CreateTextureRGBA/DestroyTexture` in `main_window.h/.cpp`. If either lands alone, CMake build breaks.
- **Resource/CMake dependency**: `assets\vexora.rc` (icon id 101) is consumed by Engine's window class
  and staged by QA's CMake; QA must add `src/guest_ui.cpp` and RC sources plus `assets/` POST_BUILD copy.
- **UI coordinate drift**: QA's `verify_settings.ps1` / `verify_input.ps1` / `verify_fullscreen.ps1`
  hardcode coordinates (gear at 1258,538, close at 1252,34, tab hit areas, top-bar 46 px / rail 52 px).
  Builder 2's new top bar/rail layout will break those scripts until QA updates them after integration.
- **Emulator serialization**: single AVD `Vexora_VM` on port 5554; only CryptFix, Droid, QA, lead may
  start/stop/install. GPU benchmarks (Engine `bench_graphics.ps1`) and boot measurements (CryptFix)
  both need the emulator and must not overlap; earlier `verify_shell.ps1` saw one transient failure
  likely from concurrent test runs.
- **Snapshot invalidation**: AVD config changes (`PatchAvdConfig` in Input-owned `config.cpp`,
  called from `App::LaunchEngine`/`ApplySettings`) alter RAM/cores/resolution; CryptFix's quick-boot
  snapshot signature/invalidation must hook or mirror that path, otherwise stale snapshots load on
  changed hardware config.
- **Baseline build vs new build**: `build-mingw\Vexora.exe` currently equals preserved baseline
  `Vexora_baseline.exe`; QA rebuilds will change its SHA. `tools\measure_perf.ps1` records the SHA
  per row so BEFORE/AFTER rows stay attributable.
- **File ownership**: sidebar.cpp is Builder 2 but Input previously restyled overlay_ui.cpp and QA
  will update verification coordinates; avoid simultaneous edits to `sidebar.cpp`/`app.cpp` and
  `main_window.cpp` while integration build runs.
