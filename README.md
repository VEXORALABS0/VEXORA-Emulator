# VEXORA Emulator

Ultra-lightweight Windows Android emulator shell built for 3-4 GB RAM machines.
A native C++17 Win32 + DirectX 11 + Dear ImGui desktop front end styled after the
MSI App Player 5 / BlueStacks 5 dark gaming shell (graphite surfaces, MSI red accent,
cool blue highlights), a built-in Raw Input keymapper, and the AOSP QEMU engine embedded
straight into the window.

- **Frontend footprint:** ~19 MB private bytes / ~40 MB working set for the VEXORA shell itself on Windows 11 (D3D11 + ImGui, no Electron/CEF); private memory stays under 30 MB.
- **Guest:** Android 9 (API 28) AOSP x86_64, no Google Play Services - lean boot, low idle RAM.
- **Renderer:** `angle_indirect` (DirectX 11) for wide GPU compatibility, including older laptops.
- **No bloatware:** only `platform-tools`, `emulator` and the Android 28 default image are installed.

---

## Requirements

- Windows 10 / 11 x64
- PowerShell 5.1 or PowerShell 7
- Java 17+ on `PATH` (`java -version` must work - required by `sdkmanager` / `avdmanager`)
- ~5 GB free disk for the engine (`engine/` is not stored in git)
- CPU virtualization (Intel VT-x / AMD-V) enabled in BIOS for usable guest speed
- For building from source: CMake 3.20+ and either Visual Studio 2022 (MSVC) or MinGW-w64 GCC

---

## 1. Set up the Android engine

From the project root:

```powershell
powershell -ExecutionPolicy Bypass -File .\setup_engine.ps1
```

The script performs four steps:

