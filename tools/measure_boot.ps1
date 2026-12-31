# measure_boot.ps1 - real wall-clock boot measurement for VEXORA Emulator.
#
# PowerShell 5.1 compatible. Measures real timestamps only - nothing is faked.
#
# Two modes of launching:
#   * direct emulator.exe (default when -ExePath is empty or points at emulator.exe):
#       t0 = emulator.exe launched
#       stages: adb-online -> boot_completed (sys.boot_completed=1)
#               -> launcher_focused (dumpsys window mCurrentFocus)
#       plus guest logcat `boot_progress_*` events.
#   * Vexora.exe (-ExePath <...>\Vexora.exe):
#       t0 = Vexora.exe launched; reads the real
#       "engine: boot stage=<name> elapsedMs=<n>" lines the app logs to
#       <exeDir>\logs\vexora.log plus adb cross-checks (boot_completed / focus).
#
# Examples:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_boot.ps1 -Mode cold -Runs 2
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_boot.ps1 -Mode warm -Snapshot quickboot -Runs 3
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_boot.ps1 -Mode auto -ExePath build-mingw\Vexora.exe
#
# Output: prints a stage/elapsed-ms table and appends JSON + CSV to -OutDir
# (default: <repo>\docs\boot_measurements.json / .csv).

param(
    [ValidateSet('cold', 'warm', 'auto')]
    [string]$Mode = 'auto',
    [string]$ExePath = '',
    [int]$Runs = 1,
    [string]$Snapshot = 'quickboot',
    [string]$AvdName = 'Vexora_VM',
    [int]$LaunchTimeoutSec = 60,
    [int]$BootTimeoutSec = 240,
    [int]$FocusTimeoutSec = 60,
    [int]$SettledFrames = 2,
    [string]$OutDir = '',
    [switch]$KeepRunning,
    [switch]$NoLogcat
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

# Native adb writes progress chatter to stderr; never let that become a terminating error.
function Invoke-AdbRaw {
    param([string[]]$AdbArgs)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & $Adb @AdbArgs 2>$null
        return $out
    } finally {
        $ErrorActionPreference = $prev
    }
}

$RepoRoot = Split-Path -Parent $PSScriptRoot
$EngineDir = Join-Path $RepoRoot 'engine'
$Adb = Join-Path $EngineDir 'platform-tools\adb.exe'
$EmulatorExe = Join-Path $EngineDir 'emulator\emulator.exe'
if ([string]::IsNullOrWhiteSpace($OutDir)) { $OutDir = Join-Path $RepoRoot 'docs' }
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
$JsonPath = Join-Path $OutDir 'boot_measurements.json'
$CsvPath = Join-Path $OutDir 'boot_measurements.csv'

function Get-AvdHome {
    if (-not [string]::IsNullOrWhiteSpace($env:ANDROID_AVD_HOME)) { return $env:ANDROID_AVD_HOME }
    return (Join-Path $env:USERPROFILE '.android\avd')
}

function Get-AvdDir {
    param([string]$Name)
    $ini = Join-Path (Get-AvdHome) ($Name + '.ini')
    if (Test-Path -LiteralPath $ini) {
        $line = Select-String -LiteralPath $ini -Pattern '^\s*path\s*=' | Select-Object -First 1
        if ($line) {
            $p = ($line.Line -replace '^\s*path\s*=\s*', '').Trim()
            if (Test-Path -LiteralPath $p) { return $p }
        }
    }
    return (Join-Path (Get-AvdHome) ($Name + '.avd'))
}

function Test-QuickbootSnapshot {
    param([string]$AvdDir, [string]$Name)
    $dir = Join-Path (Join-Path $AvdDir 'snapshots') $Name
    if (-not (Test-Path -LiteralPath $dir)) { return $false }
    $files = @(Get-ChildItem -LiteralPath $dir -Recurse -Force -File -ErrorAction SilentlyContinue)
    if ($files.Count -eq 0) { return $false }
    # A saved snapshot always carries a snapshot.pb (metadata) next to ram.img.
    $hasMeta = @($files | Where-Object { $_.Name -match '^snapshot\.pb$' }).Count -gt 0
    return $hasMeta
}

