# verify_fullscreen.ps1 - VEXORA Emulator fullscreen (F11 / Esc) verification.
# Target: Windows PowerShell 5.1. ASCII-only.
#
# Flow:
#   1. Launch Vexora.exe (param -ExePath; default ..\dist\Vexora.exe, fallback
#      ..\build-mingw\Vexora.exe), wait up to 8s for the main window titled VEXORA.
#   2. Wait up to -WaitSec (default 40s) for the embedded Qt emulator window inside
#      the VexoraViewportHost child (visible, Qt fills host, >= 600x300).
#   3. Record the windowed rect + GWL_STYLE as baseline.
#   4. Post F11 (WM_KEYDOWN, VK 0x7A) to the main window and assert:
#        - main window rect == MonitorFromWindow rcMonitor
#        - GWL_STYLE contains WS_CLIPCHILDREN (0x02000000)
#        - ViewportHost + reparented Qt emulator child visible and filling the window
#          (Qt rect matches host within 4px, host covers the fullscreen canvas)
#        - PrintWindow(main, PW_RENDERFULLCONTENT) is non-blank (pixel variance +
#          PNG byte size reported; saved to $env:TEMP\vexora_fullscreen.png)
#        - no stray visible top-level Qt toolbar ('Emulator' / ToolSaveBits)
#   5. Post Esc (WM_KEYDOWN, VK 0x1B) and assert the windowed state is restored:
#        - main rect back to the baseline windowed rect (tolerance 2px)
#        - GWL_STYLE contains WS_THICKFRAME (0x00040000) and keeps WS_CLIPCHILDREN
#        - no stray visible top-level Qt toolbar
#   6. Post WM_CLOSE and assert the process exits cleanly (exit code 0).
#
# Exit code 0 only if every assertion passes. The script never launches or kills
# an emulator directly; it only drives the Vexora shell window it started.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_fullscreen.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_fullscreen.ps1 -ExePath "C:\path\Vexora.exe" -WaitSec 40

[CmdletBinding()]
param(
    [string]$ExePath = "",
    [int]$WaitSec = 40
)

$ErrorActionPreference = 'Continue'

$script:WS_CLIPCHILDREN = 0x02000000
$script:WS_THICKFRAME   = 0x00040000
$script:WS_POPUP        = 0x80000000
$script:WM_KEYDOWN      = 0x0100
$script:WM_KEYUP        = 0x0101
$script:WM_CLOSE        = 0x0010
$script:VK_F11          = 0x7A
$script:VK_ESCAPE       = 0x1B

