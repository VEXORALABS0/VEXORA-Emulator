# VEXORA Android boot optimization

Measured on the real AVD (`Vexora_VM`) with the shipped engine. All numbers below are
wall-clock measurements from `tools\measure_boot.ps1` / `adb`; nothing is estimated.

## Environment

| Item | Value |
|---|---|
| Host | Intel i5-8265U, 16 GB RAM, Windows 11, WHPX acceleration |
| Emulator | `engine\emulator\emulator.exe` 37.3.10 (`qemu-system-x86_64-headless` for measurements) |
| System image | `system-images;android-28;default;x86_64` (AOSP, API 28) |
| AVD | `Vexora_VM` — 1280x720 @ 320 dpi, 1536 MB RAM, 2 cores, `angle_indirect`, data partition 6 GB |
| Measurement launch flags (cold) | `-avd Vexora_VM -gpu angle_indirect -no-boot-anim -no-snapshot-load -no-snapshot-save -memory 1536 -cores 2 -no-metrics -netdelay none -netspeed full -no-window` |
| Measurement launch flags (warm) | `-avd Vexora_VM -gpu angle_indirect -no-boot-anim -snapshot quickboot -no-snapshot-save -memory 1536 -cores 2 -no-metrics -netdelay none -netspeed full -no-window` |

"launcher_focused" is the first `dumpsys window mCurrentFocus` line with a real window
(`Window{...}`, never CryptKeeper) observed twice in a row by the measuring script.

## Before / after

### Cold boot — baseline (before debloat, `com.android.launcher3` home)

Run recorded in `docs\boot_measurements.json` (first run, host page cache cold):

| Stage | elapsed ms |
|---|---:|
| adb-online | 14,587 |
| boot_completed (`sys.boot_completed=1`) | 37,929 |
| launcher_focused | 45,275 |

An exploratory second cold run with the host file cache already warm measured
8,423 / 20,109 / 24,946 ms — host page-cache state moves cold boot by ~15-20 s, so
compare cold numbers only across runs with the same cache condition.

### Cold boot — after debloat + animation scales + VEXORA Home (still `-no-snapshot-load -no-snapshot-save`)

Two measured runs (`tools\measure_boot.ps1 -Mode cold -Runs 2`):

| Stage | Run 1 (ms) | Run 2 (ms) |
|---|---:|---:|
| adb-online | 9,078 | 12,161 |
| boot_completed | 24,964 | 27,375 |
| launcher_focused (`com.vexora.home`) | 28,702 | 30,644 |
| guest `boot_progress start` → `enable_screen` | 9,597 | 10,835 |

Guest boot progress (run 1, relative to `boot_progress start`):
`pms_ready` +5,793 ms, `ams_ready` +7,582 ms, `enable_screen` +9,597 ms.
Debloat removes 39 non-essential packages (87 enabled → 48 before installing VEXORA
Home, 49 after); the visible cold-boot gain is modest (package scan / receiver load),
the large win comes from the snapshot path below.

### Warm boot — quick-boot snapshot `quickboot` (final snapshot: debloated + VEXORA Home)

All warm runs on the final snapshot (`tools\measure_boot.ps1 -Mode warm -Snapshot quickboot`)
are listed here, including the slow outliers — no runs are dropped from the recorded set:

| Recorded | adb-online (ms) | boot_completed (ms) | launcher_focused (ms) | Notes |
|---|---:|---:|---:|---|
| 09:17:04 | 3,425 | 3,644 | 4,992 | fast |
| 09:21:44 | 3,795 | 4,041 | 5,012 | fast |
| 09:22:00 | 32,686 | 32,793 | 33,650 | adb registration delay (see below) |
| 09:23:15 | 32,571 | 32,634 | 33,367 | adb registration delay (see below) |
| 09:23:59 | 2,111 | 2,178 | 3,051 | fast |

All successful runs report `mCurrentFocus=Window{... com.vexora.home/com.vexora.home.MainActivity}`.
Distribution of the recorded runs: 3 runs at **3.1–5.0 s** to VEXORA Home focused (median 5.0 s),
2 runs at **33.4–33.7 s**. That is about 9–15x faster than the 45.3 s baseline cold boot on typical
runs, comfortably under the 30 s target; the slow outliers still beat baseline cold. A separate
integration verification pass (`tools\verify_upgrade.ps1`, 09:33 build) measured launcher focus at
3.1 s (`boot_completed` 2,307 ms; embedded host stages in `docs\baseline-metrics.md`); its raw
stage values were not appended to the CSV, so they are quoted only as a cross-check.

