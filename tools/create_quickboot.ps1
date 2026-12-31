# create_quickboot.ps1 - build/refresh the Vexora_VM quick-boot snapshot.
#
# PowerShell 5.1 compatible. Flow (idempotent):
#   1) stop any running emulator
#   2) cold-boot the AVD headless-free (windowed, same flags the app uses minus -no-window
#      unless -NoWindow) and wait for sys.boot_completed=1 + non-CryptKeeper focus
#   3) tools\debloat_guest.ps1 (disable non-essential packages, animation scales 0.5,
#      verifier_verify_adb_installs=0)
#   4) install assets\vexora-home.apk when present, set com.vexora.home as default home,
#      press HOME and wait for the VEXORA launcher window to focus
#   5) `adb emu avd snapshot save quickboot` (bounded), verify snapshot.pb exists
#   6) write the config signature file the app checks (quickboot.sig) and an APK hash
#      marker (quickboot.apk) so setup can decide when to refresh
#   7) stop the emulator
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\create_quickboot.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\create_quickboot.ps1 -NoWindow
# Options: -AvdName, -Snapshot, -ApkPath, -RamMb, -Cores, -Width, -Height, -Gpu, -NoWindow,
#          -SkipLauncher, -SkipDebloat, -BootTimeoutSec

param(
    [string]$AvdName = 'Vexora_VM',
    [string]$Snapshot = 'quickboot',
    [string]$ApkPath = '',
    [int]$RamMb = 1536,
    [int]$Cores = 2,
    [int]$Width = 1280,
    [int]$Height = 720,
    [string]$Gpu = 'angle_indirect',
    [int]$BootTimeoutSec = 200,
    [switch]$NoWindow,
    [switch]$SkipLauncher,
    [switch]$SkipDebloat
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$EngineDir = Join-Path $RepoRoot 'engine'
$Adb = Join-Path $EngineDir 'platform-tools\adb.exe'
$EmulatorExe = Join-Path $EngineDir 'emulator\emulator.exe'
$Serial = 'emulator-5554'
if ([string]::IsNullOrWhiteSpace($ApkPath)) { $ApkPath = Join-Path $RepoRoot 'assets\vexora-home.apk' }

if (-not (Test-Path -LiteralPath $Adb)) { throw "adb not found: $Adb" }
if (-not (Test-Path -LiteralPath $EmulatorExe)) { throw "emulator.exe not found: $EmulatorExe" }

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

function Invoke-AdbCmd {
    param([string[]]$CmdArgs, [int]$TimeoutSec = 30)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & $Adb -s $Serial @CmdArgs 2>&1
        $code = $LASTEXITCODE
        return [pscustomobject]@{ Code = $code; Out = @($out) }
    } finally {
        $ErrorActionPreference = $prev
    }
}

function Stop-EmulatorTree {
    param([System.Diagnostics.Process]$Proc)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { & $Adb emu kill 2>$null | Out-Null } catch { }
    $ErrorActionPreference = $prev
    $deadline = (Get-Date).AddSeconds(10)
    while ((Get-Date) -lt $deadline) {
        if ($Proc -and $Proc.HasExited) { break }
        if (-not $Proc) {
            $devs = @(& $Adb devices 2>$null | Select-String -Pattern '^emulator-\d+\s+device')
            if ($devs.Count -eq 0) { break }
        }
        Start-Sleep -Milliseconds 300
    }
    if ($Proc -and -not $Proc.HasExited) {
        try { $Proc.Kill() } catch { }
    }
    # Kill any leftover qemu / emulator child from this engine install.
    $left = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match '^(qemu-system-x86_64|emulator)' })
    foreach ($p in $left) {
        try {
            $path = $p.Path
            if (-not $path -or $path.StartsWith($EngineDir, [System.StringComparison]::OrdinalIgnoreCase)) {
                Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
            }
        } catch { }
    }
    Start-Sleep -Milliseconds 500
}

function Get-FocusLine {
    $r = Invoke-AdbCmd -CmdArgs @('shell', 'dumpsys', 'window')
    $m = @($r.Out | Select-String -Pattern 'mCurrentFocus' | Select-Object -First 1)
    if ($m.Count -gt 0) { return ([string]$m[0].Line).Trim() }
    return ''
}

