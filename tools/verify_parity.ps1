# verify_parity.ps1 - VEXORA Emulator BlueStacks-5 parity verification (rail + panels).
# Target: Windows PowerShell 5.1. ASCII-only.
#
# Pinned against the landed sources (task 8b2718f7):
#   src\sidebar.cpp  (DrawSidebar / Draw*Panel; sha mtime 14:39)
#   src\bs_actions.cpp (PostLog strings; sha 62B7AC17..., mtime 14:42)
#
# Layout under test (client pixels, W = client width, H = client height).
# Geometry matches src\sidebar.cpp exactly and is recomputed from the live client
# rect so it holds at any window size:
#   top bar 46 px, right rail 52 px wide (center x = W - 26), status bar 0.
#   railH = H - 46; btn = clamp(floor((railH - 10 - 8 - 4*14) / 15), 26, 40);
#   pitch = btn + 4; first center y = 46 + 10 + floor(btn/2)  (34 px / pitch 38
#   / first center 73 at H=640; 40 px / pitch 44 / first center 76 when tall).
#   15 buttons in rightbar.config order (indices below).
#   bottom nav: floating viewport overlay, 48 px pitch, y = H - 30,
#   cx = (W - 52) / 2 -> Back(cx-48), Home(cx), Recents(cx+48);
#   1286x640: (569/617/665, 610); 1366x768: (609/657/705, 738).
#   Panels (client-rect anchors at 1286x640): macro (938,238), multi (876,276),
#   video (954,390), shared (924,420), location (936,412).
#
# Panels (anchored left of the rail, pw x ph, at railY(idx) - 8 clamped):
#   macro 286x318 idx 5, multi 348x340 idx 6, video 270x156 idx 9,
#   shared 300x212 idx 12, location 288x220 idx 13.
#   Probe hit points computed from the panel rect unless overridden by params
#   (>0 overrides; -1 disables the probe).
#
# What it covers:
#   A. Launch, main window, assets staged, embedded Qt child ready.
#   B. Guest boot + VEXORA Home launcher foreground + guest screencap (adb).
#   C. Rail presence: PrintWindow capture of the shell, every one of the 15
#      button boxes must render contrast against the rail background (#111215).
#   D. Rail behavior, one click each at the pinned center:
#        settings opens settings page (Qt child hidden), closes again.
#        keymap opens overlay (log + Qt hidden), closes again.
#        volume +/- and sync append a log line matching their action.
#        fullscreen logs 'fullscreen on', Esc restores ('fullscreen off').
#        macro / multi-instance / video / shared-folder / location open their
#        panel (screenshot distinct-color delta OR log line), then re-click close.
#        apk opens the native install dialog (#32770) which is then cancelled.
#        screenshot writes a new PNG into screenshots\ (or logs 'screenshot saved').
#        shake / rotate append their existing log lines.
#   E. Quick-boot stage timings from logs\vexora.log (reported, not asserted).
#   F. Frontend private memory guardrail (< 30 MB) + WM_CLOSE clean exit (code 0).
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_parity.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_parity.ps1 `
#       -ExePath "C:\path\Vexora.exe" -WaitSec 60 -ShotDir "screenshots"

[CmdletBinding()]
param(
    [string]$ExePath = "",
    [int]$WaitSec = 60,
    [int]$QuickBootWaitSec = 45,
    [string]$ShotDir = "",
    [switch]$SkipAdb,
    [switch]$SkipApkDialog,
    [switch]$SkipPanels,
    [switch]$KeepRunning,
    # --- rail geometry (client pixels; 0 = auto from sidebar.cpp geometry) ---
    [int]$RailXFromRight = 26,
    [int]$RailFirstY = 0,
    [int]$RailPitch = 0,
    [int]$RailBtnSize = 0,
    [int]$RailBoxHalf = 0,
    [int]$RailContrastThreshold = 30,
    [int]$RailMinContrastPixels = 6,
    [int]$ActionSettleMs = 500,
    # --- deep panel probe hit points (client pixels; 0 = auto from panel rect,
    #     -1 = disable that probe) ---
    [int]$PanelLocationSetX = 0,
    [int]$PanelLocationSetY = 0,
    [int]$PanelVideoToggleX = 0,
    [int]$PanelVideoToggleY = 0,
    [int]$PanelMacroRecordX = 0,
    [int]$PanelMacroRecordY = 0,
    [int]$PanelMacroStopX = 0,
    [int]$PanelMacroStopY = 0,
    [int]$PanelSharedPushX = 0,
    [int]$PanelSharedPushY = 0,
    [int]$PanelSharedPullX = 0,
    [int]$PanelSharedPullY = 0
)

$ErrorActionPreference = 'Continue'

$script:WM_CLOSE       = 0x0010
$script:WM_KEYDOWN     = 0x0100
$script:WM_KEYUP       = 0x0101
$script:WM_MOUSEMOVE   = 0x0200
$script:WM_LBUTTONDOWN = 0x0201
$script:WM_LBUTTONUP   = 0x0202
$script:MK_LBUTTON     = 0x0001
$script:VK_ESC         = 0x1B

# ---------------------------------------------------------------------------
# Rail action table.
#   Id        short name used in result keys + screenshot names
#   Index     button index in the 15-button stack (0 = top)
#   Kind      verification strategy (see the action loop)
#   Pattern   exact log regex from the landed sources:
#             sidebar.cpp  -> app.Log lines for volume/sync
#             bs_actions.cpp PostLog for the BS-5 backends
#             app.cpp      -> keymap/fullscreen/screenshot/shake/rotate
# ---------------------------------------------------------------------------
$RailSpecs = @(
    @{ Id = 'settings';      Index = 0;  Kind = 'settings';   Pattern = '' },
    @{ Id = 'keymap';        Index = 1;  Kind = 'keymap';     Pattern = 'keymap overlay opened' },
    @{ Id = 'volplus';       Index = 2;  Kind = 'log';        Pattern = 'media volume ->' },
    @{ Id = 'volminus';      Index = 3;  Kind = 'log';        Pattern = 'media volume ->' },
    @{ Id = 'fullscreen';    Index = 4;  Kind = 'fullscreen'; Pattern = 'fullscreen on' },
    @{ Id = 'macro';         Index = 5;  Kind = 'panel';      Pattern = 'macro:? recording started|macro saved:' },
    @{ Id = 'multi';         Index = 6;  Kind = 'panel';      Pattern = 'instance started:|instance stopped:|instance created|multi: deleted' },
    @{ Id = 'apk';           Index = 7;  Kind = 'apk';        Pattern = '' },
    @{ Id = 'screenshot';    Index = 8;  Kind = 'screenshot'; Pattern = 'screenshot saved' },
    @{ Id = 'video';         Index = 9;  Kind = 'panel';      Pattern = 'screen recording (started|saved)' },
    @{ Id = 'sync';          Index = 10; Kind = 'log';        Pattern = '(?i)input sync (on|off)' },
    @{ Id = 'shake';         Index = 11; Kind = 'log';        Pattern = 'shake sent to accelerometer' },
    @{ Id = 'sharedfolder';  Index = 12; Kind = 'panel';      Pattern = 'shared folder (pushed|pulled)' },
    @{ Id = 'location';      Index = 13; Kind = 'panel';      Pattern = 'location set:' },
    @{ Id = 'rotate';        Index = 14; Kind = 'log';        Pattern = 'screen rotation ->' }
)

# ---------------------------------------------------------------------------
# P/Invoke helpers (window tree, rects, clicks, keys, capture)
# ---------------------------------------------------------------------------
$nativeCode = @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public class VxParWindowInfo {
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

public static class VxParNative {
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

    private static VxParWindowInfo Describe(IntPtr hWnd) {
        VxParWindowInfo w = new VxParWindowInfo();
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

    public static VxParWindowInfo[] AllWindows() {
        List<VxParWindowInfo> list = new List<VxParWindowInfo>();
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

    public static VxParWindowInfo Get(long hwnd) {
        IntPtr p = new IntPtr(hwnd);
        if (!IsWindow(p)) return null;
        return Describe(p);
    }
}
'@

try { [void][VxParNative]::SetProcessDPIAware() } catch {}
if (-not ('VxParNative' -as [type])) {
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
        $w = [VxParNative]::Get($QtHwnd)
        if ($w) { return $w }
    }
    $wins = [VxParNative]::AllWindows()
    $map = @{}
    foreach ($w in $wins) { $map[[long]$w.Hwnd] = $w }
    foreach ($w in $wins) {
        if (-not (($w.ClassName -match 'Qt') -and ($w.Title -match 'Android Emulator'))) { continue }
        if (Test-Ancestor -Map $map -Child ([long]$w.Hwnd) -Ancestor $MainHwnd) { return $w }
    }
    return $null
}

# Post WM_MOUSEMOVE + WM_LBUTTONDOWN + WM_LBUTTONUP at client (X, Y).
function Send-ClientClick {
    param([long]$Hwnd, [int]$X, [int]$Y)
    $lp = [IntPtr](($Y -shl 16) -bor ($X -band 0xFFFF))
    $r1 = [VxParNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_MOUSEMOVE, [IntPtr]::Zero, $lp)
    $r2 = [VxParNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_LBUTTONDOWN, [IntPtr]$script:MK_LBUTTON, $lp)
    $r3 = [VxParNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_LBUTTONUP, [IntPtr]::Zero, $lp)
    return ($r1 -and $r2 -and $r3)
}

function Send-Key {
    param([long]$Hwnd, [int]$Vk)
    $down = [VxParNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_KEYDOWN, [IntPtr]$Vk, [IntPtr]1)
    Start-Sleep -Milliseconds 40
    $up = [VxParNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_KEYUP, [IntPtr]$Vk, [IntPtr]1)
    return ($down -and $up)
}

function Save-WindowPng {
    param([long]$Hwnd, [string]$Path)
    $res = [pscustomobject]@{ Saved = $false; Distinct = 0; Bytes = 0; Reason = ""; Width = 0; Height = 0 }
    try {
        Add-Type -AssemblyName System.Drawing -ErrorAction Stop
        $w = [VxParNative]::Get($Hwnd)
        if (-not $w) { $res.Reason = 'invalid hwnd'; return $res }
        if ($w.Minimized) { $res.Reason = 'minimized'; return $res }
        if ($w.Width -lt 8 -or $w.Height -lt 8) { $res.Reason = 'too small'; return $res }
        $bmp = New-Object System.Drawing.Bitmap -ArgumentList $w.Width, $w.Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $hdc = $g.GetHdc()
            $ok = $false
            try { $ok = [VxParNative]::PrintWindow([IntPtr]$Hwnd, $hdc, 2) } finally { $g.ReleaseHdc($hdc) }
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
            $res.Width = $w.Width; $res.Height = $w.Height
        } finally {
            $g.Dispose(); $bmp.Dispose()
        }
    } catch {
        $res.Reason = $_.Exception.Message
    }
    return $res
}

# Sample a small client-pixel box of the main window PrintWindow bitmap and
# count pixels whose max channel delta from the rail background (17,18,21)
# exceeds the contrast threshold. Used to prove each rail button renders.
function Get-RailBoxContrast {
    param([long]$Hwnd, [int]$ClientX, [int]$ClientY, [int]$Half, [int]$Threshold)
    $res = [pscustomobject]@{ Sampled = $false; Contrast = 0; Total = 0; Reason = "" }
    try {
        Add-Type -AssemblyName System.Drawing -ErrorAction Stop
        $w = [VxParNative]::Get($Hwnd)
        if (-not $w) { $res.Reason = 'invalid hwnd'; return $res }
        $bmp = New-Object System.Drawing.Bitmap -ArgumentList $w.Width, $w.Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $hdc = $g.GetHdc()
            $ok = $false
            try { $ok = [VxParNative]::PrintWindow([IntPtr]$Hwnd, $hdc, 2) } finally { $g.ReleaseHdc($hdc) }
            if (-not $ok) { $res.Reason = 'PrintWindow false'; return $res }
            $offX = $w.ClientLeft - $w.Left
            $offY = $w.ClientTop - $w.Top
            $bgR = 17; $bgG = 18; $bgB = 21
            for ($dy = -$Half; $dy -le $Half; $dy++) {
                for ($dx = -$Half; $dx -le $Half; $dx++) {
                    $px = $offX + $ClientX + $dx
                    $py = $offY + $ClientY + $dy
                    if ($px -lt 0 -or $py -lt 0 -or $px -ge $w.Width -or $py -ge $w.Height) { continue }
                    $c = $bmp.GetPixel($px, $py)
                    $d = [Math]::Max([Math]::Abs([int]$c.R - $bgR), [Math]::Max([Math]::Abs([int]$c.G - $bgG), [Math]::Abs([int]$c.B - $bgB)))
                    $res.Total++
                    if ($d -gt $Threshold) { $res.Contrast++ }
                }
            }
            $res.Sampled = $true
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

function Get-LogMatchCount {
    param([string]$LogPath, [string]$Pattern)
    if (-not $Pattern) { return 0 }
    $lines = @(Read-LogTail -Path $LogPath)
    $c = 0
    foreach ($l in $lines) { if ($l -match $Pattern) { $c++ } }
    return $c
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

# Wait until the embedded Qt child visibility equals $WantVisible (or timeout).
function Wait-QtVisible {
    param([long]$MainHwnd, [long]$QtHwnd, [bool]$WantVisible, [int]$TimeoutMs = 2500)
    $dl = (Get-Date).AddMilliseconds($TimeoutMs)
    while ((Get-Date) -lt $dl) {
        $q = Get-QtState -MainHwnd $MainHwnd -QtHwnd $QtHwnd
        if ($q -and ([bool]$q.Visible -eq $WantVisible)) { return $true }
        Start-Sleep -Milliseconds 120
    }
    return $false
}

# Wait until the log line count for $Pattern grows above $Before (or timeout).
function Wait-LogGrowth {
    param([string]$LogPath, [string]$Pattern, [int]$Before, [int]$TimeoutMs = 2500)
    $dl = (Get-Date).AddMilliseconds($TimeoutMs)
    while ((Get-Date) -lt $dl) {
        Start-Sleep -Milliseconds 150
        if ((Get-LogMatchCount -LogPath $LogPath -Pattern $Pattern) -gt $Before) { return $true }
    }
    return $false
}

# Move the pointer off the rail (into the corner) so hover states do not
# contaminate PrintWindow captures.
function Clear-Hover {
    param([long]$Hwnd)
    $lp = [IntPtr]((2 -shl 16) -bor 2)
    [void][VxParNative]::PostMessageW([IntPtr]$Hwnd, [uint32]$script:WM_MOUSEMOVE, [IntPtr]::Zero, $lp)
    Start-Sleep -Milliseconds 80
}

# Rail geometry replicated from src\sidebar.cpp (top bar 46, rail 52, pad 10,
# gap 4, 15 buttons, adaptive size clamped 26..40).
function Get-RailGeom {
    param([int]$ClientW, [int]$ClientH, [int]$OverrideFirst = 0, [int]$OverridePitch = 0, [int]$OverrideBtn = 0)
    $railH = [double]$ClientH - 46.0
    $sz = [Math]::Floor(($railH - 10.0 - 8.0 - 4.0 * 14.0) / 15.0)
    if ($sz -gt 40.0) { $sz = 40.0 }
    if ($sz -lt 26.0) { $sz = 26.0 }
    if ($OverrideBtn -gt 0) { $sz = [double]$OverrideBtn }
    $pitch = [int]($sz + 4.0)
    if ($OverridePitch -gt 0) { $pitch = $OverridePitch }
    $first = [int](46.0 + 10.0 + [Math]::Floor($sz / 2.0))
    if ($OverrideFirst -gt 0) { $first = $OverrideFirst }
    $half = [int][Math]::Floor($sz / 2.0)
    return [pscustomobject]@{
        X = ($ClientW - 26); Btn = [int]$sz; Half = $half; Pitch = $pitch;
        FirstY = $first; Top = 46.0 + 10.0; RailH = $railH
    }
}

# Anchored panel rect replicated from src\sidebar.cpp rectFor()/ClampPanelPos().
function Get-PanelRect {
    param([string]$Panel, [int]$ClientW, [int]$ClientH)
    $pw = 0.0; $ph = 0.0; $idx = 0
    switch ($Panel) {
        'macro'        { $pw = 286.0; $ph = 318.0; $idx = 5 }
        'multi'        { $pw = 348.0; $ph = 340.0; $idx = 6 }
        'video'        { $pw = 270.0; $ph = 156.0; $idx = 9 }
        'sharedfolder' { $pw = 300.0; $ph = 212.0; $idx = 12 }
        'location'     { $pw = 288.0; $ph = 220.0; $idx = 13 }
        default { return $null }
    }
    $g = Get-RailGeom -ClientW $ClientW -ClientH $ClientH
    $r0x = [double]$ClientW - 52.0 - 10.0 - $pw
    $minY = 46.0 + 8.0
    $maxY = [double]$ClientH - 8.0
    $ry = [double]($g.Top + $idx * $g.Pitch - 8.0)
    if ($ry + $ph -gt $maxY) { $ry = $maxY - $ph }
    if ($ry -lt $minY) { $ry = $minY }
    return [pscustomobject]@{ X = [int]$r0x; Y = [int]$ry; W = [int]$pw; H = [int]$ph }
}

# Sample a client-pixel region of the PrintWindow bitmap as packed 0xRRGGBB.
function Get-RegionLuma {
    param([long]$Hwnd, [int]$ClientX, [int]$ClientY, [int]$Width, [int]$Height, [int]$Step = 3)
    $out = New-Object 'System.Collections.Generic.List[int]'
    try {
        Add-Type -AssemblyName System.Drawing -ErrorAction Stop
        $w = [VxParNative]::Get($Hwnd)
        if (-not $w) { return $out }
        $bmp = New-Object System.Drawing.Bitmap -ArgumentList $w.Width, $w.Height, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        try {
            $hdc = $g.GetHdc()
            $ok = $false
            try { $ok = [VxParNative]::PrintWindow([IntPtr]$Hwnd, $hdc, 2) } finally { $g.ReleaseHdc($hdc) }
            if (-not $ok) { return $out }
            $offX = $w.ClientLeft - $w.Left
            $offY = $w.ClientTop - $w.Top
            for ($dy = 0; $dy -lt $Height; $dy += $Step) {
                for ($dx = 0; $dx -lt $Width; $dx += $Step) {
                    $px = $offX + $ClientX + $dx
                    $py = $offY + $ClientY + $dy
                    if ($px -lt 0 -or $py -lt 0 -or $px -ge $w.Width -or $py -ge $w.Height) { continue }
                    $c = $bmp.GetPixel($px, $py)
                    [void]$out.Add((([int]$c.R -shl 16) -bor ([int]$c.G -shl 8) -bor [int]$c.B))
                }
            }
        } finally {
            $g.Dispose(); $bmp.Dispose()
        }
    } catch {}
    return $out
}

function Measure-RegionChange {
    param($Before, $After, [int]$Threshold = 24)
    $n = [Math]::Min($Before.Count, $After.Count)
    $changed = 0
    for ($i = 0; $i -lt $n; $i++) {
        $a = [int]$Before[$i]; $b = [int]$After[$i]
        $dr = [Math]::Abs((($a -shr 16) -band 0xFF) - (($b -shr 16) -band 0xFF))
        $dg = [Math]::Abs((($a -shr 8) -band 0xFF) - (($b -shr 8) -band 0xFF))
        $db = [Math]::Abs(($a -band 0xFF) - ($b -band 0xFF))
        if ([Math]::Max($dr, [Math]::Max($dg, $db)) -gt $Threshold) { $changed++ }
    }
    return [pscustomobject]@{ Count = $changed; Total = $n }
}

function Measure-RegionBright {
    param($Pixels, [int]$LumaMin = 90)
    $c = 0
    foreach ($p in $Pixels) {
        $v = [int]$p
        $r = ($v -shr 16) -band 0xFF
        $g = ($v -shr 8) -band 0xFF
        $b = $v -band 0xFF
        $luma = ($r * 77 + $g * 150 + $b * 29) -shr 8
        if ($luma -ge $LumaMin) { $c++ }
    }
    return $c
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
$launchedProc = $null
$exitCode = 1
$results = [ordered]@{}

# -SkipPanels disables every deep panel probe (geometry auto-detect -> -1).
if ($SkipPanels) {
    $PanelLocationSetX = -1; $PanelLocationSetY = -1
    $PanelVideoToggleX = -1; $PanelVideoToggleY = -1
    $PanelMacroRecordX = -1; $PanelMacroRecordY = -1
    $PanelMacroStopX = -1; $PanelMacroStopY = -1
    $PanelSharedPushX = -1; $PanelSharedPushY = -1
    $PanelSharedPullX = -1; $PanelSharedPullY = -1
}

try {
    Write-Host "============================================================"
    Write-Host " VEXORA Emulator - BlueStacks-5 parity verification"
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
    $logPath = Join-Path $exeDir 'logs\vexora.log'

    # staged assets check
    $assetsDir = Join-Path $exeDir 'assets'
    $assetsStaged = @()
    if (Test-Path -LiteralPath $assetsDir) { $assetsStaged = @(Get-ChildItem -LiteralPath $assetsDir -File | ForEach-Object { $_.Name }) }
    Write-Check $(if ($assetsStaged.Count -gt 0) { 'PASS' } else { 'FAIL' }) ("assets staged beside exe (" + $assetsStaged.Count + " files): " + ($assetsStaged -join ', '))
    $results['assets staged'] = ($assetsStaged.Count -gt 0)
    $results['assets: vexora-home.apk staged'] = ($assetsStaged -contains 'vexora-home.apk')

    # --- launch ------------------------------------------------------------
    $launchedProc = Start-Process -FilePath $exe -WorkingDirectory $exeDir -PassThru
    $procId = $launchedProc.Id
    $launchAt = Get-Date
    Write-Check 'PASS' ("process launched: PID " + $procId)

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
                $wi = [VxParNative]::Get($hnd.ToInt64())
                if ($wi -and $wi.Pid -eq $procId -and $wi.Visible) { $mainInfo = $wi; break }
            }
        } catch {}
        try {
            $snap = [VxParNative]::AllWindows()
            $hit = $snap | Where-Object { $_.Pid -eq $procId -and $_.TopLevel -and ($_.Title -match 'VEXORA') -and $_.Visible } | Select-Object -First 1
            if ($hit) { $mainInfo = $hit; break }
        } catch {}
        Start-Sleep -Milliseconds 150
    }
    if (-not $mainInfo) {
        Write-Check 'FAIL' ("main window titled 'VEXORA' not found within 10s (PID " + $procId + ", exitedEarly=" + $exitedEarly + ")")
        throw "no-main-window"
    }
    $mainHwnd = [long]$mainInfo.Hwnd
    Write-Check 'PASS' ("main window found: " + (Format-Window $mainInfo))

    # --- wait for embedded Qt emulator child -------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host (" Waiting up to " + $WaitSec + "s for embedded Qt emulator window")
    Write-Host "------------------------------------------------------------"
    $embedDeadline = (Get-Date).AddSeconds($WaitSec)
    $embed = $null
    while ($true) {
        $snapWindows = [VxParNative]::AllWindows()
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

    $mainNow = [VxParNative]::Get($mainHwnd)
    $clientW = [int]$mainNow.ClientWidth
    $clientH = [int]$mainNow.ClientHeight
    Write-Check 'INFO' ("client size: " + $clientW + "x" + $clientH)

    # --- B. guest boot + launcher (adb) ------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Guest boot + launcher home"
    Write-Host "------------------------------------------------------------"
    $adb = $null
    if (-not $SkipAdb) { $adb = Find-Adb -ExeDir $exeDir }
    $serial = 'emulator-5554'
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
            $focus = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " shell dumpsys window windows") -TimeoutMs 8000
            $focusText = [string]$focus.Output
            $homeFocus = ($focusText -match 'mCurrentFocus=.*com\.vexora\.home') -or ($focusText -match 'mFocusedApp=.*com\.vexora\.home') -or ($focusText -match 'mCurrentFocus=.*Launcher')
            Write-Check $(if ($homeFocus) { 'PASS' } else { 'FAIL' }) ("foreground window is launcher home: " + $homeFocus)
            $results['launcher home in foreground'] = $homeFocus

            $guestShot = Join-Path $shotDirFull 'parity_guest_home.png'
            $gs = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " shell screencap -p /sdcard/vexora_parity_home.png") -TimeoutMs 10000
            $gp = Invoke-Adb -Adb $adb -Arguments ("-s " + $serial + " pull /sdcard/vexora_parity_home.png `"" + $guestShot + "`"") -TimeoutMs 15000
            $guestOk = (-not $gp.TimedOut) -and ($gp.ExitCode -eq 0) -and (Test-Path -LiteralPath $guestShot)
            $guestBytes = 0
            if ($guestOk) { $guestBytes = (Get-Item -LiteralPath $guestShot).Length }
            Write-Check $(if ($guestOk) { 'PASS' } else { 'WARN' }) ("guest home screenshot via adb screencap: " + $guestOk + " bytes=" + $guestBytes)
            $results['guest home screenshot via adb'] = $guestOk
        }
    }

    # --- E. quick-boot stage timings (reported) -----------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Quick-boot stage timings (reported)"
    Write-Host "------------------------------------------------------------"
    $stages = Get-BootStages -Lines @(Read-LogTail -Path $logPath)
    if ($stages.Count -gt 0) {
        foreach ($k in $stages.Keys) { Write-Check 'INFO' ("boot stage " + $k + ": " + $stages[$k] + " ms") }
        $stageEnd = 0
        if ($stages.Contains('input_ready')) { $stageEnd = $stages['input_ready'] }
        elseif ($stages.Contains('boot_completed')) { $stageEnd = $stages['boot_completed'] }
        elseif ($stages.Count -gt 0) { $stageEnd = $stages[$stages.Keys[$stages.Count - 1]] }
        Write-Check 'INFO' ("launch->last stage wall ms: " + [int]((Get-Date) - $launchAt).TotalMilliseconds + " (stage elapsedMs=" + $stageEnd + ")")
    } else {
        Write-Check 'WARN' "no 'engine: boot stage=' lines found in log tail yet"
    }

    # --- C. rail geometry + presence ----------------------------------------
    $railGeom = Get-RailGeom -ClientW $clientW -ClientH $clientH -OverrideFirst $RailFirstY -OverridePitch $RailPitch -OverrideBtn $RailBtnSize
    $railBoxHalf = if ($RailBoxHalf -gt 0) { $RailBoxHalf } else { $railGeom.Half }
    Write-Host "------------------------------------------------------------"
    Write-Host (" Rail buttons: 15 at x=W-" + $RailXFromRight + ", btn=" + $railGeom.Btn + " px, first center y=" + $railGeom.FirstY + ", pitch=" + $railGeom.Pitch + ", half=" + $railBoxHalf + " (client " + $clientW + "x" + $clientH + ")")
    Write-Host "------------------------------------------------------------"
    $railX = $clientW - $RailXFromRight
    $sShell = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'parity_00_shell.png')
    Write-Check $(if ($sShell.Saved) { 'PASS' } else { 'WARN' }) ("screenshot shell: saved=" + $sShell.Saved + " distinct=" + $sShell.Distinct + " bytes=" + $sShell.Bytes + $(if ($sShell.Reason) { " reason=" + $sShell.Reason } else { "" }))
    Clear-Hover -Hwnd $mainHwnd

    # rail background reference pixel (just below the top bar, above button 0)
    $bgProbe = Get-RailBoxContrast -Hwnd $mainHwnd -ClientX $railX -ClientY 54 -Half 1 -Threshold $RailContrastThreshold
    $results['rail background reference sampled'] = [bool]$bgProbe.Sampled
    Write-Check $(if ($bgProbe.Sampled) { 'PASS' } else { 'FAIL' }) ("rail reference pixel sampled at (" + $railX + ",54): " + $bgProbe.Sampled + " contrastPixels=" + $bgProbe.Contrast)

    $presentCount = 0
    foreach ($spec in $RailSpecs) {
        $y = $railGeom.FirstY + $railGeom.Pitch * [int]$spec.Index
        $box = Get-RailBoxContrast -Hwnd $mainHwnd -ClientX $railX -ClientY $y -Half $railBoxHalf -Threshold $RailContrastThreshold
        $ok = ($box.Sampled -and ($box.Contrast -ge $RailMinContrastPixels))
        if ($ok) { $presentCount++ }
        Write-Check $(if ($ok) { 'PASS' } else { 'FAIL' }) ("rail button renders: idx=" + $spec.Index + " " + $spec.Id + " at (" + $railX + "," + $y + ") contrastPixels=" + $box.Contrast + "/" + $box.Total + " threshold>=" + $RailMinContrastPixels)
    }
    $results['rail: 15 buttons rendered'] = ($presentCount -eq $RailSpecs.Count)
    Write-Check $(if ($presentCount -eq $RailSpecs.Count) { 'PASS' } else { 'FAIL' }) ("rail presence total: " + $presentCount + "/" + $RailSpecs.Count)

    # bottom nav presence: floating bottom-center viewport overlay, 48 px pitch,
    # y = H - 30, cx = (W - 52) / 2 -> Back(cx-48), Home(cx), Recents(cx+48).
    # 1286x640: 569/617/665 at y=610; 1366x768: 609/657/705 at y=738.
    $navCx = [int][Math]::Floor(($clientW - 52) / 2.0)
    $navCy = $clientH - 30
    $bottomIdx = 0
    foreach ($bx in @(($navCx - 48), $navCx, ($navCx + 48))) {
        $box = Get-RailBoxContrast -Hwnd $mainHwnd -ClientX ([int]$bx) -ClientY $navCy -Half 12 -Threshold $RailContrastThreshold
        $ok = ($box.Sampled -and ($box.Contrast -ge $RailMinContrastPixels))
        $names = @('back', 'home', 'recents')
        Write-Check $(if ($ok) { 'PASS' } else { 'FAIL' }) ("bottom nav overlay renders: " + $names[$bottomIdx] + " at (" + $bx + "," + $navCy + ") contrastPixels=" + $box.Contrast)
        $results['bottom nav renders: ' + $names[$bottomIdx]] = $ok
        $bottomIdx++
    }

    # --- D. rail behavior, one button at a time -----------------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Rail button actions"
    Write-Host "------------------------------------------------------------"
    $qtBefore = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
    $vx0 = [VxParNative]::Get($mainHwnd)
    Write-Check 'INFO' ("pre-action state: qtVisible=" + [bool]$qtBefore.Visible + " client=" + $vx0.ClientWidth + "x" + $vx0.ClientHeight)

    # baseline shot distinct for panel open/close delta checks
    Start-Sleep -Milliseconds 200
    Clear-Hover -Hwnd $mainHwnd
    $baseShot = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'parity_01_baseline.png')
    Write-Check 'INFO' ("baseline frame distinct=" + $baseShot.Distinct)

    foreach ($spec in $RailSpecs) {
        $id = [string]$spec.Id
        $kind = [string]$spec.Kind
        $pattern = [string]$spec.Pattern
        $mainNow = [VxParNative]::Get($mainHwnd)
        $clientW = [int]$mainNow.ClientWidth
        $clientH = [int]$mainNow.ClientHeight
        $specGeom = Get-RailGeom -ClientW $clientW -ClientH $clientH -OverrideFirst $RailFirstY -OverridePitch $RailPitch -OverrideBtn $RailBtnSize
        $y = $specGeom.FirstY + $specGeom.Pitch * [int]$spec.Index
        $railX = $clientW - $RailXFromRight
        $x = $railX
        $key = 'rail ' + $id

        if ($kind -eq 'settings') {
            $okClick = Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y
            $opened = Wait-QtVisible -MainHwnd $mainHwnd -QtHwnd $qtHwnd -WantVisible $false -TimeoutMs 2500
            Write-Check $(if ($opened) { 'PASS' } else { 'FAIL' }) ("rail settings at (" + $x + "," + $y + ") opened settings page (Qt hidden): " + $opened)
            $results[$key + ' opens'] = $opened
            if ($opened) {
                Start-Sleep -Milliseconds 400
                $s = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'parity_10_settings.png')
                Write-Check 'INFO' ("settings page screenshot: saved=" + $s.Saved + " distinct=" + $s.Distinct + " bytes=" + $s.Bytes)
                # close via X at (W - 34, 30), fallback Esc
                Send-ClientClick -Hwnd $mainHwnd -X ($clientW - 34) -Y 30 | Out-Null
                $closed = Wait-QtVisible -MainHwnd $mainHwnd -QtHwnd $qtHwnd -WantVisible $true -TimeoutMs 2500
                if (-not $closed) {
                    Send-Key -Hwnd $mainHwnd -Vk $script:VK_ESC | Out-Null
                    $closed = Wait-QtVisible -MainHwnd $mainHwnd -QtHwnd $qtHwnd -WantVisible $true -TimeoutMs 2500
                }
                Write-Check $(if ($closed) { 'PASS' } else { 'FAIL' }) ("settings closed (Qt visible): " + $closed)
                $results[$key + ' closes'] = $closed
            }
        }
        elseif ($kind -eq 'keymap') {
            $before = Get-LogMatchCount -LogPath $logPath -Pattern $pattern
            Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
            $logOk = Wait-LogGrowth -LogPath $logPath -Pattern $pattern -Before $before -TimeoutMs 2500
            $qtHidden = Wait-QtVisible -MainHwnd $mainHwnd -QtHwnd $qtHwnd -WantVisible $false -TimeoutMs 2000
            $ok = ($logOk -and $qtHidden)
            Write-Check $(if ($ok) { 'PASS' } else { 'FAIL' }) ("rail keymap at (" + $x + "," + $y + ") opened overlay (log delta=" + $logOk + " qtHidden=" + $qtHidden + "): " + $ok)
            $results[$key + ' opens'] = $ok
            if ($ok) {
                Start-Sleep -Milliseconds 400
                $s = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'parity_11_keymap.png')
                Write-Check 'INFO' ("keymap overlay screenshot: saved=" + $s.Saved + " distinct=" + $s.Distinct + " bytes=" + $s.Bytes)
                Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
                $closed = Wait-QtVisible -MainHwnd $mainHwnd -QtHwnd $qtHwnd -WantVisible $true -TimeoutMs 2500
                if (-not $closed) {
                    Send-Key -Hwnd $mainHwnd -Vk $script:VK_ESC | Out-Null
                    $closed = Wait-QtVisible -MainHwnd $mainHwnd -QtHwnd $qtHwnd -WantVisible $true -TimeoutMs 2500
                }
                Write-Check $(if ($closed) { 'PASS' } else { 'FAIL' }) ("keymap overlay closed (Qt visible): " + $closed)
                $results[$key + ' closes'] = $closed
            }
        }
        elseif ($kind -eq 'log') {
            $before = Get-LogMatchCount -LogPath $logPath -Pattern $pattern
            Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
            $logOk = Wait-LogGrowth -LogPath $logPath -Pattern $pattern -Before $before -TimeoutMs 3000
            $after = Get-LogMatchCount -LogPath $logPath -Pattern $pattern
            Write-Check $(if ($logOk) { 'PASS' } else { 'FAIL' }) ("rail " + $id + " click at (" + $x + "," + $y + ") logged /" + $pattern + "/ (count " + $before + " -> " + $after + "): " + $logOk)
            $results[$key + ' action logged'] = $logOk
            if ($id -eq 'sync' -and $logOk) {
                # sync is now ON: click the nav overlay Back button and expect
                # the key broadcast ('sync keyevent 4 -> N device(s)'), then
                # toggle sync back off.
                Start-Sleep -Milliseconds 250
                $navCxNow = [int][Math]::Floor(($clientW - 52) / 2.0)
                $navCyNow = $clientH - 30
                $bkBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'sync keyevent 4'
                Send-ClientClick -Hwnd $mainHwnd -X ($navCxNow - 48) -Y $navCyNow | Out-Null
                $bkOk = Wait-LogGrowth -LogPath $logPath -Pattern 'sync keyevent 4' -Before $bkBefore -TimeoutMs 3000
                Write-Check $(if ($bkOk) { 'PASS' } else { 'FAIL' }) ("nav Back overlay at (" + ($navCxNow - 48) + "," + $navCyNow + ") with sync ON logged 'sync keyevent 4': " + $bkOk)
                $results['nav back click broadcasts sync keyevent 4'] = $bkOk
                Start-Sleep -Milliseconds 200
                $before2 = Get-LogMatchCount -LogPath $logPath -Pattern $pattern
                Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
                $logOk2 = Wait-LogGrowth -LogPath $logPath -Pattern $pattern -Before $before2 -TimeoutMs 3000
                Write-Check $(if ($logOk2) { 'PASS' } else { 'FAIL' }) ("rail sync toggle-off click logged /" + $pattern + "/: " + $logOk2)
                $results[$key + ' toggle off'] = $logOk2
            }
        }
        elseif ($kind -eq 'fullscreen') {
            $before = Get-LogMatchCount -LogPath $logPath -Pattern $pattern
            Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
            $logOk = Wait-LogGrowth -LogPath $logPath -Pattern $pattern -Before $before -TimeoutMs 2500
            Write-Check $(if ($logOk) { 'PASS' } else { 'FAIL' }) ("rail fullscreen click at (" + $x + "," + $y + ") logged 'fullscreen on': " + $logOk)
            $results[$key + ' on'] = $logOk
            Start-Sleep -Milliseconds 500
            $fullShot = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'parity_12_fullscreen.png')
            Write-Check 'INFO' ("fullscreen screenshot: saved=" + $fullShot.Saved + " distinct=" + $fullShot.Distinct)
            $offBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'fullscreen off'
            Send-Key -Hwnd $mainHwnd -Vk $script:VK_ESC | Out-Null
            $offOk = Wait-LogGrowth -LogPath $logPath -Pattern 'fullscreen off' -Before $offBefore -TimeoutMs 2500
            Start-Sleep -Milliseconds 400
            $qtVis = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
            $ok = ($offOk -and $qtVis -and [bool]$qtVis.Visible)
            Write-Check $(if ($ok) { 'PASS' } else { 'FAIL' }) ("Esc restored from fullscreen (log 'fullscreen off'=" + $offOk + ", qtVisible=" + $(if ($qtVis) { $qtVis.Visible } else { 'n/a' }) + "): " + $ok)
            $results[$key + ' off via Esc'] = $ok
        }
        elseif ($kind -eq 'panel') {
            Clear-Hover -Hwnd $mainHwnd
            $pre = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull ('parity_tmp_pre_' + $id + '.png'))
            $rect = Get-PanelRect -Panel $id -ClientW $clientW -ClientH $clientH
            $preSig = $null
            if ($rect) { $preSig = Get-RegionLuma -Hwnd $mainHwnd -ClientX $rect.X -ClientY $rect.Y -Width $rect.W -Height $rect.H -Step 3 }
            $before = Get-LogMatchCount -LogPath $logPath -Pattern $pattern
            Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
            Start-Sleep -Milliseconds $ActionSettleMs
            $post = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull ('parity_20_' + $id + '.png'))
            Start-Sleep -Milliseconds 350
            $logDelta = (Get-LogMatchCount -LogPath $logPath -Pattern $pattern) - $before
            $distinctDelta = $post.Distinct - $pre.Distinct
            $rectChanged = 0
            $rectTotal = 0
            if ($rect) {
                $postSig = Get-RegionLuma -Hwnd $mainHwnd -ClientX $rect.X -ClientY $rect.Y -Width $rect.W -Height $rect.H -Step 3
                $chg = Measure-RegionChange -Before $preSig -After $postSig -Threshold 24
                $rectChanged = $chg.Count
                $rectTotal = $chg.Total
            }
            $regionOk = ($rect -and $rectTotal -gt 0 -and $rectChanged -ge [Math]::Max(50, [int]($rectTotal * 0.04)))
            $openOk = ($logDelta -gt 0) -or $regionOk -or ($distinctDelta -ge 6)
            $rectTxt = if ($rect) { ("rect=" + $rect.X + "," + $rect.Y + " " + $rect.W + "x" + $rect.H + " changed=" + $rectChanged + "/" + $rectTotal) } else { 'rect=n/a' }
            Write-Check $(if ($openOk) { 'PASS' } else { 'FAIL' }) ("rail " + $id + " panel at (" + $x + "," + $y + ") opened (logDelta=" + $logDelta + ", " + $rectTxt + ", distinct " + $pre.Distinct + " -> " + $post.Distinct + "): " + $openOk)
            $results[$key + ' panel opens'] = $openOk
            if ($openOk) {
                # --- deep probes: coords auto from sidebar.cpp panel geometry
                #     (param >0 overrides, -1 disables) ---
                if ($id -eq 'location' -and $rect) {
                    if ($PanelLocationSetX -ne -1) {
                        $lx = if ($PanelLocationSetX -gt 0) { $PanelLocationSetX } else { $rect.X + [int][Math]::Floor($rect.W / 2) }
                        $ly = if ($PanelLocationSetY -gt 0) { $PanelLocationSetY } else { $rect.Y + 148 }
                        if ($PanelLocationSetX -le 0) {
                            # click the SF preset chip first (defaults are already SF, this
                            # also exercises the preset row): centers at rect.X+44/111/178/245, y+108
                            Send-ClientClick -Hwnd $mainHwnd -X ($rect.X + 44) -Y ($rect.Y + 108) | Out-Null
                            Start-Sleep -Milliseconds 200
                        }
                        $locBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'location set:'
                        Send-ClientClick -Hwnd $mainHwnd -X $lx -Y $ly | Out-Null
                        $locOk = Wait-LogGrowth -LogPath $logPath -Pattern 'location set:' -Before $locBefore -TimeoutMs 6000
                        Write-Check $(if ($locOk) { 'PASS' } else { 'FAIL' }) ("location probe: Set at (" + $lx + "," + $ly + ") logs 'location set: lat,lon': " + $locOk)
                        $results['location probe logs location set'] = $locOk
                        if ($locOk) {
                            $locShot = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull 'parity_21_location_after.png')
                            Write-Check 'INFO' ("location probe screenshot: saved=" + $locShot.Saved + " distinct=" + $locShot.Distinct)
                        }
                    } else { Write-Check 'INFO' "location probe disabled (-PanelLocationSetX -1)" }
                }
                elseif ($id -eq 'video' -and $rect) {
                    if ($PanelVideoToggleX -ne -1) {
                        $vx = if ($PanelVideoToggleX -gt 0) { $PanelVideoToggleX } else { $rect.X + [int][Math]::Floor($rect.W / 2) }
                        $vy = if ($PanelVideoToggleY -gt 0) { $PanelVideoToggleY } else { $rect.Y + 82 }
                        $recDir = Join-Path $exeDir 'screenshots'
                        if (-not (Test-Path -LiteralPath $recDir)) { $recDir = $shotDirFull }
                        $beforeMp4 = @{}
                        foreach ($f in @(Get-ChildItem -LiteralPath $recDir -Filter 'vexora_rec_*.mp4' -File -ErrorAction SilentlyContinue)) { $beforeMp4[$f.Name] = $f.Length }
                        $vStartBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'screen recording started'
                        Send-ClientClick -Hwnd $mainHwnd -X $vx -Y $vy | Out-Null
                        $vStart = Wait-LogGrowth -LogPath $logPath -Pattern 'screen recording started' -Before $vStartBefore -TimeoutMs 5000
                        Write-Check $(if ($vStart) { 'PASS' } else { 'FAIL' }) ("video probe: start at (" + $vx + "," + $vy + ") logged 'screen recording started': " + $vStart)
                        Start-Sleep -Milliseconds 5000
                        $vSaveBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'screen recording saved'
                        Send-ClientClick -Hwnd $mainHwnd -X $vx -Y $vy | Out-Null
                        $vSave = Wait-LogGrowth -LogPath $logPath -Pattern 'screen recording saved' -Before $vSaveBefore -TimeoutMs 12000
                        $newMp4 = @()
                        $mp4Dl = (Get-Date).AddSeconds(12)
                        while ((Get-Date) -lt $mp4Dl) {
                            if ($vSave) { break }
                            Start-Sleep -Milliseconds 350
                            $curMp4 = @(Get-ChildItem -LiteralPath $recDir -Filter 'vexora_rec_*.mp4' -File -ErrorAction SilentlyContinue)
                            $newMp4 = @($curMp4 | Where-Object { (-not $beforeMp4.ContainsKey($_.Name)) -or ($beforeMp4[$_.Name] -ne $_.Length) })
                            if ($newMp4.Count -gt 0) { break }
                        }
                        $curMp4 = @(Get-ChildItem -LiteralPath $recDir -Filter 'vexora_rec_*.mp4' -File -ErrorAction SilentlyContinue)
                        $newMp4 = @($curMp4 | Where-Object { (-not $beforeMp4.ContainsKey($_.Name)) -or ($beforeMp4[$_.Name] -ne $_.Length) })
                        $mp4Ok = ($newMp4.Count -gt 0 -and $newMp4[0].Length -gt 0)
                        $mp4Name = ''; $mp4Bytes = 0
                        if ($newMp4.Count -gt 0) { $mp4Name = $newMp4[0].FullName; $mp4Bytes = $newMp4[0].Length }
                        Write-Check $(if ($mp4Ok) { 'PASS' } else { 'FAIL' }) ("video probe: saved new vexora_rec_*.mp4 in " + $recDir + " (logSaved=" + $vSave + " new=" + $newMp4.Count + " name=" + $mp4Name + " bytes=" + $mp4Bytes + "): " + $mp4Ok)
                        $videoOk = ($vStart -and $vSave -and $mp4Ok)
                        $results['video probe start+save'] = $videoOk
                    } else { Write-Check 'INFO' "video probe disabled (-PanelVideoToggleX -1)" }
                }
                elseif ($id -eq 'macro' -and $rect) {
                    if ($PanelMacroRecordX -ne -1) {
                        $mx = if ($PanelMacroRecordX -gt 0) { $PanelMacroRecordX } else { $rect.X + [int][Math]::Floor($rect.W / 2) }
                        $my = if ($PanelMacroRecordY -gt 0) { $PanelMacroRecordY } else { $rect.Y + 84 }
                        $sx = if ($PanelMacroStopX -gt 0) { $PanelMacroStopX } else { $mx }
                        $sy = if ($PanelMacroStopY -gt 0) { $PanelMacroStopY } else { $my }
                        $macroDir = Join-Path $exeDir 'macros'
                        $beforeJson = @{}
                        foreach ($f in @(Get-ChildItem -LiteralPath $macroDir -Filter 'macro_*.json' -File -ErrorAction SilentlyContinue)) { $beforeJson[$f.Name] = $f.Length }
                        $mStartBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'macro:? recording started'
                        Send-ClientClick -Hwnd $mainHwnd -X $mx -Y $my | Out-Null
                        $mStart = Wait-LogGrowth -LogPath $logPath -Pattern 'macro:? recording started' -Before $mStartBefore -TimeoutMs 4000
                        Write-Check $(if ($mStart) { 'PASS' } else { 'FAIL' }) ("macro probe: Record at (" + $mx + "," + $my + ") logged 'macro recording started': " + $mStart)
                        Start-Sleep -Milliseconds 300
                        # one tap inside the emulator viewport becomes a recorded touch op
                        $cfgW = 1280; $cfgH = 720
                        $cfgPath = Join-Path $exeDir 'config.json'
                        if (Test-Path -LiteralPath $cfgPath) {
                            try {
                                $cfgJson = Get-Content -Raw -LiteralPath $cfgPath | ConvertFrom-Json
                                if ($cfgJson.width) { $cfgW = [int]$cfgJson.width }
                                if ($cfgJson.height) { $cfgH = [int]$cfgJson.height }
                            } catch {}
                        }
                        $cw = [double]$clientW - 52.0
                        $ch = [double]$clientH - 46.0
                        $aspect = [double]$cfgW / [double][Math]::Max(1, $cfgH)
                        $maxW = $cw - 24.0; $maxH = $ch - 24.0
                        $vw = $maxW; $vh = $vw / $aspect
                        if ($vh -gt $maxH) { $vh = $maxH; $vw = $vh * $aspect }
                        $vcx = [int][Math]::Round(($cw - $vw) / 2.0 + $vw / 2.0)
                        $vcy = [int][Math]::Round(46.0 + ($ch - $vh) / 2.0 + $vh / 2.0)
                        Send-ClientClick -Hwnd $mainHwnd -X $vcx -Y $vcy | Out-Null
                        Start-Sleep -Milliseconds 2000
                        $mSaveBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'macro saved:|macro: saved'
                        Send-ClientClick -Hwnd $mainHwnd -X $sx -Y $sy | Out-Null
                        $mStop = Wait-LogGrowth -LogPath $logPath -Pattern 'macro saved:|macro: saved' -Before $mSaveBefore -TimeoutMs 5000
                        Write-Check $(if ($mStop) { 'PASS' } else { 'FAIL' }) ("macro probe: Stop at (" + $sx + "," + $sy + ") logged 'macro saved': " + $mStop)
                        $newJson = @()
                        $jsonDl = (Get-Date).AddSeconds(6)
                        while ((Get-Date) -lt $jsonDl) {
                            $curJson = @(Get-ChildItem -LiteralPath $macroDir -Filter 'macro_*.json' -File -ErrorAction SilentlyContinue)
                            $newJson = @($curJson | Where-Object { (-not $beforeJson.ContainsKey($_.Name)) -or ($beforeJson[$_.Name] -ne $_.Length) })
                            if ($newJson.Count -gt 0) { break }
                            Start-Sleep -Milliseconds 300
                        }
                        $jsonOk = ($newJson.Count -gt 0)
                        $jsonName = ''; $jsonBytes = 0
                        if ($jsonOk) { $jsonName = $newJson[0].FullName; $jsonBytes = $newJson[0].Length }
                        Write-Check $(if ($jsonOk) { 'PASS' } else { 'FAIL' }) ("macro probe: saved new macros\\macro_*.json (new=" + $newJson.Count + " name=" + $jsonName + " bytes=" + $jsonBytes + "): " + $jsonOk)
                        $macroOk = ($mStart -and $mStop -and $jsonOk)
                        $results['macro probe record->save'] = $macroOk
                        if ($mStart -and -not $mStop) {
                            # leave no recording dangling if Stop did not register
                            Send-ClientClick -Hwnd $mainHwnd -X $mx -Y $my | Out-Null
                        }
                    } else { Write-Check 'INFO' "macro probe disabled (-PanelMacroRecordX -1)" }
                }
                elseif ($id -eq 'sharedfolder' -and $rect) {
                    $shareDir = Join-Path $exeDir 'share'
                    if ($PanelSharedPushX -ne -1) {
                        $px = if ($PanelSharedPushX -gt 0) { $PanelSharedPushX } else { $rect.X + 80 }
                        $py = if ($PanelSharedPushY -gt 0) { $PanelSharedPushY } else { $rect.Y + 135 }
                        if (-not (Test-Path -LiteralPath $shareDir)) { New-Item -ItemType Directory -Path $shareDir -Force | Out-Null }
                        $probeFile = Join-Path $shareDir 'parity_probe.txt'
                        [System.IO.File]::WriteAllText($probeFile, "vexora parity probe " + (Get-Date).ToString('s'))
                        $pBefore = Get-LogMatchCount -LogPath $logPath -Pattern 'shared folder pushed'
                        Send-ClientClick -Hwnd $mainHwnd -X $px -Y $py | Out-Null
                        $pushOk = Wait-LogGrowth -LogPath $logPath -Pattern 'shared folder pushed' -Before $pBefore -TimeoutMs 15000
                        Write-Check $(if ($pushOk) { 'PASS' } else { 'FAIL' }) ("shared folder probe: Push at (" + $px + "," + $py + ") logged 'shared folder pushed' (probe file " + $probeFile + "): " + $pushOk)
                        $results['shared folder probe push'] = $pushOk
                    } else { Write-Check 'INFO' "shared folder probe: Push disabled (-PanelSharedPushX -1)" }
                    if ($PanelSharedPullX -ne -1) {
                        $qx = if ($PanelSharedPullX -gt 0) { $PanelSharedPullX } else { $rect.X + 220 }
                        $qy = if ($PanelSharedPullY -gt 0) { $PanelSharedPullY } else { $rect.Y + 135 }
                        $pBefore2 = Get-LogMatchCount -LogPath $logPath -Pattern 'shared folder pulled'
                        Send-ClientClick -Hwnd $mainHwnd -X $qx -Y $qy | Out-Null
                        $pullOk = Wait-LogGrowth -LogPath $logPath -Pattern 'shared folder pulled' -Before $pBefore2 -TimeoutMs 15000
                        Write-Check $(if ($pullOk) { 'PASS' } else { 'FAIL' }) ("shared folder probe: Pull at (" + $qx + "," + $qy + ") logged 'shared folder pulled': " + $pullOk)
                        $results['shared folder probe pull'] = $pullOk
                    } else { Write-Check 'INFO' "shared folder probe: Pull disabled (-PanelSharedPullX -1)" }
                }
                elseif ($id -eq 'multi' -and $rect) {
                    # list is UI-only (no log on panel open): sample the first
                    # instance row for rendered text pixels against dark panel bg
                    $rowSig = Get-RegionLuma -Hwnd $mainHwnd -ClientX ($rect.X + 14) -ClientY ($rect.Y + 36) -Width ($rect.W - 28) -Height 46 -Step 2
                    $bright = Measure-RegionBright -Pixels $rowSig -LumaMin 100
                    $rowOk = ($bright -ge 10)
                    Write-Check $(if ($rowOk) { 'PASS' } else { 'FAIL' }) ("multi-instance probe: first instance row rendered in panel at (" + $rect.X + "," + $rect.Y + ") brightPixels=" + $bright + "): " + $rowOk)
                    $results['multi-instance panel lists rows'] = $rowOk
                }
                # close: click the same rail button again, then verify the panel
                # region pixels return to the pre-open signature.
                Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
                Start-Sleep -Milliseconds $ActionSettleMs
                Clear-Hover -Hwnd $mainHwnd
                $afterClose = Save-WindowPng -Hwnd $mainHwnd -Path (Join-Path $shotDirFull ('parity_tmp_post_' + $id + '.png'))
                $closeChanged = 0
                if ($rect) {
                    $closeSig = Get-RegionLuma -Hwnd $mainHwnd -ClientX $rect.X -ClientY $rect.Y -Width $rect.W -Height $rect.H -Step 3
                    $closeChg = Measure-RegionChange -Before $preSig -After $closeSig -Threshold 24
                    $closeChanged = $closeChg.Count
                }
                $closedOk = ([Math]::Abs($afterClose.Distinct - $pre.Distinct) -le 3)
                if ($rect) { $closedOk = ($closeChanged -le [Math]::Max(20, [int]($rectTotal * 0.05))) }
                Write-Check $(if ($closedOk) { 'PASS' } else { 'FAIL' }) ("rail " + $id + " panel re-click closed (region residual=" + $closeChanged + "/" + $rectTotal + ", distinct " + $afterClose.Distinct + " vs pre " + $pre.Distinct + "): " + $closedOk)
                $results[$key + ' panel closes'] = $closedOk
            }
        }
        elseif ($kind -eq 'apk') {
            if ($SkipApkDialog) {
                Write-Check 'INFO' "rail apk dialog test skipped (-SkipApkDialog)"
            } else {
                Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
                $dlg = $null
                $dlgDl = (Get-Date).AddSeconds(4)
                while ((Get-Date) -lt $dlgDl) {
                    Start-Sleep -Milliseconds 200
                    $wins = [VxParNative]::AllWindows()
                    $hit = $wins | Where-Object { $_.Pid -eq $procId -and $_.TopLevel -and $_.Visible -and ($_.ClassName -eq '#32770' -or $_.ClassName -match 'Dialog') } | Select-Object -First 1
                    if ($hit) { $dlg = $hit; break }
                }
                $openOk = ($null -ne $dlg)
                Write-Check $(if ($openOk) { 'PASS' } else { 'FAIL' }) ("rail apk at (" + $x + "," + $y + ") opened install dialog (#32770): " + $openOk + $(if ($dlg) { " title='" + $dlg.Title + "'" } else { "" }))
                $results[$key + ' dialog opens'] = $openOk
                if ($dlg) {
                    [void][VxParNative]::PostMessageW([IntPtr]([long]$dlg.Hwnd), [uint32]$script:WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
                    $gone = $false
                    $goneDl = (Get-Date).AddSeconds(3)
                    while ((Get-Date) -lt $goneDl) {
                        Start-Sleep -Milliseconds 150
                        $still = [VxParNative]::Get([long]$dlg.Hwnd)
                        if (-not $still -or -not $still.Visible) { $gone = $true; break }
                    }
                    $alive = -not $launchedProc.HasExited
                    $qtVis = Get-QtState -MainHwnd $mainHwnd -QtHwnd $qtHwnd
                    $closedOk = ($gone -and $alive)
                    Write-Check $(if ($closedOk) { 'PASS' } else { 'FAIL' }) ("install dialog cancelled: gone=" + $gone + " processAlive=" + $alive)
                    $results[$key + ' dialog cancelled'] = $closedOk
                }
            }
        }
        elseif ($kind -eq 'screenshot') {
            $shotsDir = Join-Path $exeDir 'screenshots'
            if (-not (Test-Path -LiteralPath $shotsDir)) { New-Item -ItemType Directory -Path $shotsDir -Force | Out-Null }
            $beforeFiles = @{}
            foreach ($f in @(Get-ChildItem -LiteralPath $shotsDir -Filter '*.png' -File -ErrorAction SilentlyContinue)) { $beforeFiles[$f.Name] = $f.Length }
            $beforeLog = Get-LogMatchCount -LogPath $logPath -Pattern $pattern
            Send-ClientClick -Hwnd $mainHwnd -X $x -Y $y | Out-Null
            $newFiles = @()
            $shotDl = (Get-Date).AddSeconds(4)
            while ((Get-Date) -lt $shotDl) {
                Start-Sleep -Milliseconds 250
                $cur = @(Get-ChildItem -LiteralPath $shotsDir -Filter '*.png' -File -ErrorAction SilentlyContinue)
                $newFiles = @($cur | Where-Object { (-not $beforeFiles.ContainsKey($_.Name)) -or ($beforeFiles[$_.Name] -ne $_.Length) })
                if ($newFiles.Count -gt 0) { break }
            }
            $logOk = ((Get-LogMatchCount -LogPath $logPath -Pattern $pattern) -gt $beforeLog)
            $ok = (($newFiles.Count -gt 0) -or $logOk)
            Write-Check $(if ($ok) { 'PASS' } else { 'FAIL' }) ("rail screenshot click at (" + $x + "," + $y + ") saved new PNG (new=" + $newFiles.Count + " logDelta=" + $logOk + "): " + $ok)
            $results[$key + ' saves png'] = $ok
        }
        Start-Sleep -Milliseconds 250
    }

    # --- panel deep probes ran inside the rail action loop above ------------

    # --- F. frontend memory --------------------------------------------------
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
        $results['frontend memory reported'] = $memOk
    } catch { Write-Check 'WARN' ("memory read failed: " + $_.Exception.Message) }

    # --- WM_CLOSE clean exit --------------------------------------------------
    if ($KeepRunning) {
        Write-Check 'INFO' ("-KeepRunning: Vexora PID " + $procId + " left running")
        $exitCode = 0
        exit $exitCode
    }
    $posted = [VxParNative]::PostMessageW([IntPtr]$mainHwnd, [uint32]$script:WM_CLOSE, [IntPtr]::Zero, [IntPtr]::Zero)
    Write-Check 'INFO' ("posted WM_CLOSE: " + $posted)
    $cleanExit = $false
    $exitVal = $null
    try {
        if ($launchedProc.WaitForExit(15000)) { $cleanExit = $true; try { $exitVal = $launchedProc.ExitCode } catch {} }
    } catch {}
    $results['WM_CLOSE clean exit'] = ($cleanExit -and ($exitVal -eq 0))
    Write-Check $(if ($results['WM_CLOSE clean exit']) { 'PASS' } else { 'FAIL' }) ("WM_CLOSE: exited=" + $cleanExit + " code=" + $exitVal)

    # --- verdict ---------------------------------------------------------------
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
