# VEXORA Emulator - frontend graphics/memory/idle benchmark (PowerShell 5.1).
#
# Measures a VEXORA frontend exe:
#   - startup-to-window time (ms, first non-zero MainWindowHandle)
#   - private bytes (private working set commit) and working set, MB
#   - CPU percent while idle over -IdleSeconds (one-core and all-core normalized)
#   - optional FPS parsed from the frontend log (logs\vexora.log)
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\bench_graphics.ps1 -Exe build-mingw\Vexora.exe -IdleSeconds 10
#   powershell -ExecutionPolicy Bypass -File tools\bench_graphics.ps1 -Exe C:\path\Vexora.exe -Standalone
#   powershell -ExecutionPolicy Bypass -File tools\bench_graphics.ps1 -Exe build-mingw\Vexora.exe -OutJson bench.json
#
# -Standalone copies ONLY the exe into a fresh temp folder and runs it there, so no
# engine/adb/emulator is present next to it. Without -Standalone the exe runs in its
# own folder (engine may auto-launch if present; closing the frontend does not stop
# a separately spawned emulator process).

param(
  [Parameter(Mandatory = $true)][string]$Exe,
  [int]$IdleSeconds = 10,
  [int]$SampleMs = 250,
  [int]$StartupTimeoutSec = 20,
  [int]$SettleMs = 1500,
  [switch]$Standalone,
  [string]$LogPath = '',
  [string]$OutJson = ''
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $Exe)) {
  throw "Executable not found: $Exe"
}
$exeFull = (Resolve-Path -LiteralPath $Exe).Path
$exeName = [System.IO.Path]::GetFileName($exeFull)

$tempDir = $null
$runExe = $exeFull
$workDir = Split-Path -Parent $exeFull

