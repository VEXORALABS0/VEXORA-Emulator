# verify_settings.ps1 - VEXORA Emulator settings page verification.
# Target: Windows PowerShell 5.1. ASCII-only.
#
# Flow:
#   1. Launch build-mingw\Vexora.exe (override with -ExePath), wait up to 8s for
#      the main window titled VEXORA.
#   2. Wait up to -WaitSec seconds for the embedded Qt emulator child inside the
#      VexoraViewportHost child (visible, under host, >= 600x300).
#   3. Click the right-rail gear (parity rail idx 0) via posted WM_MOUSEMOVE /
#      WM_LBUTTONDOWN / WM_LBUTTONUP at client (clientW - 26, firstRailCenterY)
#      -- pinned from sidebar.cpp: rail x = W - 52; 15 buttons, adaptive size
#      btn = clamp(floor((H-120)/15), 26, 40), first center = 56 + floor(btn/2)
#      (640 -> 73, 768 -> 76). Assert the embedded Qt child is hidden while the
#      full-page settings overlay is open.
#   4. PrintWindow(main, PW_RENDERFULLCONTENT) -> $env:TEMP\vexora_settings.png.
#      Assert the capture is non-blank and distinctColors >= 6.
#   5. Click the settings page X at client (clientW - 34, 30) -- pinned from
#      sidebar.cpp: bx = W - 52, by = 12, 36x36 button. If the Qt child does not
#      come back within 2s, post Esc (VK_ESCAPE) and wait up to 4s more. Assert
#      the Qt child is visible again (settings closed).
#      The script NEVER clicks the Save changes button.
#   6. Post WM_CLOSE and assert the process exits within 10s with exit code 0.
#
# Exit code 0 only if every assertion passes. Cleanup only stops the Vexora PID
# this script launched; it never launches or kills emulator/adb processes.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_settings.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_settings.ps1 -ExePath "C:\path\Vexora.exe" -WaitSec 40

[CmdletBinding()]
param(
    [string]$ExePath = "",
    [int]$WaitSec = 40
)

$ErrorActionPreference = 'Continue'

$script:WM_CLOSE       = 0x0010
$script:WM_MOUSEMOVE   = 0x0200
$script:WM_LBUTTONDOWN = 0x0201
$script:WM_LBUTTONUP   = 0x0202
$script:MK_LBUTTON     = 0x0001

