# VEXORA Emulator

Ultra-lightweight Windows Android emulator shell built for 3-4 GB RAM machines.
A native C++17 Win32 + DirectX 11 + Dear ImGui desktop front end styled after the
MSI App Player 5 / BlueStacks 5 dark gaming shell (graphite surfaces, VEXORA red accent,
sparing cool-blue highlights), a built-in Raw Input keymapper, a VEXORA Home Android
launcher (`com.vexora.home`) and the AOSP QEMU engine embedded straight into the window.

- **Frontend footprint:** ~15.8 MB private bytes standalone / ~17.1 MB with the engine
  running (`WorkingSet` 3.8-9.9 MB) for the VEXORA shell itself on Windows 11
  (D3D11 + ImGui, no Electron/CEF); private memory stays under 30 MB.
- **Guest:** Android 9 (API 28) AOSP x86_64, no Google Play Services - lean boot, low idle RAM.
- **Renderer:** `angle_indirect` (DirectX 11) for wide GPU compatibility, including older laptops.
- **Boot:** quick-boot snapshot `quickboot` (typical warm boot 3-5 s to VEXORA Home; cold
  ~25-31 s), debloated guest (39 packages disabled), animation scales 0.5.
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
   | `disk.dataPartition.size` | `4096M` (existing value preserved) |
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
4. **Dear ImGui v1.91.9b** - Win32 + DirectX 11 backends fetched into `third_party\imgui\`.

Optional switches: `-SkipSdk` (skip steps 1-3), `-SkipImGui` (skip step 4) and `-FactoryReset`
(wipe the AVD data partition and re-run the first-boot warmup). The script is re-runnable and
skips work that is already complete (cached downloads included). Progress is printed to the
console; when run via a background job you can redirect it to `engine\setup.log`.

> The script needs `java.exe` on `PATH`. If it is missing, install a JDK (Temurin 17 or similar),
> open a new terminal and run `setup_engine.ps1` again.

### Optional: fast boot snapshot + guest trim

- `tools\debloat_guest.ps1` - idempotent guest trim (disables 39 non-essential AOSP packages,
  animation scales 0.5, `verifier_verify_adb_installs=0`) and installs `assets\vexora-home.apk`
  as default home.
- `tools\create_quickboot.ps1` - boots the AVD headless and saves the `quickboot` snapshot
  (`snapshots\quickboot`, ~898 MiB) so later VEXORA launches resume in seconds.
- `tools\measure_boot.ps1` - cold/warm boot measurement harness (writes
  `docs\boot_measurements.csv` / `.json`). Details and raw runs: `docs\boot-optimization.md`.

Without the snapshot VEXORA still boots cold (and logs the typed stage timings). With
`quickBoot` on and a signature-matching snapshot present, startup uses
`-snapshot quickboot -no-snapshot-save`; a mismatching RAM/cores/resolution/GPU signature
automatically invalidates the stale snapshot and falls back to a cold boot.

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
cmake -S . -B build-mingw -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-mingw --parallel
```

Output: `build-mingw\Vexora.exe` (statically linked with `-static -static-libgcc -static-libstdc++`).

If `third_party/imgui` is missing at configure time, CMake fetches Dear ImGui `v1.91.9b`
automatically via `FetchContent`. The build compiles `assets\vexora.rc` (Win32 icon id 101
and VERSIONINFO) and stages `assets\`, `profiles\`, `screenshots\` and `logs\` next to the
executable (POST_BUILD copy), so `assets\vexora-home.apk` and the brand images are found at
`<exeDir>\assets\`. A prebuilt package is produced by the GitHub Actions workflow below.

---

## 3. Run

Run `Vexora.exe` from the project root (or its build folder). At startup it looks for
`engine\` next to the exe, then in the parent/current working directories. Layout:

```
Vexora.exe
assets\                 vexora-home.apk, vexora_logo*.png, vexora.ico, vexora_launcher_icon.png, vexora_wallpaper.png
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
2. checks `quickBoot`: with a signature-matching `snapshots\quickboot` it spawns
   `engine\emulator\emulator.exe -avd Vexora_VM -gpu angle_indirect -no-boot-anim
   -snapshot quickboot -no-snapshot-save -memory <MB> -cores <N> -no-metrics -netdelay none
   -netspeed full`, otherwise it cold-boots with `-no-snapshot-load -no-snapshot-save`,