$avdDir = Get-AvdDir -Name $AvdName
$snapDir = Join-Path (Join-Path $avdDir 'snapshots') $Snapshot
$sigPath = Join-Path $avdDir 'quickboot.sig'
$apkMarkerPath = Join-Path $avdDir 'quickboot.apk'
$sigValue = ('avd={0};ram={1};cores={2};res={3}x{4};gpu={5}' -f $AvdName, $RamMb, $Cores, $Width, $Height, $Gpu)
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

if (-not (Test-Path -LiteralPath $avdDir)) { throw "AVD directory not found: $avdDir" }

Write-Host "[quickboot] avd=$AvdName dir=$avdDir snapshot=$Snapshot"
Write-Host "[quickboot] signature=$sigValue"

# 1) Stop any running emulator so the snapshot is saved from a clean launch.
Stop-EmulatorTree -Proc $null

# 2) Cold-boot the AVD.
$emuArgs = @('-avd', $AvdName, '-gpu', $Gpu, '-no-boot-anim', '-no-snapshot-load', '-no-snapshot-save',
             '-memory', "$RamMb", '-cores', "$Cores", '-no-metrics', '-netdelay', 'none', '-netspeed', 'full')
if ($NoWindow) { $emuArgs += '-no-window' }
$outLog = Join-Path $env:TEMP 'vexora_quickboot_emulator.out.log'
$errLog = Join-Path $env:TEMP 'vexora_quickboot_emulator.err.log'
Write-Host ('[quickboot] launching: emulator.exe ' + ($emuArgs -join ' '))
$swBoot = [System.Diagnostics.Stopwatch]::StartNew()
if ($NoWindow) {
    $proc = Start-Process -FilePath $EmulatorExe -ArgumentList $emuArgs -PassThru -WindowStyle Hidden -RedirectStandardOutput $outLog -RedirectStandardError $errLog
} else {
    $proc = Start-Process -FilePath $EmulatorExe -ArgumentList $emuArgs -PassThru -RedirectStandardOutput $outLog -RedirectStandardError $errLog
}

$ready = $false
$lastFocus = ''
$bootMs = -1
$deadline = (Get-Date).AddSeconds($BootTimeoutSec)
while ((Get-Date) -lt $deadline) {
    if ($proc.HasExited) { break }
    $boot = ''
    try {
        $r = Invoke-AdbCmd -CmdArgs @('shell', 'getprop', 'sys.boot_completed')
        if ($r.Code -eq 0) { $boot = (($r.Out | Select-Object -First 1) + '').Trim() }
    } catch { }
    if ($boot -eq '1') {
        $lastFocus = Get-FocusLine
        if (($lastFocus -match 'mCurrentFocus=Window\{') -and ($lastFocus -notmatch 'CryptKeeper')) {
            $ready = $true
            $bootMs = $swBoot.ElapsedMilliseconds
            break
        }
    }
    Start-Sleep -Milliseconds 1000
}
if (-not $ready) {
    Stop-EmulatorTree -Proc $proc
    throw "AVD did not reach a booted launcher within $BootTimeoutSec s (focus='$lastFocus', exit=$(if ($proc.HasExited) { $proc.ExitCode } else { 'running' }))"
}
Write-Host ("[quickboot] booted in {0} ms; focus: {1}" -f $bootMs, $lastFocus)

