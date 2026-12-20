# ZeroLatencyDeEsser — install an already built VST3 (Windows)
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File install-windows.ps1 [-Source <path>] [-AllUsers]
#
# Default target (per user, no admin rights):
#   %LOCALAPPDATA%\Programs\Common\VST3
# With -AllUsers (administrator shell):
#   C:\Program Files\Common Files\VST3

param(
    [string]$Source = "",
    [switch]$AllUsers
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

if (-not $Source) {
    $candidate = Get-ChildItem -Path (Join-Path $repoRoot "build-win") `
                               -Filter "ZeroLatencyDeEsser.vst3" -Recurse -ErrorAction SilentlyContinue |
                 Where-Object { -not $_.PSIsContainer } |
                 Select-Object -First 1
    if ($candidate) { $Source = $candidate.FullName }
}

if (-not $Source -or -not (Test-Path $Source)) {
    Write-Error "Plugin not found. Build it first (installer\windows\build-windows.ps1) or pass -Source <path to ZeroLatencyDeEsser.vst3>."
    exit 1
}

if ($AllUsers) {
    if (-not ([Security.Principal.WindowsPrincipal] `
              [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
              [Security.Principal.WindowsBuiltInRole]::Administrator)) {
        Write-Error "-AllUsers requires an elevated PowerShell window."
        exit 1
    }
    $Destination = Join-Path $env:CommonProgramFiles "VST3"
} else {
    $Destination = Join-Path $env:LOCALAPPDATA "Programs\Common\VST3"
}

New-Item -ItemType Directory -Path $Destination -Force | Out-Null
$destFile = Join-Path $Destination "ZeroLatencyDeEsser.vst3"
Copy-Item -Path $Source -Destination $destFile -Force

Write-Host "Installed: $destFile"
Write-Host "VST3 folder: $Destination"
Write-Host "Restart your DAW and rescan VST3 plugins."