function Get-AdbDeviceStates {
    $out = Invoke-AdbRaw @('devices')
    $map = @{}
    foreach ($line in $out) {
        if ($line -match '^(emulator-\d+)\s+(device|offline|unauthorized|bootloader)$') {
            $map[$Matches[1]] = $Matches[2]
        }
    }
    return $map
}

function Stop-EmulatorProcesses {
    param([string]$AdbExe)
    try {
        $prevEap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'; & $AdbExe emu kill 2>$null | Out-Null; $ErrorActionPreference = $prevEap
    } catch { }
    Start-Sleep -Milliseconds 600
    # Kill any qemu/emulator process belonging to this engine install.
    try {
        $prevEap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'; & $AdbExe kill-server 2>$null | Out-Null; $ErrorActionPreference = $prevEap
    } catch { }
    $procs = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(qemu-system-x86_64|emulator)' })
    foreach ($p in $procs) {
        try {
            $path = $p.Path
            if (-not $path -or ($path -like (Join-Path $EngineDir '*'))) {
                Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
            }
        } catch { }
    }
    $deadline = (Get-Date).AddSeconds(8)
    while ((Get-Date) -lt $deadline) {
        $left = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(qemu-system-x86_64|emulator)' })
        if ($left.Count -eq 0) { break }
        Start-Sleep -Milliseconds 250
    }
    Start-Sleep -Milliseconds 300
}

function Start-AdbServer {
    $prevEap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'; & $Adb start-server 2>$null | Out-Null; $ErrorActionPreference = $prevEap
}