try {
    # 3) Debloat + animation tuning.
    if (-not $SkipDebloat) {
        $debloat = Join-Path $PSScriptRoot 'debloat_guest.ps1'
        & powershell -NoProfile -ExecutionPolicy Bypass -File $debloat -Serial $Serial
        if ($LASTEXITCODE -ne 0) { throw "debloat_guest.ps1 failed (exit $LASTEXITCODE)" }
    }

    # 4) Install the VEXORA launcher and make it the default home.
    $apkHash = 'none'
    if ((-not $SkipLauncher) -and (Test-Path -LiteralPath $ApkPath)) {
        $apkHash = (Get-FileHash -LiteralPath $ApkPath -Algorithm SHA256).Hash.ToLowerInvariant()
        Write-Host ("[quickboot] installing {0} (sha256 {1})" -f $ApkPath, $apkHash)
        $prev = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        try {
            $installOut = & $Adb -s $Serial install -r $ApkPath 2>&1
            $installCode = $LASTEXITCODE
        } finally { $ErrorActionPreference = $prev }
        $installText = ($installOut -join ' ')
        Write-Host ("[quickboot] adb install exit={0} {1}" -f $installCode, $installText.Trim())
        if ($installCode -ne 0 -or $installText -notmatch 'Success') { throw "launcher install failed: $installText" }

        # $HOME is a read-only PowerShell automatic variable - do not shadow it.
        $homeRes = Invoke-AdbCmd -CmdArgs @('shell', 'cmd', 'package', 'set-home-activity', 'com.vexora.home/.MainActivity')
        Write-Host ("[quickboot] set-home-activity exit={0} {1}" -f $homeRes.Code, (($homeRes.Out -join ' ').Trim()))
        $res = Invoke-AdbCmd -CmdArgs @('shell', 'cmd', 'package', 'resolve-activity', '--brief', '-c', 'android.intent.category.HOME', '-a', 'android.intent.action.MAIN')
        $homeLine = @($res.Out | Where-Object { $_ -match 'com\.vexora\.home' })
        if ($homeLine.Count -eq 0) {
            Write-Host '[quickboot] warning: resolve-activity did not report com.vexora.home as HOME'
        } else {
            Write-Host ("[quickboot] default home: {0}" -f (($res.Out | Select-Object -Last 1) + '').Trim())
        }
        # Bring the launcher to the foreground so the snapshot captures it focused.
        [void](Invoke-AdbCmd -CmdArgs @('shell', 'input', 'keyevent', 'KEYCODE_HOME'))
        $homeDeadline = (Get-Date).AddSeconds(12)
        $homeFocus = ''
        while ((Get-Date) -lt $homeDeadline) {
            $homeFocus = Get-FocusLine
            if ($homeFocus -match 'com\.vexora\.home') { break }
            Start-Sleep -Milliseconds 500
        }
        Write-Host ("[quickboot] focus after HOME: {0}" -f $homeFocus)
        if ($homeFocus -notmatch 'com\.vexora\.home') {
            Write-Host '[quickboot] warning: VEXORA Home did not take focus; snapshot will capture current screen'
        }
    } else {
        Write-Host '[quickboot] launcher apk not installed/skipped'
    }

    # 5) Save the snapshot.
    $swSave = [System.Diagnostics.Stopwatch]::StartNew()
    $save = Invoke-AdbCmd -CmdArgs @('emu', 'avd', 'snapshot', 'save', $Snapshot)
    $swSave.Stop()
    $saveOut = ($save.Out -join ' ').Trim()
    Write-Host ("[quickboot] snapshot save exit={0} elapsedMs={1} out={2}" -f $save.Code, $swSave.ElapsedMilliseconds, $saveOut)
    if ($save.Code -ne 0 -or ($saveOut -notmatch 'OK')) { throw "snapshot save failed: $saveOut" }

    $pb = Join-Path $snapDir 'snapshot.pb'
    if (-not (Test-Path -LiteralPath $pb)) { throw "snapshot.pb missing after save: $pb" }

    # 6) Write signature + APK marker files the app/setup check.
    [System.IO.File]::WriteAllText($sigPath, $sigValue, $utf8NoBom)
    [System.IO.File]::WriteAllText($apkMarkerPath, $apkHash, $utf8NoBom)

    $files = @(Get-ChildItem -LiteralPath $snapDir -File -Force)
    $totalBytes = ($files | Measure-Object -Property Length -Sum).Sum
    $list = ($files | ForEach-Object { "{0}={1}" -f $_.Name, $_.Length }) -join ', '
    Write-Host ("[quickboot] snapshot saved: {0}" -f $snapDir)
    Write-Host ("[quickboot] snapshot size: {0:N1} MB ({1} bytes) files: {2}" -f ($totalBytes / 1MB), $totalBytes, $list)
    Write-Host ("[quickboot] signature written: {0}" -f $sigPath)
    Write-Host ("[quickboot] apk marker: {0}" -f $apkHash)
} finally {
    Stop-EmulatorTree -Proc $proc
    # Remove emulator's default_boot memory-backing stub if present (not a saved snapshot).
    $defaultBoot = Join-Path (Join-Path $avdDir 'snapshots') 'default_boot'
    if (Test-Path -LiteralPath $defaultBoot) {
        Remove-Item -LiteralPath $defaultBoot -Recurse -Force -ErrorAction SilentlyContinue
    }
}
Write-Host '[quickboot] done'
exit 0
