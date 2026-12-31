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

(to be appended by QA/lead; add rows to `docs\perf_measurements.csv` with `-Label after_frontend` etc.)
