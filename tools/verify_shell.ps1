# verify_shell.ps1 - VEXORA Emulator automated shell / embedding smoke verification.
# Target: Windows PowerShell 5.1.
#
# What it checks:
#   1. Finds and launches Vexora.exe, waits up to -WindowWaitSec (8s) for the main
#      window titled *VEXORA*, reports the process id.
#   2. Polls (up to -EmbedWaitSec, default 30s) for the VexoraViewportHost child
#      window and the reparented Qt emulator window (class contains 'Qt', title
#      contains 'Android Emulator'). Critical: both visible, inside the Vexora main
#      client area, at least 600x300, and the Qt window fills the host window.
#   3. Critical: no visible top-level Qt toolbar ('Emulator' / class containing
#      'ToolSaveBits') and no visible top-level Android Emulator window remain on
#      the desktop while Vexora is running.
#   4. Reports embedding lines from <exeDir>\logs\vexora.log tail.
#   5. Optional adb sanity: devices + getprop sys.boot_completed, with timeouts.
#   6. Optional screenshot of the Vexora main window -> $env:TEMP\vexora_verify.png
#      (PrintWindow -> BitBlt -> CopyFromScreen fallbacks).
#
# Exit code 0 only when all three critical checks pass.
# The script never launches or kills an emulator itself. By default it closes the
# Vexora process it started at the end (normal WM_CLOSE); pass -KeepRunning to leave it.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_shell.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_shell.ps1 -ExePath "C:\path\Vexora.exe" -EmbedWaitSec 60

[CmdletBinding()]
param(
    [string]$ExePath = "",
    [int]$WindowWaitSec = 8,
    [int]$EmbedWaitSec = 30,
    [switch]$SkipAdb,
    [switch]$SkipScreenshot,
    [switch]$KeepRunning
)

$ErrorActionPreference = 'Continue'