# ---------------------------------------------------------------------------
# P/Invoke helpers
# ---------------------------------------------------------------------------
$nativeCode = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public class VxSetWindowInfo {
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

public static class VxSetNative {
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

    private static VxSetWindowInfo Describe(IntPtr hWnd) {
        VxSetWindowInfo w = new VxSetWindowInfo();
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

    public static VxSetWindowInfo[] AllWindows() {
        List<VxSetWindowInfo> list = new List<VxSetWindowInfo>();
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

    public static VxSetWindowInfo Get(long hwnd) {
        IntPtr p = new IntPtr(hwnd);
        if (!IsWindow(p)) return null;
        return Describe(p);
    }
}
'@

try { [void][VxSetNative]::SetProcessDPIAware() } catch {}
if (-not ('VxSetNative' -as [type])) {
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

# Return the Qt emulator window child under MainHwnd (visible or hidden).
function Get-QtWindowState {
    param([long]$MainHwnd, [long]$QtHwnd)
    if ($QtHwnd -ne 0) {
        $w = [VxSetNative]::Get($QtHwnd)
        if ($w) { return $w }
    }
    $wins = [VxSetNative]::AllWindows()
    $map = @{}
    foreach ($w in $wins) { $map[[long]$w.Hwnd] = $w }
    foreach ($w in $wins) {
        if (-not (($w.ClassName -match 'Qt') -and ($w.Title -match 'Android Emulator'))) { continue }
        if (Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor $MainHwnd) { return $w }
    }
    return $null
}

# Post WM_MOUSEMOVE + WM_LBUTTONDOWN + WM_LBUTTONUP at client (X, Y).
# The ImGui win32 backend takes the cursor position from WM_MOUSEMOVE only;
# the button messages must follow in order without an intervening sleep.
function Send-ClientClick {
    param([long]$Hwnd, [int]$X, [int]$Y)
    $lp = [IntPtr](($Y -shl 16) -bor ($X -band 0xFFFF))
    $r1 = [VxSetNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_MOUSEMOVE, [IntPtr]::Zero, $lp)
    $r2 = [VxSetNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_LBUTTONDOWN, [IntPtr]$script:MK_LBUTTON, $lp)
    $r3 = [VxSetNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_LBUTTONUP, [IntPtr]::Zero, $lp)
    return ($r1 -and $r2 -and $r3)
}

function Test-PrintWindowStats {
    param([long]$Hwnd, [string]$SavePath = "")
    $res = [pscustomobject]@{ Captured = $false; Distinct = 0; Width = 0; Height = 0; Bytes = 0; Path = $SavePath; Reason = "" }
    try {
        Add-Type -AssemblyName System.Drawing -ErrorAction Stop
        $w = [VxSetNative]::Get($Hwnd)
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
            try { $ok = [VxSetNative]::PrintWindow([IntPtr]$Hwnd, $hdc, 2) } finally { $g.ReleaseHdc($hdc) }
            $res.Captured = $ok
            if (-not $ok) { $res.Reason = 'PrintWindow returned false' }

            # Sample a ~48x48 grid and count distinct ARGB values (cap 256).
            $colors = New-Object 'System.Collections.Generic.HashSet[int]'
            $stepX = [Math]::Max(1, [int]($width / 48))
            $stepY = [Math]::Max(1, [int]($height / 48))
            $stop = $false
            for ($y = 0; $y -lt $height -and -not $stop; $y += $stepY) {
                for ($x = 0; $x -lt $width; $x += $stepX) {
                    [void]$colors.Add($bmp.GetPixel($x, $y).ToArgb())
                    if ($colors.Count -ge 256) { $stop = $true; break }
                }
            }
            $res.Distinct = $colors.Count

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
    Write-Host " VEXORA Emulator - settings page verification"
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
                $wi = [VxSetNative]::Get($hnd.ToInt64())
                if ($wi -and $wi.Pid -eq $procId) {
                    if ($wi.Visible) { $mainInfo = $wi; break }
                    if (-not $mainFallback) { $mainFallback = $wi }
                }
            }
        } catch {}
        try {
            $snap = [VxSetNative]::AllWindows()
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
    $procGone = $false
    while ($true) {
        $snapWindows = [VxSetNative]::AllWindows()
        $embed = Get-EmbeddedState -MainHwnd $mainHwnd -Windows $snapWindows
        if ($embed.Ok) { break }
        try { if ($launchedProc.HasExited) { $procGone = $true; break } } catch {}
        if ((Get-Date) -ge $embedDeadline) { break }
        Start-Sleep -Milliseconds 400
    }
    if (-not $embed.Ok) {
        $results['embedded Qt emulator before settings'] = $false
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
    $results['embedded Qt emulator before settings'] = $true
    Write-Check 'PASS' ("embedded Qt emulator found: host " + (Format-Window $embed.Host))
    Write-Check 'PASS' ("embedded Qt child: " + (Format-Window $embed.Qt))
    $qtHwnd = [long]$embed.Qt.Hwnd

    # Re-read current client size for the click coordinates.
    $mainNow = [VxSetNative]::Get($mainHwnd)
    $clientW = [int]$mainNow.ClientWidth
    $clientH = [int]$mainNow.ClientHeight
    Write-Check 'INFO' ("main client: " + $clientW + "x" + $clientH)

    # --- click rail gear -> open settings ----------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Click rail gear -> open settings"
    Write-Host "------------------------------------------------------------"
    $railBtn = [Math]::Floor(($clientH - 120.0) / 15.0)
    if ($railBtn -gt 40.0) { $railBtn = 40.0 }
    if ($railBtn -lt 26.0) { $railBtn = 26.0 }
    $gearX = $clientW - 26
    $gearY = [int](56.0 + [Math]::Floor($railBtn / 2.0))
    $settingsOpened = $false
    $qtState = $null
    $attempts = 0
    while ($attempts -lt 2 -and -not $settingsOpened) {
        $attempts++
        $gearClickOk = Send-ClientClick -Hwnd $mainHwnd -X $gearX -Y $gearY
        Write-Check 'INFO' ("clicked rail gear at client (" + $gearX + "," + $gearY + ") via WM_MOUSEMOVE/WM_LBUTTONDOWN/WM_LBUTTONUP: posted=" + $gearClickOk + " attempt=" + $attempts)
        $openDeadline = (Get-Date).AddMilliseconds(2500)
        while ((Get-Date) -lt $openDeadline) {
            Start-Sleep -Milliseconds 120
            $qtState = Get-QtWindowState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
            if ($qtState -and (-not $qtState.Visible)) { $settingsOpened = $true; break }
            try { if ($launchedProc.HasExited) { break } } catch {}
        }
    }
    if ($qtState) {
        Write-Check 'INFO' ("Qt child after gear click: " + (Format-Window $qtState))
    } else {
        Write-Check 'INFO' "Qt child not enumerable after gear click"
    }
    Write-Check $(if ($settingsOpened) { 'PASS' } else { 'FAIL' }) ("settings open: embedded Qt child hidden: " + $settingsOpened)
    if ($settingsOpened) {
        # Let the settings page paint a few frames before the capture.
        Start-Sleep -Milliseconds 800
    }

    # --- PrintWindow of the settings page ----------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " PrintWindow(main) while settings is open"
    Write-Host "------------------------------------------------------------"
    $shotPath = Join-Path $env:TEMP 'vexora_settings.png'
    $shot = $null
    $shotDeadline = (Get-Date).AddSeconds(5)
    while ($true) {
        $shot = Test-PrintWindowStats -Hwnd $mainHwnd -SavePath $shotPath
        if ($shot.Captured -and ($shot.Distinct -ge 6)) { break }
        if ((Get-Date) -ge $shotDeadline) { break }
        Start-Sleep -Milliseconds 350
    }
    $shotNonBlank = ($shot.Captured -and ($shot.Distinct -gt 1))
    $shotRich = ($shot.Captured -and ($shot.Distinct -ge 6))
    Write-Check 'INFO' ("PrintWindow(main): captured=" + $shot.Captured + " distinctColors=" + $shot.Distinct + " pngBytes=" + $shot.Bytes + " size=" + $shot.Width + "x" + $shot.Height + " saved=" + $shot.Path + $(if ($shot.Reason) { " reason=" + $shot.Reason } else { "" }))
    Write-Check $(if ($shotNonBlank) { 'PASS' } else { 'FAIL' }) ("settings screenshot non-blank (captured + pixel variance): " + $shotNonBlank)
    $results['settings screenshot non-blank'] = $shotNonBlank
    Write-Check $(if ($shotRich) { 'PASS' } else { 'FAIL' }) ("settings screenshot distinctColors >= 6 (got " + $shot.Distinct + "): " + $shotRich)
    $results['settings screenshot distinctColors >= 6'] = $shotRich

    # Qt child must still be hidden while the settings page is open.
    $qtDuringShot = Get-QtWindowState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
    $qtHiddenOk = ($settingsOpened -and $qtDuringShot -and (-not $qtDuringShot.Visible))
    Write-Check $(if ($qtHiddenOk) { 'PASS' } else { 'FAIL' }) ("settings open: Qt child hidden while settings page shown: " + $qtHiddenOk)
    $results['settings open: Qt child hidden'] = $qtHiddenOk

    # --- click X -> close settings -----------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Click settings X -> close settings"
    Write-Host "------------------------------------------------------------"
    $restoredVisible = $false
    if ($settingsOpened) {
        $closeX = $clientW - 34
        $closeY = 30
        $closeClickOk = Send-ClientClick -Hwnd $mainHwnd -X $closeX -Y $closeY
        Write-Check 'INFO' ("clicked settings X at client (" + $closeX + "," + $closeY + ") via WM_MOUSEMOVE/WM_LBUTTONDOWN/WM_LBUTTONUP: posted=" + $closeClickOk)
        $closeDeadline = (Get-Date).AddMilliseconds(2000)
        while ((Get-Date) -lt $closeDeadline) {
            Start-Sleep -Milliseconds 120
            $qtAfter = Get-QtWindowState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
            if ($qtAfter -and $qtAfter.Visible) { $restoredVisible = $true; break }
            try { if ($launchedProc.HasExited) { break } } catch {}
        }
        if (-not $restoredVisible) {
            # Fallback: Esc closes the settings page (sidebar.cpp handles Esc).
            Write-Check 'INFO' "primary X click did not restore Qt child; posting Esc"
            $escDown = [VxSetNative]::PostMessageW([IntPtr]$mainHwnd, [uint32]$script:WM_KEYDOWN, [IntPtr]0x1B, [IntPtr]1)
            Start-Sleep -Milliseconds 40
            $escUp = [VxSetNative]::PostMessageW([IntPtr]$mainHwnd, [uint32]$script:WM_KEYUP, [IntPtr]0x1B, [IntPtr]1)
            Write-Check 'INFO' ("posted Esc: " + ($escDown -and $escUp))
            $closeDeadline2 = (Get-Date).AddMilliseconds(4000)
            while ((Get-Date) -lt $closeDeadline2) {
                Start-Sleep -Milliseconds 120
                $qtAfter = Get-QtWindowState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
                if ($qtAfter -and $qtAfter.Visible) { $restoredVisible = $true; break }
                try { if ($launchedProc.HasExited) { break } } catch {}
            }
        }
    } else {
        Write-Check 'INFO' "settings never opened; skipping X click (top-right is the main window close button when no modal is open)"
    }

    $qtRestored = Get-QtWindowState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
    if ($qtRestored) {
        Write-Check 'INFO' ("Qt child after close click: " + (Format-Window $qtRestored))
    } else {
        Write-Check 'INFO' "Qt child not enumerable after close click"
    }
    $settingsClosedOk = ($settingsOpened -and $restoredVisible)
    Write-Check $(if ($settingsClosedOk) { 'PASS' } else { 'FAIL' }) ("settings closed: Qt child visible again: " + $settingsClosedOk)
    $results['settings closed: Qt child visible again'] = $settingsClosedOk

    # Confirm the embed is intact after closing settings (host + Qt visible, filling).
    if ($restoredVisible) {
        $restoredEmbed = Get-EmbeddedState -MainHwnd $mainHwnd -Windows ([VxSetNative]::AllWindows())
        Write-Check 'INFO' ("embed after close: ok=" + $restoredEmbed.Ok + " hostVisible=" + $restoredEmbed.HostVisible + " qtVisible=" + $restoredEmbed.QtVisible + " qtFillsHost=" + $restoredEmbed.QtFillsHost)
    }

    # --- WM_CLOSE clean exit ------------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " WM_CLOSE"
    Write-Host "------------------------------------------------------------"
    $postedClose = [VxSetNative]::PostMessageW([IntPtr]$mainHwnd, [uint32]$script:WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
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

    # --- verdict ------------------------------------------------------------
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
    if ($shot -and $shot.Path) {
        Write-Host ("SCREENSHOT: " + $shot.Path + " (" + $shot.Bytes + " bytes)")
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
