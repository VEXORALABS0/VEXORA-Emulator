# measure_perf.ps1 - VEXORA Emulator reusable frontend performance measurement.
# Target: Windows PowerShell 5.1.
#
# Measures one VEXORA frontend launch:
#   - startup time from process start to a main window handle
#   - idle wait (-WaitSec, default 6s)
#   - PrivateMemorySize64 (private bytes), WorkingSet64
#   - CPU% over -SampleSec (default 10s): delta TotalProcessorTime / wall / logical cores * 100
#   - exit code after WM_CLOSE
#   - optional PrintWindow(PW_RENDERFULLCONTENT) screenshot
# Prints a table and appends one row to docs\perf_measurements.csv (header created once).
#
# -Standalone copies the exe, profiles\ and config.json (if present) into an isolated
# temp folder WITHOUT an `engine` sibling, so no Android emulator launches. The copy is
# removed after the process exits. Without -Standalone the exe is launched in place
# (which may auto-launch the engine if an engine folder is next to it).
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_perf.ps1 -ExePath "C:\path\Vexora.exe" -Standalone -Label before_frontend
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\measure_perf.ps1 -ExePath build-mingw\Vexora.exe -Standalone -WaitSec 6 -SampleSec 10 -Label after_frontend -ScreenshotPath screenshots\after_ui.png

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$ExePath,
    [switch]$Standalone,
    [int]$WaitSec = 6,
    [int]$SampleSec = 10,
    [string]$Label = "unlabeled",
    [string]$ScreenshotPath = "",
    [string]$CsvPath = "",
    [int]$WindowWaitSec = 15
)

$ErrorActionPreference = 'Stop'

$scriptDir = $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($scriptDir)) {
    $scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
}
$repoRoot = Split-Path -Parent $scriptDir
if ([string]::IsNullOrWhiteSpace($CsvPath)) {
    $CsvPath = Join-Path $repoRoot 'docs\perf_measurements.csv'
}

$nativeCode = @'
using System;
using System.Runtime.InteropServices;

public static class VxPerfNative {
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }

    [DllImport("user32.dll")]
    public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);

    [DllImport("user32.dll")]
    public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);

    [DllImport("user32.dll")]
    public static extern bool IsWindowVisible(IntPtr hWnd);
}
'@
if (-not ('VxPerfNative' -as [type])) {
    Add-Type -TypeDefinition $nativeCode
}
try { Add-Type -AssemblyName System.Drawing -ErrorAction Stop } catch { }

function Resolve-FullPath([string]$p) {
    if ([System.IO.Path]::IsPathRooted($p)) { return [System.IO.Path]::GetFullPath($p) }
    return [System.IO.Path]::GetFullPath((Join-Path (Get-Location).Path $p))
}

function Get-LogicalCores {
    $n = [Environment]::ProcessorCount
    if ($n -lt 1) { $n = 1 }
    return $n
}

$sourceExe = Resolve-FullPath $ExePath
if (-not (Test-Path -LiteralPath $sourceExe)) {
    throw "Exe not found: $sourceExe"
}

$launchExe = $sourceExe
$tempDir = $null
$sourceDir = Split-Path -Parent $sourceExe

