# debloat_guest.ps1 - idempotent AOSP API 28 guest debloat + UI/install tuning.
#
# PowerShell 5.1 compatible. Run against a booted emulator (serial defaults to emulator-5554).
# Called by setup_engine.ps1 and can be run standalone:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\debloat_guest.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\debloat_guest.ps1 -Serial emulator-5554
#
# Actions:
#   1) pm disable-user --user 0 <pkg> for non-essential AOSP packages (launcher, keyboard,
#      WebView, providers, media/downloads, SystemUI, Settings, package installer, shell,
#      external storage and input services are protected and never disabled).
#   2) Animation scales -> 0.5 (window / transition / animator).
#   3) Disable adb install verification (verifier_verify_adb_installs=0).
# Every step is safe to re-run; already-disabled packages and equal settings are left alone.

param(
    [string]$Serial = 'emulator-5554',
    [string]$AdbPath = '',
    [switch]$SkipAnimations,
    [switch]$SkipVerifier,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$RepoRoot = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($AdbPath)) { $AdbPath = Join-Path $RepoRoot 'engine\platform-tools\adb.exe' }
if (-not (Test-Path -LiteralPath $AdbPath)) { throw "adb not found: $AdbPath" }

# Packages that must never be disabled (protect against accidental config edits).
$Protected = @(
    'android',
    'com.android.systemui',
    'com.android.settings',
    'com.android.settings.intelligence',
    'com.android.inputmethod.latin',
    'com.android.webview',
    'com.android.packageinstaller',
    'com.android.shell',
    'com.android.defcontainer',
    'com.android.externalstorage',
    'com.android.documentsui',
    'com.android.providers.settings',
    'com.android.providers.media',
    'com.android.providers.downloads',
    'com.android.providers.downloads.ui',
    'com.android.providers.telephony',
    'com.android.providers.contacts',
    'com.android.providers.calendar',
    'com.android.providers.blockednumber',
    'com.android.providers.userdictionary',
    'com.android.keychain',
    'com.android.certinstaller',
    'com.android.inputdevices',
    'com.android.location.fused',
    'com.android.mtp',
    'com.android.phone',
    'com.android.server.telecom',
    'com.android.mms.service',
    'com.android.carrierconfig',
    'com.android.carrierdefaultapp',
    'com.android.se',
    'com.android.storagemanager',
    'com.android.managedprovisioning',
    'com.android.provision',
    'com.android.sdksetup',
    'com.vexora.home',
    'com.android.vending',
    'com.google.android.gms',
    'com.google.android.gsf',
    'com.google.android.gm',
    'com.android.chrome'
)

# Non-essential AOSP apps/services disabled on user 0 (safe to disable; nothing depends on them
# for a working home screen, APK install, input, WebView or media provider).
$DebloatPackages = @(
    # OEM launcher: VEXORA Home replaces it, and leaving it enabled shows the AOSP
    # quickstep splash/recents instead of the launcher while VEXORA Home sits idle.
    'com.android.launcher3',
    'com.android.bips',
    'com.android.printspooler',
    'com.android.printservice.recommendation',
    'com.android.calculator2',
    'com.android.calendar',
    'com.android.deskclock',
    'com.android.email',
    'com.android.gallery3d',
    'com.android.music',
    'com.android.musicfx',
    'com.android.messaging',
    'com.android.quicksearchbox',
    'com.android.egg',
    'com.android.dreams.basic',
    'com.android.dreams.phototable',
    'com.android.wallpaper.livepicker',
    'com.android.wallpapercropper',
    'com.android.wallpaperbackup',
    'com.android.traceur',
    'org.chromium.webview_shell',
    'com.android.htmlviewer',
    'com.android.camera2',
    'com.android.cellbroadcastreceiver',
    'com.android.bookmarkprovider',
    'com.android.captiveportallogin',
    'com.android.companiondevicemanager',
    'com.android.bluetoothmidiservice',
    'com.android.cts.ctsshim',
    'com.android.cts.priv.ctsshim',
    'com.android.sharedstoragebackup',
    'com.android.backupconfirm',
    'com.android.calllogbackup',
    'com.android.simappdialog',
    'com.android.statementservice',
    'com.android.proxyhandler',
    'com.android.pacprocessor',
    'com.android.vpndialogs',
    'com.android.onetimeinitializer',
    'com.android.nfc',
    # Google Play / apps bloat (keep Play Store, Play Services, GSF, Gmail, Chrome)
    'com.google.android.youtube',
    'com.google.android.apps.maps',
    'com.google.android.calendar',
    'com.google.android.contacts',
    'com.google.android.deskclock',
    'com.google.android.music',
    'com.google.android.videos',
    'com.google.android.talk',
    'com.google.android.apps.photos',
    'com.google.android.keep',
    'com.google.android.apps.docs'
)

$AnimPackages = @('window_animation_scale', 'transition_animation_scale', 'animator_duration_scale')
$AnimValue = '0.5'

function Invoke-Adb {
    param([string[]]$AdbArgs)
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & $AdbPath -s $Serial @AdbArgs 2>$null
        $code = $LASTEXITCODE
        return [pscustomobject]@{ Code = $code; Out = @($out) }
    } finally {
        $ErrorActionPreference = $prev
    }
}

function Get-PackageSet {
    param([string]$FilterFlag)
    $r = Invoke-Adb -AdbArgs @('shell', 'pm', 'list', 'packages', $FilterFlag)
    $set = New-Object 'System.Collections.Generic.HashSet[string]'
    foreach ($line in $r.Out) {
        if ($line -match '^package:(.+)$') { [void]$set.Add($Matches[1].Trim()) }
    }
    return $set
}