function Stop-EmulatorGraceful {
    param([string]$Serial, [System.Diagnostics.Process]$Process, [string]$AdbExe)
    if ($Serial) {
        $prevEap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'; try { & $AdbExe -s $Serial emu kill 2>$null | Out-Null } catch { } finally { $ErrorActionPreference = $prevEap }
    } else {
        try { $prevEap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'; & $AdbExe emu kill 2>$null | Out-Null; $ErrorActionPreference = $prevEap } catch { }
    }
    $deadline = (Get-Date).AddSeconds(12)
    while ((Get-Date) -lt $deadline) {
        if ($Process -and $Process.HasExited) { break }
        if (-not $Process) {
            $st = Get-AdbDeviceStates
            if ($st.Count -eq 0) { break }
        }
        Start-Sleep -Milliseconds 300
    }
    if ($Process -and -not $Process.HasExited) {
        try { $Process.Kill() } catch { }
    }
    $deadline = (Get-Date).AddSeconds(6)
    while ((Get-Date) -lt $deadline) {
        $left = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(qemu-system-x86_64|emulator)' })
        if ($left.Count -eq 0) { break }
        Start-Sleep -Milliseconds 250
    }
    $left = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(qemu-system-x86_64|emulator)' })
    foreach ($p in $left) {
        try { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } catch { }
    }
    Start-Sleep -Milliseconds 400
}

function Get-FocusLine {
    param([string]$Serial)
    $out = Invoke-AdbRaw @('-s', $Serial, 'shell', 'dumpsys', 'window')
    $match = @($out | Select-String -Pattern 'mCurrentFocus' | Select-Object -First 1)
    if ($match.Count -eq 0) { return '' }
    return ([string]$match[0].Line).Trim()
}

function Get-FocusPackage {
    param([string]$FocusLine)
    if ($FocusLine -match '([A-Za-z0-9_.]+)/[A-Za-z0-9_.$]+') { return $Matches[1] }
    return ''
}

function Get-BootProgressEvents {
    param([string]$Serial)
    $events = @()
    try {
        $out = Invoke-AdbRaw @('-s', $Serial, 'logcat', '-b', 'events', '-d', '-v', 'threadtime')
        foreach ($line in $out) {
            if ($line -match 'boot_progress_([a-zA-Z0-9_]+)') {
                $name = $Matches[1]
                $ts = ''
                if ($line -match '^(\d\d-\d\d\s+\d\d:\d\d:\d\d\.\d+)') { $ts = $Matches[1] }
                $val = ''
                if ($line -match ':\s+(-?\d+)\s*$') { $val = $Matches[1] }
                $events += [pscustomobject]@{ event = $name; guestTime = $ts; value = $val; raw = $line.Trim() }
            }
        }
    } catch { }
    return $events
}

function Parse-BootStageLines {
    param([string]$LogPath, [long]$FromOffset)
    $result = [ordered]@{}
    if (-not (Test-Path -LiteralPath $LogPath)) { return $result }
    try {
        $fs = [System.IO.File]::Open($LogPath, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        try {
            if ($FromOffset -gt $fs.Length) { $FromOffset = 0 }
            $fs.Seek($FromOffset, [System.IO.SeekOrigin]::Begin) | Out-Null
            $sr = New-Object System.IO.StreamReader($fs, [System.Text.Encoding]::UTF8)
            $text = $sr.ReadToEnd()
        } finally { $fs.Close() }
    } catch { return $result }
    foreach ($line in ($text -split "`r?`n")) {
        if ($line -match 'engine: boot stage=([a-zA-Z0-9_]+) elapsedMs=(\d+)') {
            $result[$Matches[1]] = [int]$Matches[2]
        }
    }
    return $result
}

function New-RunRecord {
    param([string]$RunMode, [string]$Runner)
    return [ordered]@{
        timestamp           = (Get-Date).ToString('yyyy-MM-dd HH:mm:ss')
        mode                = $RunMode
        runner              = $Runner
        snapshot            = $Snapshot
        avd                 = $AvdName
        success             = $false
        serial              = ''
        hostStagesMs        = [ordered]@{}
        guestBootProgress   = @()
        focusAtLauncher     = ''
        focusPackage        = ''
        emulatorExitCode    = $null
        notes               = ''
    }
}

function Invoke-DirectRun {
    param([string]$RunMode)
    $avdDir = Get-AvdDir -Name $AvdName
    $hasSnap = Test-QuickbootSnapshot -AvdDir $avdDir -Name $Snapshot
    if ($RunMode -eq 'warm' -and -not $hasSnap) {
        Write-Host "[measure] no snapshot '$Snapshot' under $avdDir\snapshots - cannot run warm; skipping"
        $rec = New-RunRecord -RunMode $RunMode -Runner 'emulator.exe'
        $rec.notes = 'snapshot missing'
        return $rec
    }

    Stop-EmulatorProcesses -AdbExe $Adb
    Start-AdbServer
    $before = Get-AdbDeviceStates
    $args = @('-avd', $AvdName, '-gpu', 'angle_indirect', '-no-boot-anim')
    if ($RunMode -eq 'warm') {
        $args += @('-snapshot', $Snapshot, '-no-snapshot-save')
    } else {
        $args += @('-no-snapshot-load', '-no-snapshot-save')
    }
    $args += @('-memory', '1536', '-cores', '2', '-no-metrics', '-netdelay', 'none', '-netspeed', 'full', '-no-window')

    $tag = '{0}_{1}_{2}' -f $RunMode, (Get-Date -Format 'yyyyMMdd_HHmmss'), $PID
    $outLog = Join-Path $env:TEMP ("vexora_measure_{0}.out.log" -f $tag)
    $errLog = Join-Path $env:TEMP ("vexora_measure_{0}.err.log" -f $tag)

    $rec = New-RunRecord -RunMode $RunMode -Runner 'emulator.exe'
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $proc = Start-Process -FilePath $EmulatorExe -ArgumentList $args -PassThru -WindowStyle Hidden -RedirectStandardOutput $outLog -RedirectStandardError $errLog
    $t0 = Get-Date
    $rec['commandLine'] = 'emulator.exe ' + ($args -join ' ')

    # --- adb-online ---------------------------------------------------------
    $serial = ''
    $launchDeadline = $sw.ElapsedMilliseconds + ($LaunchTimeoutSec * 1000)
    while ($sw.ElapsedMilliseconds -lt $launchDeadline) {
        $states = Get-AdbDeviceStates
        foreach ($k in $states.Keys) {
            if (-not $before.ContainsKey($k) -and $states[$k] -eq 'device') { $serial = $k; break }
        }
        if (-not $serial) {
            foreach ($k in $states.Keys) {
                if ($states[$k] -eq 'device') { $serial = $k; break }
            }
        }
        if ($serial) { break }
        if ($proc.HasExited) { break }
        Start-Sleep -Milliseconds 150
    }
    $adbMs = $sw.ElapsedMilliseconds
    if (-not $serial) {
        $rec.hostStagesMs['adb-online'] = $adbMs
        $rec.notes = 'adb device never came online'
        if (-not $proc.HasExited) { Stop-EmulatorGraceful -Serial '' -Process $proc -AdbExe $Adb }
        $rec.emulatorExitCode = if ($proc.HasExited) { $proc.ExitCode } else { $null }
        return $rec
    }
    $rec.serial = $serial
    $rec.hostStagesMs['adb-online'] = $adbMs

    # --- boot_completed -----------------------------------------------------
    $booted = $false
    $bootDeadline = $sw.ElapsedMilliseconds + ($BootTimeoutSec * 1000)
    $bootMs = -1
    while ($sw.ElapsedMilliseconds -lt $bootDeadline) {
        if ($proc.HasExited) { break }
        $val = ''
        try {
            $val = ([string](Invoke-AdbRaw @('-s', $serial, 'shell', 'getprop', 'sys.boot_completed'))).Trim()
        } catch { }
        if ($val -eq '1') { $booted = $true; $bootMs = $sw.ElapsedMilliseconds; break }
        Start-Sleep -Milliseconds 200
    }
    if ($booted) { $rec.hostStagesMs['boot_completed'] = $bootMs }

    # --- launcher focused ---------------------------------------------------
    $launcherFocusMs = -1
    $settledCount = 0
    $lastFocus = ''
    $focusDeadline = $sw.ElapsedMilliseconds + ($FocusTimeoutSec * 1000)
    if ($booted) {
        while ($sw.ElapsedMilliseconds -lt $focusDeadline) {
            if ($proc.HasExited) { break }
            $focus = Get-FocusLine -Serial $serial
            $pkg = Get-FocusPackage -FocusLine $focus
            if ($pkg -and ($focus -notmatch 'CryptKeeper')) {
                # Settled = same non-CryptKeeper package seen in consecutive polls.
                if ($pkg -eq (Get-FocusPackage -FocusLine $lastFocus)) {
                    $settledCount++
                } else {
                    $settledCount = 0
                }
                $lastFocus = $focus
                if ($settledCount -ge $SettledFrames) {
                    $launcherFocusMs = $sw.ElapsedMilliseconds
                    break
                }
            } else {
                $settledCount = 0
                $lastFocus = $focus
            }
            Start-Sleep -Milliseconds 250
        }
    }
    if ($launcherFocusMs -ge 0) {
        $rec.hostStagesMs['launcher_focused'] = $launcherFocusMs
        $rec.focusAtLauncher = $lastFocus
        $rec.focusPackage = Get-FocusPackage -FocusLine $lastFocus
    }

    # --- guest boot_progress events ----------------------------------------
    if ($booted -and -not $NoLogcat) {
        $ev = Get-BootProgressEvents -Serial $serial
        $rec.guestBootProgress = @($ev)
    }

    $rec.success = ($booted -and $launcherFocusMs -ge 0 -and ($rec.focusPackage -notmatch 'CryptKeeper'))
    if ($booted -and $launcherFocusMs -ge 0) {
        $rec.notes = 'boot_completed and launcher focus observed'
    } elseif ($booted) {
        $rec.notes = 'boot_completed=1 but launcher focus not confirmed'
    } elseif ($proc.HasExited) {
        $rec.notes = ("emulator exited early (exit {0}); see {1} / {2}" -f $proc.ExitCode, $errLog, $outLog)
    } else {
        $rec.notes = 'timed out waiting for sys.boot_completed=1'
    }
    $rec['outLog'] = $outLog
    $rec['errLog'] = $errLog

    if ($KeepRunning) {
        $rec.notes += ' (kept running)'
    } else {
        Stop-EmulatorGraceful -Serial $serial -Process $proc -AdbExe $Adb
    }
    if ($proc.HasExited) { $rec.emulatorExitCode = $proc.ExitCode }
    return $rec
}

function Invoke-VexoraRun {
    param([string]$RunMode)
    $exe = [System.IO.Path]::GetFullPath($(if ($ExePath) { $ExePath } else { Join-Path $RepoRoot 'build-mingw\Vexora.exe' }))
    if (-not (Test-Path -LiteralPath $exe)) {
        $rec = New-RunRecord -RunMode $RunMode -Runner 'Vexora.exe'
        $rec.notes = "Vexora.exe not found: $exe"
        return $rec
    }
    $exeDir = Split-Path -Parent $exe
    $logPath = Join-Path $exeDir 'logs\vexora.log'
    New-Item -ItemType Directory -Path (Split-Path -Parent $logPath) -Force | Out-Null
    if (-not (Test-Path -LiteralPath $logPath)) { New-Item -ItemType File -Path $logPath -Force | Out-Null }
    $logOffset = (Get-Item -LiteralPath $logPath).Length

    if (-not $KeepRunning) { Stop-EmulatorProcesses -AdbExe $Adb }
    Start-AdbServer
    $before = Get-AdbDeviceStates
    $rec = New-RunRecord -RunMode $RunMode -Runner 'Vexora.exe'
    $status = ''

    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $proc = Start-Process -FilePath $exe -WorkingDirectory $exeDir -PassThru
    $rec['exePath'] = $exe
    $rec['logPath'] = $logPath

    $stages = [ordered]@{}
    $booted = $false
    $adbMs = -1
    $bootMs = -1
    $launchDeadline = $sw.ElapsedMilliseconds + ($LaunchTimeoutSec * 1000)
    $bootDeadline = $sw.ElapsedMilliseconds + ($BootTimeoutSec * 1000)
    $seenLaunching = $false

    while ($sw.ElapsedMilliseconds -lt $bootDeadline) {
        if ($proc.HasExited) { $status = "Vexora exited early (code $($proc.ExitCode))"; break }
        # Re-scan log lines appended since t0.
        $stages = Parse-BootStageLines -LogPath $logPath -FromOffset $logOffset
        if ($stages.Count -gt 0) { $seenLaunching = $true }
        $fs = $null
        try {
            $fs = [System.IO.File]::Open($logPath, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
            if ($fs.Length -gt $logOffset) {
                $fs.Seek($logOffset, [System.IO.SeekOrigin]::Begin) | Out-Null
                $bytes = New-Object byte[] ($fs.Length - $logOffset)
                $read = $fs.Read($bytes, 0, $bytes.Length)
                $text = [System.Text.Encoding]::UTF8.GetString($bytes, 0, $read)
                if ($text -match 'engine: launching') { $seenLaunching = $true }
            }
        } catch { } finally { if ($fs) { $fs.Close() } }

        if (-not $seenLaunching -and $sw.ElapsedMilliseconds -gt $launchDeadline) {
            $status = 'Vexora never logged an engine launch within LaunchTimeoutSec'
            break
        }
        if ($stages.Contains('boot_completed') -and -not $booted) {
            $booted = $true
            $bootMs = $stages['boot_completed']
            $adbMs = $stages['adb-online']
        }

        if ($booted) {
            # Vexora logs input_ready itself; if the app is an older build,
            # confirm focus via adb as a fallback and stop once input_ready
            # (or 3s after boot_completed) is seen.
            if ($stages.Contains('input_ready')) { break }
            if (($sw.ElapsedMilliseconds -gt ($bootMs + 4000)) -and $stages.Contains('embedded')) {
                break
            }
        }
        Start-Sleep -Milliseconds 200
    }

    $stages = Parse-BootStageLines -LogPath $logPath -FromOffset $logOffset
    foreach ($k in $stages.Keys) { $rec.hostStagesMs[$k] = $stages[$k] }

    # Cross-check with adb if the emulator is up.
    try {
        $states = Get-AdbDeviceStates
        $serial = ''
        foreach ($k in $states.Keys) {
            if ($states[$k] -eq 'device' -and -not $before.ContainsKey($k)) { $serial = $k; break }
        }
        if (-not $serial) {
            foreach ($k in $states.Keys) { if ($states[$k] -eq 'device') { $serial = $k; break } }
        }
        if ($serial) {
            $rec.serial = $serial
            if (-not $NoLogcat) {
                $rec.guestBootProgress = @(Get-BootProgressEvents -Serial $serial)
            }
            $focus = Get-FocusLine -Serial $serial
            $rec.focusAtLauncher = $focus
            $rec.focusPackage = Get-FocusPackage -FocusLine $focus
            if (-not $rec.hostStagesMs.Contains('launcher_focused') -and $stages.Contains('boot_completed')) {
                $rec.hostStagesMs['confirmed_after'] = $sw.ElapsedMilliseconds
            }
        }
    } catch { }

    $hasBoot = $rec.hostStagesMs.Contains('boot_completed')
    $rec.success = ($hasBoot -and ($rec.focusPackage -ne ''))
    if (-not $status) {
        if ($hasBoot) { $status = 'engine boot stage lines observed' } else { $status = 'no boot_completed stage line within timeout' }
    }
    $rec.notes = $status

    if (-not $KeepRunning -and -not $proc.HasExited) {
        # Ask the app to close gracefully (WM_CLOSE), then make sure the emulator tree is gone.
        try { $proc.CloseMainWindow() | Out-Null } catch { }
        $closeDeadline = (Get-Date).AddSeconds(8)
        while (-not $proc.HasExited -and (Get-Date) -lt $closeDeadline) { Start-Sleep -Milliseconds 250 }
        if (-not $proc.HasExited) { try { $proc.Kill() } catch { } }
        Stop-EmulatorProcesses -AdbExe $Adb
    }
    return $rec
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
if (-not (Test-Path -LiteralPath $Adb)) { Write-Host "[measure] adb not found: $Adb"; exit 2 }
$avdDir = Get-AvdDir -Name $AvdName
$isVexora = $false
if (-not [string]::IsNullOrWhiteSpace($ExePath)) {
    $base = [System.IO.Path]::GetFileName($ExePath).ToLowerInvariant()
    if ($base -eq 'vexora.exe') { $isVexora = $true }
    if ($base -eq 'emulator.exe') { $EmulatorExe = [System.IO.Path]::GetFullPath($ExePath) }
}

$records = @()
for ($i = 1; $i -le $Runs; $i++) {
    $runMode = $Mode
    if ($runMode -eq 'auto') {
        $runMode = 'cold'
        if (Test-QuickbootSnapshot -AvdDir $avdDir -Name $Snapshot) {
            $sigPath = Join-Path $avdDir 'quickboot.sig'
            $runMode = 'warm'
        }
    }
    Write-Host ("[measure] run {0}/{1}: mode={2} runner={3} snapshot={4}" -f $i, $Runs, $runMode, $(if ($isVexora) { 'Vexora.exe' } else { 'emulator.exe' }), $Snapshot)
    # -KeepRunning leaves the final run alive; earlier runs in a multi-run pass must
    # still be stopped first or a second emulator launches on the same AVD and can
    # corrupt the quickboot snapshot.
    if ($KeepRunning -and $i -gt 1) {
        Write-Host "[measure] stopping previous kept emulator before run $i"
        Stop-EmulatorProcesses -AdbExe $Adb
    }
    if ($isVexora) {
        $rec = Invoke-VexoraRun -RunMode $runMode
    } else {
        $rec = Invoke-DirectRun -RunMode $runMode
    }
    $rec['run'] = $i
    $records += $rec

    # ----- table print -----
    Write-Host ''
    Write-Host ("  run {0}  mode={1}  success={2}" -f $i, $rec.mode, $rec.success)
    Write-Host ('  {0,-22} {1,10}' -f 'stage', 'elapsed ms')
    Write-Host ('  {0,-22} {1,10}' -f '----------------------', '----------')
    $prev = 0
    foreach ($k in $rec.hostStagesMs.Keys) {
        $v = $rec.hostStagesMs[$k]
        $delta = $v - $prev
        Write-Host ('  {0,-22} {1,10}  (+{2} ms)' -f $k, $v, $delta)
        $prev = $v
    }
    if ($rec.guestBootProgress.Count -gt 0) {
        Write-Host '  guest boot_progress events:'
        $baseVal = $null
        foreach ($e in $rec.guestBootProgress) {
            if ($e.event -eq 'start' -and $e.value -match '^\d+$') { $baseVal = [long]$e.value }
        }
        foreach ($e in $rec.guestBootProgress) {
            $rel = ''
            if ($baseVal -ne $null -and $e.value -match '^\d+$') {
                $rel = ' (+{0} ms from start)' -f ([long]$e.value - $baseVal)
            }
            Write-Host ('    {0,-28} {1}{2}' -f $e.event, $e.guestTime, $rel)
        }
    }
    if ($rec.focusPackage) {
        Write-Host ("  focus: {0}" -f $rec.focusAtLauncher)
    }
    if ($rec.notes) { Write-Host ("  note: {0}" -f $rec.notes) }
    Write-Host ''
}

# ----- JSON / CSV output -----
$existing = @()
if (Test-Path -LiteralPath $JsonPath) {
    try {
        $raw = Get-Content -LiteralPath $JsonPath -Raw -Encoding UTF8
        if ($raw.Trim().Length -gt 0) {
            $parsed = $raw | ConvertFrom-Json
            if ($parsed -is [System.Array]) { $existing = @($parsed) } elseif ($null -ne $parsed) { $existing = @($parsed) }
        }
    } catch { $existing = @() }
}
$all = @($existing) + @($records)
try {
    $json = $all | ConvertTo-Json -Depth 8
    [System.IO.File]::WriteAllText($JsonPath, $json, (New-Object System.Text.UTF8Encoding($false)))
} catch { Write-Host "[measure] JSON write failed: $($_.Exception.Message)" }

$csvRows = @()
foreach ($r in $all) {
    $st = $r.hostStagesMs
    $bootProg = @($r.guestBootProgress)
    $gpStart = ($bootProg | Where-Object { $_.event -eq 'start' } | Select-Object -First 1)
    $gpEnable = ($bootProg | Where-Object { $_.event -eq 'enable_screen' } | Select-Object -First 1)
    $csvRows += [pscustomobject]@{
        timestamp          = $r.timestamp
        mode               = $r.mode
        runner             = $r.runner
        run                = $r.run
        success            = $r.success
        snapshot           = $r.snapshot
        avd                = $r.avd
        spawned_ms         = $st.spawned
        embedded_ms        = $st.embedded
        adb_online_ms      = $st.'adb-online'
        boot_completed_ms  = $st.boot_completed
        input_ready_ms     = $st.input_ready
        launcher_focus_ms  = $st.'launcher_focused'
        focus_package      = $r.focusPackage
        guest_boot_start   = $gpStart.value
        guest_enable_screen = $gpEnable.value
        notes              = $r.notes
    }
}
if ($csvRows.Count -gt 0) {
    $csvRows | Export-Csv -LiteralPath $CsvPath -NoTypeInformation -Encoding UTF8
}
Write-Host "[measure] wrote $JsonPath"
Write-Host "[measure] wrote $CsvPath"

$failed = @($records | Where-Object { -not $_.success }).Count
if ($failed -gt 0) { exit 1 } else { exit 0 }