3. waits for the emulator Qt window, calls `SetParent` + `WS_CHILD` to reparent it into the
   `VexoraViewportHost` child window inside the viewport (the original AOSP border is stripped),
4. polls `sys.boot_completed`, records typed log lines
   `engine: boot stage=<spawned|embedded|adb-online|boot_completed|input_ready> elapsedMs=<n>`,
   enables the keymapper/touch bridge, and installs/focuses VEXORA Home
   (`guest::EnsureLauncher()`) if `com.vexora.home` is missing. On stop, a quick-boot snapshot
   is persisted when `quickBoot` is on.

VEXORA does **not** pass `-qt-hide-window`: the emulator window must exist so it can be
reparented into the VEXORA canvas. Some emulator builds leave a thin strip of their own
chrome above/right of the guest framebuffer - trim it live with
**Settings -> VIEWPORT CROP -> right / top** (in client pixels) if you see it.

---

## UI reference

MSI App Player 5 / BlueStacks 5-inspired dark gaming shell: graphite/charcoal surfaces
(`#101217` background, `#14171D` rail/panels), VEXORA red accent (`#FF2D3F`), white text,
cool blue highlight (`#3B9EFF`) only for state, green/amber status colors. Brand art comes
from real `assets\` images (VEXORA emblem texture), with vector icons drawn at runtime.

- **Top bar (46 px):**
  - real VEXORA emblem + `VEXORA EMULATOR` wordmark (red `EMULATOR` chip),
  - instance selector button (`Vexora_VM` + status dot, dropdown listing AVDs from
    `%USERPROFILE%\.android\avd\*.ini` via `guest::ListAvds()`; selecting one updates
    `config.avdName` and saves),
  - application tabs: `Home` plus a tab for the foreground Android app observed by the guest
    bridge; clicking a tab calls `guest::BringAppToFront()` / `guest::LaunchHome()`,
  - live **FPS** chip (from the shell frame pacing) and **RAM** chip (guest
    `MemTotal - MemAvailable` from `guest::Get()` when running, shell working set otherwise),
  - window buttons: fullscreen, minimize, maximize/restore, close. Drag the bar to move the
    window; double-click to maximize.
- **Right rail (52 px, 44x44 buttons):**

  | button (top → bottom) | action |
  | --- | --- |
  | fullscreen | toggle borderless fullscreen (same as **F11**) |
  | volume | expands a volume panel (`-` / `+` and 0..15 slider) wired to `guest::SetMediaVolume()` |
  | rotate | locks auto-rotate off and cycles `user_rotation` 0 -> 1 -> 2 -> 3 (0/90/180/270), logged |
  | camera | Screenshot - `screencap -p` on the guest, pulled to `screenshots\vexora_<timestamp>.png` |
  | APK | Install APK - Windows file dialog for `.apk`, runs `adb install -r <file>` |
  | keyboard | toggle the keymapping overlay (same as **F1**) |
  | gear | open the full-page Settings (Performance tab) |
  | tools (wrench) | expandable flyout: shake device, activity log drawer, **Save fast-boot snapshot**, restart engine, stop engine |
  | back / home / recents (bottom) | Android navigation: `keyevent 4` / `3` / `187` |

- **Play area:** rounded dark card with a red outline hosting the embedded Android frame;
  during launch the standby card shows the VEXORA emblem, instance name, stage lines and
  **STOP**. No fake Android screens are drawn - the viewport only ever shows the real guest.
- **Status bar:** brand/state dot, latest engine/log line (e.g.
  `keymap overlay opened - drag controls, F1 to close`, `keymap overlay closed`,
  `fullscreen on/off`), active keymap profile, touch injection mode, shortcut hints.
- **Fullscreen:** press **F11** (or the top-bar / rail fullscreen button) to toggle borderless
  monitor fullscreen; **Esc** leaves fullscreen. Entering fullscreen closes the keymap overlay,
  settings page and log drawer. The `WS_CLIPCHILDREN` window style is preserved when switching
  styles so the embedded emulator child window is never painted over - the emulator stays
  visible and active in fullscreen instead of going black or hidden (verified by
  `verify_fullscreen.ps1` at 1366x768).
- **Drag-and-drop APK install:** drop an `.apk` file from Explorer onto the VEXORA window while
  the engine is running; it runs `adb install -r <dropped file>` and reports the result as a
  toast and a log line. Any other dropped file shows a hint toast.

### Settings page

The rail gear opens a full-page VEXORA Settings overlay (graphite surfaces, red active tab,
no leftover BlueStacks navy) with a left tab rail and content pane:

| tab | contents |
|---|---|
| **Performance** | CPU allocation dropdown (1 / 2 / 4 cores), memory dropdown (1 / 1.5 / 2 GB), frame-rate slider (1-60, up to 120 with high frame rate), **Enable high frame rate** toggle, **Enable VSync** toggle, **Display FPS during gameplay** toggle, **Fast boot (quick-boot snapshot)** toggle (`quickBoot`) |
| **Display** | resolution (960x540 / 1280x720), display options |
| **Graphics** | GPU mode (`angle_indirect` / `swiftshader_indirect`) and renderer notes |
| **Preferences** | viewport crop right / top (px of reparented emulator chrome to clip), root touch injection (`adb root` + `sendevent` evdev multitouch; off = `input` fallback) |
| **Device settings** | AVD name / device profile info |
| **Advanced** | engine paths, AVD config patch status, diagnostics |
| **About** | VEXORA version, engine / Android image info, footprint notes |

**Save changes** writes `config.json` next to `Vexora.exe`, patches the AVD `config.ini`
(RAM, cores, resolution, GPU mode), applies shell settings live (no restart required for
visual/fast-boot flags; AVD hardware changes apply on the next engine launch/restart), and
closes the page. **Esc** also closes the page.

`config.json` keys (defaults in parentheses):

| key | type | default | effect |
| --- | --- | --- | --- |
| `quickBoot` | bool | `true` | load the saved `quickboot` snapshot when present; off forces cold boot |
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

### VEXORA Home launcher (`com.vexora.home`)

A real Android app (`android/vexora-home/`, prebuilt `assets\vexora-home.apk`) installed
into the guest and set as the default home activity. VEXORA installs it automatically if
missing (`guest::EnsureLauncher()`, logged) and keeps it in the quick-boot snapshot.

- Header: VEXORA emblem + `VEXORA HOME` wordmark, battery/Android pill, clock/date.
- Search bar, **Home / Apps / Games** tabs, instaled-app count (`4 APPS / 0 GAMES` on the
  lean image).
- Clock card + VEXORA chip, **GAME LIBRARY** card (games installed in the guest; empty until a
  game package is installed).
- Installed apps grid and bottom dock (Settings, Phone, Contacts, Files); tapping launches the
  real Android activity.

---

## Key list and keymapping

| key | bind |
| --- | --- |
| **F1** | toggle the keymap overlay editor (also exits aim mode if active) |
| **F11** | toggle fullscreen |
| **Esc** | exit fullscreen (when in fullscreen) / close settings page |
| **W / A / S / D** | analog d-pad swipe around the WASD d-pad anchor |
| **Right mouse button (hold)** | aim mode: captures the mouse inside the viewport and converts deltas into swipe motion |
| **Left mouse button** | fire tap at the FIRE control while aiming |
| **Space, Shift, R, 1, 2, 3, 4, Tab** | custom tap keys at their overlay coordinates |

Press **F1** (or the rail keyboard button) to open the MSI App Player 5 / BlueStacks 5-style
keymapping editor as a dark graphite floating panel over the dimmed viewport. While the editor
is open the emulator child window is hidden so the overlay takes input.

- **Floating panel:** rounded `#13161D` card with shadow, subtle border, faint grid, soft
  blue/red corner wash, a red top-edge highlight and a 64 px `#171B24` header strip with VEXORA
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
  the emulator view.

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
CMakeLists.txt          Windows x64 build, RC icon resource, static runtime, assets staging
assets/                 vexora.ico, vexora.rc, vexora_logo*.png, vexora_launcher_icon.png, vexora_wallpaper.png, vexora-home.apk
android/vexora-home/    source of the VEXORA Home Android launcher (com.vexora.home)
profiles/default_fps.json   default keymap layout
src/
  main.cpp              wWinMain entry
  main_window.cpp       borderless Win32 window, D3D11 swapchain, F11/Esc fullscreen, APK drop, ImGui loop
  app.h / app.cpp       shared state, actions (APK, screenshot, rotate, shake, fullscreen), frame composition
  sidebar.cpp           top bar, right rail, status bar, log drawer, Settings page
  overlay_ui.cpp        floating keymap editor panel (VEXORA chips, tooltips, drag, wheel, sliders, save)
  ui_theme.h / ui_theme.cpp   dark theme, fonts, vector icon set, buttons, pills
  emulator_host.*       emulator spawning, quick-boot snapshot, window reparenting, boot stages, shutdown
  guest_ui.*            throttled adb bridge: foreground app, guest RAM, media volume, AVD list, launcher install
  touch_injector.*      persistent sendevent multitouch bridge + input fallback
  keymapper.*           Raw Input handler, WASD d-pad, aim mode, tap/fire keys
  adb_bridge.*          async adb job queue + blocking runner
  config.*              config.json + keymap profiles + AVD config.ini patcher
  proc.* / common.*     child process pipes, paths, strings, timing
  json_min.h            header-only JSON DOM