1. **Android SDK Command-Line Tools** - downloaded from Google and extracted to
   `engine\cmdline-tools\latest\`.
2. **SDK packages** - accepts licenses automatically and installs only:
   - `platform-tools` (`engine\platform-tools\adb.exe`)
   - `emulator` (`engine\emulator\emulator.exe`)
   - `system-images;android-28;default;x86_64` (debloated AOSP image, no Play Services)
3. **AVD `Vexora_VM`** - created with `avdmanager`, then its `config.ini`
   (`%USERPROFILE%\.android\avd\Vexora_VM.avd\config.ini`, or `ANDROID_AVD_HOME` when set)
   is patched for low-end hosts:

   | key | value |
   | --- | --- |
   | `hw.ramSize` | `1536` |
   | `hw.cpu.ncore` | `2` |
   | `hw.lcd.width` / `hw.lcd.height` / `hw.lcd.density` | `1280` / `720` / `320` (240 at 960x540) |
   | `hw.gpu.enabled` / `hw.gpu.mode` | `yes` / `angle_indirect` |
   | `hw.keyboard` / `hw.mainKeys` | `yes` / `yes` |
   | `disk.dataPartition.size` | `4096M` |
   | `skin.dynamic` / `skin.name` | `yes` / `1280x720` |
   | `showDeviceFrame` | `no` |
   | `hw.audioInput` / `hw.camera.back` / `hw.camera.front` | `no` / `none` / `none` |

   The script **removes `skin.path` and `disk.dataPartition.path` lines**. That is the
   persistent AVD userdata fix for Android's **"Encryption unsuccessful"** screen: AVDs
   created by recent `avdmanager` builds can point `disk.dataPartition.path` at a throwaway
   `<temp>` path while the `encryptionkey.img` stays in the AVD folder. On the next boot the
   key no longer matches the wiped data partition and Android refuses to mount `/data`.
   Dropping that line keeps `userdata-qemu.img` and `encryptionkey.img` together inside the
   AVD directory, so the guest boots cleanly every time. VEXORA applies the same removal in
   `PatchAvdConfig` before every engine launch.

   **Vendor fstab patch + first-boot warmup (the "Encryption unsuccessful" fix):**
   `setup_engine.ps1` also strips `,forceencrypt=/dev/block/vdd` from
   `engine\system-images\android-28\default\x86_64\vendor.img` (the token is overwritten with
   spaces, byte length unchanged, so ext4 metadata stays intact). Without that flag Android's
   vold no longer forces full-disk encryption on `/data`, so the first-boot-encryption race that
   stranded old AVDs in `CryptKeeper` cannot happen. The AVD is left unencrypted
   (`ro.crypto.state=unsupported`), which also boots faster and is the default for this lean
   AOSP image. As a belt-and-braces step, `setup_engine.ps1` still runs a headless cold-boot
   warmup after patching the AVD (`-no-window`, no snapshots): it waits until
   `sys.boot_completed=1` and the focused window is not `CryptKeeper` (up to 240s), then shuts
   down cleanly with `adb emu kill`. If a pass fails it wipes `userdata-qemu.img*`,
   `encryptionkey.img*`, `cache.img*`, locks and `snapshots/` and retries once. An already-warmed
   AVD (`userdata-qemu.img` + `encryptionkey.img` + `bootcompleted.ini`) skips the warmup on
   later runs; pass **`-FactoryReset`** to wipe the data partition and redo it on demand.
   `PatchAvdConfig` preserves an existing `disk.dataPartition.size` (only seeding `4096M` when
   the key is missing), so launches never resize the data partition.
4. **Dear ImGui v1.91.9b** - Win32 + DirectX 11 backends fetched into `third_party\imgui\`.

Optional switches: `-SkipSdk` (skip steps 1-3), `-SkipImGui` (skip step 4) and `-FactoryReset`
(wipe the AVD data partition and re-run the first-boot warmup). The script is
re-runnable and skips work that is already complete (cached downloads included). Progress is
printed to the console; when run via a background job you can redirect it to `engine\setup.log`.

> The script needs `java.exe` on `PATH`. If it is missing, install a JDK (Temurin 17 or similar),
> open a new terminal and run `setup_engine.ps1` again.

---

## 2. Build `Vexora.exe`

### Visual Studio 2022 (MSVC, recommended)

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

Output: `build\Release\Vexora.exe` (x64, static CRT - no VC++ redistributable needed).

### MinGW-w64

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Output: `build\Vexora.exe` (statically linked with `-static -static-libgcc -static-libstdc++`).

If `third_party/imgui` is missing at configure time, CMake fetches Dear ImGui `v1.91.9b`
automatically via `FetchContent`. The build also stages `profiles\`, `screenshots\` and
`logs\` next to the executable. A prebuilt package is produced by the GitHub Actions workflow
described below.

---

## 3. Run

Run `Vexora.exe` from the project root (or its build folder). At startup it looks for
`engine\` next to the exe, then in the parent/current working directories. Layout:

```
Vexora.exe
engine\                 (created by setup_engine.ps1)
profiles\default_fps.json
screenshots\
logs\vexora.log
```

Like BlueStacks, VEXORA **auto-launches straight into the Android instance** on startup when
the engine is present (`engine\platform-tools\adb.exe` and `engine\emulator\emulator.exe`):
the first frame schedules `LaunchEngine()` automatically, no click required. If the engine
folder is missing, the standby card offers **RE-CHECK ENGINE** and reminds you to run
`setup_engine.ps1`. The engine can also be started manually with **START ENGINE** or stopped
with **STOP** on the boot overlay.

At launch VEXORA:

1. patches the AVD `config.ini` with the current Settings values (and strips `skin.path` /
   `disk.dataPartition.path`),
2. spawns `engine\emulator\emulator.exe -avd Vexora_VM -gpu angle_indirect -no-boot-anim
   -no-snapshot-load -no-snapshot-save -memory <MB> -cores <N> -no-metrics -netdelay none -netspeed full`,
3. waits for the emulator Qt window, calls `SetParent` + `WS_CHILD` to reparent it into the
   `VexoraViewportHost` child window inside the canvas (the original AOSP border is stripped),
4. polls `sys.boot_completed`, then enables the keymapper and touch bridge.

VEXORA does **not** pass `-qt-hide-window`: the emulator window must exist so it can be
reparented into the VEXORA canvas. Some emulator builds leave a thin strip of their own
chrome above/right of the guest framebuffer - trim it live with
**Settings -> VIEWPORT CROP -> right / top** (in client pixels) if you see it.

---

## UI reference

MSI App Player 5 / BlueStacks 5-inspired dark gaming shell: graphite/charcoal surfaces
(`#101217` background, `#14171D` sidebar, `#161A22` panels), MSI red accent (`#FF2D3F`),
cool blue highlight (`#3B9EFF`), green/amber status colors, and a vector icon set drawn at
runtime (no image assets).