if ($Standalone) {
  # Resolve the long temp path (TEMP may be an 8.3 path; PS 5.1 Remove-Item trips on it).
  $tempRoot = (Get-Item -LiteralPath $env:TEMP).FullName
  $tempDir = Join-Path $tempRoot ("vexora_bench_" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
  New-Item -ItemType Directory -Path $tempDir -Force | Out-Null
  $runExe = Join-Path $tempDir $exeName
  Copy-Item -LiteralPath $exeFull -Destination $runExe -Force
  $workDir = $tempDir
}

if ([string]::IsNullOrEmpty($LogPath)) {
  $LogPath = Join-Path (Join-Path $workDir 'logs') 'vexora.log'
}

$cores = [Environment]::ProcessorCount
$result = [ordered]@{
  exe                  = $exeFull
  standalone           = [bool]$Standalone
  startedAt            = (Get-Date).ToString('o')
  startupToWindowMs    = $null
  idleSeconds          = $IdleSeconds
  samples              = 0
  privateMbAvg         = $null
  privateMbPeak        = $null
  workingSetMbAvg      = $null
  workingSetMbPeak     = $null
  cpuPctOneCore        = $null
  cpuPctAllCores       = $null
  cpuSeconds           = $null
  fps                  = $null
  logPath              = $LogPath
  error                = $null
}

$proc = $null
try {
  $swStart = [System.Diagnostics.Stopwatch]::StartNew()
  $proc = Start-Process -FilePath $runExe -WorkingDirectory $workDir -PassThru

  # 1) Startup to first window handle.
  $startupDeadline = (Get-Date).AddSeconds($StartupTimeoutSec)
  $windowFound = $false
  while (-not $proc.HasExited -and (Get-Date) -lt $startupDeadline) {
    $proc.Refresh()
    if ($proc.MainWindowHandle -ne [IntPtr]::Zero) {
      $windowFound = $true
      break
    }
    Start-Sleep -Milliseconds 25
  }
  if ($windowFound) {
    $result.startupToWindowMs = [math]::Round($swStart.Elapsed.TotalMilliseconds, 1)
  } else {
    throw "Window did not appear within $StartupTimeoutSec s (exited=$($proc.HasExited))"
  }

  Start-Sleep -Milliseconds $SettleMs
  if ($proc.HasExited) { throw "Process exited during settle (exit code $($proc.ExitCode))" }

  # 2) Idle sampling window.
  $privSamples = New-Object System.Collections.Generic.List[double]
  $wsSamples = New-Object System.Collections.Generic.List[double]
  $proc.Refresh()
  $cpuFirst = $proc.TotalProcessorTime
  $swCpu = [System.Diagnostics.Stopwatch]::StartNew()
  $sampleCount = [math]::Max(1, [int](($IdleSeconds * 1000) / $SampleMs))
  for ($i = 0; $i -lt $sampleCount; $i++) {
    Start-Sleep -Milliseconds $SampleMs
    if ($proc.HasExited) { break }
    $proc.Refresh()
    $privSamples.Add([double]$proc.PrivateMemorySize64)
    $wsSamples.Add([double]$proc.WorkingSet64)
  }
  $swCpu.Stop()
  $proc.Refresh()
  $cpuLast = $proc.TotalProcessorTime
  $cpuSeconds = ($cpuLast - $cpuFirst).TotalSeconds
  $cpuWall = $swCpu.Elapsed.TotalSeconds

  $result.samples = $privSamples.Count
  if ($privSamples.Count -gt 0 -and $cpuWall -gt 0) {
    $privSum = 0.0; $privPeak = 0.0
    foreach ($v in $privSamples) { $privSum += $v; if ($v -gt $privPeak) { $privPeak = $v } }
    $wsSum = 0.0; $wsPeak = 0.0
    foreach ($v in $wsSamples) { $wsSum += $v; if ($v -gt $wsPeak) { $wsPeak = $v } }

    $result.privateMbAvg = [math]::Round(($privSum / $privSamples.Count) / 1MB, 2)
    $result.privateMbPeak = [math]::Round($privPeak / 1MB, 2)
    $result.workingSetMbAvg = [math]::Round(($wsSum / $wsSamples.Count) / 1MB, 2)
    $result.workingSetMbPeak = [math]::Round($wsPeak / 1MB, 2)
    $result.cpuSeconds = [math]::Round($cpuSeconds, 3)
    $oneCore = ($cpuSeconds / $cpuWall) * 100.0
    $result.cpuPctOneCore = [math]::Round($oneCore, 2)
    $result.cpuPctAllCores = [math]::Round($oneCore / $cores, 2)
  }

  # 3) Optional FPS from log ("fps=60.0" / "fps: 60" style lines).
  if (Test-Path -LiteralPath $LogPath) {
    $fpsMatches = @()
    try {
      $lines = Get-Content -LiteralPath $LogPath -Tail 400 -ErrorAction Stop
      foreach ($line in $lines) {
        if ($line -match '(?i)\bfps\s*[=:]\s*([0-9]+(?:\.[0-9]+)?)') {
          $fpsMatches += [double]$Matches[1]
        }
      }
    } catch { }
    if ($fpsMatches.Count -gt 0) {
      $sum = 0.0
      foreach ($f in $fpsMatches) { $sum += $f }
      $result.fps = [math]::Round($sum / $fpsMatches.Count, 1)
    }
  }
} catch {
  $result.error = $_.Exception.Message
} finally {
  if ($proc -ne $null) {
    try {
      if (-not $proc.HasExited) {
        [void]$proc.CloseMainWindow()
        if (-not $proc.WaitForExit(3000)) { $proc.Kill() }
      }
    } catch { }
  }
  if ($tempDir -ne $null) {
    try {
      Start-Sleep -Milliseconds 300
      Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction Stop
    } catch { }
  }
}

$out = New-Object psobject -Property $result

Write-Host '=== VEXORA frontend benchmark ==='
Write-Host ("exe:                 " + $result.exe)
Write-Host ("standalone:          " + $result.standalone)
if ($result.error) {
  Write-Host ("ERROR:               " + $result.error)
} else {
  Write-Host ("startup->window ms:  " + $result.startupToWindowMs)
  Write-Host ("samples:             " + $result.samples + " over " + $result.idleSeconds + "s")
  Write-Host ("private MB avg/peak: " + $result.privateMbAvg + " / " + $result.privateMbPeak)
  Write-Host ("workingset MB avg/pk:" + $result.workingSetMbAvg + " / " + $result.workingSetMbPeak)
  Write-Host ("CPU % (1 core):      " + $result.cpuPctOneCore)
  Write-Host ("CPU % (all cores):   " + $result.cpuPctAllCores + "  (cores=" + $cores + ")")
  if ($result.fps -ne $null) {
    Write-Host ("fps (from log):      " + $result.fps)
  } else {
    Write-Host ("fps (from log):      n/a")
  }
}

if (-not [string]::IsNullOrEmpty($OutJson)) {
  $out | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $OutJson -Encoding UTF8
  Write-Host ("json:                " + $OutJson)
}

if ($result.error) { exit 1 }
exit 0