tools/verify_shell.ps1, verify_fullscreen.ps1, verify_input.ps1, verify_settings.ps1, verify_upgrade.ps1
tools/measure_perf.ps1, measure_boot.ps1, bench_graphics.ps1
tools/debloat_guest.ps1, create_quickboot.ps1, build_launcher.ps1
tools/make_dist.ps1     stage dist\ from build-mingw\Vexora.exe + write SHA256SUMS.txt
docs/                   architecture-audit.md, baseline-metrics.md, boot-optimization.md, boot_measurements.*, perf_measurements.csv
.github/workflows/build.yml   Windows CI build + artifact upload
```

## GitHub Actions

`.github/workflows/build.yml` builds on `windows-latest`:

1. checks out the repo and fetches Dear ImGui v1.91.9b into `third_party/imgui` when missing,
2. configures with `cmake -G "Visual Studio 17 2022" -A x64` and builds `Release`,
3. verifies `build\Release\Vexora.exe` and stages `Vexora.exe`, `setup_engine.ps1`, `README.md`,
   `assets\`, `tools\`, `profiles\`, `screenshots\`, `logs\`,
4. uploads the `Vexora-Windows-x64` artifact (`Vexora-Windows-x64.zip`, 30-day retention).

The engine (`engine/`) is not bundled - end users run `setup_engine.ps1` once on their PC.

## Verification scripts

All scripts are Windows PowerShell 5.1+ compatible, accept `-ExePath` (default
`dist\Vexora.exe`, then `build-mingw\Vexora.exe`) and exit `0` only when every assertion
passes. Latest results are recorded in `docs\baseline-metrics.md` (AFTER section).

| script | what it checks |
|---|---|
| `tools\verify_shell.ps1` | launches Vexora, finds the main window + `VexoraViewportHost` + reparented Qt emulator child, asserts geometry/visibility, no stray top-level emulator window, optional adb + screenshot |
| `tools\verify_fullscreen.ps1` | F11 -> borderless rect equals monitor rcMonitor, `WS_CLIPCHILDREN` kept, embedded host/Qt fill the window; Esc -> windowed rect restored; captures screenshots |
| `tools\verify_input.ps1` | `WS_EX_ACCEPTFILES`, Esc no-op while windowed, F11/Esc log lines, SendInput F1 opens/closes the keymap overlay (Qt child hidden then visible) |
| `tools\verify_settings.ps1` | clicks the right-rail gear `(W-26, 380)`, asserts the embedded Qt child is hidden while the settings page is shown, captures `%TEMP%\vexora_settings.png` (non-blank, distinctColors >= 6), clicks the X `(W-34, 30)` (Esc fallback), asserts Qt child visible again, clean WM_CLOSE exit 0 |
| `tools\verify_upgrade.ps1` | end-to-end upgrade check: staged assets, shell window, embedded Qt child, guest `sys.boot_completed=1`, `com.vexora.home` installed + focused (`dumpsys window`), guest screencap via adb, boot stage timings from the log, top-bar fullscreen click, rail rotate click, rail settings -> quickBoot toggle -> **Save changes** flips `config.json` `quickBoot` without restart and is restored, rail keymap overlay open/close, Vexora.exe private memory < 30 MB, clean exit 0; screenshots written to `-ShotDir` (default `screenshots\`) as `upgrade_*.png` |

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_shell.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_upgrade.ps1 `
  -ExePath "C:\path\Vexora.exe" -ShotDir "C:\path\screenshots" -QuickBootWaitSec 45