- **Top bar (dark tab strip):** VEXORA logo and brand, AVD name and engine-state pills, live
  FPS and shell RAM (working-set) pills, and the window controls (minimize / maximize / close).
  Drag the bar to move the window; double-click to maximize.
- **Right toolbar (56 px):**

  | button | action |
  | --- | --- |
  | keyboard icon | toggle keymapping overlay (same as **F1**) |
  | APK icon | Install APK - Windows file dialog for `.apk`, runs `adb install -r <file>` |
  | camera | Screenshot - `screencap -p` on the guest, pulled to `screenshots\vexora_<timestamp>.png` |
  | speaker+ / speaker- | Volume Up (`keyevent 24`) / Volume Down (`keyevent 25`) |
  | rotate | Rotate Screen - locks auto-rotate off and cycles `user_rotation` 0 -> 1 -> 2 -> 3 (0/90/180/270) |
  | shake | Shake Device - `adb emu sensor set acceleration` pulse sequence |
  | document icon | Activity log drawer (last 500 lines, also written to `logs\vexora.log`) |
  | gear | Settings page (BlueStacks 5-style full-window panel) |
  | back / home / recents | Android navigation: `keyevent 4` / `3` / `187` |

- **Status bar:** engine state dot, latest log line, active keymap profile, touch injection mode,
  shortcut hints.
- **Fullscreen:** press **F11** (or the title-bar / toolbar fullscreen button) to toggle borderless
  monitor fullscreen; **Esc** leaves fullscreen. Entering fullscreen closes the keymap overlay,
  settings page and log drawer. The `WS_CLIPCHILDREN` window style is preserved when switching
  styles so the embedded emulator child window is never painted over - the emulator stays visible
  and active in fullscreen instead of going black or hidden.
- **Drag-and-drop APK install:** drop an `.apk` file from Explorer onto the VEXORA window while
  the engine is running; it runs `adb install -r <dropped file>` and reports the result as a
  toast and a log line. Any other dropped file shows a hint toast.

### Settings page

The gear button (right toolbar or top bar) opens a BlueStacks 5-style **full-window Settings
page** over a dark navy backdrop, with a left tab rail and a content area:

| tab | contents |
| --- | --- |
| **Performance** | CPU cores dropdown (1 / 2 / 4), Memory dropdown (1 GB / 1.5 GB / 2 GB), frame-rate slider (1-60, up to 120), **Enable high frame rate** toggle, **Enable VSync** toggle, **Display FPS during gameplay** toggle |
| **Display** | resolution (960x540 / 1280x720), FPS cap / display options |
| **Graphics** | GPU mode (`angle_indirect` / `swiftshader_indirect`) and renderer notes |
| **Preferences** | viewport crop right / top (px of reparented emulator chrome to clip), root touch injection (`adb root` + `sendevent` evdev multitouch; off = `input` fallback) |
| **Device settings** | AVD name / device profile info |
| **Advanced** | engine paths, AVD config patch status, diagnostics |
| **About** | VEXORA version, engine / Android image info, footprint notes |

