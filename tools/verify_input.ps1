# verify_input.ps1 - VEXORA Emulator input-path verification (F11/Esc fullscreen, APK drop acceptance).
# Target: Windows PowerShell 5.1.
#
# What it checks:
#   1. Launches build-mingw\Vexora.exe (or -ExePath), waits for the main window
#      (class VexoraMainWindow / title *VEXORA*) owned by the launched process.
#   2. Escape while windowed is a no-op: window rect, style and fullscreen log
#      counts stay unchanged (Escape exits fullscreen only).
#   3. WM_KEYDOWN VK_F11 posted to the main window switches it to borderless
#      fullscreen: GetWindowRect equals the current monitor's rcMonitor, style
#      has WS_POPUP|WS_VISIBLE with no WS_CAPTION, and vexora.log gains a
#      "fullscreen on" line.
#   4. WM_KEYDOWN VK_ESCAPE in fullscreen restores the saved windowed rect and
#      window style, and vexora.log gains a "fullscreen off" line.
#   5. APK drag-and-drop acceptance: the main window has WS_EX_ACCEPTFILES set,
#      which DragAcceptFiles(hwnd, TRUE) applies. Simulating a real WM_DROPFILES
#      shell drop payload is skipped here (needs a shell drag source / HDROP
#      handoff); the accept-files extended style is the observable contract.
#   6. Reports keymapper-related log lines (keymap / touch inject / fullscreen)
#      from <exeDir>\logs\vexora.log.
#
# Exit code 0 only when all critical checks pass.
# The script never launches or kills emulator processes itself. Vexora may spawn
# one; shutdown is via WM_CLOSE to the Vexora main window, then waiting for the
# Vexora process to exit. Pass -KeepRunning to leave it running.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_input.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\verify_input.ps1 -ExePath "C:\path\Vexora.exe"

[CmdletBinding()]
param(
    [string]$ExePath = "",
    [int]$WindowWaitSec = 10,
    [int]$ActionWaitSec = 4,
    [switch]$KeepRunning
)

$ErrorActionPreference = 'Continue'