```

Pinned UI hit points (client pixels; see `docs\baseline-metrics.md` for formulas):

| target | click |
|---|---|
| rail settings gear | `(W - 26, 380)` |
| rail rotate | `(W - 26, 188)` |
| rail keymap | `(W - 26, 332)` |
| top-bar fullscreen | `(W - 157, 23)` |
| settings close X | `(W - 34, 30)` |
| settings Save changes | `(contentX + contentW - 66, H - 48)` |
| settings quickBoot toggle | `(contentX + contentW - 18, contentTop + 415)` |

`contentW = min(720, max(420, W - 160))`, `contentX = (W - contentW) / 2`,
`contentTop = max(40, 0.09 * H)`.

Note: `PrintWindow` of the main window does not capture the reparented Qt child content
(viewport shows blank); shell screenshots for the guest use either a foreground screen
capture or `adb shell screencap -p` pulled to the host.

### Performance measurement

`tools\measure_perf.ps1` measures the frontend in isolation (copies the exe to a temp dir
without an `engine` sibling so no emulator launches):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_perf.ps1 `
  -ExePath build-mingw\Vexora.exe -Standalone -WaitSec 6 -SampleSec 10 `
  -Label after_frontend -ScreenshotPath screenshots\after_ui.png
```

It records startup ms, private/working-set MB, CPU %, exit code and appends a row to
`docs\perf_measurements.csv`. See `docs\baseline-metrics.md` for BEFORE/AFTER tables.

