<#
.SYNOPSIS
    LEGACY/UNVERIFIED: MSVC + vcpkg build helper. Not the supported build path.

.DESCRIPTION
    LEGACY/UNVERIFIED - the verified build path is the MinGW CMake presets
    (windows-mingw / windows-mingw-ci; see README.md). Qt, OpenCV and ONNX
    Runtime are consumed as prebuilt/pinned dependencies and are NOT resolved
    by vcpkg, so this script cannot currently produce a working build without
    manual dependency setup.

    Kept for reference only. Its original intent was to configure, build,
    and optionally test the project with the MSVC (Visual Studio 2022)
    toolchain and the vcpkg dependency manager.

    Original requirements (legacy):
      - Windows 10 or later
      - Visual Studio 2022 with the "Desktop development with C++" workload
      - CMake 3.21 or newer (bundled with Visual Studio)
      - vcpkg with the VCPKG_ROOT environment variable pointing to its
        checkout.

.PARAMETER Configuration
    Build configuration: Debug or Release. Default: Release.

.PARAMETER RunTests
    Run the CTest suite after a successful build.

.PARAMETER Clean
    Delete the build directory before configuring.

.PARAMETER SkipVcpkgCheck
    Do not verify that VCPKG_ROOT is set.

.EXAMPLE
    .\scripts\build-windows.ps1

.EXAMPLE
    .\scripts\build-windows.ps1 -Configuration Debug -RunTests

.EXAMPLE
    .\scripts\build-windows.ps1 -Clean -SkipVcpkgCheck
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release',

    [switch]$RunTests,

    [switch]$Clean,

    [switch]$SkipVcpkgCheck
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3.0

$RepoRoot = Split-Path -Parent $PSScriptRoot
$ConfigurePreset = 'windows-msvc'
$ConfigLower = $Configuration.ToLowerInvariant()
$BuildPreset = "windows-msvc-$ConfigLower"
$TestPreset = "windows-msvc-$ConfigLower"

function Write-Step([string]$Message) {
    Write-Host "==> $Message" -ForegroundColor Cyan
}

function Invoke-Native([scriptblock]$Command, [string]$Description) {
    Write-Step $Description
    & $Command
    if ($LASTEXITCODE -ne 0) {
        Write-Error "$Description failed with exit code $LASTEXITCODE."
        exit $LASTEXITCODE
    }
}

# --- Preflight checks -------------------------------------------------------

Write-Step 'Locating CMake'
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    Write-Error @'
cmake was not found on PATH. Install CMake 3.21 or newer, for example via
Visual Studio 2022 (the "Desktop development with C++" workload includes
it) or from https://cmake.org/download/, then reopen the terminal.
'@
    exit 1
}

if (-not $SkipVcpkgCheck -and -not $env:VCPKG_ROOT) {
    Write-Error @'
VCPKG_ROOT is not set. vcpkg provides the third-party dependencies
(Qt, OpenCV, ONNX Runtime) once they are introduced. Install vcpkg:

    git clone https://github.com/microsoft/vcpkg "$env:USERPROFILE\vcpkg"
    & "$env:USERPROFILE\vcpkg\bootstrap-vcpkg.bat"
    [Environment]::SetEnvironmentVariable('VCPKG_ROOT', "$env:USERPROFILE\vcpkg", 'User')

Then reopen the terminal. To build without vcpkg for now, rerun with
-SkipVcpkgCheck.
'@
    exit 1
}

Set-Location $RepoRoot

if ($Clean) {
    $BuildDir = Join-Path $RepoRoot "out\build\$ConfigurePreset"
    Write-Step "Cleaning $BuildDir"
    if (Test-Path $BuildDir) {
        Remove-Item -Recurse -Force $BuildDir
    }
}

# --- Configure, build, test -------------------------------------------------

Invoke-Native { cmake --preset $ConfigurePreset } "Configuring (preset: $ConfigurePreset)"
Invoke-Native { cmake --build --preset $BuildPreset } "Building (preset: $BuildPreset)"

if ($RunTests) {
    Invoke-Native { ctest --preset $TestPreset } "Running tests (preset: $TestPreset)"
}

Write-Host ''
Write-Host "Exam Scanner build succeeded ($Configuration)." -ForegroundColor Green