# ---------------------------------------------------------------------------
# Native helpers (P/Invoke): window lookup, rect/style reads, key/close posts.
# ---------------------------------------------------------------------------
$nativeCode = @'
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class VxInputNative {
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }

    [StructLayout(LayoutKind.Sequential)]
    public struct MONITORINFO {
        public int cbSize;
        public RECT rcMonitor;
        public RECT rcWork;
        public uint dwFlags;
    }

    [StructLayout(LayoutKind.Sequential)] public struct KEYBDINPUT { public ushort wVk; public ushort wScan; public uint dwFlags; public uint time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Sequential)] public struct MOUSEINPUT { public int dx; public int dy; public uint mouseData; public uint dwFlags; public uint time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Explicit)] public struct InputUnion { [FieldOffset(0)] public MOUSEINPUT mi; [FieldOffset(0)] public KEYBDINPUT ki; }
    [StructLayout(LayoutKind.Sequential)] public struct INPUT { public uint type; public InputUnion U; }

    private delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(IntPtr hWndParent, EnumWindowsProc lpEnumFunc, IntPtr lParam);
    [DllImport("user32.dll", SetLastError = true)] private static extern uint SendInput(uint nInputs, INPUT[] pInputs, int cbSize);

    // Synthetic F1 keypress via SendInput (the raw-input path the keymapper listens on).
    public static uint SendF1() {
        INPUT[] inputs = new INPUT[2];
        inputs[0].type = 1;  // INPUT_KEYBOARD
        inputs[0].U.ki.wVk = 0x70;  // VK_F1
        inputs[0].U.ki.wScan = 0x3B;
        inputs[0].U.ki.dwFlags = 0;
        inputs[1].type = 1;
        inputs[1].U.ki.wVk = 0x70;
        inputs[1].U.ki.wScan = 0x3B;
        inputs[1].U.ki.dwFlags = 2;  // KEYEVENTF_KEYUP
        return SendInput(2, inputs, Marshal.SizeOf(typeof(INPUT)));
    }

    // Find the embedded Qt emulator child under mainHwnd: returns { hwnd, visible(0/1) }.
    public static long[] FindQtChild(long mainHwnd) {
        long hit = 0; int vis = 0;
        EnumChildWindows(new IntPtr(mainHwnd), delegate(IntPtr h, IntPtr l) {
            StringBuilder cls = new StringBuilder(256);
            GetClassNameW(h, cls, cls.Capacity);
            StringBuilder txt = new StringBuilder(512);
            GetWindowTextW(h, txt, txt.Capacity);
            string c = cls.ToString(); string t = txt.ToString();
            if (c.IndexOf("Qt", StringComparison.OrdinalIgnoreCase) >= 0 && t.IndexOf("Android Emulator", StringComparison.OrdinalIgnoreCase) >= 0) {
                hit = h.ToInt64(); vis = IsWindowVisible(h) ? 1 : 0;
                return false;
            }
            return true;
        }, IntPtr.Zero);
        return new long[] { hit, vis };
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassNameW(IntPtr hWnd, StringBuilder lpClassName, int nMaxCount);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowTextW(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);
    [DllImport("user32.dll")] private static extern IntPtr GetParent(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern bool IsWindow(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr hWnd, out RECT lpRect);
    [DllImport("user32.dll", EntryPoint = "GetWindowLongPtrW")] private static extern IntPtr GetWindowLongPtr64(IntPtr hWnd, int nIndex);
    [DllImport("user32.dll", EntryPoint = "GetWindowLongW")] private static extern int GetWindowLong32(IntPtr hWnd, int nIndex);
    [DllImport("user32.dll")] private static extern IntPtr MonitorFromWindow(IntPtr hwnd, uint dwFlags);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern bool GetMonitorInfoW(IntPtr hMonitor, ref MONITORINFO lpmi);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern bool PostMessageW(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")] private static extern bool SetProcessDPIAware();

    public static void MakeDpiAware() {
        try { SetProcessDPIAware(); } catch { }
    }

    public static long FindMainWindow(uint pid) {
        long visibleHit = 0;
        long anyHit = 0;
        EnumWindows(delegate(IntPtr h, IntPtr l) {
            uint p = 0;
            GetWindowThreadProcessId(h, out p);
            if (p != pid) return true;
            if (GetParent(h) != IntPtr.Zero) return true;
            StringBuilder cls = new StringBuilder(256);
            GetClassNameW(h, cls, cls.Capacity);
            StringBuilder txt = new StringBuilder(512);
            GetWindowTextW(h, txt, txt.Capacity);
            string c = cls.ToString();
            string t = txt.ToString();
            bool match = (c == "VexoraMainWindow") || (t.IndexOf("VEXORA", StringComparison.OrdinalIgnoreCase) >= 0);
            if (!match) return true;
            if (IsWindowVisible(h)) { visibleHit = h.ToInt64(); return false; }
            if (anyHit == 0) anyHit = h.ToInt64();
            return true;
        }, IntPtr.Zero);
        if (visibleHit != 0) return visibleHit;
        return anyHit;
    }

    public static bool WindowAlive(long hwnd) {
        if (hwnd == 0) return false;
        return IsWindow(new IntPtr(hwnd));
    }

    public static int[] GetRectArray(long hwnd) {
        IntPtr h = new IntPtr(hwnd);
        if (!IsWindow(h)) return null;
        RECT r;
        if (!GetWindowRect(h, out r)) return null;
        return new int[] { r.Left, r.Top, r.Right, r.Bottom };
    }

    public static long GetStyle(long hwnd, int index) {
        IntPtr h = new IntPtr(hwnd);
        if (IntPtr.Size == 8) return GetWindowLongPtr64(h, index).ToInt64();
        return (long)GetWindowLong32(h, index);
    }

    public static int[] GetMonitorRectArray(long hwnd) {
        IntPtr h = new IntPtr(hwnd);
        if (!IsWindow(h)) return null;
        IntPtr mon = MonitorFromWindow(h, 2);
        if (mon == IntPtr.Zero) return null;
        MONITORINFO mi = new MONITORINFO();
        mi.cbSize = Marshal.SizeOf(typeof(MONITORINFO));
        if (!GetMonitorInfoW(mon, ref mi)) return null;
        return new int[] { mi.rcMonitor.Left, mi.rcMonitor.Top, mi.rcMonitor.Right, mi.rcMonitor.Bottom };
    }

    public static bool PostKeyDown(long hwnd, int vk) {
        return PostMessageW(new IntPtr(hwnd), 0x0100, new IntPtr(vk), new IntPtr(1));
    }

    public static bool PostClose(long hwnd) {
        return PostMessageW(new IntPtr(hwnd), 0x0010, IntPtr.Zero, IntPtr.Zero);
    }
}
'@

if (-not ('VxInputNative' -as [type])) {
    try {
        Add-Type -TypeDefinition $nativeCode -Language CSharp -ErrorAction Stop
    } catch {
        Write-Host ("[FAIL] could not compile P/Invoke helper: " + $_.Exception.Message)
        exit 2
    }
}
try { [VxInputNative]::MakeDpiAware() } catch {}

# Style / message constants (decimal longs to stay PS 5.1 safe).
$MASK32 = [long]4294967295            # 0xFFFFFFFF
$WS_POPUP = [long]2147483648         # 0x80000000
$WS_VISIBLE = [long]268435456        # 0x10000000
$WS_CAPTION = [long]12582912         # 0x00C00000
$GWLP_STYLE = -16
$GWLP_EXSTYLE = -20
$WS_EX_ACCEPTFILES = [long]16        # 0x00000010
$VK_ESCAPE = 0x1B
$VK_F11 = 0x7A

# ---------------------------------------------------------------------------
# Small helpers
# ---------------------------------------------------------------------------
function Write-Check {
    param([string]$Status, [string]$Message)
    Write-Host ("[{0}] {1}" -f $Status, $Message)
}

function Format-Rect {
    param($R)
    if ($null -eq $R) { return '<none>' }
    return ("({0},{1})-({2},{3}) {4}x{5}" -f $R[0], $R[1], $R[2], $R[3], ([int]$R[2] - [int]$R[0]), ([int]$R[3] - [int]$R[1]))
}

function Compare-Rect {
    param($A, $B, [int]$Tolerance = 2)
    if ($null -eq $A -or $null -eq $B) { return $false }
    if ($A.Length -ne 4 -or $B.Length -ne 4) { return $false }
    for ($i = 0; $i -lt 4; $i++) {
        if ([Math]::Abs([int]$A[$i] - [int]$B[$i]) -gt $Tolerance) { return $false }
    }
    return $true
}

function Read-LogTail {
    param([string]$Path, [int]$MaxBytes = 131072)
    if (-not (Test-Path -LiteralPath $Path)) { return '' }
    $fs = $null
    try {
        $fs = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        if ($fs.Length -gt $MaxBytes) { [void]$fs.Seek($fs.Length - $MaxBytes, [System.IO.SeekOrigin]::Begin) }
        $sr = New-Object -TypeName System.IO.StreamReader -ArgumentList $fs, ([System.Text.Encoding]::UTF8)
        $text = $sr.ReadToEnd()
        return $text
    } catch {
        return ''
    } finally {
        if ($fs) { $fs.Dispose() }
    }
}

function Count-LogLine {
    param([string]$Text, [string]$Pattern)
    $count = 0
    if ([string]::IsNullOrEmpty($Text)) { return 0 }
    foreach ($line in ($Text -split "`r?`n")) {
        if ($line -match $Pattern) { $count++ }
    }
    return $count
}

# Send F1 through SendInput (raw input sink path, same as a physical key), then
# wait for the embedded Qt child's visibility to flip to $ExpectVisible and the
# matching overlay log line to appear.
function Test-F1OverlayToggle {
    param([long]$MainHwnd, [string]$LogPath, [bool]$ExpectVisible, [string]$LogPattern, [int]$TimeoutMs = 3000)
    $qt = [VxInputNative]::FindQtChild($MainHwnd)
    if ($qt[0] -eq 0) { return [pscustomobject]@{ Ok = $false; Detail = 'Qt child not found under main window' } }
    $sent = [VxInputNative]::SendF1()
    $deadline = (Get-Date).AddMilliseconds($TimeoutMs)
    $lastVis = -1
    $logHit = $false
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 120
        $now = [VxInputNative]::FindQtChild($MainHwnd)
        if ($now[0] -eq 0) { return [pscustomobject]@{ Ok = $false; Detail = 'Qt child disappeared' } }
        $lastVis = [int]$now[1]
        $logHit = ((Count-LogLine (Read-LogTail $LogPath) $LogPattern) -gt 0)
        if (($lastVis -eq $(if ($ExpectVisible) { 1 } else { 0 })) -and $logHit) {
            return [pscustomobject]@{ Ok = $true; Detail = ("SendInput returned " + $sent + ", qtVisible=" + $lastVis + ", logHit=" + $logHit) }
        }
    }
    return [pscustomobject]@{ Ok = $false; Detail = ("SendInput returned " + $sent + ", qtVisible=" + $lastVis + ", logHit=" + $logHit + " (expected visible=" + $ExpectVisible + " + log /" + $LogPattern + "/)") }
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
$launchedProc = $null
$hwnd = [long]0
$logPath = ''
$exitCode = 1
$winOk = $false
$escNoopOk = $false
$fsOk = $false
$restoreOk = $false
$dragOk = $false
$f1OpenOk = $false
$f1CloseOk = $false

try {
    Write-Host "============================================================"
    Write-Host " VEXORA Emulator - input / fullscreen verification"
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
        $exitCode = 1
        throw 'exe-not-found'
    }
    $exeDir = Split-Path -Parent $exe
    $logPath = Join-Path $exeDir 'logs\vexora.log'
    Write-Check 'INFO' ("exe: " + $exe)
    Write-Check 'INFO' ("log: " + $logPath)

    # --- launch ------------------------------------------------------------
    $launchedProc = Start-Process -FilePath $exe -WorkingDirectory $exeDir -PassThru
    $procPid = [uint32]$launchedProc.Id
    Write-Check 'PASS' ("process launched: PID " + $procPid)

    # --- wait for main window ---------------------------------------------
    $deadline = (Get-Date).AddSeconds($WindowWaitSec)
    $exitedEarly = $false
    while ((Get-Date) -lt $deadline) {
        try { if ($launchedProc.HasExited) { $exitedEarly = $true; break } } catch {}
        $h = [VxInputNative]::FindMainWindow($procPid)
        if ($h -ne 0) { $hwnd = $h; break }
        Start-Sleep -Milliseconds 200
    }
    if ($hwnd -ne 0) {
        $winOk = $true
        $initialRect = [VxInputNative]::GetRectArray($hwnd)
        Write-Check 'PASS' ("main window found: hwnd=0x" + $hwnd.ToString('X') + " rect=" + (Format-Rect $initialRect))
    } else {
        if ($exitedEarly) {
            $earlyCode = '?'
            try { $earlyCode = $launchedProc.ExitCode } catch {}
            Write-Check 'FAIL' ("Vexora exited before creating its main window (exit code " + $earlyCode + ")")
        } else {
            Write-Check 'FAIL' ("main window class 'VexoraMainWindow' / title '*VEXORA*' not found within " + $WindowWaitSec + "s (PID " + $procPid + ")")
        }
        throw 'no-main-window'
    }

    # Let the window settle (ShowWindow / first frames).
    Start-Sleep -Milliseconds 400

    $savedRect = [VxInputNative]::GetRectArray($hwnd)
    $savedStyle = [VxInputNative]::GetStyle($hwnd, $GWLP_STYLE) -band $MASK32
    $savedExStyle = [VxInputNative]::GetStyle($hwnd, $GWLP_EXSTYLE) -band $MASK32
    Write-Check 'INFO' ("windowed rect: " + (Format-Rect $savedRect) + " style=0x" + $savedStyle.ToString('X8') + " exstyle=0x" + $savedExStyle.ToString('X8'))

    $logOnBefore = Count-LogLine (Read-LogTail $logPath) 'fullscreen on'
    $logOffBefore = Count-LogLine (Read-LogTail $logPath) 'fullscreen off'

    # --- check E: APK drag-drop acceptance (WS_EX_ACCEPTFILES) -------------
    $dragOk = (($savedExStyle -band $WS_EX_ACCEPTFILES) -ne 0)
    Write-Check $(if ($dragOk) { 'PASS' } else { 'FAIL' }) ("DragAcceptFiles applied (WS_EX_ACCEPTFILES=0x10): " + $dragOk + " (exstyle=0x" + $savedExStyle.ToString('X8') + ")")
    Write-Check 'INFO' "WM_DROPFILES payload simulation skipped (needs a shell drag source / HDROP handoff); WS_EX_ACCEPTFILES is the observable contract"

    # --- check B: Escape while windowed is a no-op -------------------------
    if (-not [VxInputNative]::PostKeyDown($hwnd, $VK_ESCAPE)) {
        Write-Check 'FAIL' "PostMessage WM_KEYDOWN VK_ESCAPE failed"
    } else {
        Start-Sleep -Milliseconds 600
        $aliveAfter = [VxInputNative]::WindowAlive($hwnd)
        $rectAfter = [VxInputNative]::GetRectArray($hwnd)
        $styleAfter = [VxInputNative]::GetStyle($hwnd, $GWLP_STYLE) -band $MASK32
        $logNow = Read-LogTail $logPath
        $onNow = Count-LogLine $logNow 'fullscreen on'
        $offNow = Count-LogLine $logNow 'fullscreen off'
        $sameRect = Compare-Rect $rectAfter $savedRect 2
        $sameStyle = ($styleAfter -eq $savedStyle)
        $noLog = (($onNow -eq $logOnBefore) -and ($offNow -eq $logOffBefore))
        $escNoopOk = ($aliveAfter -and $sameRect -and $sameStyle -and $noLog)
        Write-Check $(if ($escNoopOk) { 'PASS' } else { 'FAIL' }) ("VK_ESCAPE while windowed is a no-op: alive=" + $aliveAfter + " rectSame=" + $sameRect + " styleSame=" + $sameStyle + " noFullscreenLog=" + $noLog)
        if (-not $escNoopOk) {
            Write-Check 'INFO' ("after Esc no-op probe: rect=" + (Format-Rect $rectAfter) + " style=0x" + $styleAfter.ToString('X8'))
        }
    }

    # --- check C: F11 -> borderless fullscreen over monitor rect -----------
    if (-not [VxInputNative]::WindowAlive($hwnd)) {
        Write-Check 'FAIL' "window disappeared before F11 test"
    } else {
        $monRect = [VxInputNative]::GetMonitorRectArray($hwnd)
        Write-Check 'INFO' ("monitor rect: " + (Format-Rect $monRect))
        if (-not [VxInputNative]::PostKeyDown($hwnd, $VK_F11)) {
            Write-Check 'FAIL' "PostMessage WM_KEYDOWN VK_F11 failed"
        } else {
            $deadline = (Get-Date).AddSeconds($ActionWaitSec)
            $probe = 'no probe'
            $rectNow = $null
            $styleNow = [long]0
            while ((Get-Date) -lt $deadline) {
                if (-not [VxInputNative]::WindowAlive($hwnd)) { $probe = 'window gone'; break }
                $rectNow = [VxInputNative]::GetRectArray($hwnd)
                $styleNow = [VxInputNative]::GetStyle($hwnd, $GWLP_STYLE) -band $MASK32
                $onNow = Count-LogLine (Read-LogTail $logPath) 'fullscreen on'
                $rectHit = Compare-Rect $rectNow $monRect 2
                $popupOn = (($styleNow -band $WS_POPUP) -ne 0)
                $visibleOn = (($styleNow -band $WS_VISIBLE) -ne 0)
                $captionOff = (($styleNow -band $WS_CAPTION) -eq 0)
                $logHit = ($onNow -gt $logOnBefore)
                if ($rectHit -and $popupOn -and $visibleOn -and $captionOff -and $logHit) {
                    $fsOk = $true
                    break
                }
                $probe = ("rect=" + (Format-Rect $rectNow) + " style=0x" + $styleNow.ToString('X8') + " monitorRectHit=" + $rectHit + " popup=" + $popupOn + " visible=" + $visibleOn + " captionOff=" + $captionOff + " fullscreenOnLog=" + $onNow + " (before " + $logOnBefore + ")")
                Start-Sleep -Milliseconds 100
            }
            if ($fsOk) {
                Write-Check 'PASS' ("VK_F11 -> borderless fullscreen: rect=" + (Format-Rect $rectNow) + " style=0x" + $styleNow.ToString('X8') + " log 'fullscreen on' +1")
            } else {
                Write-Check 'FAIL' ("VK_F11 did not switch to borderless fullscreen: " + $probe)
            }
        }
    }

    # --- check D: Escape in fullscreen restores windowed rect/style --------
    if (-not [VxInputNative]::WindowAlive($hwnd)) {
        Write-Check 'FAIL' "window disappeared before Esc restore test"
    } else {
        $logOffBefore2 = Count-LogLine (Read-LogTail $logPath) 'fullscreen off'
        if (-not [VxInputNative]::PostKeyDown($hwnd, $VK_ESCAPE)) {
            Write-Check 'FAIL' "PostMessage WM_KEYDOWN VK_ESCAPE failed"
        } else {
            $deadline = (Get-Date).AddSeconds($ActionWaitSec)
            $probe = 'no probe'
            $rectNow = $null
            $styleNow = [long]0
            while ((Get-Date) -lt $deadline) {
                if (-not [VxInputNative]::WindowAlive($hwnd)) { $probe = 'window gone'; break }
                $rectNow = [VxInputNative]::GetRectArray($hwnd)
                $styleNow = [VxInputNative]::GetStyle($hwnd, $GWLP_STYLE) -band $MASK32
                $offNow = Count-LogLine (Read-LogTail $logPath) 'fullscreen off'
                $rectBack = Compare-Rect $rectNow $savedRect 2
                $styleBack = ($styleNow -eq $savedStyle)
                $logHit = ($offNow -gt $logOffBefore2)
                if ($rectBack -and $styleBack -and $logHit) {
                    $restoreOk = $true
                    break
                }
                $probe = ("rect=" + (Format-Rect $rectNow) + " (saved " + (Format-Rect $savedRect) + ") style=0x" + $styleNow.ToString('X8') + " (saved 0x" + $savedStyle.ToString('X8') + ") rectBack=" + $rectBack + " styleBack=" + $styleBack + " fullscreenOffLog=" + $offNow + " (before " + $logOffBefore2 + ")")
                Start-Sleep -Milliseconds 100
            }
            if ($restoreOk) {
                Write-Check 'PASS' ("VK_ESCAPE -> windowed restored: rect=" + (Format-Rect $rectNow) + " style=0x" + $styleNow.ToString('X8') + " log 'fullscreen off' +1")
            } else {
                Write-Check 'FAIL' ("VK_ESCAPE did not restore windowed window: " + $probe)
            }
        }
    }

    # --- check F1: SendInput F1 opens / closes the keymap overlay ----------
    # The overlay hides the embedded Qt child, so wait for the child to embed first.
    $qtWaitDeadline = (Get-Date).AddSeconds(40)
    while ([VxInputNative]::WindowAlive($hwnd) -and (Get-Date) -lt $qtWaitDeadline) {
        $qtProbe = [VxInputNative]::FindQtChild($hwnd)
        if ($qtProbe[0] -ne 0) { break }
        Start-Sleep -Milliseconds 500
    }
    if ([VxInputNative]::WindowAlive($hwnd)) {
        $f1Open = Test-F1OverlayToggle -MainHwnd $hwnd -LogPath $logPath -ExpectVisible $false -LogPattern 'keymap overlay opened'
        $f1OpenOk = $f1Open.Ok
        Write-Check $(if ($f1OpenOk) { 'PASS' } else { 'FAIL' }) ("SendInput F1 opens keymap overlay (Qt child hidden + log): " + $f1OpenOk + " (" + $f1Open.Detail + ")")
        if ($f1OpenOk) {
            $f1Close = Test-F1OverlayToggle -MainHwnd $hwnd -LogPath $logPath -ExpectVisible $true -LogPattern 'keymap overlay closed'
            $f1CloseOk = $f1Close.Ok
            Write-Check $(if ($f1CloseOk) { 'PASS' } else { 'FAIL' }) ("SendInput F1 closes keymap overlay (Qt child visible + log): " + $f1CloseOk + " (" + $f1Close.Detail + ")")
        }
    }

    # --- check F: report keymapper-related log lines -----------------------
    Write-Host "------------------------------------------------------------"
    Write-Host " Keymapper / fullscreen log lines (tail of vexora.log)"
    Write-Host "------------------------------------------------------------"
    $logTail = Read-LogTail $logPath
    $matched = @()
    if (-not [string]::IsNullOrEmpty($logTail)) {
        foreach ($line in ($logTail -split "`r?`n")) {
            if ($line -match '(?i)(keymap|keymapper|touch inject|fullscreen)') { $matched += $line }
        }
    }
    $show = $matched
    if ($show.Count -gt 20) { $show = $show[($show.Count - 20)..($show.Count - 1)] }
    if ($show.Count -gt 0) {
        foreach ($line in $show) { Write-Host ("  " + $line) }
        Write-Check 'PASS' ("keymapper/fullscreen log lines reported: " + $matched.Count + " matching line(s), showing last " + $show.Count)
    } else {
        Write-Check 'WARN' ("no keymapper/fullscreen lines found in " + $logPath)
    }

    # --- verdict -----------------------------------------------------------
    Write-Host "------------------------------------------------------------"
    Write-Check $(if ($winOk) { 'PASS' } else { 'FAIL' }) "check A: Vexora main window found"
    Write-Check $(if ($escNoopOk) { 'PASS' } else { 'FAIL' }) "check B: Escape only exits fullscreen (windowed no-op)"
    Write-Check $(if ($fsOk) { 'PASS' } else { 'FAIL' }) "check C: F11 switches to borderless fullscreen over monitor rect"
    Write-Check $(if ($restoreOk) { 'PASS' } else { 'FAIL' }) "check D: Escape restores windowed rect/style"
    Write-Check $(if ($dragOk) { 'PASS' } else { 'FAIL' }) "check E: DragAcceptFiles (WS_EX_ACCEPTFILES) set"
    Write-Check $(if ($f1OpenOk) { 'PASS' } else { 'FAIL' }) "check F: SendInput F1 opens keymap overlay (raw input)"
    Write-Check $(if ($f1CloseOk) { 'PASS' } else { 'FAIL' }) "check G: SendInput F1 closes keymap overlay"
    if ($winOk -and $escNoopOk -and $fsOk -and $restoreOk -and $dragOk -and $f1OpenOk -and $f1CloseOk) {
        $exitCode = 0
        Write-Host "RESULT: PASS"
    } else {
        $exitCode = 1
        Write-Host "RESULT: FAIL"
    }
    Write-Host "============================================================"
} catch {
    if ($_.Exception.Message -eq 'exe-not-found' -or $_.Exception.Message -eq 'no-main-window') {
        Write-Host "============================================================"
        Write-Host "RESULT: FAIL"
        Write-Host "============================================================"
    } else {
        Write-Host ("[FAIL] unexpected error: " + $_.Exception.Message)
        if ($_.ScriptStackTrace) { Write-Host ("       " + ($_.ScriptStackTrace -replace "`r?`n", " | ")) }
    }
    $exitCode = 1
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
                    # Close Vexora cleanly via WM_CLOSE; Vexora itself stops the emulator it spawned.
                    if ($hwnd -ne 0 -and [VxInputNative]::WindowAlive($hwnd)) {
                        [void][VxInputNative]::PostClose($hwnd)
                    } else {
                        [void]$launchedProc.CloseMainWindow()
                    }
                    if (-not $launchedProc.WaitForExit(20000)) {
                        Write-Host ("[WARN] Vexora (PID " + $launchedProc.Id + ") did not exit after WM_CLOSE - forcing stop of Vexora only")
                        try { Stop-Process -Id $launchedProc.Id -Force -ErrorAction SilentlyContinue } catch {}
                    } else {
                        $exitText = '?'
                        try { $exitText = $launchedProc.ExitCode } catch {}
                        Write-Host ("[INFO] Vexora (PID " + $launchedProc.Id + ") closed via WM_CLOSE (exit code " + $exitText + ")")
                    }
                }
            } catch {
                Write-Host ("[WARN] cleanup error: " + $_.Exception.Message)
            }
        }
    }
}

exit $exitCode
