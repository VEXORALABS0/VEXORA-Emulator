# VEXORA Emulator — BEFORE Baseline Metrics

Measured: 2026-12-31 (audit task `df52aa9b`, owner Ada). All figures below are observed on this
host; nothing is simulated or estimated. AFTER measurements should be appended in the "AFTER" section
by QA/lead using `tools\measure_perf.ps1` (rows land in `docs\perf_measurements.csv`).

## Host specifications

| Item | Value | Source |
|---|---|---|
| CPU | Intel Core i5-8265U @ 1.60 GHz, 4 cores / 8 logical processors (MaxClockSpeed 1800 MHz) | `Win32_Processor` |
| RAM | 16,612,120 KB (~15.84 GiB) total visible; 5,175,272 KB (~4.94 GiB) free at audit time | `Win32_OperatingSystem` |
| GPU | Intel UHD Graphics 620, driver 31.0.101.2115, 1 GB reported adapter RAM | `Win32_VideoController` |
| OS | Microsoft Windows 11 Pro, version 10.0.26300 | `Win32_OperatingSystem` |
| Virtualization | WHPX installed and usable per upgrade brief; `systeminfo` reports "A hypervisor has been detected" | brief + `systeminfo` |
| Disk (C:) | 191,409,401,856 bytes free (~178.3 GiB); 64,055,164,928 bytes used (~59.7 GiB) | `Get-PSDrive C` |
| Console | 1366x768 working area; VEXORA window client 1286x640 at baseline rect (40,40)-(1326,680) | window capture / verify scripts |

## Baseline executable identity

- Preserved copy: `C:\Users\This PC\AppData\Local\Temp\opencode\vexora_baseline\Vexora_baseline.exe`
- Original build: `C:\Users\This PC\Desktop\VEXORA-Emulator\build-mingw\Vexora.exe`
- Both SHA-256: `116ACA28FB96F315922E62C3067351E8C14F900E209E54606331F80FD4709AA4` (identical; also equal to `vexora_baseline\Vexora_dist.exe`).

## BEFORE table

| Metric | Value | Method / source |
|---|---|---|
| Frontend startup to main window handle | **312 ms** | `tools\measure_perf.ps1` standalone launch, process start → non-zero `MainWindowHandle` |
| Frontend PrivateMemorySize64 | **23.52 MB** (Process.PrivateMemorySize64 / 1 MiB) | same, after 6 s idle + 10 s sample |
| Frontend WorkingSet64 | **50.39 MB** | same |
| Frontend CPU usage | **0.21 %** (delta `TotalProcessorTime` over 10.008 s wall / 8 logical cores * 100) | same, -SampleSec 10 |
| Standalone idle window | 1286x640, title "VEXORA Emulator" | same |
| Exit code on WM_CLOSE | **0** | same |
| BEFORE UI screenshot | `screenshots\before_ui.png`, **68,321 bytes**, 1286x640, SHA-256 `4C45AE3F6869B4A07E7085069595D3C830D5158EC67EB7FB67D0CF35FB6B69FA` | `PrintWindow(main, PW_RENDERFULLCONTENT=2)` inside `measure_perf.ps1`; 691 distinct sampled colors (4 px stride) |
| Cold boot wall clock (launch → Android boot completed) | **63 s** (08:19:49 → 08:20:52) | `build-mingw\logs\vexora.log` lines `[20261231_081949] VEXORA Emulator started` … `[20261231_082052] engine: Android boot completed` |
| Launch → emulator window embedded | **4 s** (08:19:49 → 08:19:53) | same log, `engine: embedded emulator window` |
| adb server ready | 08:19:51 | same log |
| Touch injection ready | 08:20:10 (`input` fallback mode, 21 s after launch) | same log, `touch injection ready: input` |
| Guest boot_progress_start (reported) | 08:20:07 | Kickoff brief guest logcat capture (raw file not persisted; see note) |
| Guest enable_screen (reported) | 08:20:33 | Kickoff brief guest logcat capture (raw file not persisted; see note) |
| Guest events delta (reported timestamps) | 26 s (08:20:07 → 08:20:33) | Arithmetic on stated timestamps; brief text says 35 s — discrepancy flagged for CryptFix |
| AVD boot marker file | `bootcompleted.ini` mtime 08:20:55 | `C:\Users\This PC\.android\avd\Vexora_VM.avd\bootcompleted.ini` |
| Quick-boot snapshot use | None (disabled by launch flags) | `src\emulator_host.cpp` Start args include `-no-snapshot-load -no-snapshot-save`; `snapshots\default_boot\ram.img` 1,610,678,272 bytes exists |