The footer carries **Save changes** (plus save & restart / cancel where shown). Saved values are
written to `config.json` next to `Vexora.exe` and applied to the AVD `config.ini` (RAM, cores,
resolution, GPU mode); a running engine can be restarted with the new values.

`config.json` keys (defaults in parentheses):

| key | type | default | effect |
| --- | --- | --- | --- |
| `vsync` | bool | `true` | DXGI swap-chain sync interval in `Present()` (on = 1, off = 0, uncapped/burst-friendly) |
| `showFps` | bool | `true` | show the live FPS pill / counter during gameplay |
| `highFrameRate` | bool | `false` | allow frame rates above 60 up to 120 in the frame-rate slider |
| `fpsCap` | int | `60` | shell presentation pacing cap (0 = uncapped) |
| `ramMb` / `cores` | int | `1536` / `2` | AVD `hw.ramSize` / `hw.cpu.ncore` |
| `width` / `height` | int | `1280` / `720` | AVD LCD size and skin |
| `gpuMode` | string | `angle_indirect` | emulator `-gpu` mode |
| `rootTouchInjection` | bool | `true` | allow `adb root` + `sendevent` injection (off = `input` fallback) |
| `viewportCropRight` / `viewportCropTop` | int | `0` / `0` | clip emulator chrome in px |
| `avdName` / `keymapProfile` | string | `Vexora_VM` / `default_fps` | AVD + keymap profile names |

---

## Key list and keymapping

| key | bind |
| --- | --- |
| **F1** | toggle the keymap overlay editor (also exits aim mode if active) |
| **F11** | toggle fullscreen |
| **Esc** | exit fullscreen (when in fullscreen) |
| **W / A / S / D** | analog d-pad swipe around the WASD d-pad anchor |
| **Right mouse button (hold)** | aim mode: captures the mouse inside the viewport and converts deltas into swipe motion |
| **Left mouse button** | fire tap at the FIRE control while aiming |
| **Space, Shift, R, 1, 2, 3, 4, Tab** | custom tap keys at their overlay coordinates |

Press **F1** (or the toolbar keyboard button) to open the MSI App Player 5 / BlueStacks 5-style
keymapping editor as a dark graphite floating panel over the dimmed viewport. While the editor
is open the emulator child window is hidden so the overlay takes input.

- **Floating panel:** rounded `#13161D` card with shadow, subtle border, faint grid, soft
  blue/red corner wash, a red top-edge highlight and a 64 px `#171B24` header strip with MSI
  red (`#FF2D3F`) accent line, active items and **KEYMAP EDITOR** mark.
- **Draggable controls:** left-drag the blue WASD D-pad circle (with W/A/S/D keycaps), the
  blue right-click aim zone (corner brackets, center crosshair, `RMB AIM ZONE` chip), the red
  fire button (`LMB FIRE`) or any blue tap key (`SPACE`, `SHIFT`, `R`, `TAB`, `1`-`4`).
- **Mouse wheel** over a control resizes it (d-pad radius, aim zone extents, tap/fire radius).
- **Clean tooltips:** hovering any control shows a floating card with its key badge, name and
  `Drag to move  -  Wheel to resize` hint, clamped inside the panel.
- **Header controls:** mouse sensitivity slider, d-pad radius slider, profile status
  (UNSAVED CHANGES / PROFILE SAVED), **RESET** (restore default layout), **SAVE PROFILE**
  (writes `profiles\<profile>.json`).
- A bottom hint strip lists the editor shortcuts; **F1** again closes the editor and restores
  the emulator view. The open editor also excludes the settings popup and activity log drawer
  so they stay clickable.

Default profile (`profiles/default_fps.json`):

| input | behaviour |
| --- | --- |
| **W / A / S / D** | analog d-pad swipe around the WASD d-pad anchor. Direction vector normalized; the finger target is `anchor + dir * dpadRadius` (fraction of viewport height), so diagonals work like a virtual stick. Slot 0. |
| **Right mouse button (hold)** | aim mode. Captures the mouse inside the viewport, places finger slot 1 at the aim anchor and converts relative mouse deltas into swipe motion scaled by mouse sensitivity. When the finger reaches the edge of the aim box it lifts and re-anchors at the center. **F1** exits aim. |
| **Left mouse button** | fire tap (slot 9) at the FIRE control while aiming. |
| **Space, Shift, R, 1-4, Tab** | custom tap keys at their overlay coordinates (slot 9). |

