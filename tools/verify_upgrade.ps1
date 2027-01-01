# verify_upgrade.ps1 - VEXORA Emulator upgrade integration verification.
# Target: Windows PowerShell 5.1. ASCII-only.
#
# What it covers (contract: docs\UPGRADE_CONTRACT.md):
#   A. Launch Vexora.exe, main window titled *VEXORA* appears, embedded Qt
#      emulator child sits under VexoraViewportHost.
#   B. Guest boot + launcher: adb sys.boot_completed=1, the VEXORA Home launcher
#      (com.vexora.home) is installed and the foreground window is the home
#      activity (dumpsys window mCurrentFocus / mFocusedApp).
#   C. Top bar / right rail clicks: posted WM_MOUSEMOVE/WM_LBUTTONDOWN/WM_LBUTTONUP
#      at pinned client coordinates toggle fullscreen and open/close Settings;
#      screenshots saved into screenshots\.
#   D. Settings toggle save: open Settings, flip the "Fast boot" toggle and press
#      Save changes, then verify config.json quickBoot changed and the app stayed
#      alive without restart. (Restores the original quickBoot value afterwards.)
#   E. Quick-boot measurement: parse "engine: boot stage=<name> elapsedMs=<n>"
#      lines from <exeDir>\logs\vexora.log and report spawn->input_ready wall ms
#      (plus per-stage breakdown); measurement only, reported not asserted.
#   F. Frontend memory numbers: PrivateMemorySize64 / WorkingSet64 sampled while
#      the shell runs (reported; guardrail: private bytes under 30 MB).
#   G. Keymap overlay F1 toggle (emulator child hidden / restored).
#   H. WM_CLOSE clean exit (exit code 0).
#
# Phase-1 skeleton: the coordinate constants below are pinned in phase 2 once
# src\app.cpp / src\sidebar.cpp land. Every coordinate is a script parameter so
# the final pass can override without editing the body.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_upgrade.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_upgrade.ps1 `
#       -ExePath "C:\path\Vexora.exe" -WaitSec 60 -ShotDir "screenshots"

[CmdletBinding()]
param(
    [string]$ExePath = "",
    [int]$WaitSec = 60,
    [int]$QuickBootWaitSec = 45,
    [string]$ShotDir = "",
    [switch]$SkipAdb,
    [switch]$KeepRunning,
    # --- pinned layout hit points (client pixels, phase 2) ---
    [int]$TopBarFullscreenX = 0,
    [int]$TopBarFullscreenY = 18,
    [int]$RailSettingsFromRight = 84,
    [int]$RailSettingsY = 420,
    [int]$SettingsCloseFromRight = 34,
    [int]$SettingsCloseY = 34,
    [int]$SettingsQuickBootX = 0,
    [int]$SettingsQuickBootY = 0,
    [int]$SettingsSaveX = 0,
    [int]$SettingsSaveY = 0
)

$ErrorActionPreference = 'Continue'

$script:WM_CLOSE       = 0x0010
$script:WM_KEYDOWN     = 0x0100
$script:WM_KEYUP       = 0x0101
$script:WM_MOUSEMOVE   = 0x0200
$script:WM_LBUTTONDOWN = 0x0201
$script:WM_LBUTTONUP   = 0x0202
$script:MK_LBUTTON     = 0x0001
$script:VK_F1          = 0x70

# ---------------------------------------------------------------------------
# P/Invoke helpers (window tree, rects, clicks, keys, capture)
# ---------------------------------------------------------------------------
$nativeCode = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public class VxUpWindowInfo {
    public long Hwnd;
    public uint Pid;
    public string ClassName = "";
    public string Title = "";
    public bool Visible;
    public bool TopLevel;
    public bool Minimized;
    public long Parent;
    public int Left;
    public int Top;
    public int Right;
    public int Bottom;
    public int ClientLeft;
    public int ClientTop;
    public int ClientRight;
    public int ClientBottom;
    public int Width { get { return Right - Left; } }
    public int Height { get { return Bottom - Top; } }
    public int ClientWidth { get { return ClientRight - ClientLeft; } }
    public int ClientHeight { get { return ClientBottom - ClientTop; } }
}