### Standalone measurement method

`tools\measure_perf.ps1 -ExePath 'C:\Users\This PC\AppData\Local\Temp\opencode\vexora_baseline\Vexora_baseline.exe' -Standalone -WaitSec 6 -SampleSec 10 -Label before_frontend -ScreenshotPath 'screenshots\before_ui.png'`:

1. Script copies the exe + `profiles\` + `config.json` to an isolated temp directory
   (`%TEMP%\vexora_perf_<id>\`) with no `engine` folder in its ancestor chain (script aborts if one
   is found), launches the copy with its temp directory as working directory, removes the temp copy
   after exit. No emulator process was started or killed.
2. Waits up to 15 s for `MainWindowHandle`, records startup ms; waits 6 s idle; samples CPU for 10 s
   (`(TotalProcessorTime_end - TotalProcessorTime_start) / wallSeconds / 8 * 100`), records
   `PrivateMemorySize64` and `WorkingSet64`; captures `PrintWindow(PW_RENDERFULLCONTENT)`;
   posts `WM_CLOSE` via `CloseMainWindow`, waits up to 10 s, records `ExitCode`.
3. Appends one row to `docs\perf_measurements.csv` (header created once).

CSV header: `Timestamp,Label,Standalone,ExePath,ExeSha256,StartupMs,PrivateMemoryMB,WorkingSetMB,CpuPct,SampleSeconds,LogicalCores,ExitCode,WindowTitle,WindowWidth,WindowHeight,ScreenshotPath,ScreenshotBytes`.
First row: `2026-12-31 08:49:10,before_frontend,True,…,116ACA…09AA4,312,23.52,50.39,0.21,10.008,8,0,VEXORA Emulator,1286,640,C:\...\screenshots\before_ui.png,68321`.

### Boot facts source detail

- `build-mingw\logs\vexora.log` was read directly and contains the 2026-12-31 08:19:49–08:20:52
  session quoted above. `logs\vexora.log` at repo root does not exist (only `logs\.gitkeep`), so the
  build-tree log is the sole persisted app log for this boot.
- The 2026-12-31 brief cites guest logcat events `boot_progress_start 08:20:07` and
  `enable_screen 08:20:33`. No raw logcat capture from that session is stored in the repo or temp
  (the temp `vx_logcat.txt` is from 2026-12-30 and has no `boot_progress` lines). Those two
  timestamps span 26 s, not the 35 s stated in the brief; record the timestamp pair as reported and
  have CryptFix re-capture `adb logcat -b events -d` during the AFTER cold boot.

## BEFORE -> AFTER targets (from contract, for reference)

- Warm boot (quick-boot snapshot): target < 30 s wall from Vexora launch to launcher visible; measure actual.
- Cold boot: as fast as achievable; re-measure guest boot_progress events, debloat effect, launch flags.
- Frontend: compare labeled rows in `docs\perf_measurements.csv` using the same standalone
  method (startup ms, private/working set MB, CPU %, exit code 0, screenshot bytes).

## AFTER measurements

Measured: 2026-12-31 09:33–09:40 (QA task `50177b7e`). Exe under test:
`build-mingw\Vexora.exe`, **4,476,969 bytes**, SHA-256
`06443952971F5F22F2D3F227B844E51C7ADA562A8BAE3EF79DD3C6662A5CF11A` (MinGW-w64 g++,
`cmake --build build-mingw -j 8`, 0 warnings, RC icon resources linked).

Final rebuild (2027-01-01 13:54, after the keymap overlay draw-list fix in `src\overlay_ui.cpp` /
`src\app.cpp`): same 4,476,969 bytes, SHA-256
`C2304CFF156750CE88899D16B5D1CF404D89F14C8E816BB89D4F768398AFAFE1`. The QA verification
scripts below ran against the 09:33 build; the final rebuild was re-verified with the standalone
perf run (`after_frontend_final`), the F1 overlay screen capture (`screenshots\after_keymap_overlay.png`),
and the fullscreen/shell source paths untouched by the overlay fix.

### Frontend (same standalone method as BEFORE)

Row in `docs\perf_measurements.csv`: `2026-12-31 09:35:50,after_frontend,True,…`.

Final-exe row in `docs\perf_measurements.csv`: `2027-01-01 13:56:20,after_frontend_final,…`
— startup **285 ms**, private **16.0 MB**, working set **10.55 MB**, CPU **0.80 %** (same 10 s
method, exit 0, screenshot `screenshots\after_ui_final.png` 39,219 B SHA-256 `4078B975…AD15`).

| Metric | BEFORE | AFTER | Delta / note |
|---|---|---|---|
| Startup to main window | 312 ms | **237 ms** (QA build) / **285 ms** (final build) | −75 / −27 ms |
| PrivateMemorySize64 | 23.52 MB | **15.8 MB** / **16.0 MB** | −7.72 / −7.52 MB |
| WorkingSet64 | 50.39 MB | **3.84 MB** / **10.55 MB** | −46.55 / −39.84 MB (idle sample; standalone, no engine) |
| CPU usage (10.016 s sample, 8 logical cores) | 0.21 % | **0.62 %** / **0.80 %** | single 10 s samples; earlier trial run measured 0.10 % |
| Exit code on WM_CLOSE | 0 | **0** | clean |
| Window | 1286x640 | 1286x640 | unchanged |
| Screenshot | `screenshots\before_ui.png`, 68,321 B | `screenshots\after_ui.png`, 70,882 B; `after_ui_final.png`, 39,219 B | SHA-256 `C3C45270…0A22` / `4078B975…AD15` |

Embedded measurement (from `verify_upgrade.ps1` while the engine/Avd was running):
Vexora.exe private **17.1 MB**, working set **9.9 MB** — under the 30 MB private budget.

### Boot (integration, embedded path)

From the `verify_upgrade.ps1` session (warm quick-boot snapshot `quickboot`, Vexora.exe
launching `engine\emulator\emulator.exe`):

| Logged stage | elapsedMs |
|---|---:|
| `spawned` | 0 |
| `embedded` | 1,515 |
| `adb-online` | 4,312 |
| `boot_completed` | 4,390 |
| `input_ready` | 5,484 |
| launch → last stage wall | ~6,300 ms |

Guest `com.vexora.home` focused (`dumpsys window mCurrentFocus`), sys.boot_completed=1
within 45 s wait window. Cold/warm distributions, snapshot details and outliers
(2 runs at 33.4–33.7 s from adb registration delay) are owned by CryptFix and recorded in
`docs\boot-optimization.md` / `docs\boot_measurements.csv` (cold boot ~24.9–27.4 s to
`boot_completed`, 28.7–30.6 s to launcher vs BEFORE 63 s wall; warm typical 3.1–5.0 s).

### AFTER verification run (all against new exe)

| Script | Exit | PASS | FAIL | Notes |
|---|---:|---:|---:|---|
| `tools\verify_shell.ps1` | 0 | 18 | 0 | 1 WARN: early `adb devices` poll before guest came online; embedding/host checks all PASS |
| `tools\verify_fullscreen.ps1` | 0 | 30 | 0 | F11 borderless rect == monitor, WS_CLIPCHILDREN kept, Qt child fills 1366x768, Esc restores |
| `tools\verify_input.ps1` | 0 | 16 | 0 | SendInput F1 opens/closes keymap overlay (Qt hidden → visible), F11/Esc, WS_EX_ACCEPTFILES |
| `tools\verify_settings.ps1` | 0 | 16 | 0 | Rail gear (1260,380) opens settings (Qt hidden), screenshot distinct=105, X (1252,30) closes |
| `tools\verify_upgrade.ps1` | 0 | 22 | 0 | assets staged (7 files incl. vexora-home.apk), launcher installed+focused, guest screencap, top bar fullscreen, rail rotate, settings quickBoot toggle→Save→config.json flips True→False without restart, quickBoot restored, rail keymap overlay open/close, memory 17.1 MB, exit 0 |

### Pinned UI hit points (client pixels, 1286x640 window)

Derived from `src\sidebar.cpp` / `src\app.cpp` layout (topBarH=46, sideBarW=52,
rail buttons 44x44 at x=W-52, button x-offset +4):

| Target | Formula | At 1286x640 |
|---|---|---|
| Rail settings gear | (W − 26, 380) | (1260, 380) |
| Rail rotate | (W − 26, 188) | (1260, 188) |
| Rail keymap | (W − 26, 332) | (1260, 332) |
| Top-bar fullscreen | (W − 157, 23) | (1129, 23) |
| Settings close X | (W − 34, 30) | (1252, 30) |
| Settings quickBoot toggle | (contentX + contentW − 18, contentTop + 415) with contentW=min(720,max(420,W−160)), contentX=(W−contentW)/2, contentTop=max(40,0.09 H) | (985, 473) |
| Settings Save changes | (contentX + contentW − 66, H − 48) | (937, 592) |

### AFTER screenshots

| File | Size | Dimensions | SHA-256 |
|---|---:|---|---|
| `screenshots\after_home.png` | 691,118 B | 1280x720 | `1D2B02549227AE5990407C0483327CED4C7D95C8C1EB5203D51CEA525555D43B` |
| `screenshots\after_shell.png` | 426,474 B | 1286x640 | `0C33431015FFFD5A3AF14D4E9C21A638ADC44753880E74FC79F05ADA016974E4` |
| `screenshots\after_keymap_overlay.png` | 124,444 B | 1286x640 | `0B626797AA94B8FCFEA1CCDFE844B907BE2249C2F89B7E0D0BEF5FD9021E3A54` |
| `screenshots\after_settings.png` | 52,081 B | 1286x640 | `9AD0A91E06B006E4FC92A1BF6B1B7E1C67F11BB79136B2CF39031BC30DABE628` |
| `screenshots\after_fullscreen.png` | 675,902 B | 1366x768 | `7FB944A6AFC543D3297FBE4E85BBFE6826E08BD6FAF81D79E99315A14F575AB1` |
| `screenshots\after_ui.png` | 70,882 B | 1286x640 | `C3C452701B7932EAFE5F3BE7D59833948AF4A9B85C442465EE58B3DBE3708A22` |
| `screenshots\upgrade_guest_home.png` | 19,957 B | adb screencap | (verify_upgrade adb pull) |

Capture method note: `PrintWindow` of the host does not include the reparented Qt child
(viewport renders blank/black in that capture), so `after_shell.png` was taken from the
screen after bringing the Vexora window to the foreground; `after_home.png` is a raw guest
`adb shell screencap -p` capture; `after_settings.png`/`upgrade_04_settings.png` are
`PrintWindow(PW_RENDERFULLCONTENT)` since the settings page is pure frontend chrome;
`after_keymap_overlay.png` was cropped from a live desktop capture with the keymap editor open
(F1) on the final exe — the editor renders into the `##root` draw list because a separate
`ImGui::Begin("##keymap_editor")` window is ordered before `##root` in ImGui 1.91.9b and was
covered by the root background (previously blank viewport).

### Known limitations (AFTER)

- Warm boot has a measured adb-registration outlier (33.4–33.7 s in 2 of 6 runs under
  host load); typical warm runs are 3.1–5.0 s.
- The keymap overlay dims/hides the embedded guest by design and draws the editor panel
  (mouse sensitivity + d-pad radius sliders, Reset, Save profile, d-pad / aim zone / fire /
  tap key controls, hint strip) over the viewport; verified visible on the final exe in
  `screenshots\after_keymap_overlay.png`.
- `verify_shell.ps1` emits a non-fatal WARN when `adb devices` is polled before the guest
  finishes registering; it does not affect the exit code.
- `after_frontend` CPU (0.62 %) and `after_frontend_final` (0.80 %) are single 10 s samples
  that vary run to run (earlier trial 0.10 %); memory and startup are stable.
- VEXORA Home shows 0 games in the Game Library because no game package is installed in
  the lean AOSP image.