# ---------------------------------------------------------------------------
# P/Invoke helpers
# ---------------------------------------------------------------------------
$nativeCode = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public class VxFsWindowInfo {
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

public class VxFsMonitorRect {
    public bool Ok;
    public int Left;
    public int Top;
    public int Right;
    public int Bottom;
}

public static class VxFsNative {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X; public int Y; }
    [StructLayout(LayoutKind.Sequential)] public struct MONITORINFO { public int cbSize; public RECT rcMonitor; public RECT rcWork; public uint dwFlags; }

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
    [DllImport("user32.dll")] private static extern IntPtr MonitorFromWindow(IntPtr hwnd, uint dwFlags);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern bool GetMonitorInfoW(IntPtr hMonitor, ref MONITORINFO lpmi);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();

    private static VxFsWindowInfo Describe(IntPtr hWnd) {
        VxFsWindowInfo w = new VxFsWindowInfo();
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

    public static VxFsWindowInfo[] AllWindows() {
        List<VxFsWindowInfo> list = new List<VxFsWindowInfo>();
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

    public static VxFsWindowInfo Get(long hwnd) {
        IntPtr p = new IntPtr(hwnd);
        if (!IsWindow(p)) return null;
        return Describe(p);
    }

    public static uint GetStyle(long hwnd) {
        return unchecked((uint)GetWindowLongW(new IntPtr(hwnd), -16));
    }

    public static VxFsMonitorRect MonitorRect(long hwnd) {
        VxFsMonitorRect r = new VxFsMonitorRect();
        IntPtr hmon = MonitorFromWindow(new IntPtr(hwnd), 2);
        if (hmon == IntPtr.Zero) return r;
        MONITORINFO mi = new MONITORINFO();
        mi.cbSize = Marshal.SizeOf(typeof(MONITORINFO));
        if (!GetMonitorInfoW(hmon, ref mi)) return r;
        r.Ok = true;
        r.Left = mi.rcMonitor.Left;
        r.Top = mi.rcMonitor.Top;
        r.Right = mi.rcMonitor.Right;
        r.Bottom = mi.rcMonitor.Bottom;
        return r;
    }
}
'@

try { [void][VxFsNative]::SetProcessDPIAware() } catch {}
if (-not ('VxFsNative' -as [type])) {
    try {
        Add-Type -TypeDefinition $nativeCode -Language CSharp -ErrorAction Stop
    } catch {
        Write-Host ("[FAIL] could not compile P/Invoke helper: " + $_.Exception.Message)
        exit 2
    }
}

# ---------------------------------------------------------------------------
# Helpers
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
    return ("hwnd=0x{0:X} pid={1} class='{2}' title='{3}' visible={4} top={5} rect={6} parent=0x{7:X}" -f `
        [long]$W.Hwnd, $W.Pid, $W.ClassName, $W.Title, $W.Visible, $W.TopLevel, (Format-Rect $W), [long]$W.Parent)
}

function Format-ObjectRect {
    param($R)
    return ("({0},{1})-({2},{3}) {4}x{5}" -f $R.Left, $R.Top, $R.Right, $R.Bottom, ($R.Right - $R.Left), ($R.Bottom - $R.Top))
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

function Test-RectsMatch {
    param([int]$L1, [int]$T1, [int]$R1, [int]$B1, [int]$L2, [int]$T2, [int]$R2, [int]$B2, [int]$Tol = 1)
    if ([Math]::Abs($L1 - $L2) -gt $Tol) { return $false }
    if ([Math]::Abs($T1 - $T2) -gt $Tol) { return $false }
    if ([Math]::Abs($R1 - $R2) -gt $Tol) { return $false }
    if ([Math]::Abs($B1 - $B2) -gt $Tol) { return $false }
    return $true
}

# Locate the VexoraViewportHost child + reparented Qt emulator window (scoped to MainHwnd).
function Get-EmbeddedState {
    param([long]$MainHwnd, $Windows)

    $res = [pscustomobject]@{
        MainFound    = $false
        Main         = $null
        Host         = $null
        HostVisible  = $false
        HostInside   = $false
        HostSizeOk   = $false
        HostCovW     = 0.0
        HostCovH     = 0.0
        HostFill     = $false
        Qt           = $null
        QtVisible    = $false
        QtUnderHost  = $false
        QtInside     = $false
        QtSizeOk     = $false
        QtFillsHost  = $false
        Ok           = $false
    }

    $map = @{}
    foreach ($w in $Windows) { $map[[long]$w.Hwnd] = $w }
    if (-not $map.ContainsKey($MainHwnd)) { return $res }
    $main = $map[$MainHwnd]
    $res.Main = $main
    $res.MainFound = $true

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
        if ($main.ClientWidth -gt 0) { $res.HostCovW = [Math]::Round($h.Width / $main.ClientWidth, 3) }
        if ($main.ClientHeight -gt 0) { $res.HostCovH = [Math]::Round($h.Height / $main.ClientHeight, 3) }
        $maxCov = [Math]::Max($res.HostCovW, $res.HostCovH)
        $res.HostFill = ($maxCov -ge 0.95 -and $res.HostCovW -ge 0.5 -and $res.HostCovH -ge 0.5)
    }

    $qt = $null
    $qtUnderHost = $false
    foreach ($w in $Windows) {
        if (-not (($w.ClassName -match 'Qt') -and ($w.Title -match 'Android Emulator'))) { continue }
        if (-not (Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor $MainHwnd)) { continue }
        $under = $false
        if ($res.Host) { $under = Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor ([long]$res.Host.Hwnd) }
        if ($under -and -not $qtUnderHost) { $qt = $w; $qtUnderHost = $true }
        elseif ($under -and $qt -and (($w.Width * $w.Height) -gt ($qt.Width * $qt.Height))) { $qt = $w }
        elseif (-not $qtUnderHost -and -not $qt) { $qt = $w }
    }
    $res.Qt = $qt
    if ($qt) {
        $res.QtVisible = [bool]$qt.Visible
        if ($res.Host) {
            $res.QtUnderHost = Test-Ancestor -Map $map -Child ([long]$qt.Hwnd) -Ancestor ([long]$res.Host.Hwnd)
            $res.QtFillsHost = ($res.QtUnderHost -and (Test-RectsMatch -L1 $qt.Left -T1 $qt.Top -R1 $qt.Right -B1 $qt.Bottom `
                -L2 $res.Host.Left -T2 $res.Host.Top -R2 $res.Host.Right -B2 $res.Host.Bottom -Tol 4))
        }
        $res.QtInside = Test-RectInside -L $qt.Left -T $qt.Top -R $qt.Right -B $qt.Bottom `
            -CL $main.ClientLeft -CT $main.ClientTop -CR $main.ClientRight -CB $main.ClientBottom -Tol 2
        $res.QtSizeOk = ($qt.Width -ge 600 -and $qt.Height -ge 300)
    }

    $res.Ok = ($res.MainFound -and $null -ne $res.Host -and $res.HostVisible -and $res.HostInside -and $res.HostSizeOk -and
               $null -ne $qt -and $res.QtVisible -and $res.QtUnderHost -and $res.QtInside -and $res.QtSizeOk -and $res.QtFillsHost)
    return $res
}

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

# Settle loop: Vexora hides stray Qt chrome on a ~400ms tick.
function Wait-NoStrayWindows {
    param([int]$SettleMs = 3000)
    $stray = @()
    $deadline = (Get-Date).AddMilliseconds($SettleMs)
    while ($true) {
        $windows = [VxFsNative]::AllWindows()
        $stray = @(Get-StrayWindows -Windows $windows)
        if ($stray.Count -eq 0) { break }
        if ((Get-Date) -ge $deadline) { break }
        Start-Sleep -Milliseconds 300
    }
    return $stray
}

function Send-WmKey {
    param([long]$Hwnd, [int]$Vk)
    $down = [VxFsNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_KEYDOWN, [IntPtr]$Vk, [IntPtr]1)
    Start-Sleep -Milliseconds 40
    $up = [VxFsNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_KEYUP, [IntPtr]$Vk, [IntPtr]1)
    return ($down -and $up)
}

function Test-PrintWindowContent {
    param([long]$Hwnd, [string]$SavePath = "")
    $res = [pscustomobject]@{ Captured = $false; Blank = $true; Distinct = 0; Width = 0; Height = 0; Bytes = 0; Path = $SavePath; Reason = "" }
    try {
        Add-Type -AssemblyName System.Drawing -ErrorAction Stop
        $w = [VxFsNative]::Get($Hwnd)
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
            $hdc = $g.GetHdc()
            $ok = $false
            try { $ok = [VxFsNative]::PrintWindow([IntPtr]$Hwnd, $hdc, 2) } finally { $g.ReleaseHdc($hdc) }
            $res.Captured = $ok
            if (-not $ok) { $res.Reason = 'PrintWindow returned false' }

            # Sample a 25x25 grid and count distinct ARGB values (cap at 16).
            $colors = New-Object 'System.Collections.Generic.HashSet[int]'
            $stepX = [Math]::Max(1, [int]($width / 24))
            $stepY = [Math]::Max(1, [int]($height / 24))
            for ($y = 0; $y -lt $height; $y += $stepY) {
                for ($x = 0; $x -lt $width; $x += $stepX) {
                    [void]$colors.Add($bmp.GetPixel($x, $y).ToArgb())
                    if ($colors.Count -ge 16) { break }
                }
                if ($colors.Count -ge 16) { break }
            }
            $res.Distinct = $colors.Count
            $res.Blank = ($colors.Count -le 1)

            if ($SavePath) {
                $dir = Split-Path -Parent $SavePath
                if ($dir -and -not (Test-Path -LiteralPath $dir)) {
                    New-Item -ItemType Directory -Path $dir -Force | Out-Null
                }
                $bmp.Save($SavePath, [System.Drawing.Imaging.ImageFormat]::Png)
                $res.Path = $SavePath
            }
        } finally {
            $g.Dispose()
            $bmp.Dispose()
        }
        if ($SavePath -and (Test-Path -LiteralPath $SavePath)) {
            $res.Bytes = (Get-Item -LiteralPath $SavePath).Length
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
$results = [ordered]@{}

try {
    Write-Host "============================================================"
    Write-Host " VEXORA Emulator - fullscreen (F11 / Esc) verification"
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
        throw "exe-not-found"
    }
    $exeDir = Split-Path -Parent $exe
    Write-Check 'INFO' ("exe: " + $exe)

    # --- launch ------------------------------------------------------------
    $launchedProc = Start-Process -FilePath $exe -WorkingDirectory $exeDir -PassThru
    $procId = $launchedProc.Id
    Write-Check 'PASS' ("process launched: PID " + $procId)

    # --- wait for main window titled VEXORA (up to 8s) ---------------------
    $mainInfo = $null
    $mainFallback = $null
    $deadline = (Get-Date).AddSeconds(8)
    $exitedEarly = $false
    while ((Get-Date) -lt $deadline) {
        try {
            if ($launchedProc.HasExited) { $exitedEarly = $true; break }
        } catch {}
        try {
            $launchedProc.Refresh()
            $hnd = $launchedProc.MainWindowHandle
            $ttl = $launchedProc.MainWindowTitle
            if ($hnd -ne [IntPtr]::Zero -and $ttl -match 'VEXORA') {
                $wi = [VxFsNative]::Get($hnd.ToInt64())
                if ($wi -and $wi.Pid -eq $procId) {
                    if ($wi.Visible) { $mainInfo = $wi; break }
                    if (-not $mainFallback) { $mainFallback = $wi }
                }
            }
        } catch {}
        try {
            $snap = [VxFsNative]::AllWindows()
            $hit = $snap | Where-Object { $_.Pid -eq $procId -and $_.TopLevel -and ($_.Title -match 'VEXORA') } | Select-Object -First 1
            if ($hit) {
                if ($hit.Visible) { $mainInfo = $hit; break }
                if (-not $mainFallback) { $mainFallback = $hit }
            }
        } catch {}
        Start-Sleep -Milliseconds 150
    }
    if (-not $mainInfo -and $mainFallback) {
        $mainInfo = $mainFallback
        Write-Check 'WARN' "main window found but still not visible after 8s wait"
    }
    if (-not $mainInfo) {
        if ($exitedEarly) {
            Write-Check 'FAIL' ("Vexora exited before creating its main window (exit code " + $launchedProc.ExitCode + ")")
        } else {
            Write-Check 'FAIL' ("main window titled 'VEXORA' not found within 8s (PID " + $procId + ")")
        }
        $results['main window created'] = $false
        throw "no-main-window"
    }
    $mainHwnd = [long]$mainInfo.Hwnd
    $results['main window created'] = $true
    Write-Check 'PASS' ("main window found: " + (Format-Window $mainInfo))

    # --- wait for embedded Qt child in viewport host (up to WaitSec) -------
    Write-Host "------------------------------------------------------------"
    Write-Host (" Waiting up to " + $WaitSec + "s for embedded Qt emulator window")
    Write-Host "------------------------------------------------------------"
    $embedDeadline = (Get-Date).AddSeconds($WaitSec)
    $embed = $null
    $snapWindows = @()
    $procGone = $false
    while ($true) {
        $snapWindows = [VxFsNative]::AllWindows()
        $embed = Get-EmbeddedState -MainHwnd $mainHwnd -Windows $snapWindows
        if ($embed.Ok) { break }
        try { if ($launchedProc.HasExited) { $procGone = $true; break } } catch {}
        if ((Get-Date) -ge $embedDeadline) { break }
        Start-Sleep -Milliseconds 400
    }
    if ($embed.Ok) {
        $results['embedded before fullscreen'] = $true
        Write-Check 'PASS' ("embedded Qt emulator found: host " + (Format-Window $embed.Host))
        Write-Check 'PASS' ("embedded Qt child: " + (Format-Window $embed.Qt))
    } else {
        $results['embedded before fullscreen'] = $false
        Write-Check 'FAIL' ("embedded Qt emulator not ready within " + $WaitSec + "s")
        if ($procGone) { Write-Check 'FAIL' "Vexora process exited while waiting for the emulator" }
        if ($embed.Host) {
            Write-Check 'INFO' ("host: " + (Format-Window $embed.Host) + " visible=" + $embed.HostVisible + " inside=" + $embed.HostInside + " sizeOk=" + $embed.HostSizeOk)
        } else {
            Write-Check 'INFO' "host window (VexoraViewportHost) not found"
        }
        if ($embed.Qt) {
            Write-Check 'INFO' ("Qt: " + (Format-Window $embed.Qt) + " underHost=" + $embed.QtUnderHost + " fillsHost=" + $embed.QtFillsHost)
        } else {
            Write-Check 'INFO' "Qt emulator window (Android Emulator) not found under this Vexora window"
        }
        throw "no-embedded-window"
    }

    # --- baseline windowed state -------------------------------------------
    $baseline = [VxFsNative]::Get($mainHwnd)
    $baseStyle = [uint32][VxFsNative]::GetStyle($mainHwnd)
    $baseRect = [pscustomobject]@{ Left = $baseline.Left; Top = $baseline.Top; Right = $baseline.Right; Bottom = $baseline.Bottom }
    Write-Host "------------------------------------------------------------"
    Write-Host " Baseline (windowed)"
    Write-Host "------------------------------------------------------------"
    Write-Check 'INFO' ("windowed rect: " + (Format-ObjectRect $baseRect))
    Write-Check 'INFO' ("windowed style: 0x{0:X8} (WS_THICKFRAME={1}, WS_CLIPCHILDREN={2})" -f $baseStyle, (($baseStyle -band $script:WS_THICKFRAME) -ne 0), (($baseStyle -band $script:WS_CLIPCHILDREN) -ne 0))

    # --- F11 -> fullscreen -------------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " F11 -> borderless fullscreen"
    Write-Host "------------------------------------------------------------"
    $sent = Send-WmKey -Hwnd $mainHwnd -Vk $script:VK_F11
    Write-Check 'INFO' ("posted F11 WM_KEYDOWN 0x7A to main window: " + $sent)

    $mon = [VxFsNative]::MonitorRect($mainHwnd)
    $fsDeadline = (Get-Date).AddMilliseconds(4000)
    $fsRectOk = $false
    $fsClipOk = $false
    $fsHostOk = $false
    $fsQtOk = $false
    $fsStyle = [uint32]0
    $fsMain = $null
    $fsEmbed = $null
    while ($true) {
        $fsMain = [VxFsNative]::Get($mainHwnd)
        if (-not $fsMain) { break }
        $mon = [VxFsNative]::MonitorRect($mainHwnd)
        $fsStyle = [uint32][VxFsNative]::GetStyle($mainHwnd)
        $fsWindows = [VxFsNative]::AllWindows()
        $fsEmbed = Get-EmbeddedState -MainHwnd $mainHwnd -Windows $fsWindows

        $fsRectOk = ($mon.Ok -and (Test-RectsMatch -L1 $fsMain.Left -T1 $fsMain.Top -R1 $fsMain.Right -B1 $fsMain.Bottom `
            -L2 $mon.Left -T2 $mon.Top -R2 $mon.Right -B2 $mon.Bottom -Tol 1))
        $fsClipOk = (($fsStyle -band $script:WS_CLIPCHILDREN) -ne 0)
        $fsHostOk = ($null -ne $fsEmbed.Host -and $fsEmbed.HostVisible -and $fsEmbed.HostInside -and $fsEmbed.HostSizeOk -and $fsEmbed.HostFill)
        $fsQtOk = ($null -ne $fsEmbed.Qt -and $fsEmbed.QtVisible -and $fsEmbed.QtUnderHost -and $fsEmbed.QtInside -and $fsEmbed.QtSizeOk -and $fsEmbed.QtFillsHost)
        if ($fsRectOk -and $fsClipOk -and $fsHostOk -and $fsQtOk) { break }
        if ((Get-Date) -ge $fsDeadline) { break }
        Start-Sleep -Milliseconds 120
    }

    Write-Check 'INFO' ("fullscreen rect: " + (Format-Rect $fsMain))
    Write-Check 'INFO' ("monitor rcMonitor: " + (Format-ObjectRect $mon))
    Write-Check $(if ($fsRectOk) { 'PASS' } else { 'FAIL' }) ("fullscreen: main rect == MonitorFromWindow rcMonitor: " + $fsRectOk)
    $results['fullscreen rect == monitor'] = $fsRectOk

    Write-Check 'INFO' ("fullscreen style: 0x{0:X8} (WS_POPUP={1}, WS_THICKFRAME={2})" -f $fsStyle, (($fsStyle -band $script:WS_POPUP) -ne 0), (($fsStyle -band $script:WS_THICKFRAME) -ne 0))
    Write-Check $(if ($fsClipOk) { 'PASS' } else { 'FAIL' }) ("fullscreen: GWL_STYLE contains WS_CLIPCHILDREN (0x02000000): " + $fsClipOk)
    $results['fullscreen WS_CLIPCHILDREN'] = $fsClipOk

    if ($fsEmbed.Host) {
        $fh = $fsEmbed.Host
        Write-Check 'INFO' ("fullscreen host: " + (Format-Window $fh) + (" coverage=" + $fsEmbed.HostCovW + "x" + $fsEmbed.HostCovH + " client=" + $fsEmbed.Main.ClientWidth + "x" + $fsEmbed.Main.ClientHeight))
    } else {
        Write-Check 'FAIL' "fullscreen: VexoraViewportHost not found"
    }
    Write-Check $(if ($fsHostOk) { 'PASS' } else { 'FAIL' }) ("fullscreen: ViewportHost visible, inside client, >=600x300, fills window: " + $fsHostOk)
    $results['fullscreen ViewportHost fills window'] = $fsHostOk

    if ($fsEmbed.Qt) {
        Write-Check 'INFO' ("fullscreen Qt child: " + (Format-Window $fsEmbed.Qt))
    } else {
        Write-Check 'FAIL' "fullscreen: embedded Qt emulator child not found"
    }
    Write-Check $(if ($fsQtOk) { 'PASS' } else { 'FAIL' }) ("fullscreen: Qt child visible and filling host: " + $fsQtOk)
    $results['fullscreen Qt child fills host'] = $fsQtOk

    # --- PrintWindow non-blank --------------------------------------------
    $shotPath = Join-Path $env:TEMP 'vexora_fullscreen.png'
    $shot = Test-PrintWindowContent -Hwnd $mainHwnd -SavePath $shotPath
    $shotNonBlank = ($shot.Captured -and ($shot.Distinct -gt 1))
    if (-not $shotNonBlank -and $shot.Bytes -gt 60000) { $shotNonBlank = $true }
    Write-Check 'INFO' ("PrintWindow(main): captured=" + $shot.Captured + " distinctColors=" + $shot.Distinct + " pngBytes=" + $shot.Bytes + " size=" + $shot.Width + "x" + $shot.Height + " saved=" + $shot.Path + $(if ($shot.Reason) { " reason=" + $shot.Reason } else { "" }))
    Write-Check $(if ($shotNonBlank) { 'PASS' } else { 'FAIL' }) ("fullscreen: PrintWindow(main) non-blank (pixel variance/byte size): " + $shotNonBlank)
    $results['fullscreen PrintWindow non-blank'] = $shotNonBlank

    # --- stray windows during fullscreen -----------------------------------
    $fsStray = @(Wait-NoStrayWindows -SettleMs 3000)
    $fsStrayOk = ($fsStray.Count -eq 0)
    if ($fsStrayOk) {
        Write-Check 'PASS' "fullscreen: no stray visible top-level Qt toolbar on desktop: True"
    } else {
        Write-Check 'FAIL' ("fullscreen: stray visible top-level Qt window(s) on desktop: " + $fsStray.Count)
        foreach ($s in $fsStray) { Write-Host ("       " + (Format-Window $s)) }
    }
    $results['fullscreen no stray Qt toolbar'] = $fsStrayOk

    # --- Esc -> restore windowed ------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Esc -> restore windowed state"
    Write-Host "------------------------------------------------------------"
    $sentEsc = Send-WmKey -Hwnd $mainHwnd -Vk $script:VK_ESCAPE
    Write-Check 'INFO' ("posted Esc WM_KEYDOWN 0x1B to main window: " + $sentEsc)

    $escDeadline = (Get-Date).AddMilliseconds(4000)
    $restRectOk = $false
    $restThickOk = $false
    $restClipOk = $false
    $restStyle = [uint32]0
    $restMain = $null
    $restEmbed = $null
    while ($true) {
        $restMain = [VxFsNative]::Get($mainHwnd)
        if (-not $restMain) { break }
        $restStyle = [uint32][VxFsNative]::GetStyle($mainHwnd)
        $restWindows = [VxFsNative]::AllWindows()
        $restEmbed = Get-EmbeddedState -MainHwnd $mainHwnd -Windows $restWindows

        $restRectOk = (Test-RectsMatch -L1 $restMain.Left -T1 $restMain.Top -R1 $restMain.Right -B1 $restMain.Bottom `
            -L2 $baseRect.Left -T2 $baseRect.Top -R2 $baseRect.Right -B2 $baseRect.Bottom -Tol 2)
        $restThickOk = (($restStyle -band $script:WS_THICKFRAME) -ne 0)
        $restClipOk = (($restStyle -band $script:WS_CLIPCHILDREN) -ne 0)
        if ($restRectOk -and $restThickOk -and $restClipOk) { break }
        if ((Get-Date) -ge $escDeadline) { break }
        Start-Sleep -Milliseconds 120
    }

    Write-Check 'INFO' ("restored rect: " + (Format-Rect $restMain) + "  baseline: " + (Format-ObjectRect $baseRect))
    Write-Check 'INFO' ("restored style: 0x{0:X8}" -f $restStyle)
    Write-Check $(if ($restRectOk) { 'PASS' } else { 'FAIL' }) ("restored: windowed rect matches baseline (tol 2px): " + $restRectOk)
    $results['restored rect'] = $restRectOk
    Write-Check $(if ($restThickOk) { 'PASS' } else { 'FAIL' }) ("restored: GWL_STYLE contains WS_THICKFRAME (0x00040000): " + $restThickOk)
    $results['restored WS_THICKFRAME'] = $restThickOk
    Write-Check $(if ($restClipOk) { 'PASS' } else { 'FAIL' }) ("restored: GWL_STYLE keeps WS_CLIPCHILDREN (0x02000000): " + $restClipOk)
    $results['restored WS_CLIPCHILDREN'] = $restClipOk

    $restEmbedOk = ($null -ne $restEmbed.Host -and $restEmbed.HostVisible -and $restEmbed.QtVisible -and $restEmbed.QtUnderHost -and $restEmbed.QtFillsHost)
    Write-Check $(if ($restEmbedOk) { 'PASS' } else { 'FAIL' }) ("restored: ViewportHost + Qt child still visible and filling: " + $restEmbedOk)
    $results['restored embed intact'] = $restEmbedOk

    # --- stray windows after restore --------------------------------------
    $restStray = @(Wait-NoStrayWindows -SettleMs 3000)
    $restStrayOk = ($restStray.Count -eq 0)
    if ($restStrayOk) {
        Write-Check 'PASS' "restored: no stray visible top-level Qt toolbar on desktop: True"
    } else {
        Write-Check 'FAIL' ("restored: stray visible top-level Qt window(s) on desktop: " + $restStray.Count)
        foreach ($s in $restStray) { Write-Host ("       " + (Format-Window $s)) }
    }
    $results['restored no stray Qt toolbar'] = $restStrayOk

    # --- WM_CLOSE clean exit ----------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " WM_CLOSE"
    Write-Host "------------------------------------------------------------"
    $postedClose = [VxFsNative]::PostMessageW([IntPtr]$mainHwnd, [uint32]$script:WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
    Write-Check 'INFO' ("posted WM_CLOSE to main window: " + $postedClose)
    $cleanExit = $false
    $exitCodeValue = $null
    try {
        if ($launchedProc.WaitForExit(10000)) {
            $cleanExit = $true
            try { $exitCodeValue = $launchedProc.ExitCode } catch {}
        }
    } catch {}
    $exitZero = ($cleanExit -and ($exitCodeValue -eq 0))
    if ($cleanExit) {
        Write-Check $(if ($exitZero) { 'PASS' } else { 'FAIL' }) ("WM_CLOSE: process exited, exit code = " + $exitCodeValue + " (expected 0)")
    } else {
        Write-Check 'FAIL' "WM_CLOSE: process did not exit within 10s"
    }
    $results['WM_CLOSE clean exit'] = $exitZero

    # --- verdict -----------------------------------------------------------
    Write-Host "============================================================"
    $total = $results.Count
    $passed = 0
    foreach ($k in $results.Keys) {
        if ($results[$k]) { $passed++ }
        Write-Check $(if ($results[$k]) { 'PASS' } else { 'FAIL' }) ("assertion: " + $k)
    }
    if ($passed -eq $total) {
        $exitCode = 0
        Write-Host ("RESULT: PASS (" + $passed + "/" + $total + " assertions passed)")
    } else {
        $exitCode = 1
        Write-Host ("RESULT: FAIL (" + $passed + "/" + $total + " assertions passed)")
    }
    Write-Host "============================================================"
} catch {
    if ($_.Exception.Message -eq 'exe-not-found' -or $_.Exception.Message -eq 'no-main-window' -or $_.Exception.Message -eq 'no-embedded-window') {
        Write-Host "============================================================"
        Write-Host ("RESULT: FAIL (" + $_.Exception.Message + ")")
        Write-Host "============================================================"
        $exitCode = 1
    } else {
        Write-Host ("[FAIL] unexpected error: " + $_.Exception.Message)
        if ($_.ScriptStackTrace) { Write-Host ("       " + ($_.ScriptStackTrace -replace "`r?`n", " | ")) }
        $exitCode = 1
    }
} finally {
    if ($launchedProc) {
        try {
            if (-not $launchedProc.HasExited) {
                Write-Host ("[WARN] Vexora (PID " + $launchedProc.Id + ") still running after verification - stopping it")
                try { Stop-Process -Id $launchedProc.Id -Force -ErrorAction SilentlyContinue } catch {}
            }
        } catch {}
    }
}

exit $exitCode