# ---------------------------------------------------------------------------
# Native helpers (P/Invoke): window tree snapshot, rects, capture primitives.
# ---------------------------------------------------------------------------
$nativeCode = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public class VxWindowInfo {
    public long Hwnd;
    public uint Pid;
    public string ClassName = "";
    public string Title = "";
    public bool Visible;
    public bool TopLevel;
    public bool Minimized;
    public long Parent;
    public long Owner;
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

public static class VxNative {
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }

    [StructLayout(LayoutKind.Sequential)]
    public struct POINT { public int X; public int Y; }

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
    [DllImport("user32.dll")] private static extern IntPtr GetWindow(IntPtr hWnd, uint uCmd);
    [DllImport("user32.dll")] private static extern int GetWindowLongW(IntPtr hWnd, int nIndex);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
    [DllImport("user32.dll")] public static extern IntPtr GetWindowDC(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr hWnd, IntPtr hDC);
    [DllImport("gdi32.dll")] public static extern bool BitBlt(IntPtr hdcDest, int nXDest, int nYDest, int nWidth, int nHeight, IntPtr hdcSrc, int nXSrc, int nYSrc, uint dwRop);

    private static VxWindowInfo Describe(IntPtr hWnd) {
        VxWindowInfo w = new VxWindowInfo();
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
        w.Owner = GetWindow(hWnd, 4).ToInt64();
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

    public static VxWindowInfo[] AllWindows() {
        List<VxWindowInfo> list = new List<VxWindowInfo>();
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

    public static VxWindowInfo[] Children(long parent) {
        List<VxWindowInfo> list = new List<VxWindowInfo>();
        IntPtr p = new IntPtr(parent);
        if (!IsWindow(p)) return list.ToArray();
        EnumChildWindows(p, delegate(IntPtr h, IntPtr l) {
            list.Add(Describe(h));
            return true;
        }, IntPtr.Zero);
        return list.ToArray();
    }

    public static VxWindowInfo Get(long hwnd) {
        IntPtr p = new IntPtr(hwnd);
        if (!IsWindow(p)) return null;
        return Describe(p);
    }

    public static long ParentOf(long hwnd) {
        return GetParent(new IntPtr(hwnd)).ToInt64();
    }
}
'@

try {
    [void][VxNative]::SetProcessDPIAware()
} catch {}
if (-not ('VxNative' -as [type])) {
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

function Format-Rect {
    param($W)
    return ("({0},{1})-({2},{3}) {4}x{5}" -f $W.Left, $W.Top, $W.Right, $W.Bottom, $W.Width, $W.Height)
}

function Format-Window {
    param($W)
    return ("hwnd=0x{0:X} pid={1} class='{2}' title='{3}' visible={4} top={5} minimized={6} rect={7} parent=0x{8:X}" -f `
        [long]$W.Hwnd, $W.Pid, $W.ClassName, $W.Title, $W.Visible, $W.TopLevel, $W.Minimized, (Format-Rect $W), [long]$W.Parent)
}

function Test-RectInside {
    param([int]$L, [int]$T, [int]$R, [int]$B, [int]$CL, [int]$CT, [int]$CR, [int]$CB, [int]$Tol = 2)
    if ($L -lt ($CL - $Tol)) { return $false }
    if ($T -lt ($CT - $Tol)) { return $false }
    if ($R -gt ($CR + $Tol)) { return $false }
    if ($B -gt ($CB + $Tol)) { return $false }
    return $true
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

# Evaluate the embedded-window state from a window snapshot.
function Evaluate-Embedding {
    param([long]$MainHwnd, $Windows)

    $res = [pscustomobject]@{
        MainFound   = $false
        Main        = $null
        Host        = $null
        HostVisible = $false
        HostInside  = $false
        HostSizeOk  = $false
        Qt          = $null
        QtCandidates = @()
        OtherQtCandidates = @()
        QtVisible   = $false
        QtUnderHost = $false
        QtInside    = $false
        QtSizeOk    = $false
        QtFillsHost = $false
        Ok          = $false
    }

    $map = @{}
    foreach ($w in $Windows) { $map[[long]$w.Hwnd] = $w }

    if (-not $map.ContainsKey($MainHwnd)) { return $res }
    $main = $map[$MainHwnd]
    $res.Main = $main
    $res.MainFound = $true

    # 1) Vexora child host window (direct child of the main window).
    foreach ($w in $Windows) {
        if ($w.ClassName -eq 'VexoraViewportHost' -and [long]$w.Parent -eq $MainHwnd) {
            $res.Host = $w
            break
        }
    }
    if ($res.Host) {
        $h = $res.Host
        $res.HostVisible = [bool]$h.Visible
        $res.HostInside = Test-RectInside -L $h.Left -T $h.Top -R $h.Right -B $h.Bottom `
            -CL $main.ClientLeft -CT $main.ClientTop -CR $main.ClientRight -CB $main.ClientBottom -Tol 2
        $res.HostSizeOk = ($h.Width -ge 600 -and $h.Height -ge 300)
    }

    # 2) Reparented Qt emulator window: class contains 'Qt', title contains 'Android Emulator'.
    #    Only windows inside this Vexora main window (or one of its descendant emulator
    #    processes) count - other running Vexora instances are ignored here.
    $cands = @()
    $otherCands = @()
    foreach ($w in $Windows) {
        if (($w.ClassName -match 'Qt') -and ($w.Title -match 'Android Emulator')) {
            $inMain = Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor $MainHwnd
            if ($inMain) { $cands += $w } else { $otherCands += $w }
        }
    }
    $res.QtCandidates = $cands
    $res.OtherQtCandidates = $otherCands

    # Prefer the largest candidate under the host window, else the largest under main.
    $qt = $null
    $qtUnderHost = $false
    foreach ($c in $cands) {
        $under = $false
        if ($res.Host) { $under = Test-Ancestor -Map $map -Child ([long]$c.Hwnd) -Ancestor ([long]$res.Host.Hwnd) }
        if ($under) {
            if (-not $qtUnderHost -or (($c.Width * $c.Height) -gt ($qt.Width * $qt.Height))) { $qt = $c; $qtUnderHost = $true }
        } elseif (-not $qtUnderHost) {
            if (-not $qt -or (($c.Width * $c.Height) -gt ($qt.Width * $qt.Height))) { $qt = $c }
        }
    }
    $res.Qt = $qt

    if ($qt) {
        $res.QtVisible = [bool]$qt.Visible
        if ($res.Host) {
            $res.QtUnderHost = Test-Ancestor -Map $map -Child ([long]$qt.Hwnd) -Ancestor ([long]$res.Host.Hwnd)
            $dw = [Math]::Abs($qt.Width - $res.Host.Width)
            $dh = [Math]::Abs($qt.Height - $res.Host.Height)
            $dl = [Math]::Abs($qt.Left - $res.Host.Left)
            $dt = [Math]::Abs($qt.Top - $res.Host.Top)
            $res.QtFillsHost = ($res.QtUnderHost -and $dw -le 4 -and $dh -le 4 -and $dl -le 4 -and $dt -le 4)
        }
        $res.QtInside = Test-RectInside -L $qt.Left -T $qt.Top -R $qt.Right -B $qt.Bottom `
            -CL $main.ClientLeft -CT $main.ClientTop -CR $main.ClientRight -CB $main.ClientBottom -Tol 2
        $res.QtSizeOk = ($qt.Width -ge 600 -and $qt.Height -ge 300)
    }

    $res.Ok = ($res.MainFound -and $null -ne $res.Host -and $res.HostVisible -and $res.HostInside -and $res.HostSizeOk -and
               $null -ne $qt -and $res.QtVisible -and $res.QtUnderHost -and $res.QtInside -and $res.QtSizeOk -and $res.QtFillsHost)
    return $res
}

# Visible top-level Qt toolbar / stray emulator windows on the desktop.
function Get-StrayWindows {
    param($Windows)
    $out = @()
    foreach ($w in $Windows) {
        if (-not $w.TopLevel) { continue }
        if (-not $w.Visible) { continue }
        $cls = [string]$w.ClassName
        $title = ([string]$w.Title).Trim()
        $isQtToolbar = ($cls -match 'ToolSaveBits') -or (($cls -match 'Qt') -and ($title -match '^Emulator$'))
        $isTopQtEmulator = ($cls -match 'Qt') -and ($title -match 'Android Emulator')
        if ($isQtToolbar -or $isTopQtEmulator) { $out += $w }
    }
    return $out
}

function Read-LogTail {
    param([string]$Path, [int]$MaxBytes = 131072)
    if (-not (Test-Path -LiteralPath $Path)) { return $null }
    try {
        $fs = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        try {
            if ($fs.Length -gt $MaxBytes) { [void]$fs.Seek($fs.Length - $MaxBytes, [System.IO.SeekOrigin]::Begin) }
            $sr = New-Object System.IO.StreamReader -ArgumentList $fs, ([System.Text.Encoding]::UTF8), $true
            $text = $sr.ReadToEnd()
            $sr.Dispose()
        } finally {
            $fs.Dispose()
        }
        return @($text -split "`r?`n")
    } catch {
        return $null
    }
}

function Invoke-WithTimeout {
    param([string]$FilePath, [string]$Arguments, [int]$TimeoutMs = 8000)
    $result = [pscustomobject]@{ TimedOut = $false; ExitCode = -1; Output = ""; Error = "" }
    try {
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = $FilePath
        $psi.Arguments = $Arguments
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $psi.CreateNoWindow = $true
        $p = New-Object System.Diagnostics.Process
        $p.StartInfo = $psi
        [void]$p.Start()
        $outTask = $p.StandardOutput.ReadToEndAsync()
        $errTask = $p.StandardError.ReadToEndAsync()
        if (-not $p.WaitForExit($TimeoutMs)) {
            $result.TimedOut = $true
            try { $p.Kill() } catch {}
            return $result
        }
        $result.ExitCode = $p.ExitCode
        try { $result.Output = $outTask.Result } catch {}
        try { $result.Error = $errTask.Result } catch {}
    } catch {
        $result.Error = $_.Exception.Message
    }
    return $result
}

function Test-BitmapBlank {
    param($Bitmap)
    $first = $null
    $stepX = [Math]::Max(1, [int]($Bitmap.Width / 16))
    $stepY = [Math]::Max(1, [int]($Bitmap.Height / 16))
    for ($y = 0; $y -lt $Bitmap.Height; $y += $stepY) {
        for ($x = 0; $x -lt $Bitmap.Width; $x += $stepX) {
            $px = $Bitmap.GetPixel($x, $y).ToArgb()
            if ($null -eq $first) { $first = $px }
            elseif ($px -ne $first) { return $false }
        }
    }
    return $true
}

function Save-WindowScreenshot {
    param([long]$Hwnd, [string]$OutPath)
    $res = [pscustomobject]@{ Saved = $false; Method = ""; Reason = ""; Path = $OutPath; Width = 0; Height = 0 }
    try {
        Add-Type -AssemblyName System.Drawing -ErrorAction Stop
        $w = [VxNative]::Get($Hwnd)
        if (-not $w) { $res.Reason = 'window handle no longer valid'; return $res }
        if ($w.Minimized) { $res.Reason = 'window is minimized'; return $res }
        $width = $w.Width
        $height = $w.Height
        if ($width -lt 8 -or $height -lt 8) { $res.Reason = 'window too small'; return $res }
        $res.Width = $width
        $res.Height = $height

        $bmp = New-Object System.Drawing.Bitmap -ArgumentList $width, $height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            # 1) PrintWindow with PW_RENDERFULLCONTENT
            $hdc = $g.GetHdc()
            $ok = $false
            try { $ok = [VxNative]::PrintWindow([IntPtr]$Hwnd, $hdc, 2) } finally { $g.ReleaseHdc($hdc) }
            if ($ok -and -not (Test-BitmapBlank $bmp)) {
                $res.Method = 'PrintWindow'
            } else {
                # 2) BitBlt from the window DC
                $g.Clear([System.Drawing.Color]::Black)
                $hdc = $g.GetHdc()
                $srcDc = [VxNative]::GetWindowDC([IntPtr]$Hwnd)
                try {
                    if ($srcDc -ne [IntPtr]::Zero) {
                        [void][VxNative]::BitBlt($hdc, 0, 0, $width, $height, $srcDc, 0, 0, 0x00CC0020)
                    }
                } finally {
                    if ($srcDc -ne [IntPtr]::Zero) { [void][VxNative]::ReleaseDC([IntPtr]$Hwnd, $srcDc) }
                    $g.ReleaseHdc($hdc)
                }
                if (-not (Test-BitmapBlank $bmp)) {
                    $res.Method = 'BitBlt'
                } else {
                    # 3) Last resort: copy the pixels currently on screen for the window rect.
                    try {
                        $g.CopyFromScreen($w.Left, $w.Top, 0, 0, (New-Object System.Drawing.Size -ArgumentList $width, $height))
                        if (-not (Test-BitmapBlank $bmp)) { $res.Method = 'CopyFromScreen' }
                        else { $res.Method = 'CopyFromScreen(blank)' }
                    } catch {
                        $res.Reason = 'capture failed: ' + $_.Exception.Message
                    }
                }
            }
            if ($res.Method) {
                $dir = Split-Path -Parent $OutPath
                if ($dir -and -not (Test-Path -LiteralPath $dir)) {
                    New-Item -ItemType Directory -Path $dir -Force | Out-Null
                }
                $bmp.Save($OutPath, [System.Drawing.Imaging.ImageFormat]::Png)
                $res.Saved = $true
            }
        } finally {
            $g.Dispose()
            $bmp.Dispose()
        }
    } catch {
        $res.Reason = $_.Exception.Message
    }
    return $res
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
$launchedProc = $null
$exitCode = 1

try {
    Write-Host "============================================================"
    Write-Host " VEXORA Emulator - shell verification"
    Write-Host "============================================================"

    # --- resolve exe -------------------------------------------------------
    $exeCandidates = @()
    if ($ExePath) {
        $exeCandidates += [System.IO.Path]::GetFullPath($ExePath)
    } else {
        $exeCandidates += [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\dist\Vexora.exe'))
        $exeCandidates += [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\build-mingw\Vexora.exe'))
    }
    $exe = $null
    foreach ($c in $exeCandidates) {
        if (Test-Path -LiteralPath $c) { $exe = $c; break }
    }
    if (-not $exe) {
        Write-Check 'FAIL' ("Vexora.exe not found (tried: " + ($exeCandidates -join '; ') + ")")
        $exitCode = 1
        throw "exe-not-found"
    }
    $exeDir = Split-Path -Parent $exe
    Write-Check 'INFO' ("exe: " + $exe)

    # --- launch ------------------------------------------------------------
    $launchedProc = Start-Process -FilePath $exe -WorkingDirectory $exeDir -PassThru
    $procId = $launchedProc.Id
    Write-Check 'PASS' ("process launched: PID " + $procId)

    # --- wait for main window titled VEXORA (up to WindowWaitSec) ----------
    $mainInfo = $null
    $mainFallback = $null
    $deadline = (Get-Date).AddSeconds($WindowWaitSec)
    $exitedEarly = $false
    while ((Get-Date) -lt $deadline) {
        try {
            if ($launchedProc.HasExited) { $exitedEarly = $true; break }
        } catch {}
        # Preferred signal: Process.MainWindowHandle / MainWindowTitle
        try {
            $launchedProc.Refresh()
            $hnd = $launchedProc.MainWindowHandle
            $ttl = $launchedProc.MainWindowTitle
            if ($hnd -ne [IntPtr]::Zero -and $ttl -match 'VEXORA') {
                $wi = [VxNative]::Get($hnd.ToInt64())
                if ($wi -and $wi.Pid -eq $procId) {
                    if ($wi.Visible) { $mainInfo = $wi; break }
                    if (-not $mainFallback) { $mainFallback = $wi }
                }
            }
        } catch {}
        # Enumeration fallback (covers MainWindowTitle not populating in time)
        try {
            $snap = [VxNative]::AllWindows()
            $hit = $snap | Where-Object { $_.Pid -eq $procId -and $_.TopLevel -and ($_.Title -match 'VEXORA') } | Select-Object -First 1
            if ($hit) {
                if ($hit.Visible) { $mainInfo = $hit; break }
                if (-not $mainFallback) { $mainFallback = $hit }
            }
        } catch {}
        Start-Sleep -Milliseconds 200
    }
    if (-not $mainInfo -and $mainFallback) {
        $mainInfo = $mainFallback
        Write-Check 'WARN' "main window found but still not visible after wait"
    }

    $winOk = $false
    if ($mainInfo) {
        $winOk = $true
        Write-Check 'PASS' ("main window found: " + (Format-Window $mainInfo))
        Write-Check 'INFO' ("main client area: {0}x{1} at ({2},{3})" -f $mainInfo.ClientWidth, $mainInfo.ClientHeight, $mainInfo.ClientLeft, $mainInfo.ClientTop)
    } else {
        if ($exitedEarly) {
            Write-Check 'FAIL' ("Vexora exited before creating its main window (exit code " + $launchedProc.ExitCode + ")")
        } else {
            Write-Check 'FAIL' ("main window titled 'VEXORA' not found within " + $WindowWaitSec + "s (PID " + $procId + ")")
        }
        $exitCode = 1
        throw "no-main-window"
    }

    $mainHwnd = [long]$mainInfo.Hwnd

    # --- wait for host + embedded Qt window --------------------------------
    $embed = $null
    $embedDeadline = (Get-Date).AddSeconds($EmbedWaitSec)
    $snapWindows = @()
    $procGone = $false
    while ($true) {
        $snapWindows = [VxNative]::AllWindows()
        $embed = Evaluate-Embedding -MainHwnd $mainHwnd -Windows $snapWindows
        if ($embed.Ok) { break }
        try { if ($launchedProc.HasExited) { $procGone = $true; break } } catch {}
        if ((Get-Date) -ge $embedDeadline) { break }
        Start-Sleep -Milliseconds 500
    }

    Write-Host "------------------------------------------------------------"
    Write-Host " Embedding check (waited up to $EmbedWaitSec s)"
    Write-Host "------------------------------------------------------------"

    if ($embed.Host) {
        $h = $embed.Host
        $status = 'PASS'
        if (-not ($embed.HostVisible -and $embed.HostInside -and $embed.HostSizeOk)) { $status = 'FAIL' }
        Write-Check $status ("host window: " + (Format-Window $h))
        Write-Check $(if ($embed.HostVisible) { 'PASS' } else { 'FAIL' }) ("host window visible: " + $embed.HostVisible)
        Write-Check $(if ($embed.HostInside) { 'PASS' } else { 'FAIL' }) ("host rect inside main client area: " + $embed.HostInside)
        Write-Check $(if ($embed.HostSizeOk) { 'PASS' } else { 'FAIL' }) ("host size >= 600x300: " + $embed.HostSizeOk + (" ({0}x{1})" -f $h.Width, $h.Height))
    } else {
        Write-Check 'FAIL' "host window (class 'VexoraViewportHost', child of main) not found"
    }

    if ($embed.Qt) {
        $q = $embed.Qt
        Write-Check 'INFO' ("Qt window: " + (Format-Window $q))
        Write-Check $(if ($embed.QtVisible) { 'PASS' } else { 'FAIL' }) ("Qt window visible: " + $embed.QtVisible)
        Write-Check $(if ($embed.QtUnderHost) { 'PASS' } else { 'FAIL' }) ("Qt window reparented under host: " + $embed.QtUnderHost)
        Write-Check $(if ($embed.QtInside) { 'PASS' } else { 'FAIL' }) ("Qt rect inside main client area: " + $embed.QtInside)
        Write-Check $(if ($embed.QtSizeOk) { 'PASS' } else { 'FAIL' }) ("Qt size >= 600x300: " + $embed.QtSizeOk + (" ({0}x{1})" -f $q.Width, $q.Height))
        Write-Check $(if ($embed.QtFillsHost) { 'PASS' } else { 'FAIL' }) ("Qt fills host viewport rect (tolerance 4px): " + $embed.QtFillsHost)
    } else {
        $candCount = @($embed.QtCandidates).Count
        $otherCount = @($embed.OtherQtCandidates).Count
        Write-Check 'FAIL' ("embedded Qt emulator window (class contains 'Qt', title contains 'Android Emulator') not found under this Vexora window; candidates=" + $candCount + ", other-instance Qt windows=" + $otherCount)
    }

    $embedOk = [bool]$embed.Ok
    Write-Check $(if ($embedOk) { 'PASS' } else { 'FAIL' }) ("critical: child host + embedded Qt emulator fill viewport: " + $embedOk)

    if (-not $embedOk) {
        if ($procGone) { Write-Check 'FAIL' "Vexora process exited while waiting for embedding" }
        if (@($embed.OtherQtCandidates).Count -gt 0) {
            Write-Check 'INFO' "Qt emulator windows exist but belong to a different top-level window (other Vexora instance?):"
            foreach ($o in $embed.OtherQtCandidates) { Write-Host ("       " + (Format-Window $o)) }
        }
        Write-Check 'INFO' "diagnostic windows (Qt / ViewportHost / Vexora / Emulator):"
        $interesting = @($snapWindows | Where-Object {
            ($_.ClassName -match 'Qt|ViewportHost|Vexora') -or ($_.Title -match 'Android Emulator|Vexora|Emulator')
        } | Select-Object -First 30)
        if ($interesting.Count -eq 0) {
            Write-Host "       (none)"
        } else {
            foreach ($w in $interesting) { Write-Host ("       " + (Format-Window $w)) }
        }
    }

    # --- stray top-level Qt toolbar / stray emulator window ----------------
    # Vexora re-hides stray Qt chrome on a ~400ms tick, so give transient toolbars
    # a short settle window and fail only if one is still visible at the end.
    $stray = @()
    $strayDeadline = (Get-Date).AddSeconds(3)
    while ($true) {
        $freshWindows = [VxNative]::AllWindows()
        $stray = @(Get-StrayWindows -Windows $freshWindows)
        if ($stray.Count -eq 0) { break }
        if ((Get-Date) -ge $strayDeadline) { break }
        Start-Sleep -Milliseconds 300
    }
    if ($stray.Count -eq 0) {
        $strayOk = $true
        Write-Check 'PASS' "critical: no stray visible top-level Qt toolbar ('Emulator' / ToolSaveBits) on desktop: True"
    } else {
        $strayOk = $false
        Write-Check 'FAIL' ("critical: stray visible top-level Qt window(s) on desktop: " + $stray.Count)
        foreach ($s in $stray) { Write-Host ("       " + (Format-Window $s)) }
    }

    # --- log tail ----------------------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Log evidence"
    Write-Host "------------------------------------------------------------"
    $logPath = Join-Path $exeDir 'logs\vexora.log'
    if (-not (Test-Path -LiteralPath $logPath)) {
        Write-Check 'WARN' ("log file not found: " + $logPath)
    } else {
        $lines = Read-LogTail -Path $logPath
        if ($null -eq $lines) {
            Write-Check 'WARN' ("could not read log (locked?): " + $logPath)
        } else {
            $nonEmpty = @($lines | Where-Object { $_ -and $_.Trim().Length -gt 0 })
            $patterns = @(
                'engine: embedded emulator window',
                'Android boot completed',
                'engine: launching',
                'engine: stopped',
                'engine: emulator exited',
                'engine: timed out',
                'engine failed',
                'engine: failed',
                'touch injection',
                'VEXORA Emulator started'
            )
            $hitLines = @($nonEmpty | Where-Object {
                $line = $_
                $matched = $false
                foreach ($p in $patterns) { if ($line -like "*$p*") { $matched = $true; break } }
                $matched
            })
            if ($hitLines.Count -gt 0) {
                Write-Check 'INFO' ("log: " + $logPath + " (" + $nonEmpty.Count + " recent lines, " + $hitLines.Count + " matching)")
                $lastHits = @($hitLines | Select-Object -Last 12)
                foreach ($l in $lastHits) { Write-Host ("       " + $l) }
            } else {
                Write-Check 'INFO' ("log: " + $logPath + " (" + $nonEmpty.Count + " recent lines, no engine embedding lines yet)")
            }
            $embedLineHit = @($hitLines | Where-Object { $_ -like '*engine: embedded emulator window*' }).Count
            $bootLineHit = @($hitLines | Where-Object { $_ -like '*Android boot completed*' }).Count
            Write-Check $(if ($embedLineHit -gt 0) { 'PASS' } else { 'INFO' }) ("log contains 'engine: embedded emulator window': " + ($embedLineHit -gt 0) + " (tail hits: " + $embedLineHit + ")")
            Write-Check 'INFO' ("log contains 'Android boot completed': " + ($bootLineHit -gt 0) + " (tail hits: " + $bootLineHit + ")")
            $tail = @($nonEmpty | Select-Object -Last 6)
            if ($tail.Count -gt 0) {
                Write-Host "       -- last log lines --"
                foreach ($l in $tail) { Write-Host ("       " + $l) }
            }
        }
    }

    # --- optional adb check ------------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " ADB check (optional)"
    Write-Host "------------------------------------------------------------"
    if ($SkipAdb) {
        Write-Check 'INFO' "adb check skipped (-SkipAdb)"
    } else {
        $adbCandidates = @()
        $d0 = $exeDir
        $d1 = Split-Path -Parent $d0
        $d2 = ''
        if ($d1) { $d2 = Split-Path -Parent $d1 }
        foreach ($base in @($d0, $d1, $d2)) {
            if ($base) { $adbCandidates += (Join-Path $base 'engine\platform-tools\adb.exe') }
        }
        $adbPath = $null
        foreach ($c in $adbCandidates) {
            $full = [System.IO.Path]::GetFullPath($c)
            if (Test-Path -LiteralPath $full) { $adbPath = $full; break }
        }
        if (-not $adbPath) {
            Write-Check 'INFO' "adb.exe not found under engine\platform-tools - skipped"
        } else {
            Write-Check 'INFO' ("adb: " + $adbPath)
            $devRes = Invoke-WithTimeout -FilePath $adbPath -Arguments 'devices' -TimeoutMs 10000
            if ($devRes.TimedOut) {
                Write-Check 'WARN' "adb devices timed out after 10s - adb may be hung (client killed)"
            } elseif ($devRes.ExitCode -ne 0) {
                Write-Check 'WARN' ("adb devices failed (exit " + $devRes.ExitCode + "): " + ($devRes.Error + $devRes.Output).Trim())
            } else {
                $serials = @()
                foreach ($line in @($devRes.Output -split "`r?`n")) {
                    if ($line -match '^\s*(\S+)\s+device(\s|$)') { $serials += $Matches[1] }
                }
                if ($serials.Count -eq 0) {
                    Write-Check 'WARN' "adb devices: no device in 'device' state (emulator offline or not running)"
                    $devOut = ($devRes.Output -split "`r?`n" | Where-Object { $_.Trim().Length -gt 0 } | Select-Object -First 6)
                    foreach ($l in $devOut) { Write-Host ("       " + $l) }
                } else {
                    Write-Check 'PASS' ("adb devices: " + ($serials -join ', '))
                    $serial = $serials[0]
                    if ($serials -contains 'emulator-5554') { $serial = 'emulator-5554' }
                    $bootRes = Invoke-WithTimeout -FilePath $adbPath -Arguments ("-s " + $serial + " shell getprop sys.boot_completed") -TimeoutMs 6000
                    if ($bootRes.TimedOut) {
                        Write-Check 'WARN' ("adb shell getprop sys.boot_completed timed out after 6s on " + $serial + " - adb may be hung (client killed)")
                    } elseif ($bootRes.ExitCode -ne 0) {
                        Write-Check 'WARN' ("adb getprop failed on " + $serial + " (exit " + $bootRes.ExitCode + "): " + ($bootRes.Error + $bootRes.Output).Trim())
                    } else {
                        $bootVal = ([string]$bootRes.Output).Trim()
                        if ($bootVal -like '1*') {
                            Write-Check 'PASS' ("adb sys.boot_completed=1 (" + $serial + ")")
                        } else {
                            Write-Check 'WARN' ("adb sys.boot_completed='" + $bootVal + "' (" + $serial + ") - device online but not booted yet")
                        }
                    }
                }
            }
        }
    }

    # --- optional screenshot ----------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Screenshot (optional)"
    Write-Host "------------------------------------------------------------"
    if ($SkipScreenshot) {
        Write-Check 'INFO' "screenshot skipped (-SkipScreenshot)"
    } else {
        $shotPath = Join-Path $env:TEMP 'vexora_verify.png'
        $shot = Save-WindowScreenshot -Hwnd $mainHwnd -OutPath $shotPath
        if ($shot.Saved) {
            Write-Check 'PASS' ("screenshot saved: " + $shot.Path + " (" + $shot.Width + "x" + $shot.Height + ", method " + $shot.Method + ")")
            if ($shot.Method -like '*blank*') {
                Write-Check 'WARN' "screenshot appears blank (window composited by GPU / obscured)"
            }
        } else {
            Write-Check 'WARN' ("screenshot not saved: " + $shot.Reason)
        }
    }

    # --- verdict -----------------------------------------------------------
    Write-Host "============================================================"
    $passedCount = 0
    if ($winOk) { $passedCount++ }
    if ($embedOk) { $passedCount++ }
    if ($strayOk) { $passedCount++ }
    Write-Check $(if ($winOk) { 'PASS' } else { 'FAIL' }) "critical 1/3: Vexora main window created"
    Write-Check $(if ($embedOk) { 'PASS' } else { 'FAIL' }) "critical 2/3: child host + embedded Qt emulator fill viewport"
    Write-Check $(if ($strayOk) { 'PASS' } else { 'FAIL' }) "critical 3/3: no stray top-level Qt toolbar"
    if ($winOk -and $embedOk -and $strayOk) {
        $exitCode = 0
        Write-Host ("RESULT: PASS (" + $passedCount + "/3 critical checks passed)")
    } else {
        $exitCode = 1
        Write-Host ("RESULT: FAIL (" + $passedCount + "/3 critical checks passed)")
    }
    Write-Host "============================================================"
} catch {
    if ($_.Exception.Message -eq 'exe-not-found' -or $_.Exception.Message -eq 'no-main-window') {
        Write-Host "============================================================"
        Write-Host "RESULT: FAIL"
        Write-Host "============================================================"
        $exitCode = 1
    } else {
        Write-Host ("[FAIL] unexpected error: " + $_.Exception.Message)
        if ($_.ScriptStackTrace) { Write-Host ("       " + ($_.ScriptStackTrace -replace "`r?`n", " | ")) }
        $exitCode = 1
    }
} finally {
    if ($launchedProc) {
        if ($KeepRunning) {
            try {
                if (-not $launchedProc.HasExited) {
                    Write-Host ("[INFO] -KeepRunning: Vexora (PID " + $launchedProc.Id + ") left running")
                }
            } catch {}
        } else {
            try {
                if (-not $launchedProc.HasExited) {
                    [void]$launchedProc.CloseMainWindow()
                    if (-not $launchedProc.WaitForExit(10000)) {
                        Write-Host ("[WARN] Vexora (PID " + $launchedProc.Id + ") did not exit after WM_CLOSE - forcing stop")
                        try { Stop-Process -Id $launchedProc.Id -Force -ErrorAction SilentlyContinue } catch {}
                    } else {
                        Write-Host ("[INFO] Vexora (PID " + $launchedProc.Id + ") closed")
                    }
                }
            } catch {
                Write-Host ("[WARN] cleanup error: " + $_.Exception.Message)
            }
        }
    }
}

exit $exitCode