Touch injection paths (auto-selected when the engine reaches Booting/Running):

1. **`sendevent` (lowest latency):** runs `adb root`, detects the touchscreen in
   `getevent -pl` (`ABS_MT_POSITION_X/Y` multitouch protocol B, or single-touch `ABS_X/Y`),
   opens one persistent `adb shell`, and streams `sendevent` batches per touch event.
   Requires the AOSP image (userdebug; `adb root` works).
2. **`input` fallback:** `adb shell input tap` / `input swipe`, used when `/dev/input/eventX`
   is not writable or root is disabled in Settings.

The status bar shows `TOUCH sendevent` or `TOUCH input`; the injector reports its device
in `logs\vexora.log`.

---

## Repository layout

```
setup_engine.ps1        one-shot engine + ImGui bootstrap (also executed by the user)
CMakeLists.txt          Windows x64 build, static runtime, ImGui bundled from third_party/
profiles/default_fps.json   default keymap layout
src/
  main.cpp              wWinMain entry
  main_window.cpp       borderless Win32 window, D3D11 swapchain, F11/Esc fullscreen, APK drop, ImGui loop
  app.h / app.cpp       shared state, actions (APK, screenshot, rotate, shake, fullscreen), frame composition
  sidebar.cpp           top bar, right toolbar, status bar, log drawer, full-window Settings page
  overlay_ui.cpp        floating keymap editor panel (MSI App Player 5 / BlueStacks chips, tooltips, drag, wheel, sliders, save)
  ui_theme.h / ui_theme.cpp   dark theme, fonts, vector icon set, buttons, pills
  emulator_host.*       emulator spawning, window reparenting, boot detection, shutdown
  touch_injector.*      persistent sendevent multitouch bridge + input fallback
  keymapper.*           Raw Input handler, WASD d-pad, aim mode, tap/fire keys
  adb_bridge.*          async adb job queue + blocking runner
  config.*              config.json + keymap profiles + AVD config.ini patcher
  proc.* / common.*     child process pipes, paths, strings, timing
  json_min.h            header-only JSON DOM
tools/verify_shell.ps1  automated shell / embedding smoke verification
tools/make_dist.ps1     stage dist\ from build-mingw\Vexora.exe + write SHA256SUMS.txt
.github/workflows/build.yml   Windows CI build + artifact upload
```

## GitHub Actions

`.github/workflows/build.yml` builds on `windows-latest`:

1. checks out the repo and fetches Dear ImGui v1.91.9b into `third_party/imgui` when missing,
2. configures with `cmake -G "Visual Studio 17 2022" -A x64` and builds `Release`,
3. verifies `build\Release\Vexora.exe` and stages `Vexora.exe`, `setup_engine.ps1`, `README.md`,
   `profiles\`, `screenshots\`, `logs\`,
4. uploads the `Vexora-Windows-x64` artifact (`Vexora-Windows-x64.zip`, 30-day retention).

The engine (`engine/`) is not bundled - end users run `setup_engine.ps1` once on their PC.

## Verification script

`tools\verify_shell.ps1` is an automated shell / embedding smoke test (Windows PowerShell 5.1+).
It never launches or kills the emulator itself; it only drives `Vexora.exe` and inspects windows:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_shell.ps1
# optional:
powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_shell.ps1 `
  -ExePath "C:\path\Vexora.exe" -EmbedWaitSec 60 -KeepRunning