Two other warm records in `docs\boot_measurements.json` are not fresh launches and are
flagged there:
- `09:17:14` (2,890/3,023/3,873 ms, note "kept running; invalid") came from a buggy
  `-KeepRunning -Runs 2` invocation: run 1's emulator was still alive, so run 2 measured
  the already-running device and launched a second emulator on the same AVD (which later
  corrupted the snapshot; rebuilt afterwards, and `measure_boot.ps1` now stops the
  previous emulator before run 2).
- `09:19:05` / `09:19:14` (`success=false`, `adb-online` 2,733/3,319 ms, "adb device never
  came online") were launches against that corrupted snapshot before the rebuild; the
  emulator exited instead of booting.

**Slow-run cause (09:22:00 and 09:23:15).** The emulator logs show
`Successfully loaded snapshot 'quickboot' using 2328 ms` and `1555 ms` — the same load
time as fast runs (1.4–2.4 s). Once `adb devices` finally showed the device, the guest
was already up: `sys.boot_completed=1` followed 107 ms / 63 ms later and the launcher
focus 0.9 s / 0.7 s after that, the same post-registration deltas as fast runs. So the
guest resumed on time; the ~30 s was lost in adb device registration/visibility, not in
snapshot loading or Android boot. What was happening on the host: the measurement
harness stops the previous emulator, runs `adb kill-server` and restarts the adb server
before every run (a restart/registration race under load), and the 09:22:00 run
overlapped another worker compiling/running `%TEMP%\opencode\gu_ec121747\test_guest.exe`
(09:22:14–09:22:56). No second emulator process and no stale AVD lock were present
after the runs, and the 09:23:15 slow run had no identified concurrent workspace/temp
activity captured — its exact host contention was not recorded. Treat 33–34 s as an
adb-registration worst case on a loaded host, not as boot time.

An earlier snapshot (same layout, previous launcher build) measured 7.1 / 5.9 / 4.7 s
across three runs (09:06:08–09:06:46).

### Snapshot details

| Item | Value |
|---|---|
| Snapshot name | `quickboot` |
| Location | `%USERPROFILE%\.android\avd\Vexora_VM.avd\snapshots\quickboot` |
| Files | `ram.bin` 936,907,600 B, `textures.bin` 4,372,593 B, `screenshot.png` 135,017 B, `snapshot.pb` 1,239 B, `hardware.ini` 4,447 B |
| Total size | 941,420,896 B (~897.8 MiB) |
| Save time | `adb -s emulator-5554 emu avd snapshot save quickboot` → exit 0, output `OK`; 2.0–6.4 s measured on this build (11.1 s on the very first cold save) |
| Config signature | `avd=Vexora_VM;ram=1536;cores=2;res=1280x720;gpu=angle_indirect` in `Vexora_VM.avd\quickboot.sig` |
| Launcher marker | SHA-256 of the installed `assets\vexora-home.apk` (`a7234a83d23ca43e65dcd21658038d398c72a317ae593a556e2cdc889778f5e8`) in `Vexora_VM.avd\quickboot.apk` |

Working flags (verified empirically):
- Warm load: `-snapshot quickboot -no-snapshot-save` (without `-no-snapshot-load`).
  `-no-snapshot-save` suppresses the emulator's own save on exit; an explicit
  `adb emu avd snapshot save quickboot` still works afterwards.
- Cold: `-no-snapshot-load -no-snapshot-save`.

### What was changed in the guest

`tools\debloat_guest.ps1` (idempotent; can be re-run at any time):
- `pm disable-user --user 0` for 39 non-essential AOSP packages (browser, calendar,
  deskclock, email, music, gallery, prints, wallpaper pickers, partner setup,
  telemetry/proxy handlers, etc.); launcher3 fallback, LatinIME, WebView, providers,
  media/downloads, SystemUI, Settings, package installer, input/storage services stay
  enabled.
- `window_animation_scale = transition_animation_scale = animator_duration_scale = 0.5`.
- `verifier_verify_adb_installs = 0`.
- `assets\vexora-home.apk` installed (`adb install -r`), default home set to
  `com.vexora.home/.MainActivity` (`cmd package set-home-activity`), `KEYCODE_HOME`
  pressed so the snapshot captures VEXORA Home focused.

Persisted state was verified after warm boot from the final snapshot: 39 packages
disabled, animation scales 0.5, verifier 0, `com.vexora.home` installed (versionName
1.0.0) and focused.
The store APK and debloat also survive a plain cold boot of the same AVD.

Idle RAM (guest `dumpsys meminfo` / `/proc/meminfo`): baseline pre-debloat Used RAM
613,932 K, post-debloat `MemAvailable` ≈ 1.15 GB; the locked snapshot is what makes
warm start fast, debloat's RAM effect is within run-to-run variance.

## EmulatorHost integration (`src\emulator_host.h/.cpp`)

- `Start(cfg, err)`:
  - `cfg.quickBoot` + valid snapshot (`snapshots\quickboot\snapshot.pb` exists and
    `quickboot.sig` equals the current signature) → launch with
    `-snapshot quickboot -no-snapshot-save`.
  - Otherwise (`quickBoot` off, snapshot missing, or signature mismatch) → cold
    `-no-snapshot-load -no-snapshot-save`. A mismatching signature deletes the stale
    snapshot first and logs `engine: quickboot snapshot invalidated (config signature changed)`.
  - Signature covers `avdName`, `ramMb`, `cores`, `width`x`height`, `gpuMode` — any
    change invalidates the snapshot so incompatible RAM/CPU/screen/GPU state is never
    loaded silently.
- Real stage logs from `Start()` (all in `logs\vexora.log`):
  `engine: boot stage=spawned|embedded|adb-online|boot_completed|input_ready elapsedMs=<n>`.
  adb polling runs on the `AdbBridge` worker every 400 ms (<= 500 ms), starts in
  `Launching` (not after embedding), first `adb get-state == device` records
  `adb-online`, then `getprop sys.boot_completed` records `boot_completed`.
  After boot, `adb shell input keyevent 0` (no-op keycode 0, ~1.2 s) confirms the
  guest input service is answering injection and records `input_ready`.
- Async auto-save after a cold boot (no valid snapshot at start): once boot completes
  the background adb worker runs `emu avd snapshot save quickboot` (bounded 25 s) and
  writes `quickboot.sig`; UI thread is never blocked.
- Warm load failure / watchdog: if a snapshot-launched emulator exits before opening
  its window or does not reach `boot_completed` within 45 s, the host logs
  `engine: quickboot load failed (...); falling back to cold boot`, removes the bad
  snapshot, kills the process tree, and relaunches cold with the same config.
- `Stop()`: when `cfg.quickBoot` and the host reached `State::Running` (fully booted),
  it first runs `emu avd snapshot save quickboot` synchronously (bounded 25 s), writes
  the signature, then performs the existing process-tree kill. A never-fully-booted
  emulator is never snapshotted. If an async save is in flight, `Stop()` waits for it
  (bounded) and invalidates the snapshot if the save timed out mid-write.
- Public API: `bool SaveQuickbootSnapshot();` (synchronous, bounded, writes signature on
  success) and `bool HasQuickbootSnapshot() const;` (snapshot.pb present + signature
  matches current config).

## setup_engine.ps1 flow

Preserved: `-SkipSdk`, `-SkipImGui`, `-FactoryReset`, first-boot data-partition/encryption
warmup (step 3b), vendor `forceencrypt` strip (step 2), AVD config patching (step 3),
Dear ImGui download (step 4).

Added step 3c (after warmup, before ImGui): compares the desired signature
`avd=Vexora_VM;ram=1536;cores=2;res=1280x720;gpu=angle_indirect` with
`Vexora_VM.avd\quickboot.sig`, checks `snapshots\quickboot\snapshot.pb`, and checks
`quickboot.apk` against the SHA-256 of `assets\vexora-home.apk` (when present).
If the snapshot is missing, the signature changed, the APK changed, or `-FactoryReset`
was passed, it invokes `tools\create_quickboot.ps1` which performs the full idempotent
sequence: cold boot → `debloat_guest.ps1` → install `assets\vexora-home.apk` → set
`com.vexora.home/.MainActivity` as default home → `KEYCODE_HOME` → save snapshot
`quickboot` → stop emulator. If everything is current, the step is a no-op. The setup
summary now lists `quickboot snap` and `quickboot sig` status.

## Commands

```powershell
# Create / refresh the final quickboot snapshot (cold boot, debloat, launcher, save, stop)
powershell -NoProfile -ExecutionPolicy Bypass -File tools\create_quickboot.ps1

# Idempotent guest debloat + animation scales + verifier (emulator must be running)
powershell -NoProfile -ExecutionPolicy Bypass -File tools\debloat_guest.ps1 -Serial emulator-5554

# Measure real boot stages: cold vs warm snapshot, writes docs\boot_measurements.json/.csv
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_boot.ps1 -Mode cold -Runs 2
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_boot.ps1 -Mode warm -Snapshot quickboot -Runs 3
powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_boot.ps1 -Mode auto -ExePath build-mingw\Vexora.exe

# Full engine setup (refreshes quickboot snapshot when config or launcher APK changed)
powershell -NoProfile -ExecutionPolicy Bypass -File setup_engine.ps1
```

`tools\measure_boot.ps1` has two runners: direct `emulator.exe` (default) and
`Vexora.exe` (`-ExePath ...\Vexora.exe`), which reads the app's
`engine: boot stage=... elapsedMs=...` lines plus adb cross-checks. `-Mode auto` picks
warm when a valid quickboot snapshot exists, cold otherwise. Output table is printed
per run; records are appended to `docs\boot_measurements.json` and
`docs\boot_measurements.csv`.

## Causes found

- The old launch flags (`-no-snapshot-load -no-snapshot-save`) discarded Android state
  and forced a full ~25-45 s guest boot every launch; the guest is a plain AOSP API 28
  image with 39 unneeded packages and default 1.0x animations, and its package manager
  scan (`pms_ready` ~5.8-7.0 s) plus launcher start dominate guest time.
- `adb-online` itself takes 9-12 s cold because adbd only appears after QEMU/guest init;
  with a `quickboot` snapshot the entire guest RAM is restored and `sys.boot_completed`
  is already 1 within ~0.2 s of the device registering, so warm boot is dominated by
  loading the 936 MB `ram.bin` and QEMU startup (~3.5-5.6 s to adb-online).
- Warm snapshot boot resumed to `com.vexora.home` directly because the snapshot was
  saved after installing the launcher, setting it as default home, and pressing HOME.
- No-snapshot flags still leave a `snapshots\default_boot\ram.img` (~1.6 GB) stub without
  a valid saved state; it is not a usable snapshot and is not loaded by `Vexora.exe`.
  `create_quickboot.ps1` removes `default_boot` after saving (when no emulator holds it).

## Limitations / caveats

- A quickboot snapshot restores RAM and userdata as of save time. Files/apps written
  after the last save are lost on the next warm boot unless the snapshot is re-saved
  (`Stop()` does this when the guest booted, and `SaveQuickbootSnapshot()` is exposed
  for explicit saves). A hard kill or a failed/timed-out save keeps the previous
  snapshot or invalidates it if the write was torn.
- Snapshot save on `Stop()` blocks the stop path up to 25 s in the worst case (typical
  measured 2-6 s); it only runs when the engine fully booted (`State::Running`).
- Snapshot validity is build/config dependent: changing avdName / RAM / cores /
  resolution / GPU mode invalidates and rebuilds it; emulator version changes,
  Windows/WHPX updates, or moving the AVD between machines may also make old snapshots
  unusable — the 45 s watchdog catches those and falls back to cold boot.
- Measurements were direct headless launches; the Vexora window embedding adds window
  discovery/SetParent time on top (not measured here with the new build; the stage log
  `embedded` captures it at runtime). `input_ready` adds one `input keyevent 0` probe
  (~1.2 s) after `boot_completed`; `measure_boot.ps1` Vexora mode was written against
  the old binary, so the new per-stage logging needs a QA rebuild before Vexora-mode
  numbers exist.
- Cold boot timings vary with host page cache and load (observed 20-45 s to launcher);
  warm snapshot timings depend on disk read speed for ~936 MB `ram.bin`.
- Debloat is tuned for AOSP API 28 default image; it disables ~39 packages that
  telephony/BT-centric tests might want (they can be re-enabled with
  `pm enable --user 0 <pkg>` and the snapshot refreshed).
- Never launch a second emulator on the same AVD while one is running (without
  `-read-only`): two emulators loading the same snapshot concurrently can corrupt
  `snapshots\quickboot` (observed once during measurement; the snapshot was rebuilt).
  `measure_boot.ps1` now stops the previous emulator between runs when
  `-KeepRunning` is combined with `-Runs` > 1; with `-KeepRunning` use `-Runs 1` for
  state inspection.
- Snapshot load time shown in the emulator log is 1.4-2.4 s, but `adb` device
  registration can stall tens of seconds under host load / adb-server restart (two of
  six measured warm runs had 32-33 s `adb-online`; full distribution and evidence are
  in the warm-boot section above).
- `tools\measure_boot.ps1` writes JSON/CSV atomically (temp file, parse/count/field
  validation, then replace) and flattens records on load so rows can never be written
  as `System.Object[]` cells. `docs\boot_measurements.json`/`.csv` hold all 14 records,
  including the two failed and two host-busy runs above.
- Verified live: `measure_boot.ps1` cold/warm, `debloat_guest.ps1`,
  `create_quickboot.ps1`, final warm boot + persisted-state check (39 disabled, anim
  0.5, verifier 0, `com.vexora.home` focused), `emulator_host.cpp` syntax check
  (`g++ -fsyntax-only`), and `setup_engine.ps1 -SkipSdk -SkipImGui` (skip path +
  summary). The full `setup_engine.ps1` path (avdmanager recreate + warmup + step 3c
  refresh) was not executed end-to-end in this pass because other workers' emulators
  were live on the same AVD; step 3c's underlying `create_quickboot.ps1` and its
  signature/APK-hash checks are implemented against the current AVD files.