if ($Standalone) {
    $baseTemp = [System.IO.Path]::GetTempPath().TrimEnd('\')
    $tempDir = Join-Path $baseTemp ("vexora_perf_" + [Guid]::NewGuid().ToString('N').Substring(0, 10))
    New-Item -ItemType Directory -Path $tempDir -Force | Out-Null
    $launchExe = Join-Path $tempDir ([System.IO.Path]::GetFileName($sourceExe))

    Copy-Item -LiteralPath $sourceExe -Destination $launchExe -Force

    $srcProfiles = Join-Path $sourceDir 'profiles'
    if (Test-Path -LiteralPath $srcProfiles) {
        Copy-Item -LiteralPath $srcProfiles -Destination (Join-Path $tempDir 'profiles') -Recurse -Force
    } else {
        $profilesFallback = Join-Path $repoRoot 'profiles'
        if (Test-Path -LiteralPath $profilesFallback) {
            Copy-Item -LiteralPath $profilesFallback -Destination (Join-Path $tempDir 'profiles') -Recurse -Force
        }
    }

    $srcConfig = Join-Path $sourceDir 'config.json'
    if (Test-Path -LiteralPath $srcConfig) {
        Copy-Item -LiteralPath $srcConfig -Destination (Join-Path $tempDir 'config.json') -Force
    }

    # Guard: the isolated folder must not have an engine sibling in its ancestor chain.
    $probe = $tempDir
    for ($i = 0; $i -lt 4 -and $probe; $i++) {
        if (Test-Path -LiteralPath (Join-Path $probe 'engine')) {
            throw "Standalone temp folder has an 'engine' sibling at $probe - aborting"
        }
        $probe = Split-Path -Parent $probe
    }
}

$sha = (Get-FileHash -LiteralPath $launchExe -Algorithm SHA256).Hash
$cores = Get-LogicalCores
$startupMs = 0
$cpuPct = 0.0
$privateMB = 0.0
$workingSetMB = 0.0
$exitCode = -999
$windowTitle = ""
$winW = 0
$winH = 0
$shotBytes = 0
$shotPathOut = ""
$sampleWall = 0.0

$proc = $null
try {
    if ([string]::IsNullOrWhiteSpace($ScreenshotPath)) {
        $shotPathOut = ""
    } elseif ([System.IO.Path]::IsPathRooted($ScreenshotPath)) {
        $shotPathOut = [System.IO.Path]::GetFullPath($ScreenshotPath)
    } else {
        $shotPathOut = [System.IO.Path]::GetFullPath((Join-Path $repoRoot $ScreenshotPath))
    }

    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $launchExe
    $psi.WorkingDirectory = (Split-Path -Parent $launchExe)
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $false

    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $proc = [System.Diagnostics.Process]::Start($psi)

    $deadline = (Get-Date).AddSeconds($WindowWaitSec)
    $hwnd = [IntPtr]::Zero
    while ((Get-Date) -lt $deadline) {
        if ($proc.HasExited) { break }
        $proc.Refresh()
        $hwnd = $proc.MainWindowHandle
        if ($hwnd -ne [IntPtr]::Zero) { break }
        Start-Sleep -Milliseconds 50
    }
    $startupMs = [int]$sw.ElapsedMilliseconds
    if ($hwnd -eq [IntPtr]::Zero) {
        throw "Vexora main window did not appear within ${WindowWaitSec}s (exited=$($proc.HasExited))"
    }
    $windowTitle = $proc.MainWindowTitle

    $rect = New-Object VxPerfNative+RECT
    if ([VxPerfNative]::GetWindowRect($hwnd, [ref]$rect)) {
        $winW = $rect.Right - $rect.Left
        $winH = $rect.Bottom - $rect.Top
    }

    # Idle settle (frontend may auto-launch or draw first frames).
    Start-Sleep -Seconds $WaitSec
    if ($proc.HasExited) { throw "Vexora exited during idle wait (exit code $($proc.ExitCode))" }

    $proc.Refresh()
    $privateMB = [math]::Round($proc.PrivateMemorySize64 / 1MB, 2)
    $workingSetMB = [math]::Round($proc.WorkingSet64 / 1MB, 2)

    # CPU% sampling window.
    $cpuStart = $proc.TotalProcessorTime
    $wall = [System.Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Seconds $SampleSec
    $wall.Stop()
    $proc.Refresh()
    $cpuEnd = $proc.TotalProcessorTime
    $sampleWall = [math]::Round($wall.Elapsed.TotalSeconds, 3)
    $cpuDelta = ($cpuEnd - $cpuStart).TotalSeconds
    if ($wall.Elapsed.TotalSeconds -gt 0 -and $cores -gt 0) {
        $cpuPct = [math]::Round(($cpuDelta / $wall.Elapsed.TotalSeconds / $cores) * 100.0, 2)
    }

    # Memory after sample too (reflect final steady state).
    $proc.Refresh()
    $privateMB = [math]::Round($proc.PrivateMemorySize64 / 1MB, 2)
    $workingSetMB = [math]::Round($proc.WorkingSet64 / 1MB, 2)

    # Optional screenshot via PrintWindow(PW_RENDERFULLCONTENT = 2).
    if ($shotPathOut -ne "") {
        $shotDir = Split-Path -Parent $shotPathOut
        if ($shotDir -and -not (Test-Path -LiteralPath $shotDir)) {
            New-Item -ItemType Directory -Path $shotDir -Force | Out-Null
        }
        $bmp = New-Object System.Drawing.Bitmap($winW, $winH)
        $gfx = [System.Drawing.Graphics]::FromImage($bmp)
        $hdc = $gfx.GetHdc()
        $ok = [VxPerfNative]::PrintWindow($hwnd, $hdc, 2)
        $gfx.ReleaseHdc($hdc)
        $gfx.Dispose()
        if (-not $ok) {
            $bmp.Dispose()
            throw "PrintWindow failed for hwnd $hwnd"
        }
        $bmp.Save($shotPathOut, [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
        $shotBytes = (Get-Item -LiteralPath $shotPathOut).Length
    }

    # Clean shutdown through WM_CLOSE and read the exit code.
    $closed = $false
    try {
        $null = $proc.CloseMainWindow()
        $closed = $proc.WaitForExit(10000)
    } catch { $closed = $false }
    if (-not $closed -and -not $proc.HasExited) {
        # Do not kill; report what happened.
        $exitCode = -998
    } else {
        if (-not $proc.HasExited) { $proc.WaitForExit(2000) | Out-Null }
        if ($proc.HasExited) { $exitCode = $proc.ExitCode }
    }
}
finally {
    if ($proc -ne $null) {
        try {
            if (-not $proc.HasExited) {
                # Best-effort cleanup of only the process this script launched.
                $proc.Kill()
                $proc.WaitForExit(3000) | Out-Null
            }
        } catch { }
        try { $proc.Dispose() } catch { }
    }
    if ($tempDir -and (Test-Path -LiteralPath $tempDir)) {
        try { Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction SilentlyContinue } catch { }
    }
}

# CSV append (header created on first write).
$csvDir = Split-Path -Parent $CsvPath
if ($csvDir -and -not (Test-Path -LiteralPath $csvDir)) {
    New-Item -ItemType Directory -Path $csvDir -Force | Out-Null
}
$header = @(
    'Timestamp', 'Label', 'Standalone', 'ExePath', 'ExeSha256', 'StartupMs',
    'PrivateMemoryMB', 'WorkingSetMB', 'CpuPct', 'SampleSeconds', 'LogicalCores',
    'ExitCode', 'WindowTitle', 'WindowWidth', 'WindowHeight', 'ScreenshotPath', 'ScreenshotBytes'
)
if (-not (Test-Path -LiteralPath $CsvPath)) {
    ($header -join ',') | Set-Content -LiteralPath $CsvPath -Encoding ASCII
}
$row = @(
    (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'),
    $Label,
    [string][bool]$Standalone,
    $launchExe,
    $sha,
    [string]$startupMs,
    [string]$privateMB,
    [string]$workingSetMB,
    [string]$cpuPct,
    [string]$sampleWall,
    [string]$cores,
    [string]$exitCode,
    $windowTitle,
    [string]$winW,
    [string]$winH,
    $shotPathOut,
    [string]$shotBytes
) | ForEach-Object {
    $s = [string]$_
    if ($s -match '[,"\r\n]') { '"' + ($s -replace '"', '""') + '"' } else { $s }
}
($row -join ',') | Add-Content -LiteralPath $CsvPath -Encoding ASCII

[pscustomobject]@{
    Label           = $Label
    Standalone      = [bool]$Standalone
    StartupMs       = $startupMs
    PrivateMemoryMB = $privateMB
    WorkingSetMB    = $workingSetMB
    CpuPct          = $cpuPct
    SampleSeconds   = $sampleWall
    LogicalCores    = $cores
    ExitCode        = $exitCode
    WindowTitle     = $windowTitle
    WindowSize      = ("{0}x{1}" -f $winW, $winH)
    Screenshot      = $shotPathOut
    ScreenshotBytes = $shotBytes
    Csv             = $CsvPath
} | Format-List

Write-Host ("CSV row appended: " + $CsvPath)
