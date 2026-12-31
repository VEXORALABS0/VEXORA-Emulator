#requires -Version 5.1
<#
.SYNOPSIS
    Builds the VEXORA Home Android launcher APK (com.vexora.home) without Gradle.

.DESCRIPTION
    Plain SDK pipeline: aapt2 compile/link -> javac -> d8 -> package classes.dex ->
    zipalign -> apksigner (local debug keystore). Framework APIs only.

    Outputs:
      android\vexora-home\build\vexora-home.apk
      assets\vexora-home.apk

    Installs platforms;android-28 and build-tools;34.0.0 into engine\ when missing.
#>
param(
    [switch]$SkipSdkCheck
)

$ErrorActionPreference = 'Stop'

function Invoke-Native {
    param(
        [string]$Exe,
        [string[]]$Arguments
    )
    $saved = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & $Exe @Arguments
        $code = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $saved
    }
    if ($code -ne 0) {
        throw ("Command failed (exit {0}): {1} {2}" -f $code, $Exe, ($Arguments -join ' '))
    }
}

function Find-JdkTool {
    param([string]$Name)
    $cmd = Get-Command ($Name + '.exe') -ErrorAction SilentlyContinue
    if ($null -ne $cmd) { return $cmd.Source }
    $candidates = @()
    if ($env:JAVA_HOME) {
        $candidates += (Join-Path $env:JAVA_HOME ('bin\' + $Name + '.exe'))
    }
    $bases = @(
        'C:\Program Files\Java',
        'C:\Program Files\Eclipse Adoptium',
        'C:\Program Files\Microsoft',
        'C:\Program Files\Zulu',
        'C:\Program Files\Android\Android Studio\jbr'
    )
    foreach ($base in $bases) {
        if (-not (Test-Path -LiteralPath $base)) { continue }
        $candidates += (Join-Path $base ('bin\' + $Name + '.exe'))
        $candidates += (Join-Path $base ('jbr\bin\' + $Name + '.exe'))
        $dirs = Get-ChildItem -LiteralPath $base -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending
        foreach ($d in $dirs) {
            $candidates += (Join-Path $d.FullName ('bin\' + $Name + '.exe'))
        }
    }
    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath $c) { return $c }
    }
    throw "JDK tool not found: $Name"
}

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $scriptDir
$sdk = Join-Path $root 'engine'
$appDir = Join-Path $root 'android\vexora-home'
$resDir = Join-Path $appDir 'res'
$srcDir = Join-Path $appDir 'src'
$manifest = Join-Path $appDir 'AndroidManifest.xml'
$build = Join-Path $appDir 'build'

$sdkManager = Join-Path $sdk 'cmdline-tools\latest\bin\sdkmanager.bat'
$androidJar = Join-Path $sdk 'platforms\android-28\android.jar'
$buildTools = Join-Path $sdk 'build-tools\34.0.0'
$aapt2 = Join-Path $buildTools 'aapt2.exe'
$zipalign = Join-Path $buildTools 'zipalign.exe'
$apksigner = Join-Path $buildTools 'apksigner.bat'
# Prefer cmdline-tools d8 (R8 9.x); build-tools 34 bundles R8 8.2 which NPEs on some javac 21 class files.
$d8 = Join-Path $sdk 'cmdline-tools\latest\bin\d8.bat'
if (-not (Test-Path -LiteralPath $d8)) {
    $d8 = Join-Path $buildTools 'd8.bat'
}

if (-not $SkipSdkCheck) {
    $needPlatform = -not (Test-Path -LiteralPath $androidJar)
    $needTools = (-not (Test-Path -LiteralPath $aapt2)) -or (-not (Test-Path -LiteralPath $zipalign)) -or (-not (Test-Path -LiteralPath $apksigner))
    if ($needPlatform -or $needTools) {
        if (-not (Test-Path -LiteralPath $sdkManager)) {
            throw "sdkmanager.bat not found: $sdkManager"
        }
        Write-Host '[launcher] installing SDK packages: platforms;android-28 build-tools;34.0.0'
        $env:ANDROID_SDK_ROOT = $sdk
        $env:ANDROID_HOME = $sdk
        $cmdLine = '"' + $sdkManager + '" --sdk_root="' + $sdk + '" "platforms;android-28" "build-tools;34.0.0"'
        $saved = $ErrorActionPreference
        $ErrorActionPreference = 'Continue'
        try {
            & cmd.exe /c $cmdLine
            $sdkCode = $LASTEXITCODE
        } finally {
            $ErrorActionPreference = $saved
        }
        if (-not (Test-Path -LiteralPath $androidJar)) {
            throw "SDK install failed (exit $sdkCode): android.jar missing at $androidJar"
        }
        if (-not (Test-Path -LiteralPath $aapt2)) {
            throw "SDK install failed (exit $sdkCode): aapt2.exe missing at $aapt2"
        }
    }
}

foreach ($req in @($androidJar, $aapt2, $zipalign, $apksigner, $d8, $manifest)) {
    if (-not (Test-Path -LiteralPath $req)) {
        throw "Required input missing: $req"
    }
}

$javac = Find-JdkTool 'javac'
$jar = Find-JdkTool 'jar'
$keytool = Find-JdkTool 'keytool'
Write-Host "[launcher] javac=$javac"
Write-Host "[launcher] keytool=$keytool"

if (-not (Test-Path -LiteralPath $build)) {
    New-Item -ItemType Directory -Path $build | Out-Null
}
$genDir = Join-Path $build 'gen'
$classesDir = Join-Path $build 'classes'
$dexDir = Join-Path $build 'dex'
foreach ($dir in @($genDir, $classesDir, $dexDir)) {
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
    New-Item -ItemType Directory -Path $dir | Out-Null
}

$resZip = Join-Path $build 'res.zip'
$baseApk = Join-Path $build 'base.apk'
$classesJar = Join-Path $build 'classes.jar'
$unsignedApk = Join-Path $build 'unsigned.apk'
$alignedApk = Join-Path $build 'aligned.apk'
$finalApk = Join-Path $build 'vexora-home.apk'
$assetsApk = Join-Path $root 'assets\vexora-home.apk'
foreach ($f in @($resZip, $baseApk, $classesJar, $unsignedApk, $alignedApk, $finalApk)) {
    if (Test-Path -LiteralPath $f) { Remove-Item -LiteralPath $f -Force }
}

Write-Host '[launcher] aapt2 compile'
Invoke-Native $aapt2 @('compile', '--dir', $resDir, '-o', $resZip)

Write-Host '[launcher] aapt2 link'
Invoke-Native $aapt2 @(
    'link',
    '-o', $baseApk,
    '-I', $androidJar,
    '--manifest', $manifest,
    '--java', $genDir,
    '--min-sdk-version', '26',
    '--target-sdk-version', '28',
    '--version-code', '1',
    '--version-name', '1.0.0',
    $resZip
)

$rJava = Join-Path $genDir 'com\vexora\home\R.java'
if (-not (Test-Path -LiteralPath $rJava)) {
    throw "aapt2 did not generate R.java at $rJava"
}

$sources = New-Object System.Collections.Generic.List[string]
$sources.Add($rJava)
Get-ChildItem -LiteralPath $srcDir -Recurse -Filter '*.java' | Sort-Object FullName | ForEach-Object { $sources.Add($_.FullName) }

$argFile = Join-Path $build 'sources.txt'
$argLines = New-Object System.Collections.Generic.List[string]
$argLines.Add('-encoding UTF-8')
$argLines.Add('-source 8')
$argLines.Add('-target 8')
$argLines.Add('-Xlint:-options')
$argLines.Add('-bootclasspath')
$argLines.Add('"' + ($androidJar -replace '\\', '/') + '"')
$argLines.Add('-d')
$argLines.Add('"' + ($classesDir -replace '\\', '/') + '"')
foreach ($s in $sources) {
    # javac @argfiles treat backslash as an escape; forward slashes avoid the strip.
    $argLines.Add('"' + ($s -replace '\\', '/') + '"')
}
Set-Content -LiteralPath $argFile -Value $argLines -Encoding ASCII

Write-Host "[launcher] javac ($($sources.Count) sources)"
Invoke-Native $javac @('@' + $argFile)

Write-Host '[launcher] jar classes'
Invoke-Native $jar @('cf', $classesJar, '-C', $classesDir, '.')

Write-Host '[launcher] d8'
Invoke-Native $d8 @('--release', '--lib', $androidJar, '--min-api', '26', '--output', $dexDir, $classesJar)
$dexFile = Join-Path $dexDir 'classes.dex'
if (-not (Test-Path -LiteralPath $dexFile)) {
    throw "d8 did not produce classes.dex at $dexFile"
}

Write-Host '[launcher] package classes.dex'
Copy-Item -LiteralPath $baseApk -Destination $unsignedApk -Force
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::Open($unsignedApk, 'Update')
try {
    $existing = $zip.GetEntry('classes.dex')
    if ($null -ne $existing) { $existing.Delete() }
    [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
        $zip,
        $dexFile,
        'classes.dex',
        [System.IO.Compression.CompressionLevel]::Optimal)
} finally {
    $zip.Dispose()
}

Write-Host '[launcher] zipalign'
Invoke-Native $zipalign @('-f', '4', $unsignedApk, $alignedApk)

$keystore = Join-Path $build 'debug.keystore'
if (-not (Test-Path -LiteralPath $keystore)) {
    Write-Host '[launcher] generating debug keystore'
    Invoke-Native $keytool @(
        '-genkeypair',
        '-keystore', $keystore,
        '-storepass', 'android',
        '-alias', 'androiddebugkey',
        '-keypass', 'android',
        '-keyalg', 'RSA',
        '-keysize', '2048',
        '-validity', '10000',
        '-dname', 'CN=VEXORA Home Debug, OU=VEXORA, O=VEXORA, L=Bench, C=US'
    )
}

Write-Host '[launcher] apksigner sign'
Invoke-Native $apksigner @(
    'sign',
    '--ks', $keystore,
    '--ks-key-alias', 'androiddebugkey',
    '--ks-pass', 'pass:android',
    '--key-pass', 'pass:android',
    '--min-sdk-version', '26',
    '--out', $finalApk,
    $alignedApk
)

Write-Host '[launcher] apksigner verify'
Invoke-Native $apksigner @('verify', '--verbose', $finalApk)

if (-not (Test-Path -LiteralPath (Split-Path -Parent $assetsApk))) {
    New-Item -ItemType Directory -Path (Split-Path -Parent $assetsApk) | Out-Null
}
Copy-Item -LiteralPath $finalApk -Destination $assetsApk -Force

$hash = (Get-FileHash -LiteralPath $finalApk -Algorithm SHA256).Hash
$size = (Get-Item -LiteralPath $finalApk).Length
Write-Host ''
Write-Host "[launcher] OK $finalApk ($size bytes)"
Write-Host "[launcher] SHA256 $hash"
Write-Host "[launcher] copied to $assetsApk"
Invoke-Native $aapt2 @('dump', 'badging', $finalApk)
