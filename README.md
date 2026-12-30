# VEXORA Emulator

Ultra-lightweight Windows Android emulator shell built for 3-4 GB RAM machines.
A native C++17 Win32 + DirectX 11 + Dear ImGui desktop front end with a BlueStacks 5-style
dark gaming UI, a built-in Raw Input keymapper, and the AOSP QEMU engine embedded straight
into the window.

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
   | `hw.gpu.enabled` | `yes` |
   | `hw.gpu.mode` | `angle_indirect` |
   | `hw.mainKeys` | `yes` |
   | `disk.dataPartition.size` | `4096M` |
   | `hw.lcd.width` / `hw.lcd.height` / `hw.lcd.density` | `1280` / `720` / `320` |

   Optional low-end extras: `hw.keyboard=yes`, `hw.audioInput=no`, front/back cameras disabled,
   dynamic 1280x720 skin, device frame off.
4. **Dear ImGui v1.91.9b** - Win32 + DirectX 11 backends fetched into `third_party\imgui\`.

Optional switches: `-SkipSdk` (skip steps 1-3) and `-SkipImGui` (skip step 4). The script is
re-runnable and skips work that is already complete. Progress is printed to the console;
when run via a background job you can redirect it to `engine\setup.log`.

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
`logs\` next to the executable.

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

Click **START ENGINE** in the canvas (or press the orange accent button on the standby card).
VEXORA then:

1. patches the AVD `config.ini` with the current Settings values,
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

- **Top bar:** VEXORA EMULATOR logo, AVD name, engine state pill, live FPS, shell RAM (process
  working set), minimize / maximize / close. Drag the bar to move the window; double-click to
  maximize.
- **Right sidebar (52 px):**

  | button | action |
  | --- | --- |
  | keyboard icon | toggle keymapping overlay (same as **F1**) |
  | APK icon | Install APK - Windows file dialog for `.apk`, runs `adb install -r <file>` |
  | camera | Screenshot - `screencap -p` on the guest, pulled to `screenshots\vexora_<timestamp>.png` |
  | speaker+ / speaker- | Volume Up (`keyevent 24`) / Volume Down (`keyevent 25`) |
  | rotate | Rotate Screen - locks auto-rotate off and cycles `user_rotation` 0 -> 1 -> 2 -> 3 (0/90/180/270) |
  | shake | Shake Device - `adb emu sensor set acceleration` pulse sequence |
  | document icon | Activity log drawer (last 500 lines, also written to `logs\vexora.log`) |
  | gear | Settings modal |
  | back / home / recents | Android navigation: `keyevent 4` / `3` / `187` |

- **Status bar:** engine state dot, latest log line, active keymap profile, touch injection mode,
  shortcut hints.

### Settings modal

Changes are stored in `config.json` next to `Vexora.exe` and applied to the AVD `config.ini`
when saved.

- **Memory:** 1 GB / 1.5 GB / 2 GB -> `hw.ramSize`
- **CPU cores:** 1 / 2 / 4 -> `hw.cpu.ncore`
- **Resolution:** 960x540 / 1280x720 -> AVD skin (`hw.lcd.*`, `skin.name`, density 240 or 320)
- **FPS cap:** 30 / 60 / 120 / Uncapped -> shell presentation pacing
- **Viewport crop:** right / top pixels of the reparented emulator window to clip away
- **Root touch injection:** try `adb root` + `sendevent` evdev multitouch; off = `input` fallback

Buttons: **SAVE** writes settings (applied on next engine start), **SAVE & RESTART ENGINE**
restarts a running engine with the new RAM / cores / resolution.

---

## Keymapping

Press **F1** (or the sidebar keyboard button) to open the visual keymap editor over the viewport.
While the editor is open the emulator child window is hidden so the overlay takes input.

- **Drag** any control to move it. **Mouse wheel** over a control resizes it (d-pad radius,
  aim zone extents, tap/fire radius).
- Toolbar: mouse sensitivity slider, d-pad radius slider, **RESET** (restore default layout),
  **SAVE PROFILE** (writes `profiles\<profile>.json`).
- **F1** again closes the editor and restores the emulator view.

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
  main_window.cpp       borderless Win32 window, D3D11 swapchain, ImGui frame loop
  app.h / app.cpp       shared state, actions (APK, screenshot, rotate, shake), frame composition
  sidebar.cpp           top bar, right sidebar, status bar, log drawer, settings modal
  overlay_ui.cpp        keymap editor overlay (drag/drop, wheel resize, sliders, save)
  ui_theme.h / ui_theme.cpp   dark theme, fonts, vector icon set, buttons, pills
  emulator_host.*       emulator spawning, window reparenting, boot detection, shutdown
  touch_injector.*      persistent sendevent multitouch bridge + input fallback
  keymapper.*           Raw Input handler, WASD d-pad, aim mode, tap/fire keys
  adb_bridge.*          async adb job queue + blocking runner
  config.*              config.json + keymap profiles + AVD config.ini patcher
  proc.* / common.*     child process pipes, paths, strings, timing
  json_min.h            header-only JSON DOM
.github/workflows/build.yml   Windows CI build + artifact upload
```

## GitHub Actions

`.github/workflows/build.yml` builds on `windows-latest`:

1. checks out the repo and fetches Dear ImGui v1.91.9b into `third_party/imgui` when missing,
2. configures with `cmake -G "Visual Studio 17 2022" -A x64` and builds `Release`,
3. stages `Vexora.exe`, `setup_engine.ps1`, `README.md`, `profiles\`, `screenshots\`, `logs\`,
4. uploads the `Vexora-Windows-x64` artifact (`Vexora-Windows-x64.zip`).

The engine (`engine/`) is not bundled - end users run `setup_engine.ps1` once on their PC.

## Troubleshooting

- **"engine not installed" on the standby card:** run `setup_engine.ps1` from the project root,
  or place `engine\` beside `Vexora.exe`, then click **RE-CHECK ENGINE**.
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