# --- ensure device is reachable ---------------------------------------------
$state = ''
for ($i = 0; $i -lt 20; $i++) {
    $r = Invoke-Adb -AdbArgs @('get-state')
    $state = (($r.Out | Select-Object -First 1) + '').Trim()
    if ($r.Code -eq 0 -and $state -eq 'device') { break }
    Start-Sleep -Milliseconds 500
}
if ($state -ne 'device') {
    Write-Host "[debloat] device $Serial not online (state='$state') - skipping guest debloat"
    exit 1
}

$allPkgs = Get-PackageSet -FilterFlag ' '
$enabledBefore = Get-PackageSet -FilterFlag '-e'
$disabledBefore = Get-PackageSet -FilterFlag '-d'
$memBefore = ''
try {
    $mi = Invoke-Adb -AdbArgs @('shell', 'cat', '/proc/meminfo')
    $memBefore = (($mi.Out | Select-Object -First 3) -join ' | ')
} catch { }

Write-Host ("[debloat] device={0} packages={1} enabled={2} disabled={3}" -f $Serial, $allPkgs.Count, $enabledBefore.Count, $disabledBefore.Count)

# --- 1) disable non-essential packages --------------------------------------
$newlyDisabled = @()
$alreadyDisabled = @()
$skippedMissing = @()
$skippedProtected = @()
$failed = @()

foreach ($pkg in ($DebloatPackages | Select-Object -Unique)) {
    if ($Protected -contains $pkg) { $skippedProtected += $pkg; continue }
    if (-not $allPkgs.Contains($pkg)) { $skippedMissing += $pkg; continue }
    if ($disabledBefore.Contains($pkg)) { $alreadyDisabled += $pkg; continue }
    if ($DryRun) { $newlyDisabled += $pkg; continue }
    $r = Invoke-Adb -AdbArgs @('shell', 'pm', 'disable-user', '--user', '0', $pkg)
    $joined = ($r.Out -join ' ')
    if ($joined -match 'disabled-user|disabled') {
        $newlyDisabled += $pkg
    } elseif ($joined -match 'not installed|Unknown package') {
        $skippedMissing += $pkg
    } else {
        $failed += ("{0}: {1}" -f $pkg, $joined.Trim())
    }
}

Write-Host ("[debloat] disabled now={0} already={1} missing={2} failed={3}" -f $newlyDisabled.Count, $alreadyDisabled.Count, $skippedMissing.Count, $failed.Count)
foreach ($p in $newlyDisabled) { Write-Host ("  [disable] {0}" -f $p) }
foreach ($f in $failed) { Write-Host ("  [fail] {0}" -f $f) }

# --- 2) animation scales -> 0.5 --------------------------------------------
if (-not $SkipAnimations) {
    foreach ($key in $AnimPackages) {
        $cur = Invoke-Adb -AdbArgs @('shell', 'settings', 'get', 'global', $key)
        $curVal = (($cur.Out | Select-Object -First 1) + '').Trim()
        if ($curVal -eq $AnimValue) {
            Write-Host ("[debloat] {0} already {1}" -f $key, $AnimValue)
            continue
        }
        if ($DryRun) { Write-Host ("[debloat] would set {0}={1} (was '{2}')" -f $key, $AnimValue, $curVal); continue }
        $r = Invoke-Adb -AdbArgs @('shell', 'settings', 'put', 'global', $key, $AnimValue)
        if ($r.Code -eq 0) {
            Write-Host ("[debloat] {0}={1} (was '{2}')" -f $key, $AnimValue, $curVal)
        } else {
            Write-Host ("[debloat] failed to set {0}: {1}" -f $key, (($r.Out -join ' ').Trim()))
        }
    }
}

# --- 3) adb install verification off ---------------------------------------
if (-not $SkipVerifier) {
    $cur = Invoke-Adb -AdbArgs @('shell', 'settings', 'get', 'global', 'verifier_verify_adb_installs')
    $curVal = (($cur.Out | Select-Object -First 1) + '').Trim()
    if ($curVal -eq '0') {
        Write-Host '[debloat] verifier_verify_adb_installs already 0'
    } elseif ($DryRun) {
        Write-Host ("[debloat] would set verifier_verify_adb_installs=0 (was '{0}')" -f $curVal)
    } else {
        $r = Invoke-Adb -AdbArgs @('shell', 'settings', 'put', 'global', 'verifier_verify_adb_installs', '0')
        Write-Host ("[debloat] verifier_verify_adb_installs=0 (was '{0}', exit {1})" -f $curVal, $r.Code)
    }
}

# --- summary + memory -------------------------------------------------------
$enabledAfter = Get-PackageSet -FilterFlag '-e'
$disabledAfter = Get-PackageSet -FilterFlag '-d'
$memAfter = ''
try {
    $mi = Invoke-Adb -AdbArgs @('shell', 'cat', '/proc/meminfo')
    $memAfter = (($mi.Out | Select-Object -First 3) -join ' | ')
} catch { }

Write-Host ("[debloat] enabled {0} -> {1}; disabled {2} -> {3}" -f $enabledBefore.Count, $enabledAfter.Count, $disabledBefore.Count, $disabledAfter.Count)
if ($memBefore) { Write-Host ("[debloat] meminfo before: {0}" -f $memBefore) }
if ($memAfter) { Write-Host ("[debloat] meminfo after:  {0}" -f $memAfter) }

if ($failed.Count -gt 0) { exit 1 }
exit 0