## Packaging `dist\`

`tools\make_dist.ps1` (Windows PowerShell 5.1+) stages the distributable folder from the repo:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_dist.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_dist.ps1 -SkipBuild
```

It copies `build-mingw\Vexora.exe` to `dist\Vexora.exe`, plus `README.md`, `setup_engine.ps1`,
`profiles\`, `assets\` (all files except `vexora.rc`) and `tools\verify_shell.ps1`,
`verify_input.ps1`, `verify_settings.ps1`, `verify_fullscreen.ps1`, `verify_upgrade.ps1`,
creates `dist\logs\` and `dist\screenshots\`, preserves an existing `dist\config.json`, and
writes `dist\SHA256SUMS.txt` with the SHA-256 of every shipped file in `dist\` (excluding
`SHA256SUMS.txt` itself and runtime files under `logs\`). It
prints the `Vexora.exe` hash. Default mode stages the existing build output and errors out if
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
- **Quick boot seems slow / not used:** `quickBoot` must be on and a snapshot matching the
  current RAM/cores/resolution/GPU must exist (`snapshots\quickboot` + `quickboot.sig` in the
  AVD folder). Changing those settings invalidates the snapshot; re-run
  `tools\create_quickboot.ps1` after the change. A slow warm boot can come from adb
  device-registration delay on a heavily loaded host (measured outlier 33-34 s vs typical 3-5 s).
- **APKs that need Google Play Services** will not run on the AOSP image by design (no Play
  services keeps idle RAM low).

## Known limitations

- The VEXORA Home launcher (`com.vexora.home`) is a lean Java app with Home / Apps / Games
  tabs, search, a clock/date card, installed-app grid, game-library card and bottom dock; the
  Game Library shows 0 games until a game package is installed in the guest.
- `PrintWindow` captures of the shell do not include the reparented emulator child; use
  screen capture or `adb screencap` when you need guest pixels (verification scripts account
  for this).
- The keymap overlay hides the guest viewport while open by design; screenshots show the
  shell chrome and status line, not the game.
- Quick-boot requires the `quickboot` snapshot (~898 MiB in the AVD folder); without it the
  emulator cold-boots in ~25-31 s on the reference host.
- CPU % of the idle frontend is low but variable across 10 s samples (0.10-0.62 %); memory and
  startup are stable.
- `assets\vexora-home.apk` is built with a local debug keystore and shipped prebuilt; rebuild
  with `tools\build_launcher.ps1` if you change the launcher source.
