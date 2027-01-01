# tools\make_dist.ps1 - stage the VEXORA distribution folder and write SHA256SUMS.txt.
# Target: Windows PowerShell 5.1+
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_dist.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_dist.ps1 -SkipBuild
#
# Stages into dist\:
#   Vexora.exe            copied from build-mingw\Vexora.exe (staging only; if it is
#                         missing the script errors out, unless -SkipBuild is off and
#                         build-mingw\Makefile + cmake are available for a rebuild)
#   README.md, setup_engine.ps1
#   profiles\             copied from repo profiles\
#   tools\verify_shell.ps1 (+ tools\verify_input.ps1 when present)
#   logs\, screenshots\   created when missing
#   config.json           preserved untouched when already present in dist\
#   SHA256SUMS.txt        SHA-256 for every file in dist\ (excludes itself)
#
# -SkipBuild: never invoke a build; requires build-mingw\Vexora.exe to exist and
#             errors out otherwise.
# The script prints the SHA-256 of dist\Vexora.exe and never deletes dist\config.json.

param(
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'

try {
    $toolsDir = $PSScriptRoot
    if ([string]::IsNullOrWhiteSpace($toolsDir)) {
        $toolsDir = Split-Path -Parent $MyInvocation.MyCommand.Path
    }
    $root = Split-Path -Parent $toolsDir
    $buildDir = Join-Path $root 'build-mingw'
    $srcExe = Join-Path $buildDir 'Vexora.exe'
    $dist = Join-Path $root 'dist'

    function Ensure-Dir([string]$path) {
        if (-not (Test-Path -LiteralPath $path)) {
            New-Item -ItemType Directory -Path $path -Force | Out-Null
        }
    }

    function Require-File([string]$path, [string]$label) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            throw "$label not found: $path"
        }
    }

    # ------------------------------------------------------------------
    # 1. Source executable (staging only by default; error when missing)
    # ------------------------------------------------------------------
    if (-not (Test-Path -LiteralPath $srcExe -PathType Leaf)) {
        if (-not $SkipBuild -and (Test-Path -LiteralPath (Join-Path $buildDir 'Makefile'))) {
            $cmakeCmd = Get-Command cmake -ErrorAction SilentlyContinue
            if ($cmakeCmd) {
                Write-Host '[build] build-mingw\Vexora.exe missing - running cmake --build build-mingw'
                & $cmakeCmd.Source --build $buildDir
                if ($LASTEXITCODE -ne 0) {
                    throw "cmake --build build-mingw failed with exit code $LASTEXITCODE"
                }
            }
        }
        if (-not (Test-Path -LiteralPath $srcExe -PathType Leaf)) {
            throw "build-mingw\Vexora.exe not found - build first (cmake --build build-mingw) and re-run"
        }
    }

    # ------------------------------------------------------------------
    # 2. Prepare dist (keep existing dist\config.json untouched)
    # ------------------------------------------------------------------
    Ensure-Dir $dist
    Ensure-Dir (Join-Path $dist 'logs')
    Ensure-Dir (Join-Path $dist 'screenshots')

    $distConfig = Join-Path $dist 'config.json'
    $hadConfig = Test-Path -LiteralPath $distConfig -PathType Leaf

    # ------------------------------------------------------------------
    # 3. Copy payload
    # ------------------------------------------------------------------
    Write-Host '[stage] Vexora.exe'
    Copy-Item -LiteralPath $srcExe -Destination (Join-Path $dist 'Vexora.exe') -Force

    Write-Host '[stage] README.md'
    Require-File (Join-Path $root 'README.md') 'README.md'
    Copy-Item -LiteralPath (Join-Path $root 'README.md') -Destination (Join-Path $dist 'README.md') -Force

    Write-Host '[stage] setup_engine.ps1'
    Require-File (Join-Path $root 'setup_engine.ps1') 'setup_engine.ps1'
    Copy-Item -LiteralPath (Join-Path $root 'setup_engine.ps1') -Destination (Join-Path $dist 'setup_engine.ps1') -Force

    Write-Host '[stage] profiles\'
    $profilesSrc = Join-Path $root 'profiles'
    if (-not (Test-Path -LiteralPath $profilesSrc -PathType Container)) {
        throw "profiles directory not found: $profilesSrc"
    }
    $profilesDst = Join-Path $dist 'profiles'
    Ensure-Dir $profilesDst
    $profileFiles = Get-ChildItem -LiteralPath $profilesSrc -File -Recurse
    foreach ($pf in $profileFiles) {
        $rel = $pf.FullName.Substring($profilesSrc.Length).TrimStart('\', '/')
        $outPath = Join-Path $profilesDst $rel
        $outParent = Split-Path -Parent $outPath
        if ($outParent -and -not (Test-Path -LiteralPath $outParent)) {
            New-Item -ItemType Directory -Path $outParent -Force | Out-Null
        }
        Copy-Item -LiteralPath $pf.FullName -Destination $outPath -Force
    }

    Write-Host '[stage] assets\'
    $assetsSrc = Join-Path $root 'assets'
    if (-not (Test-Path -LiteralPath $assetsSrc -PathType Container)) {
        throw "assets directory not found: $assetsSrc"
    }
    $assetsDst = Join-Path $dist 'assets'
    Ensure-Dir $assetsDst
    $assetFiles = Get-ChildItem -LiteralPath $assetsSrc -File -Recurse | Where-Object { $_.Extension -ne '.rc' }
    foreach ($af in $assetFiles) {
        Copy-Item -LiteralPath $af.FullName -Destination (Join-Path $assetsDst $af.Name) -Force
    }

    Write-Host '[stage] tools\verify_*.ps1'
    $toolsDst = Join-Path $dist 'tools'
    Ensure-Dir $toolsDst
    $verifyShell = Join-Path $toolsDir 'verify_shell.ps1'
    Require-File $verifyShell 'tools\verify_shell.ps1'
    Copy-Item -LiteralPath $verifyShell -Destination (Join-Path $toolsDst 'verify_shell.ps1') -Force
    foreach ($vname in @('verify_input.ps1', 'verify_settings.ps1', 'verify_fullscreen.ps1', 'verify_upgrade.ps1')) {
        $vsrc = Join-Path $toolsDir $vname
        if (Test-Path -LiteralPath $vsrc -PathType Leaf) {
            Write-Host ("[stage] tools\{0}" -f $vname)
            Copy-Item -LiteralPath $vsrc -Destination (Join-Path $toolsDst $vname) -Force
        } else {
            Write-Host ("[stage] tools\{0} not present - skipped" -f $vname)
        }
    }

    if ($hadConfig) {
        Write-Host '[keep]  config.json (preserved)'
    }

    # ------------------------------------------------------------------
    # 4. SHA256SUMS.txt for every file in dist\ (excluding itself)
    # ------------------------------------------------------------------
    $sumsPath = Join-Path $dist 'SHA256SUMS.txt'
    if (Test-Path -LiteralPath $sumsPath) {
        Remove-Item -LiteralPath $sumsPath -Force
    }
    $files = Get-ChildItem -LiteralPath $dist -File -Recurse |
        Where-Object {
            $_.Name -ne 'SHA256SUMS.txt' -and
            -not $_.FullName.StartsWith((Join-Path $dist 'logs') + '\', [System.StringComparison]::OrdinalIgnoreCase)
        } |
        Sort-Object FullName

    $lines = New-Object System.Collections.Generic.List[string]
    foreach ($f in $files) {
        $rel = $f.FullName.Substring($dist.Length).TrimStart('\', '/')
        $hash = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash
        $lines.Add(("{0}  {1}" -f $hash, $rel))
    }
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllLines($sumsPath, $lines.ToArray(), $utf8NoBom)

    # ------------------------------------------------------------------
    # 5. Report
    # ------------------------------------------------------------------
    $exeHash = (Get-FileHash -LiteralPath (Join-Path $dist 'Vexora.exe') -Algorithm SHA256).Hash
    Write-Host ''
    Write-Host ("Vexora.exe SHA-256: {0}" -f $exeHash)
    Write-Host ("SHA256SUMS.txt: {0} files -> {1}" -f $lines.Count, $sumsPath)
    Write-Host ("dist: {0}" -f $dist)
    exit 0
} catch {
    Write-Host ("[error] {0}" -f $_.Exception.Message)
    exit 1
}
