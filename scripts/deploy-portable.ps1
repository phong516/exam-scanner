# Builds a portable, double-clickable Exam Scanner bundle that runs on
# any Windows 10/11 x64 machine without an installed Qt or the exam-scanner
# dependencies. Run AFTER a successful windows-mingw (or windows-mingw-ci)
# build:
#
#   powershell -ExecutionPolicy Bypass -File scripts\deploy-portable.ps1
#
# Output: out\deploy\ExamScanner\ - zip the folder and copy it anywhere.
# The bundle self-configures on first launch: it auto-loads the bundled
# demo exam (exam-config.json) and the bundled VietOCR models (models\),
# so OCR identity works out of the box.
#
# Parameters default to the verified local toolchain layout; GitHub Actions
# passes its own paths (see .github/workflows/ci.yml).

[CmdletBinding()]
param(
    [string]$QtBin = 'C:\Qt\6.8.3\mingw_64\bin',
    [string]$MingwBin = 'C:\Qt\Tools\mingw1310_64\bin',
    [string]$VietocrDir = 'C:\Users\phong\exam-scanner-deps\vietocr-onnx',
    [string]$BuildAppDir = '',
    [string]$OutputDir = ''
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
if (-not $BuildAppDir) { $BuildAppDir = Join-Path $repo 'out\build\windows-mingw\app' }
if (-not $OutputDir) { $OutputDir = Join-Path $repo 'out\deploy\ExamScanner' }
$buildApp = $BuildAppDir
$deploy = $OutputDir

foreach ($required in @(
        (Join-Path $buildApp 'ExamScanner.exe'),
        (Join-Path $repo 'configs\demo-12q-101.json'),
        (Join-Path $repo 'configs\demo-12q-101-blank.png'),
        (Join-Path $repo 'configs\demo-12q-101-example.png'),
        (Join-Path $VietocrDir 'vietocr_encoder.onnx'),
        (Join-Path $VietocrDir 'vietocr_decoder.onnx'),
        (Join-Path $VietocrDir 'vietocr.json'))) {
    if (-not (Test-Path $required)) {
        throw "missing prerequisite: $required (build first, and generate the demo sheets)"
    }
}

# det.onnx is only used by the future exam-paper OCR mode, which the current
# app does not load: warn, but do not fail the bundle.
if (-not (Test-Path (Join-Path $VietocrDir 'det.onnx'))) {
    Write-Warning "det.onnx is missing from $VietocrDir; exam-paper OCR will be unavailable in the bundle."
}

if (Test-Path $deploy) {
    Remove-Item $deploy -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $deploy | Out-Null

# The executable and the ONNX Runtime DLL (copied next to the exe at
# build time; the Windows inbox System32 copy must not shadow it).
Copy-Item (Join-Path $buildApp 'ExamScanner.exe') $deploy
Copy-Item (Join-Path $buildApp 'onnxruntime.dll') $deploy

# Qt runtime + plugins (incl. the multimedia backends) and the MinGW
# runtime DLLs.
$env:Path = "$QtBin;$MingwBin;$env:Path"
& (Join-Path $QtBin 'windeployqt.exe') --release --compiler-runtime `
    (Join-Path $deploy 'ExamScanner.exe') | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw 'windeployqt failed'
}

# Self-configured on first launch (main.cpp auto-discovery): the demo
# exam as <exe>\exam-config.json and the OCR models as <exe>\models.
Copy-Item (Join-Path $repo 'configs\demo-12q-101.json') `
    (Join-Path $deploy 'exam-config.json')
Copy-Item $VietocrDir (Join-Path $deploy 'models') -Recurse

# Printable answer sheets for the demo exam (print at 100% / actual
# size on A4; see docs\TESTING.md section 7).
Copy-Item (Join-Path $repo 'configs\demo-12q-101-blank.png') $deploy
Copy-Item (Join-Path $repo 'configs\demo-12q-101-example.png') $deploy

$size = [math]::Round((Get-ChildItem $deploy -Recurse | Measure-Object Length -Sum).Sum / 1MB, 1)
Write-Output "Portable bundle ready: $deploy ($size MB)"
Write-Output 'Zip that folder and copy it to any Windows 10/11 x64 machine.'