```

Parameters: `-ExePath`, `-WindowWaitSec` (default 8), `-EmbedWaitSec` (default 30), `-SkipAdb`,
`-SkipScreenshot`, `-KeepRunning`.

Checks performed:

1. Finds/locates `Vexora.exe`, launches it and waits for the main window titled `*VEXORA*`.
2. Polls for the `VexoraViewportHost` child window and the reparented Qt emulator window
   (class contains `Qt`, title contains `Android Emulator`) - both must be visible, inside the
   VEXORA client area, at least 600x300, and the Qt window must fill the host.
3. Critical: no visible top-level Qt toolbar (`Emulator` / class containing `ToolSaveBits`) and
   no visible top-level Android Emulator window may remain on the desktop.
4. Prints embedding lines from `logs\vexora.log`.
5. Optional adb sanity: `adb devices` and `getprop sys.boot_completed` (skipped with `-SkipAdb`).
6. Optional screenshot of the VEXORA window to `%TEMP%\vexora_verify.png` (`-SkipScreenshot`).

Exit code `0` only when all three critical checks pass; by default the script closes the
VEXORA process it started (pass `-KeepRunning` to leave it running).

If the repo also contains `tools\verify_input.ps1` (keymap / touch injection verification), the
packaging script below stages it alongside `verify_shell.ps1` into `dist\tools\`.

## Packaging `dist\`

`tools\make_dist.ps1` (Windows PowerShell 5.1+) stages the distributable folder from the repo:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_dist.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_dist.ps1 -SkipBuild
```

It copies `build-mingw\Vexora.exe` to `dist\Vexora.exe`, plus `README.md`, `setup_engine.ps1`,
`profiles\` and `tools\verify_shell.ps1` (and `tools\verify_input.ps1` when present), creates
`dist\logs\` and `dist\screenshots\`, preserves an existing `dist\config.json`, and writes
`dist\SHA256SUMS.txt` with the SHA-256 of every file in `dist\` (excluding itself). It prints
the `Vexora.exe` hash. Default mode stages the existing build output and errors out if
`build-mingw\Vexora.exe` is missing (it may try an incremental `cmake --build build-mingw`
when the build folder and CMake are available); `-SkipBuild` never invokes a build and errors
out when the executable is missing.

## Troubleshooting

- **"engine not installed" on the standby card:** run `setup_engine.ps1` from the project root,
  or place `engine\` beside `Vexora.exe`, then click **RE-CHECK ENGINE**.
- **Android shows "Encryption unsuccessful":** confirm the AVD `config.ini` has no
  `disk.dataPartition.path=` line (VEXORA and `setup_engine.ps1` remove it). If the screen
  appears on an older AVD, stop the emulator, run `setup_engine.ps1 -FactoryReset` (it wipes
  `userdata-qemu.img*`, `encryptionkey.img*`, `cache.img*` and `snapshots/`, then performs the
  headless first-boot warmup until the launcher is reached), and start VEXORA again. Never close
  VEXORA/emulator during the initial ~60s encryption pass; the warmup in `setup_engine.ps1`
  handles it once so later launches boot straight to the launcher.
- **Emulator fails to launch:** check `logs\vexora.log`; verify hardware virtualization is on and
  test manually with `engine\emulator\emulator.exe -avd Vexora_VM -gpu angle_indirect`. If ANGLE
  misbehaves on an old GPU, set `config.json` `"gpuMode"` to `"swiftshader_indirect"`.
- **Viewport misaligned / AOSP toolbar visible:** adjust **Settings -> Viewport crop** right/top
  until the guest fills the frame.
- **Keymapper does nothing:** confirm the status bar shows `TOUCH sendevent` or `TOUCH input` and
  the engine state is RUNNING. With `TOUCH input`, ensure **Root touch injection** is enabled in
  Settings for sendevent latency; without root the `input` fallback still works with higher latency.
- **Aim cursor stuck / hidden:** press **F1** or right-click again; losing window focus releases
  all touches and unclips the cursor.
- **APKs that need Google Play Services** will not run on the AOSP image by design (no Play
  services keeps idle RAM low).
