param(
    [switch]$SkipSdk,
    [switch]$SkipImGui,
    [switch]$FactoryReset,
    [int]$ApiLevel = 30
)

# VEXORA-Emulator - Android SDK engine bootstrap (Windows PowerShell 5.1 compatible)
# Steps: cmdline-tools, licenses + packages, AVD Vexora_VM, Dear ImGui v1.91.9b.

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
} catch {
    # TLS 1.2 unavailable - WebClient falls back to system default.
}

$Root = $PSScriptRoot
$Engine = Join-Path $Root 'engine'
# Resolve the long form of TEMP: on some machines $env:TEMP is an 8.3 short path
# (C:\Users\NAME~1\...) that breaks Move-Item in Windows PowerShell 5.1.
$TempDir = [System.IO.Path]::GetTempPath().TrimEnd('\')
$CmdUrl = 'https://dl.google.com/android/repository/commandlinetools-win-17093898_latest.zip'
$ImguiUrl = 'https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b.zip'
$SysImagePackage = "system-images;android-$ApiLevel;google_apis_playstore;x86_64"
$SysImageDir = Join-Path $Engine "system-images\android-$ApiLevel\google_apis_playstore\x86_64"
$SdkManager = Join-Path $Engine 'cmdline-tools\latest\bin\sdkmanager.bat'
$AvdManager = Join-Path $Engine 'cmdline-tools\latest\bin\avdmanager.bat'
$ImguiDir = Join-Path $Root 'third_party\imgui'

function Get-CachedDownload {
    param(
        [string]$Url,
        [string]$Destination,
        [long]$MinBytes
    )

    if (Test-Path -LiteralPath $Destination) {
        try {
            $existing = (Get-Item -LiteralPath $Destination).Length
            if ($existing -ge $MinBytes) {
                Write-Host "[cache] $Destination ($existing bytes)"
                return
            }
            Write-Host "[cache] $Destination too small ($existing bytes), re-downloading"
        } catch {
            # fall through to download
        }
    }

    $part = $Destination + '.part'
    if (Test-Path -LiteralPath $part) {
        Remove-Item -LiteralPath $part -Force -ErrorAction SilentlyContinue
    }

    for ($attempt = 1; $attempt -le 3; $attempt++) {
        try {
            Write-Host "[download] $Url (attempt $attempt)"
            $client = New-Object System.Net.WebClient
            try {
                $client.Headers.Add('User-Agent', 'VEXORA-setup/1.0')
                $client.DownloadFile($Url, $part)
            } finally {
                $client.Dispose()
            }
            $size = (Get-Item -LiteralPath $part).Length
            if ($size -ge $MinBytes) {
                Move-Item -LiteralPath $part -Destination $Destination -Force
                Write-Host "[download] saved $Destination ($size bytes)"
                return
            }
            Write-Host "[download] attempt $attempt returned only $size bytes"
        } catch {
            Write-Host "[download] attempt $attempt failed: $($_.Exception.Message)"
        }
        if (Test-Path -LiteralPath $part) {
            Remove-Item -LiteralPath $part -Force -ErrorAction SilentlyContinue
        }
        Start-Sleep -Seconds 3
    }

    throw "Failed to download $Url"
}

function Invoke-Tool {
    param(
        [string]$Exe,
        [string[]]$Arguments,
        [string]$StdinText
    )

    if (-not (Test-Path -LiteralPath $Exe)) {
        throw "Required tool not found: $Exe"
    }

    # Windows PowerShell 5.1 leaves semicolons/comma args unquoted for .bat/cmd
    # execution, and cmd splits them into separate arguments. Wrap them in literal
    # double quotes so sdkmanager/avdmanager receive one token (e.g. system-images;...).
    $callArgs = @()
    foreach ($arg in $Arguments) {
        if ($arg -match '[;,]') {
            $callArgs += ('"' + $arg + '"')
        } else {
            $callArgs += $arg
        }
    }

    $saved = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    $exitCode = 1
    try {
        if ($null -ne $StdinText -and $StdinText.Length -gt 0) {
            $StdinText | & $Exe @callArgs
        } else {
            & $Exe @callArgs
        }
        $exitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $saved
    }

    if ($exitCode -ne 0) {
        throw "Command failed (exit $exitCode): $Exe $($Arguments -join ' ')"
    }
}

function Set-IniKey {
    param(
        [System.Collections.ArrayList]$Lines,
        [string]$Key,
        [string]$Value
    )

    $pattern = '^\s*' + [regex]::Escape($Key) + '\s*='
    $replaced = $false
    for ($i = 0; $i -lt $Lines.Count; $i++) {
        if ($Lines[$i] -match $pattern) {
            if (-not $replaced) {
                $Lines[$i] = "$Key=$Value"
                $replaced = $true
            } else {
                $Lines.RemoveAt($i)
                $i--
            }
        }
    }
    if (-not $replaced) {
        [void]$Lines.Add("$Key=$Value")
    }
}

function Get-AvdHome {
    $avdHome = $env:ANDROID_AVD_HOME
    if ([string]::IsNullOrWhiteSpace($avdHome)) {
        $avdHome = Join-Path $env:USERPROFILE '.android\avd'
    }
    return $avdHome
}

function Disable-VendorForceEncrypt {
    param([string]$ImagePath)

    # The android-$ApiLevel emulator /vendor/etc/fstab.ranchu forces full-disk
    # encryption with its key footer on /dev/block/vdd (encryptionkey.img).
    # An interrupted first-boot encryption leaves CRYPT_INCONSISTENT_STATE in
    # that footer, so vold drops to CryptKeeper ("Encryption unsuccessful") on
    # every later boot even after userdata is wiped. Remove the forceencrypt
    # flag from the ext4 vendor image by overwriting ",forceencrypt=/dev/block/vdd"
    # with spaces (identical byte length keeps all ext4 metadata intact).
    if (-not (Test-Path -LiteralPath $ImagePath)) { return $false }

    $token = ',forceencrypt=/dev/block/vdd'
    $chunkSize = 4194304
    $fs = [System.IO.File]::Open($ImagePath, [System.IO.FileMode]::Open, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::Read)
    try {
        $buf = New-Object byte[] $chunkSize
        $tail = ''
        $base = [long]0
        while (($read = $fs.Read($buf, 0, $buf.Length)) -gt 0) {
            $text = [System.Text.Encoding]::ASCII.GetString($buf, 0, $read)
            $combined = $tail + $text
            $idx = $combined.IndexOf($token)
            if ($idx -ge 0) {
                $offset = $base - $tail.Length + $idx
                $fs.Seek($offset, [System.IO.SeekOrigin]::Begin) | Out-Null
                $pad = New-Object byte[] $token.Length
                for ($i = 0; $i -lt $pad.Length; $i++) { $pad[$i] = 0x20 }
                $fs.Write($pad, 0, $pad.Length)
                $fs.Flush()
                return $true
            }
            $base += $read
            $keep = [Math]::Min($token.Length - 1, $combined.Length)
            $tail = $combined.Substring($combined.Length - $keep)
        }
        return $false
    } finally {
        $fs.Close()
    }
}

try {
    New-Item -ItemType Directory -Path $Engine -Force | Out-Null

    # ------------------------------------------------------------------
    # Step 1 - Android SDK Command-Line Tools -> engine\cmdline-tools\latest
    # ------------------------------------------------------------------
    if ($SkipSdk) {
        Write-Host '[step 1] skipped (-SkipSdk)'
    } elseif (Test-Path -LiteralPath $SdkManager) {
        Write-Host "[step 1] cmdline-tools already present: $SdkManager"
    } else {
        Write-Host '[step 1] fetching Android SDK command-line tools'
        $cmdZip = Join-Path $TempDir 'commandlinetools-win-17093898_latest.zip'
        Get-CachedDownload -Url $CmdUrl -Destination $cmdZip -MinBytes 5000000

        $extractDir = Join-Path $TempDir 'vexora-cmdline-tools-extract'
        if (Test-Path -LiteralPath $extractDir) {
            Remove-Item -LiteralPath $extractDir -Recurse -Force
        }
        New-Item -ItemType Directory -Path $extractDir -Force | Out-Null
        Expand-Archive -LiteralPath $cmdZip -DestinationPath $extractDir -Force

        $zipRoot = Join-Path $extractDir 'cmdline-tools'
        if (-not (Test-Path -LiteralPath (Join-Path $zipRoot 'bin\sdkmanager.bat'))) {
            throw "cmdline-tools zip layout unexpected: bin\sdkmanager.bat missing under $zipRoot"
        }

        $latestDir = Join-Path $Engine 'cmdline-tools\latest'
        $toolsParent = Join-Path $Engine 'cmdline-tools'
        New-Item -ItemType Directory -Path $toolsParent -Force | Out-Null
        if (Test-Path -LiteralPath $latestDir) {
            Remove-Item -LiteralPath $latestDir -Recurse -Force
        }
        Move-Item -LiteralPath $zipRoot -Destination $latestDir
        Remove-Item -LiteralPath $extractDir -Recurse -Force -ErrorAction SilentlyContinue

        if (-not (Test-Path -LiteralPath $SdkManager)) {
            throw "sdkmanager.bat missing after moving cmdline-tools to $latestDir"
        }
        Write-Host "[step 1] installed: $SdkManager"
    }

    # ------------------------------------------------------------------
    # Step 2 - licenses + platform-tools, emulator, Android 28 x86_64 image
    # ------------------------------------------------------------------
    $env:ANDROID_SDK_ROOT = $Engine
    $env:ANDROID_HOME = $Engine

    if ($SkipSdk) {
        Write-Host '[step 2] skipped (-SkipSdk)'
    } else {
        if (-not (Get-Command java -ErrorAction SilentlyContinue)) {
            throw 'Java was not found on PATH. Install JDK 17 or newer (java.exe must be available on PATH) and re-run setup_engine.ps1.'
        }

        $yLines = 1..25 | ForEach-Object { 'y' }
        $yText = ($yLines -join "`n") + "`n"

        Write-Host '[step 2] accepting SDK licenses'
        Invoke-Tool -Exe $SdkManager -Arguments @("--sdk_root=$Engine", '--licenses') -StdinText $yText

        $adbExe = Join-Path $Engine 'platform-tools\adb.exe'
        $emuExe = Join-Path $Engine 'emulator\emulator.exe'
        $haveSysImg = (Test-Path -LiteralPath (Join-Path $SysImageDir 'system.img')) -or (Test-Path -LiteralPath (Join-Path $SysImageDir 'system.img.qcow2'))
        if ((Test-Path -LiteralPath $adbExe) -and (Test-Path -LiteralPath $emuExe) -and $haveSysImg) {
            Write-Host '[step 2] platform-tools, emulator and system image already installed'
        } else {
            Write-Host "[step 2] installing platform-tools, emulator, $SysImagePackage"
            Invoke-Tool -Exe $SdkManager -Arguments @("--sdk_root=$Engine", 'platform-tools', 'emulator', $SysImagePackage) -StdinText $yText
        }

        # Strip forced FDE from the ranchu fstab so /data always boots straight
        # to the launcher and can never stick in the CryptKeeper state.
        $vendorImg = Join-Path $SysImageDir 'vendor.img'
        if (Test-Path -LiteralPath $vendorImg) {
            if (Disable-VendorForceEncrypt -ImagePath $vendorImg) {
                Write-Host "[step 2] removed forceencrypt from vendor fstab: $vendorImg"
            } else {
                Write-Host "[step 2] vendor fstab already unencrypted: $vendorImg"
            }
        }
    }

    # ------------------------------------------------------------------
    # Step 3 - AVD Vexora_VM + config.ini patching
    # ------------------------------------------------------------------
    $avdHome = Get-AvdHome
    $configPath = Join-Path $avdHome 'Vexora_VM.avd\config.ini'

    if ($SkipSdk) {
        Write-Host '[step 3] skipped (-SkipSdk)'
    } else {
        Write-Host '[step 3] creating AVD Vexora_VM'
        Invoke-Tool -Exe $AvdManager -Arguments @('create', 'avd', '-n', 'Vexora_VM', '-k', $SysImagePackage, '-d', 'pixel', '--force') -StdinText "no`n"

        if (-not (Test-Path -LiteralPath $configPath)) {
            throw "AVD config.ini not found after create: $configPath"
        }

        $lines = New-Object System.Collections.ArrayList
        foreach ($line in [System.IO.File]::ReadAllLines($configPath)) {
            [void]$lines.Add($line)
        }

        for ($i = $lines.Count - 1; $i -ge 0; $i--) {
            if ($lines[$i] -match '^\s*skin\.path\s*=' -or $lines[$i] -match '^\s*disk\.dataPartition\.path\s*=') {
                $lines.RemoveAt($i)
            }
        }

        $required = [ordered]@{
            'hw.ramSize'              = '1536'
            'hw.cpu.ncore'            = '2'
            'hw.gpu.enabled'          = 'yes'
            'hw.gpu.mode'             = 'angle_indirect'
            'hw.mainKeys'             = 'yes'
            'disk.dataPartition.size' = '4096M'
            'hw.keyboard'             = 'yes'
            'hw.lcd.width'            = '1280'
            'hw.lcd.height'           = '720'
            'hw.lcd.density'          = '320'
            'skin.dynamic'            = 'yes'
            'skin.name'               = '1280x720'
            'showDeviceFrame'         = 'no'
            'hw.audioInput'           = 'no'
            'hw.camera.back'          = 'none'
            'hw.camera.front'         = 'none'
        }

        foreach ($key in $required.Keys) {
            Set-IniKey -Lines $lines -Key $key -Value $required[$key]
        }

        for ($i = $lines.Count - 1; $i -ge 0; $i--) {
            if ($lines[$i] -match '^\s*skin\.path\s*=') {
                $lines.RemoveAt($i)
            }
        }

        $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
        [string[]]$outLines = $lines.ToArray()
        [System.IO.File]::WriteAllLines($configPath, $outLines, $utf8NoBom)
        Write-Host "[step 3] patched: $configPath"
    }

    # ------------------------------------------------------------------
    # Step 3b - First-boot data partition warmup (fixes CryptKeeper loop)
    # ------------------------------------------------------------------
    # AOSP android-28 x86_64 runs first-boot full-disk encryption on the data
    # partition (~60s). Killing the emulator before that finishes, or a partial
    # userdata/encryptionkey pair, sends Android into CryptKeeper
    # ("Encryption unsuccessful"). Let one cold headless boot complete here so
    # every later launch boots straight into the launcher.
    if ($SkipSdk) {
        Write-Host '[step 3b] skipped (-SkipSdk)'
    } elseif (-not (Test-Path -LiteralPath (Join-Path $Engine 'emulator\emulator.exe'))) {
        Write-Host '[step 3b] skipped (emulator not installed)'
    } else {
        $AvdHome = Get-AvdHome
        $AvdDir = Join-Path $AvdHome 'Vexora_VM.avd'
        $adbWarm = Join-Path $Engine 'platform-tools\adb.exe'
        $emuWarm = Join-Path $Engine 'emulator\emulator.exe'

        function Remove-AvdUserdata {
            param([string]$Dir)
            foreach ($pattern in @('userdata-qemu.img*', 'encryptionkey.img*', 'cache.img*', '*.lock')) {
                Get-ChildItem -LiteralPath $Dir -Filter $pattern -Force -ErrorAction SilentlyContinue | ForEach-Object {
                    Remove-Item -LiteralPath $_.FullName -Force -ErrorAction SilentlyContinue
                }
            }
            $snap = Join-Path $Dir 'snapshots'
            if (Test-Path -LiteralPath $snap) {
                Remove-Item -LiteralPath $snap -Recurse -Force -ErrorAction SilentlyContinue
            }
        }

        function Stop-WarmupEmulator {
            param([System.Diagnostics.Process]$Process)
            if ($Process -and -not $Process.HasExited) {
                try { & $adbWarm emu kill 2>$null | Out-Null } catch { }
                for ($w = 0; $w -lt 20; $w++) {
                    Start-Sleep -Milliseconds 500
                    if ($Process.HasExited) { break }
                }
                if (-not $Process.HasExited) {
                    try { $Process.Kill() } catch { }
                    Start-Sleep -Seconds 2
                }
            }
        }

        function Invoke-AvdWarmup {
            $outLog = Join-Path $Env:TEMP 'vexora_avd_warmup.out.log'
            $errLog = Join-Path $Env:TEMP 'vexora_avd_warmup.err.log'
            $emuArgs = @('-avd', 'Vexora_VM', '-gpu', 'angle_indirect', '-no-boot-anim',
                         '-no-snapshot-load', '-no-snapshot-save', '-memory', '1536', '-cores', '2',
                         '-no-metrics', '-no-window')
            $proc = Start-Process -FilePath $emuWarm -ArgumentList $emuArgs -PassThru -WindowStyle Hidden -RedirectStandardOutput $outLog -RedirectStandardError $errLog
            $deadline = (Get-Date).AddSeconds(260)
            $ok = $false
            $lastFocus = ''
            while ((Get-Date) -lt $deadline) {
                Start-Sleep -Seconds 3
                if ($proc.HasExited) { break }
                $boot = ''
                try { $boot = ([string](& $adbWarm -s emulator-5554 shell getprop sys.boot_completed 2>$null)).Trim() } catch { }
                if ($boot -eq '1') {
                    try {
                        $winDump = & $adbWarm -s emulator-5554 shell dumpsys window 2>$null
                        $focusMatch = $winDump | Select-String -Pattern 'mCurrentFocus' | Select-Object -First 1
                        if ($focusMatch) { $lastFocus = ([string]$focusMatch.Line).Trim() }
                    } catch { }
                    if ($lastFocus -and ($lastFocus -notmatch 'CryptKeeper')) {
                        $ok = $true
                        break
                    }
                }
            }
            Stop-WarmupEmulator -Process $proc
            return $ok
        }

        $haveData = (Test-Path -LiteralPath (Join-Path $AvdDir 'userdata-qemu.img')) -and
                    (Test-Path -LiteralPath (Join-Path $AvdDir 'encryptionkey.img')) -and
                    (Test-Path -LiteralPath (Join-Path $AvdDir 'bootcompleted.ini'))
        if ($FactoryReset) {
            Write-Host '[step 3b] factory reset: wiping AVD userdata before warmup'
            Remove-AvdUserdata -Dir $AvdDir
            $haveData = $false
        }

        $warmed = $false
        if ($haveData) {
            Write-Host '[step 3b] AVD userdata already initialized - skipping first-boot warmup'
            $warmed = $true
        } else {
            for ($attempt = 1; $attempt -le 2 -and -not $warmed; $attempt++) {
                Write-Host "[step 3b] warming up AVD first boot (pass $attempt/2, headless, up to ~4 min)"
                if (Invoke-AvdWarmup) {
                    $warmed = $true
                } else {
                    Write-Host '[step 3b] first boot did not reach the launcher - wiping userdata and retrying'
                    Stop-Process -Name 'qemu-system-x86_64*' -Force -ErrorAction SilentlyContinue
                    Stop-Process -Name 'emulator' -Force -ErrorAction SilentlyContinue
                    try { & $adbWarm kill-server 2>$null | Out-Null } catch { }
                    Start-Sleep -Seconds 2
                    Remove-AvdUserdata -Dir $AvdDir
                }
            }
        }
        if ($warmed) {
            Write-Host '[step 3b] AVD ready (userdata initialized, boots to launcher)'
        } else {
            Write-Host '[step 3b] warning: warmup did not confirm the launcher - rerun with -FactoryReset'
        }
    }

    # ------------------------------------------------------------------
    # Step 3c - Guest debloat + VEXORA Home + quick-boot snapshot
    # ------------------------------------------------------------------
    # Runs after the data partition warmup. Refreshes the quick-boot snapshot
    # whenever it is missing, the hardware/config signature changed, the
    # launcher APK changed, or -FactoryReset was requested. create_quickboot
    # does the full sequence idempotently: cold boot -> debloat + animation
    # scales -> install assets\vexora-home.apk -> default home -> save
    # snapshot 'quickboot' -> stop emulator.
    if ($SkipSdk) {
        Write-Host '[step 3c] skipped (-SkipSdk)'
    } elseif (-not (Test-Path -LiteralPath (Join-Path $Engine 'emulator\emulator.exe'))) {
        Write-Host '[step 3c] skipped (emulator not installed)'
    } else {
        $AvdHomeQb = Get-AvdHome
        $AvdDirQb = Join-Path $AvdHomeQb 'Vexora_VM.avd'
        $QuickbootScript = Join-Path $Root 'tools\create_quickboot.ps1'
        $SnapshotName = 'quickboot'
        # Must match QuickbootSignature() in src\emulator_host.cpp and config.h defaults.
        $QuickbootSig = 'avd=Vexora_VM;ram=1536;cores=2;res=1280x720;gpu=angle_indirect'
        $SigPathQb = Join-Path $AvdDirQb 'quickboot.sig'
        $SnapPbQb = Join-Path $AvdDirQb "snapshots\$SnapshotName\snapshot.pb"
        $ApkPathQb = Join-Path $Root 'assets\vexora-home.apk'
        $ApkMarkerQb = Join-Path $AvdDirQb 'quickboot.apk'

        $apkHashQb = 'none'
        $haveApkQb = Test-Path -LiteralPath $ApkPathQb
        if ($haveApkQb) {
            $apkHashQb = (Get-FileHash -LiteralPath $ApkPathQb -Algorithm SHA256).Hash.ToLowerInvariant()
        }

        $sigOk = $false
        if (Test-Path -LiteralPath $SigPathQb) {
            $sigText = ''
            try { $sigText = ([System.IO.File]::ReadAllText($SigPathQb)).Trim() } catch { }
            $sigOk = ($sigText -eq $QuickbootSig)
        }
        $snapOk = Test-Path -LiteralPath $SnapPbQb
        $apkOk = $true
        if (Test-Path -LiteralPath $ApkMarkerQb) {
            $markerText = ''
            try { $markerText = ([System.IO.File]::ReadAllText($ApkMarkerQb)).Trim() } catch { }
            $apkOk = ($markerText -eq $apkHashQb)
        } elseif ($haveApkQb) {
            $apkOk = $false
        }

        if (-not (Test-Path -LiteralPath $QuickbootScript)) {
            Write-Host "[step 3c] warning: $QuickbootScript missing - cannot create quick-boot snapshot"
        } elseif ($snapOk -and $sigOk -and $apkOk -and (-not $FactoryReset)) {
            Write-Host ("[step 3c] quick-boot snapshot '{0}' up to date ({1})" -f $SnapshotName, $QuickbootSig)
        } else {
            $reason = @()
            if (-not $snapOk) { $reason += 'snapshot missing' }
            if (-not $sigOk) { $reason += 'config signature changed' }
            if (-not $apkOk) { $reason += 'launcher apk changed' }
            if ($FactoryReset) { $reason += 'factory reset requested' }
            Write-Host ("[step 3c] building quick-boot snapshot '{0}' ({1})" -f $SnapshotName, ($reason -join ', '))
            $prevEap = $ErrorActionPreference
            $ErrorActionPreference = 'Continue'
            $qbExit = 1
            try {
                & powershell -NoProfile -ExecutionPolicy Bypass -File $QuickbootScript -AvdName 'Vexora_VM' -Snapshot $SnapshotName -NoWindow
                $qbExit = $LASTEXITCODE
            } finally {
                $ErrorActionPreference = $prevEap
            }
            if ($qbExit -ne 0) {
                Write-Host "[step 3c] warning: create_quickboot.ps1 exited $qbExit - AVD still boots cold"
            } else {
                Write-Host "[step 3c] quick-boot snapshot ready: $SnapPbQb"
            }
        }
    }

    # ------------------------------------------------------------------
    # Step 4 - Dear ImGui v1.91.9b -> third_party\imgui
    # ------------------------------------------------------------------
    if ($SkipImGui) {
        Write-Host '[step 4] skipped (-SkipImGui)'
    } elseif (Test-Path -LiteralPath (Join-Path $ImguiDir 'imgui.cpp')) {
        Write-Host "[step 4] Dear ImGui already present: $(Join-Path $ImguiDir 'imgui.cpp')"
    } else {
        Write-Host '[step 4] fetching Dear ImGui v1.91.9b'
        $imguiZip = Join-Path $TempDir 'imgui-1.91.9b.zip'
        Get-CachedDownload -Url $ImguiUrl -Destination $imguiZip -MinBytes 200000

        $extractDir = Join-Path $TempDir 'vexora-imgui-extract'
        if (Test-Path -LiteralPath $extractDir) {
            Remove-Item -LiteralPath $extractDir -Recurse -Force
        }
        New-Item -ItemType Directory -Path $extractDir -Force | Out-Null
        Expand-Archive -LiteralPath $imguiZip -DestinationPath $extractDir -Force

        $srcDir = Join-Path $extractDir 'imgui-1.91.9b'
        if (-not (Test-Path -LiteralPath (Join-Path $srcDir 'imgui.cpp'))) {
            throw "ImGui archive layout unexpected: imgui.cpp missing under $srcDir"
        }

        New-Item -ItemType Directory -Path (Join-Path $Root 'third_party') -Force | Out-Null
        if (Test-Path -LiteralPath $ImguiDir) {
            Remove-Item -LiteralPath $ImguiDir -Recurse -Force
        }
        New-Item -ItemType Directory -Path $ImguiDir -Force | Out-Null
        Copy-Item -Path (Join-Path $srcDir '*') -Destination $ImguiDir -Recurse -Force
        Remove-Item -LiteralPath $extractDir -Recurse -Force -ErrorAction SilentlyContinue

        if (-not (Test-Path -LiteralPath (Join-Path $ImguiDir 'imgui.cpp'))) {
            throw "imgui.cpp missing after copy into $ImguiDir"
        }
        Write-Host "[step 4] installed: $ImguiDir"
    }

    # ------------------------------------------------------------------
    # Summary
    # ------------------------------------------------------------------
    $adbPath = Join-Path $Engine 'platform-tools\adb.exe'
    $emuPath = Join-Path $Engine 'emulator\emulator.exe'
    $imguiCpp = Join-Path $ImguiDir 'imgui.cpp'
    $imguiWin32 = Join-Path $ImguiDir 'backends\imgui_impl_win32.cpp'
    $imguiDx11 = Join-Path $ImguiDir 'backends\imgui_impl_dx11.cpp'
    $quickbootPb = Join-Path (Join-Path (Get-AvdHome) 'Vexora_VM.avd\snapshots\quickboot') 'snapshot.pb'
    $quickbootSig = Join-Path (Join-Path (Get-AvdHome) 'Vexora_VM.avd') 'quickboot.sig'

    Write-Host ''
    Write-Host '=== VEXORA engine setup summary ==='
    $items = @(
        @{ Name = 'adb.exe';            Path = $adbPath },
        @{ Name = 'emulator.exe';       Path = $emuPath },
        @{ Name = 'sdkmanager.bat';     Path = $SdkManager },
        @{ Name = 'system image dir';   Path = $SysImageDir },
        @{ Name = 'avd config.ini';     Path = $configPath },
        @{ Name = 'quickboot snap';     Path = $quickbootPb },
        @{ Name = 'quickboot sig';      Path = $quickbootSig },
        @{ Name = 'imgui.cpp';          Path = $imguiCpp },
        @{ Name = 'imgui_impl_win32';   Path = $imguiWin32 },
        @{ Name = 'imgui_impl_dx11';    Path = $imguiDx11 }
    )
    foreach ($item in $items) {
        $state = 'MISSING'
        if (Test-Path -LiteralPath $item.Path) { $state = 'OK' }
        Write-Host ("{0,-18} [{1}] {2}" -f $item.Name, $state, $item.Path)
    }
    Write-Host '=== done ==='
    exit 0
} catch {
    Write-Host "[error] $($_.Exception.Message)"
    exit 1
}
