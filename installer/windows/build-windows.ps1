# ---------------------------------------------------------------------------
# Zero Latency De-Esser - build the Windows VST3 plug-in and the installer.
#
# Requirements: CMake 3.25+, Visual Studio 2022 (Desktop C++), NSIS 3
# (https://nsis.sourceforge.io, or: choco install nsis).
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File installer\windows\build-windows.ps1
#   ... -Vst3Sdk C:\src\vst3sdk -Configuration Release -SkipInstaller
#
# The VST3 SDK is looked up in this order:
#   1. -Vst3Sdk parameter
#   2. $env:VST3SDK_ROOT
#   3. ..\vst3sdk next to the repository root
# ---------------------------------------------------------------------------
[CmdletBinding()]
param(
    [string]$Vst3Sdk    = "",
    [string]$Configuration = "Release",
    [switch]$SkipInstaller,
    [switch]$NoZip
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$version  = "1.0.0"
$buildDir = Join-Path $repoRoot "build-win"
$distDir  = Join-Path $repoRoot "installer\dist"

function Fail([string]$message) {
    Write-Host "ERROR: $message" -ForegroundColor Red
    exit 1
}

# --- locate the VST3 SDK ----------------------------------------------------
if (-not $Vst3Sdk -and $env:VST3SDK_ROOT) { $Vst3Sdk = $env:VST3SDK_ROOT }
if (-not $Vst3Sdk) {
    $candidate = Join-Path (Split-Path $repoRoot -Parent) "vst3sdk"
    if (Test-Path $candidate) { $Vst3Sdk = $candidate }
}
if (-not $Vst3Sdk -or -not (Test-Path (Join-Path $Vst3Sdk "public.sdk"))) {
    Fail "VST3 SDK not found. Clone it (git clone --recurse-submodules https://github.com/steinbergmedia/vst3sdk) and pass -Vst3Sdk <path>."
}
$Vst3Sdk = (Resolve-Path $Vst3Sdk).Path

# --- configure / build ------------------------------------------------------
Write-Host "==> Configuring ($Configuration, x64)" -ForegroundColor Cyan
# Default generator on Windows is the installed Visual Studio (2022 or newer).
cmake -S $repoRoot -B $buildDir -A x64 `
      -DVST3SDK_ROOT="$Vst3Sdk" -DCMAKE_BUILD_TYPE=$Configuration
if ($LASTEXITCODE -ne 0) { Fail "CMake configuration failed." }

Write-Host "==> Building plug-in" -ForegroundColor Cyan
cmake --build $buildDir --config $Configuration --target DeEsser
if ($LASTEXITCODE -ne 0) { Fail "Build failed." }

Write-Host "==> Building DSP regression test" -ForegroundColor Cyan
cmake --build $buildDir --config $Configuration --target deesser_dsp_test
if ($LASTEXITCODE -ne 0) { Fail "DSP test build failed." }

Write-Host "==> Building VST3 load/UI smoke test" -ForegroundColor Cyan
cmake --build $buildDir --config $Configuration --target deesser_vst3_load_test
if ($LASTEXITCODE -ne 0) { Fail "VST3 load/UI test build failed." }

$dspTest = Get-ChildItem -Path $buildDir -Filter "deesser_dsp_test.exe" -Recurse |
           Select-Object -First 1
if ($dspTest) {
    Write-Host "==> Running DSP test" -ForegroundColor Cyan
    & $dspTest.FullName
    if ($LASTEXITCODE -ne 0) { Fail "DSP test failed." }
}

$plugin = Get-ChildItem -Path $buildDir -Filter "ZeroLatencyDeEsser.vst3" -Recurse |
          Where-Object { -not $_.PSIsContainer } |
          Sort-Object LastWriteTime -Descending |
          Select-Object -First 1
if (-not $plugin) { Fail "Built plug-in not found under $buildDir." }
Write-Host "Plug-in: $($plugin.FullName)" -ForegroundColor Green

New-Item -ItemType Directory -Path $distDir -Force | Out-Null

# --- VST3 load/UI smoke test (writes a PNG of the GDI+ editor) --------------
$loadTest = Get-ChildItem -Path $buildDir -Filter "deesser_vst3_load_test.exe" -Recurse |
            Select-Object -First 1
if ($loadTest) {
    Write-Host "==> Running VST3 load/UI smoke test" -ForegroundColor Cyan
    & $loadTest.FullName $plugin.FullName (Join-Path $distDir "deesser_editor.png")
    if ($LASTEXITCODE -ne 0) { Fail "VST3 load/UI test failed." }
}

# --- portable zip -----------------------------------------------------------
$zipPath = Join-Path $distDir "ZeroLatencyDeEsser-$version-windows-x64.zip"
if (-not $NoZip) {
    Write-Host "==> Packing portable zip" -ForegroundColor Cyan
    $stage = Join-Path $env:TEMP "zdes-portable-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $stage -Force | Out-Null
    Copy-Item $plugin.FullName (Join-Path $stage "ZeroLatencyDeEsser.vst3")
    Copy-Item (Join-Path $PSScriptRoot "portable-install.cmd")   $stage
    Copy-Item (Join-Path $PSScriptRoot "portable-uninstall.cmd") $stage
    Copy-Item (Join-Path $PSScriptRoot "README.txt")             $stage
    if (Test-Path $zipPath) { Remove-Item $zipPath -Force }
    Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zipPath
    Remove-Item $stage -Recurse -Force
    Write-Host "ZIP: $zipPath" -ForegroundColor Green
}

# --- installer --------------------------------------------------------------
if (-not $SkipInstaller) {
    $makensis = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source
    if (-not $makensis) {
        $candidates = @(
            "${env:ProgramFiles(x86)}\NSIS\makensis.exe",
            "$env:ProgramFiles\NSIS\makensis.exe"
        )
        $makensis = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    }
    if (-not $makensis) {
        Write-Host "NSIS not found - skipping the installer. Install it with: choco install nsis" -ForegroundColor Yellow
    } else {
        Write-Host "==> Building installer" -ForegroundColor Cyan
        & $makensis "-DPLUGIN_SRC=$($plugin.FullName)" `
                    "-DOUT_FILE=$(Join-Path $distDir "ZeroLatencyDeEsser-$version-windows-x64-setup.exe")" `
                    (Join-Path $PSScriptRoot "ZeroLatencyDeEsser.nsi")
        if ($LASTEXITCODE -ne 0) { Fail "makensis failed." }
    }
}

Write-Host ""
Write-Host "Artifacts in $distDir" -ForegroundColor Green
Get-ChildItem $distDir | Select-Object Name, Length | Format-Table -AutoSize