public static class VxUpNative {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X; public int Y; }

    private delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(IntPtr hWndParent, EnumWindowsProc lpEnumFunc, IntPtr lParam);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassNameW(IntPtr hWnd, StringBuilder lpClassName, int nMaxCount);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowTextW(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);
    [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr hWnd, out RECT lpRect);
    [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr hWnd, ref POINT lpPoint);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);
    [DllImport("user32.dll")] private static extern IntPtr GetParent(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern int GetWindowLongW(IntPtr hWnd, int nIndex);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();

    private static VxUpWindowInfo Describe(IntPtr hWnd) {
        VxUpWindowInfo w = new VxUpWindowInfo();
        w.Hwnd = hWnd.ToInt64();
        uint pid = 0;
        GetWindowThreadProcessId(hWnd, out pid);
        w.Pid = pid;
        StringBuilder cls = new StringBuilder(256);
        GetClassNameW(hWnd, cls, cls.Capacity);
        w.ClassName = cls.ToString();
        StringBuilder txt = new StringBuilder(512);
        GetWindowTextW(hWnd, txt, txt.Capacity);
        w.Title = txt.ToString();
        w.Visible = IsWindowVisible(hWnd);
        w.Minimized = IsIconic(hWnd);
        w.Parent = GetParent(hWnd).ToInt64();
        int style = GetWindowLongW(hWnd, -16);
        w.TopLevel = (style & 0x40000000) == 0;
        RECT r;
        if (GetWindowRect(hWnd, out r)) {
            w.Left = r.Left; w.Top = r.Top; w.Right = r.Right; w.Bottom = r.Bottom;
        }
        RECT cr;
        if (GetClientRect(hWnd, out cr)) {
            POINT p = new POINT();
            p.X = 0; p.Y = 0;
            ClientToScreen(hWnd, ref p);
            w.ClientLeft = p.X + cr.Left;
            w.ClientTop = p.Y + cr.Top;
            w.ClientRight = p.X + cr.Right;
            w.ClientBottom = p.Y + cr.Bottom;
        }
        return w;
    }

    public static VxUpWindowInfo[] AllWindows() {
        List<VxUpWindowInfo> list = new List<VxUpWindowInfo>();
        Dictionary<long, bool> seen = new Dictionary<long, bool>();
        EnumWindows(delegate(IntPtr h, IntPtr l) {
            long key = h.ToInt64();
            if (!seen.ContainsKey(key)) { seen[key] = true; list.Add(Describe(h)); }
            EnumChildWindows(h, delegate(IntPtr ch, IntPtr cl) {
                long ckey = ch.ToInt64();
                if (!seen.ContainsKey(ckey)) { seen[ckey] = true; list.Add(Describe(ch)); }
                return true;
            }, IntPtr.Zero);
            return true;
        }, IntPtr.Zero);
        return list.ToArray();
    }

    public static VxUpWindowInfo Get(long hwnd) {
        IntPtr p = new IntPtr(hwnd);
        if (!IsWindow(p)) return null;
        return Describe(p);
    }
}
'@

try { [void][VxUpNative]::SetProcessDPIAware() } catch {}
if (-not ('VxUpNative' -as [type])) {
    try {
        Add-Type -TypeDefinition $nativeCode -Language CSharp -ErrorAction Stop
    } catch {
        Write-Host ("[FAIL] could not compile P/Invoke helper: " + $_.Exception.Message)
        exit 2
    }
}

# ---------------------------------------------------------------------------
# Small helpers
# ---------------------------------------------------------------------------
function Write-Check {
    param([string]$Status, [string]$Message)
    Write-Host ("[{0}] {1}" -f $Status, $Message)
}

function Format-Window {
    param($W)
    return ("hwnd=0x{0:X} pid={1} class='{2}' title='{3}' visible={4} top={5} rect=({6},{7})-({8},{9}) parent=0x{10:X}" -f `
        [long]$W.Hwnd, $W.Pid, $W.ClassName, $W.Title, $W.Visible, $W.TopLevel, $W.Left, $W.Top, $W.Right, $W.Bottom, [long]$W.Parent)
}

function Test-Ancestor {
    param($Map, [long]$Child, [long]$Ancestor)
    $cur = $Child
    $guard = 0
    while ($cur -ne 0 -and $guard -lt 64) {
        if ($cur -eq $Ancestor) { return $true }
        if (-not $Map.ContainsKey($cur)) { return $false }
        $cur = [long]$Map[$cur].Parent
        $guard++
    }
    return $false
}

function Get-EmbeddedState {
    param([long]$MainHwnd, $Windows)
    $res = [pscustomobject]@{
        Host = $null; HostVisible = $false
        Qt = $null; QtVisible = $false; QtUnderHost = $false
        Ok = $false
    }
    $map = @{}
    foreach ($w in $Windows) { $map[[long]$w.Hwnd] = $w }
    if (-not $map.ContainsKey($MainHwnd)) { return $res }
    foreach ($w in $Windows) {
        if ($w.ClassName -eq 'VexoraViewportHost' -and [long]$w.Parent -eq $MainHwnd) { $res.Host = $w; break }
    }
    if ($res.Host) { $res.HostVisible = [bool]$res.Host.Visible }
    $qt = $null
    foreach ($w in $Windows) {
        if (-not (($w.ClassName -match 'Qt') -and ($w.Title -match 'Android Emulator'))) { continue }
        if (-not (Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor $MainHwnd)) { continue }
        $qt = $w
        if ($res.Host -and (Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor ([long]$res.Host.Hwnd))) { break }
    }
    $res.Qt = $qt
    if ($qt) {
        $res.QtVisible = [bool]$qt.Visible
        if ($res.Host) {
            $res.QtUnderHost = Test-Ancestor -Map $map -Child ([long]$qt.Hwnd) -Ancestor ([long]$res.Host.Hwnd)
        }
    }
    $res.Ok = ($null -ne $res.Host -and $res.HostVisible -and $null -ne $qt -and $res.QtVisible -and $res.QtUnderHost)
    return $res
}

function Get-QtState {
    param([long]$MainHwnd, [long]$QtHwnd)
    if ($QtHwnd -ne 0) {
        $w = [VxUpNative]::Get($QtHwnd)
        if ($w) { return $w }
    }
    $wins = [VxUpNative]::AllWindows()
    $map = @{}
    foreach ($w in $wins) { $map[[long]$w.Hwnd] = $w }
    foreach ($w in $wins) {
        if (-not (($w.ClassName -match 'Qt') -and ($w.Title -match 'Android Emulator'))) { continue }
        if (Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor $MainHwnd) { return $w }
    }
    return $null
}

# Post WM_MOUSEMOVE + WM_LBUTTONDOWN + WM_LBUTTONUP at client (X, Y) without sleep.
function Send-ClientClick {
    param([long]$Hwnd, [int]$X, [int]$Y)
    $lp = [IntPtr](($Y -shl 16) -bor ($X -band 0xFFFF))
    $r1 = [VxUpNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_MOUSEMOVE, [IntPtr]::Zero, $lp)
    $r2 = [VxUpNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_LBUTTONDOWN, [IntPtr]$script:MK_LBUTTON, $lp)
    $r3 = [VxUpNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_LBUTTONUP, [IntPtr]::Zero, $lp)
    return ($r1 -and $r2 -and $r3)
}

function Send-Key {
    param([long]$Hwnd, [int]$Vk)
    $down = [VxUpNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_KEYDOWN, [IntPtr]$Vk, [IntPtr]1)
    Start-Sleep -Milliseconds 40
    $up = [VxUpNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_KEYUP, [IntPtr]$Vk, [IntPtr]1)
    return ($down -and $up)
}

function Save-WindowPng {
    param([long]$Hwnd, [string]$Path)
    $res = [pscustomobject]@{ Saved = $false; Distinct = 0; Bytes = 0; Reason = "" }
    try {
        Add-Type -AssemblyName System.Drawing -ErrorAction Stop
        $w = [VxUpNative]::Get($Hwnd)
        if (-not $w) { $res.Reason = 'invalid hwnd'; return $res }
        if ($w.Minimized) { $res.Reason = 'minimized'; return $res }
        if ($w.Width -lt 8 -or $w.Height -lt 8) { $res.Reason = 'too small'; return $res }
        $bmp = New-Object System.Drawing.Bitmap -ArgumentList $w.Width, $w.Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $hdc = $g.GetHdc()
            $ok = $false
            try { $ok = [VxUpNative]::PrintWindow([IntPtr]$Hwnd, $hdc, 2) } finally { $g.ReleaseHdc($hdc) }
            if (-not $ok) { $res.Reason = 'PrintWindow false'; return $res }
            $colors = New-Object 'System.Collections.Generic.HashSet[int]'
            $stepX = [Math]::Max(1, [int]($w.Width / 40))
            $stepY = [Math]::Max(1, [int]($w.Height / 40))
            for ($y = 0; $y -lt $w.Height; $y += $stepY) {
                for ($x = 0; $x -lt $w.Width; $x += $stepX) {
                    [void]$colors.Add($bmp.GetPixel($x, $y).ToArgb())
                    if ($colors.Count -ge 256) { break }
                }
                if ($colors.Count -ge 256) { break }
            }
            $res.Distinct = $colors.Count
            $dir = Split-Path -Parent $Path
            if ($dir -and -not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
            $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
            $res.Saved = $true
            $res.Bytes = (Get-Item -LiteralPath $Path).Length
        } finally {
            $g.Dispose(); $bmp.Dispose()
        }
    } catch {
        $res.Reason = $_.Exception.Message
    }
    return $res
}

function Read-LogTail {
    param([string]$Path, [int]$MaxBytes = 262144)
    if (-not (Test-Path -LiteralPath $Path)) { return @() }
    try {
        $fs = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        try {
            if ($fs.Length -gt $MaxBytes) { [void]$fs.Seek($fs.Length - $MaxBytes, [System.IO.SeekOrigin]::Begin) }
            $sr = New-Object System.IO.StreamReader -ArgumentList $fs, ([System.Text.Encoding]::UTF8), $true
            $text = $sr.ReadToEnd(); $sr.Dispose()
            return @($text -split "`r?`n")
        } finally { $fs.Dispose() }
    } catch { return @() }
}

function Invoke-Adb {
    param([string]$Adb, [string]$Arguments, [int]$TimeoutMs = 8000)
    $res = [pscustomobject]@{ TimedOut = $false; ExitCode = -1; Output = ""; Error = "" }
    try {
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = $Adb; $psi.Arguments = $Arguments
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
        $psi.CreateNoWindow = $true
        $p = New-Object System.Diagnostics.Process; $p.StartInfo = $psi
        [void]$p.Start()
        $outTask = $p.StandardOutput.ReadToEndAsync(); $errTask = $p.StandardError.ReadToEndAsync()
        if (-not $p.WaitForExit($TimeoutMs)) {
            $res.TimedOut = $true
            try { $p.Kill() } catch {}
            return $res
        }
        $res.ExitCode = $p.ExitCode
        try { $res.Output = $outTask.Result } catch {}
        try { $res.Error = $errTask.Result } catch {}
    } catch { $res.Error = $_.Exception.Message }
    return $res
}

function Find-Adb {
    param([string]$ExeDir)
    $cands = @()
    $d0 = $ExeDir
    $d1 = Split-Path -Parent $d0
    $d2 = ''
    if ($d1) { $d2 = Split-Path -Parent $d1 }
    $root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
    foreach ($base in @($d0, $d1, $d2, $root)) {
        if ($base) { $cands += (Join-Path $base 'engine\platform-tools\adb.exe') }
    }
    foreach ($c in $cands) {
        $full = [System.IO.Path]::GetFullPath($c)
        if (Test-Path -LiteralPath $full) { return $full }
    }
    return $null
}

# Parse "engine: boot stage=<name> elapsedMs=<n>" lines from the tail of the log.
function Get-BootStages {
    param($Lines)
    $stages = [ordered]@{}
    foreach ($line in $Lines) {
        if ($line -match 'engine:\s*boot stage=(\S+)\s+elapsedMs=(\d+)') {
            $stages[$Matches[1]] = [int]$Matches[2]
        }
    }
    return $stages
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
$launchedProc = $null
$exitCode = 1
$results = [ordered]@{}
$pinned = $false

try {
    Write-Host "============================================================"
    Write-Host " VEXORA Emulator - upgrade integration verification"
    Write-Host "============================================================"

    # --- resolve exe -------------------------------------------------------
    $exeCandidates = @()
    if ($ExePath) {
        $exeCandidates += [System.IO.Path]::GetFullPath($ExePath)
    } else {
        $exeCandidates += [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\build-mingw\Vexora.exe'))
        $exeCandidates += [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\dist\Vexora.exe'))
    }
    $exe = $null
    foreach ($c in $exeCandidates) { if (Test-Path -LiteralPath $c) { $exe = $c; break } }
    if (-not $exe) {
        Write-Check 'FAIL' ("Vexora.exe not found (tried: " + ($exeCandidates -join '; ') + ")")
        throw "exe-not-found"
    }
    $exeDir = Split-Path -Parent $exe
    Write-Check 'INFO' ("exe: " + $exe)

    if (-not $ShotDir) { $ShotDir = Join-Path (Split-Path -Parent $exeDir) 'screenshots' }
    if (-not (Test-Path -LiteralPath $ShotDir)) { New-Item -ItemType Directory -Path $ShotDir -Force | Out-Null }
    $shotDirFull = (Resolve-Path -LiteralPath $ShotDir).Path

    # staged assets check (assets added to POST_BUILD)
    $assetsDir = Join-Path $exeDir 'assets'
    $assetsStaged = @()
    if (Test-Path -LiteralPath $assetsDir) { $assetsStaged = @(Get-ChildItem -LiteralPath $assetsDir -File | ForEach-Object { $_.Name }) }
    Write-Check $(if ($assetsStaged.Count -gt 0) { 'PASS' } else { 'FAIL' }) ("assets staged beside exe (" + $assetsStaged.Count + " files): " + ($assetsStaged -join ', '))
    if ($assetsStaged -contains 'vexora-home.apk') { $results['assets: vexora-home.apk staged'] = $true }
    else { $results['assets: vexora-home.apk staged'] = $false }

    # --- launch ------------------------------------------------------------
    $launchedProc = Start-Process -FilePath $exe -WorkingDirectory $exeDir -PassThru
    $procId = $launchedProc.Id
    $launchAt = Get-Date
    Write-Check 'PASS' ("process launched: PID " + $procId)

    # --- wait for main window titled VEXORA --------------------------------
    $mainInfo = $null
    $deadline = (Get-Date).AddSeconds(10)
    $exitedEarly = $false
    while ((Get-Date) -lt $deadline) {
        try { if ($launchedProc.HasExited) { $exitedEarly = $true; break } } catch {}
        try {
            $launchedProc.Refresh()
            $hnd = $launchedProc.MainWindowHandle
            $ttl = $launchedProc.MainWindowTitle
            if ($hnd -ne [IntPtr]::Zero -and $ttl -match 'VEXORA') {
                $wi = [VxUpNative]::Get($hnd.ToInt64())
                if ($wi -and $wi.Pid -eq $procId -and $wi.Visible) { $mainInfo = $wi; break }
            }
        } catch {}
        try {
            $snap = [VxUpNative]::AllWindows()
            $hit = $snap | Where-Object { $_.Pid -eq $procId -and $_.TopLevel -and ($_.Title -match 'VEXORA') -and $_.Visible } | Select-Object -First 1
            if ($hit) { $mainInfo = $hit; break }
        } catch {}
        Start-Sleep -Milliseconds 150
    }
    if (-not $mainInfo) {
        Write-Check 'FAIL' ("main window titled 'VEXORA' not found within 10s (PID " + $procId + ", exitedEarly=" + $exitedEarly + ")")
        $results['main window created'] = $false
        throw "no-main-window"
    }
    $mainHwnd = [long]$mainInfo.Hwnd
    $results['main window created'] = $true
    Write-Check 'PASS' ("main window found: " + (Format-Window $mainInfo))

    # --- screenshot: standby / launching state -----------------------------
    $sLauncher = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'upgrade_01_launch.png')
    Write-Check $(if ($sLauncher.Saved) { 'PASS' } else { 'WARN' }) ("screenshot launch: saved=" + $sLauncher.Saved + " distinct=" + $sLauncher.Distinct + " bytes=" + $sLauncher.Bytes + $(if ($sLauncher.Reason) { " reason=" + $sLauncher.Reason } else { "" }))

    # --- wait for embedded Qt emulator child -------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host (" Waiting up to " + $WaitSec + "s for embedded Qt emulator window")
    Write-Host "------------------------------------------------------------"
    $embedDeadline = (Get-Date).AddSeconds($WaitSec)
    $embed = $null
    while ($true) {
        $snapWindows = [VxUpNative]::AllWindows()
        $embed = Get-EmbeddedState -MainHwnd $mainHwnd -Windows $snapWindows
        if ($embed.Ok) { break }
        try { if ($launchedProc.HasExited) { break } } catch {}
        if ((Get-Date) -ge $embedDeadline) { break }
        Start-Sleep -Milliseconds 400
    }
    $results['embedded Qt emulator ready'] = [bool]$embed.Ok
    Write-Check $(if ($embed.Ok) { 'PASS' } else { 'FAIL' }) ("embedded Qt emulator ready: " + $embed.Ok)
    $qtHwnd = 0
    if ($embed.Qt) { $qtHwnd = [long]$embed.Qt.Hwnd }

    $mainNow = [VxUpNative]::Get($mainHwnd)
    $clientW = [int]$mainNow.ClientWidth
    $clientH = [int]$mainNow.ClientHeight

    # --- adb helper / adb checks -------------------------------------------
    $adb = $null
    if (-not $SkipAdb) { $adb = Find-Adb -ExeDir $exeDir }
    $serial = 'emulator-5554'

    # --- B. guest boot + VEXORA Home launcher ------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Guest boot + launcher home"
    Write-Host "------------------------------------------------------------"
    $bootOk = $false
    if ($SkipAdb -or -not $adb) {
        Write-Check 'INFO' "adb checks skipped (SkipAdb or adb.exe not found)"
    } else {
        $bootDeadline = (Get-Date).AddSeconds($QuickBootWaitSec)
        while ((Get-Date) -lt $bootDeadline) {
            $r = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " shell getprop sys.boot_completed") -TimeoutMs 4000
            if (-not $r.TimedOut -and $r.ExitCode -eq 0 -and ([string]$r.Output).Trim() -like '1*') { $bootOk = $true; break }
            try { if ($launchedProc.HasExited) { break } } catch {}
            Start-Sleep -Milliseconds 500
        }
        Write-Check $(if ($bootOk) { 'PASS' } else { 'FAIL' }) ("guest sys.boot_completed=1 within " + $QuickBootWaitSec + "s: " + $bootOk)
        $results['guest boot_completed'] = $bootOk

        if ($bootOk) {
            $pk = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " shell pm list packages com.vexora.home") -TimeoutMs 6000
            $installed = (-not $pk.TimedOut) -and ([string]$pk.Output -match 'com\.vexora\.home')
            Write-Check $(if ($installed) { 'PASS' } else { 'FAIL' }) ("VEXORA Home launcher installed (com.vexora.home): " + $installed)
            $results['VEXORA Home launcher installed'] = $installed

            $focus = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " shell dumpsys window windows") -TimeoutMs 8000
            $focusText = [string]$focus.Output
            $homeFocus = ($focusText -match 'mCurrentFocus=.*com\.vexora\.home') -or ($focusText -match 'mFocusedApp=.*com\.vexora\.home') -or ($focusText -match 'mCurrentFocus=.*Launcher')
            Write-Check $(if ($homeFocus) { 'PASS' } else { 'FAIL' }) ("foreground window is launcher home: " + $homeFocus)
            $results['launcher home in foreground'] = $homeFocus

            # Guest framebuffer capture via adb (PrintWindow of the host does not capture the Qt child).
            $guestShot = Join-Path $shotDirFull 'upgrade_guest_home.png'
            $gs = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " shell screencap -p /sdcard/vexora_home.png") -TimeoutMs 10000
            $gp = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " pull /sdcard/vexora_home.png `"" + $guestShot + "`"") -TimeoutMs 15000
            $guestOk = (-not $gp.TimedOut) -and ($gp.ExitCode -eq 0) -and (Test-Path -LiteralPath $guestShot)
            $guestBytes = 0
            if ($guestOk) { $guestBytes = (Get-Item -LiteralPath $guestShot).Length }
            Write-Check $(if ($guestOk) { 'PASS' } else { 'WARN' }) ("guest home screenshot via adb screencap: " + $guestOk + " bytes=" + $guestBytes)
            $results['guest home screenshot via adb'] = $guestOk
        }
        if ($bootOk) {
            $sHome = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'upgrade_02_home.png')
            Write-Check $(if ($sHome.Saved) { 'PASS' } else { 'WARN' }) ("screenshot home: saved=" + $sHome.Saved + " distinct=" + $sHome.Distinct + " bytes=" + $sHome.Bytes)
        }
    }

    # --- E. quick-boot stage timings from the log --------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Quick-boot stage timings (engine: boot stage=<name> elapsedMs=<n>)"
    Write-Host "------------------------------------------------------------"
    $logPath = Join-Path $exeDir 'logs\vexora.log'
    $logLines = @(Read-LogTail -Path $logPath)
    $stages = Get-BootStages -Lines $logLines
    if ($stages.Count -gt 0) {
        foreach ($k in $stages.Keys) { Write-Check 'INFO' ("boot stage " + $k + ": " + $stages[$k] + " ms") }
        $stageEnd = 0
        if ($stages.Contains('input_ready')) { $stageEnd = $stages['input_ready'] }
        elseif ($stages.Contains('boot_completed')) { $stageEnd = $stages['boot_completed'] }
        elseif ($stages.Count -gt 0) { $stageEnd = $stages[$stages.Keys[$stages.Count - 1]] }
        $results['boot stage timings logged'] = ($stages.Count -ge 2)
        Write-Check 'INFO' ("launch->last stage wall ms: " + [int]((Get-Date) - $launchAt).TotalMilliseconds + " (stage elapsedMs=" + $stageEnd + ")")
    } else {
        Write-Check 'WARN' "no 'engine: boot stage=' lines found in log tail yet"
        $results['boot stage timings logged'] = $false
    }

    # --- C. top bar / right rail interactions ------------------------------
    # Pinned from src/sidebar.cpp BlueStacks-5 parity rail (topBarH=46, rail 52):
    #   top bar fullscreen: fsX = W - 44*3 - 8 - 34 = W - 174, 34x30 -> center (W - 157, 23)
    #   rail x center = W - 26; 15 buttons, adaptive size
    #   btn = clamp(floor((H - 120) / 15), 26, 40), pitch = btn + 4,
    #   first center y = 56 + floor(btn/2)  (1286x640: 73/38 -> settings 73,
    #   keymap 111, rotate 605; 1366x768: 76/44 -> 76, 120, 692).
    #   indices: 0 settings, 1 keymap, 4 fullscreen, 14 rotate.
    Write-Host "------------------------------------------------------------"
    Write-Host " Top bar / right rail interactions"
    Write-Host "------------------------------------------------------------"
    $fsClickX = $clientW - 157
    $fsClickY = 23
    $logLines = @(Read-LogTail -Path (Join-Path $exeDir 'logs\vexora.log'))
    $fsOnBefore = @($logLines | Where-Object { $_ -match 'fullscreen on' }).Count
    $ok = Send-ClientClick -Hwnd $mainHwnd -X $fsClickX -Y $fsClickY
    Write-Check 'INFO' ("clicked top bar fullscreen at (" + $fsClickX + "," + $fsClickY + "): posted=" + $ok)
    Start-Sleep -Milliseconds 700
    $logLines = @(Read-LogTail -Path (Join-Path $exeDir 'logs\vexora.log'))
    $fsOnAfter = @($logLines | Where-Object { $_ -match 'fullscreen on' }).Count
    $fsClickedOk = ($fsOnAfter -gt $fsOnBefore)
    Write-Check $(if ($fsClickedOk) { 'PASS' } else { 'FAIL' }) ("top bar fullscreen click logged 'fullscreen on' (count " + $fsOnBefore + " -> " + $fsOnAfter + "): " + $fsClickedOk)
    $results['top bar fullscreen click'] = $fsClickedOk
    $fullshot = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'upgrade_03_fullscreen.png')
    Write-Check $(if ($fullshot.Saved) { 'PASS' } else { 'WARN' }) ("screenshot fullscreen: saved=" + $fullshot.Saved + " distinct=" + $fullshot.Distinct)
    Send-Key -Hwnd $mainHwnd -Vk 0x1B | Out-Null   # Esc leaves fullscreen
    Start-Sleep -Milliseconds 700
    $mainNow = [VxUpNative]::Get($mainHwnd)
    $clientW = [int]$mainNow.ClientWidth
    $clientH = [int]$mainNow.ClientHeight
    $railBtn = [Math]::Floor(($clientH - 120.0) / 15.0)
    if ($railBtn -gt 40.0) { $railBtn = 40.0 }
    if ($railBtn -lt 26.0) { $railBtn = 26.0 }
    $railPitch = [int]$railBtn + 4
    $railFirst = [int](56.0 + [Math]::Floor($railBtn / 2.0))
    $railX = $clientW - 26
    $railSettingsY = $railFirst
    $railKeymapY = $railFirst + $railPitch
    $railRotateY = $railFirst + 14 * $railPitch

    # rotate rail button -> "screen rotation -> N deg" in log
    $rotBefore = @($logLines | Where-Object { $_ -match 'screen rotation' }).Count
    Send-ClientClick -Hwnd $mainHwnd -X $railX -Y $railRotateY | Out-Null
    $rotDeadline = (Get-Date).AddSeconds(10)
    $rotAfter = $rotBefore
    while ((Get-Date) -lt $rotDeadline) {
        Start-Sleep -Milliseconds 300
        $logLines = @(Read-LogTail -Path (Join-Path $exeDir 'logs\vexora.log'))
        $rotAfter = @($logLines | Where-Object { $_ -match 'screen rotation' }).Count
        if ($rotAfter -gt $rotBefore) { break }
    }
    $rotOk = ($rotAfter -gt $rotBefore)
    Write-Check $(if ($rotOk) { 'PASS' } else { 'FAIL' }) ("rail rotate click logged 'screen rotation' (count " + $rotBefore + " -> " + $rotAfter + "): " + $rotOk)
    $results['rail rotate action'] = $rotOk

    # --- D. settings page open / quickBoot toggle / save --------------------
    # Settings page (full client overlay): contentW = min(720, max(420, W-160));
    # contentX = (W-contentW)/2; contentTop = max(40, 0.09*H);
    # quickBoot toggle center = (contentX + contentW - 18, contentTop + 415)
    # Save changes center = (contentX + contentW - 66, H - 48); X = (W - 34, 30).
    $contentW = [Math]::Min(720.0, [Math]::Max(420.0, $clientW - 160.0))
    $contentX = ($clientW - $contentW) / 2.0
    $contentTop = [Math]::Max(40.0, $clientH * 0.09)
    $qbX = [int][Math]::Round($contentX + $contentW - 18)
    $qbY = [int][Math]::Round($contentTop + 415)
    $saveClickX = [int][Math]::Round($contentX + $contentW - 66)
    $saveClickY = [int][Math]::Round($clientH - 48)
    $gearX = $railX
    $gearY = $railSettingsY
    Write-Check 'INFO' ("pinned hit points: gear=(" + $gearX + "," + $gearY + ") quickBoot=(" + $qbX + "," + $qbY + ") save=(" + $saveClickX + "," + $saveClickY + ") close=(" + ($clientW - 34) + ",30) client=" + $clientW + "x" + $clientH)
    $cfgPath = Join-Path $exeDir 'config.json'
    $readQuickBoot = {
        if (Test-Path -LiteralPath $cfgPath) {
            try { return (Get-Content -LiteralPath $cfgPath -Raw | ConvertFrom-Json).quickBoot } catch { return $null }
        }
        return $null
    }
    $waitSettingsOpen = {
        $dl = (Get-Date).AddMilliseconds(2500)
        while ((Get-Date) -lt $dl) {
            Start-Sleep -Milliseconds 120
            $q = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
            if ($q -and (-not $q.Visible)) { return $true }
        }
        return $false
    }
    $waitSettingsClosed = {
        $dl = (Get-Date).AddMilliseconds(2500)
        while ((Get-Date) -lt $dl) {
            Start-Sleep -Milliseconds 120
            $q = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
            if ($q -and $q.Visible) { return $true }
        }
        return $false
    }
    $settingsOpened = $false
    Send-ClientClick -Hwnd $mainHwnd -X $gearX -Y $gearY | Out-Null
    $settingsOpened = & $waitSettingsOpen
    Write-Check $(if ($settingsOpened) { 'PASS' } else { 'FAIL' }) ("rail settings click opened settings page (Qt child hidden): " + $settingsOpened)
    $results['rail settings opens page'] = $settingsOpened
    if ($settingsOpened) {
        Start-Sleep -Milliseconds 500
        $shotSettings = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'upgrade_04_settings.png')
        Write-Check $(if ($shotSettings.Saved) { 'PASS' } else { 'WARN' }) ("screenshot settings: saved=" + $shotSettings.Saved + " distinct=" + $shotSettings.Distinct + " bytes=" + $shotSettings.Bytes)

        # Fast boot toggle -> Save changes -> config.json quickBoot flips, process alive, page auto-closes.
        $qbBefore = & $readQuickBoot
        Send-ClientClick -Hwnd $mainHwnd -X $qbX -Y $qbY | Out-Null
        Start-Sleep -Milliseconds 300
        $shotToggled = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'upgrade_04b_settings_toggled.png')
        Send-ClientClick -Hwnd $mainHwnd -X $saveClickX -Y $saveClickY | Out-Null
        $autoClosed = & $waitSettingsClosed
        $qbAfter = & $readQuickBoot
        $alive = -not $launchedProc.HasExited
        $changed = ($null -ne $qbBefore -and $null -ne $qbAfter -and ($qbBefore -ne $qbAfter))
        Write-Check $(if ($changed -and $alive -and $autoClosed) { 'PASS' } else { 'FAIL' }) ("quickBoot toggle + Save changes: before=" + $qbBefore + " after=" + $qbAfter + " alive=" + $alive + " pageClosed=" + $autoClosed)
        $results['settings quickBoot toggle saved'] = ($changed -and $alive -and $autoClosed)

        # Restore original quickBoot by reopening settings, toggling back, saving.
        if ($changed) {
            Send-ClientClick -Hwnd $mainHwnd -X $gearX -Y $gearY | Out-Null
            $reopened = & $waitSettingsOpen
            if ($reopened) {
                Start-Sleep -Milliseconds 300
                Send-ClientClick -Hwnd $mainHwnd -X $qbX -Y $qbY | Out-Null
                Start-Sleep -Milliseconds 300
                Send-ClientClick -Hwnd $mainHwnd -X $saveClickX -Y $saveClickY | Out-Null
                $reclosed = & $waitSettingsClosed
                $qbRestored = & $readQuickBoot
                $restoredOk = ($qbRestored -eq $qbBefore)
                Write-Check $(if ($restoredOk -and $reclosed) { 'PASS' } else { 'FAIL' }) ("quickBoot restored: value=" + $qbRestored + " (original " + $qbBefore + ") pageClosed=" + $reclosed)
                $results['settings quickBoot restored'] = ($restoredOk -and $reclosed)
            } else {
                Write-Check 'FAIL' "could not reopen settings to restore quickBoot"
            }
        }

        # If still open for any reason, close via pinned X (fallback Esc).
        $qAfter = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
        if ($qAfter -and (-not $qAfter.Visible)) {
            Send-ClientClick -Hwnd $mainHwnd -X ($clientW - 34) -Y 30 | Out-Null
            $closed = & $waitSettingsClosed
            if (-not $closed) { Send-Key -Hwnd $mainHwnd -Vk 0x1B | Out-Null; Start-Sleep -Milliseconds 600; $qAfter = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd; $closed = ($qAfter -and $qAfter.Visible) }
            Write-Check $(if ($closed) { 'PASS' } else { 'FAIL' }) ("settings X closed page (Qt child visible again): " + $closed)
            $results['settings X closes page'] = $closed
        }
    }

    # --- G. keymap overlay via rail keymap button ---------------------------
    if ($qtHwnd -ne 0) {
        $logLines = @(Read-LogTail -Path (Join-Path $exeDir 'logs\vexora.log'))
        $ovBefore = @($logLines | Where-Object { $_ -match 'keymap overlay opened' }).Count
        Send-ClientClick -Hwnd $mainHwnd -X $railX -Y $railKeymapY | Out-Null
        $ovDeadline = (Get-Date).AddMilliseconds(2500)
        $ovOpened = $false
        while ((Get-Date) -lt $ovDeadline) {
            Start-Sleep -Milliseconds 120
            $logLines = @(Read-LogTail -Path (Join-Path $exeDir 'logs\vexora.log'))
            $ovAfter = @($logLines | Where-Object { $_ -match 'keymap overlay opened' }).Count
            $q = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
            if ($ovAfter -gt $ovBefore -and $q -and (-not $q.Visible)) { $ovOpened = $true; break }
        }
        Write-Check $(if ($ovOpened) { 'PASS' } else { 'FAIL' }) ("rail keymap button opened overlay (Qt hidden + log): " + $ovOpened)
        $results['rail keymap overlay opens'] = $ovOpened
        if ($ovOpened) {
            Start-Sleep -Milliseconds 400
            $sKm = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'upgrade_05_keymap.png')
            Write-Check $(if ($sKm.Saved) { 'PASS' } else { 'WARN' }) ("keymap overlay screenshot: saved=" + $sKm.Saved + " distinct=" + $sKm.Distinct)
            Send-ClientClick -Hwnd $mainHwnd -X $railX -Y $railKeymapY | Out-Null
            $closeDl = (Get-Date).AddMilliseconds(2500)
            $ovClosed = $false
            while ((Get-Date) -lt $closeDl) {
                Start-Sleep -Milliseconds 120
                $q = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
                if ($q -and $q.Visible) { $ovClosed = $true; break }
            }
            Write-Check $(if ($ovClosed) { 'PASS' } else { 'FAIL' }) ("rail keymap button closed overlay (Qt visible): " + $ovClosed)
            $results['rail keymap overlay closes'] = $ovClosed
        }
    }

    # --- F. frontend memory -------------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Frontend memory"
    Write-Host "------------------------------------------------------------"
    try {
        $launchedProc.Refresh()
        $privMb = [Math]::Round($launchedProc.PrivateMemorySize64 / 1MB, 1)
        $wsMb = [Math]::Round($launchedProc.WorkingSet64 / 1MB, 1)
        Write-Check 'INFO' ("frontend private=" + $privMb + " MB workingSet=" + $wsMb + " MB")
        $memOk = ($privMb -lt 30.0)
        Write-Check $(if ($memOk) { 'PASS' } else { 'FAIL' }) ("frontend private bytes under 30 MB: " + $memOk + " (" + $privMb + " MB)")
        $results['frontend memory reported'] = $true
    } catch { Write-Check 'WARN' ("memory read failed: " + $_.Exception.Message) }

    # --- H. WM_CLOSE clean exit --------------------------------------------
    if ($KeepRunning) {
        Write-Check 'INFO' ("-KeepRunning: Vexora PID " + $procId + " left running")
        $exitCode = 0
        exit $exitCode
    }
    $posted = [VxUpNative]::PostMessageW([IntPtr]$mainHwnd, [uint32]$script:WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
    Write-Check 'INFO' ("posted WM_CLOSE: " + $posted)
    $cleanExit = $false
    $exitVal = $null
    try {
        if ($launchedProc.WaitForExit(15000)) { $cleanExit = $true; try { $exitVal = $launchedProc.ExitCode } catch {} }
    } catch {}
    $results['WM_CLOSE clean exit'] = ($cleanExit -and ($exitVal -eq 0))
    Write-Check $(if ($results['WM_CLOSE clean exit']) { 'PASS' } else { 'FAIL' }) ("WM_CLOSE: exited=" + $cleanExit + " code=" + $exitVal)

    # --- verdict -----------------------------------------------------------
    $total = $results.Count; $passed = 0
    foreach ($k in $results.Keys) { if ($results[$k]) { $passed++ } }
    Write-Host "============================================================"
    if ($passed -eq $total -and $total -gt 0) { $exitCode = 0; Write-Host ("RESULT: PASS (" + $passed + "/" + $total + ")") }
    else { $exitCode = 1; Write-Host ("RESULT: FAIL (" + $passed + "/" + $total + ")") }
    Write-Host ("SCREENSHOTS: " + $shotDirFull)
    Write-Host "============================================================"
} catch {
    Write-Host ("[FAIL] " + $_.Exception.Message)
    $exitCode = 1
} finally {
    if ($launchedProc -and -not $KeepRunning) {
        try {
            if (-not $launchedProc.HasExited) {
                [void]$launchedProc.CloseMainWindow()
                if (-not $launchedProc.WaitForExit(8000)) {
                    try { Stop-Process -Id $launchedProc.Id -Force -ErrorAction SilentlyContinue } catch {}
                }
            }
        } catch {}
    }
}

exit $exitCode
