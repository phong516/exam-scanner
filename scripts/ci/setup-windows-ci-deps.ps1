# ----------------------------------------------------------------------------
# setup-windows-ci-deps.ps1
#
# Acquires and verifies every external dependency needed to build and test
# exam-scanner with the windows-mingw-ci CMake preset:
#
#   $DepsRoot/
#     onnxruntime/    ONNX Runtime 1.32.0 official win-x64 release
#                     (include/, lib/, bin/onnxruntime.dll)
#     vietocr-onnx/   det.onnx + vietocr encoder/decoder/json (release ocr-v1)
#     opencv/         OpenCV 4.14.0 static MinGW build, installed
#
# Every downloaded artifact is hash-pinned: the ONNX Runtime release zip and
# the four model files by SHA-256, the OpenCV source by tag + commit (the
# mutable tag is checked out, then the resolved commit is verified against
# $OpenCvCommit). Restored ONNX Runtime / model files are re-verified by
# hash before use and a restored OpenCV install is verified against the
# .build-manifest written when it was built; a mismatch rebuilds/re-downloads.
# Used by .github/workflows/ci.yml and runnable locally
# for rehearsal. Must run with the MinGW toolchain (mingw32-make) and CMake
# on PATH - the OpenCV build needs them.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts\ci\setup-windows-ci-deps.ps1 `
#       -DepsRoot <dir> [-Jobs <n>] [-Force]
#
# Idempotent: re-runs verify hashes and only rebuild what is missing. A
# $Revision change (see the marker below) rebuilds OpenCV so build-flag
# changes take effect. -Force rebuilds OpenCV and re-verifies everything.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$DepsRoot,

    [ValidateRange(1, [int]::MaxValue)]
    [int]$Jobs = 4,

    # Bump when the OpenCV build flags below change; the CI cache key in
    # .github/workflows/ci.yml (DEPS_REVISION) must be bumped with it.
    [string]$Revision = 'r3',

    [string]$OpenCvTag = '4.14.0',
    [string]$OpenCvCommit = '0654a42e19215ef25b1d367d822f3c630447e7c7',
    [string]$OnnxRuntimeVersion = '1.32.0',

    [switch]$Force
)

$ErrorActionPreference = 'Stop'

# --- Pinned artifacts (docs/OCR-EVALUATION.md records their provenance) -----

$OnnxRuntimeUrl =
    "https://github.com/microsoft/onnxruntime/releases/download/v$OnnxRuntimeVersion/onnxruntime-win-x64-$OnnxRuntimeVersion.zip"
$OnnxRuntimeSha256 = 'AAA1D04FCF86BD31E84B90BC0CBDE80E632BD0720DCC5D8BA05C4FE45C09D127'

# Files of the extracted release that a restored cache must still match.
$OrtFileSha256 = @{
    'lib\onnxruntime.lib' = '3BB2E100E5B0CA0C660997AB6AE1670FF3DDF51A30182F6C1F43A57FE4FDE55D'
    'lib\onnxruntime.dll' = '348C3D29D6995EEE37E3451825EADDB7EA7400BE3AFDA6CA2286B12BC775F042'
    'include\onnxruntime_c_api.h' = '46B146F79B611682CFF95E000A3F9B58983E7A915687159E12D0E9A29F0D948C'
}

$ModelsBaseUrl = 'https://github.com/duchoa1297/vietocr-onnx/releases/download/ocr-v1'
$ModelSha256 = @{
    'det.onnx'            = '090F04ABCD9D9A7498BC4EBF677E4CB9BDCE1FE4197DDB7E529F1EF44E1FF94F'
    'vietocr_encoder.onnx'= '7375C11AD23D52547A344EC5F53ADF89DB8302F035CEB3F1E67CFF2C04069AE7'
    'vietocr_decoder.onnx'= '73B92CD370563952B345703ECDCE84D8374A9F0A7018AFEE062170EFE04F21F5'
    'vietocr.json'        = '518345B7672FD36E534FB8FFCF6F6599C687793541259170834789FE2F7DD6E6'
}

$OpenCvRepository = 'https://github.com/opencv/opencv.git'

function Write-Step([string]$Message)
{
    Write-Host "==> $Message" -ForegroundColor Cyan
}

function Assert-Sha256([string]$Path, [string]$Expected, [string]$Label)
{
    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
    if ($actual -ne $Expected) {
        throw ("{0}: SHA-256 mismatch. expected {1}, got {2} ({3})" -f $Label, $Expected, $actual, $Path)
    }
}

function Invoke-Checked([scriptblock]$Command, [string]$Description)
{
    Write-Step $Description
    & $Command
    if ($LASTEXITCODE -ne 0) {
        throw "$Description failed with exit code $LASTEXITCODE."
    }
}

New-Item -ItemType Directory -Force -Path $DepsRoot | Out-Null

# The marker records the dependency revision that produced $DepsRoot. A
# mismatch (or -Force) rebuilds OpenCV so build-flag/revision changes take
# effect even against a stale restored directory. The GitHub Actions cache
# key embeds the same revision, so on CI the marker and the cache always
# agree; the check matters for local reruns.
$markerPath = Join-Path $DepsRoot '.ci-deps-ready'
$markerBody = "$Revision|$OpenCvTag|$OnnxRuntimeVersion|ocr-v1"
$markerMatches = $false
if (Test-Path $markerPath) {
    $markerMatches = ((Get-Content $markerPath -Raw).Trim() -eq $markerBody)
}
$rebuildOpenCv = $Force -or -not $markerMatches

# --- Helper: download to a temp file, verify, atomically move in place ------
# (An interrupted download must never leave a partial file where the final
# artifact belongs: the next run would verify the truncated file and fail.)

function Save-VerifiedFile([string]$Url, [string]$Target, [string]$Sha256, [string]$Label)
{
    $temp = "$Target.download"
    if (Test-Path $temp) { Remove-Item -Force $temp }
    Invoke-WebRequest -Uri $Url -OutFile $temp
    Assert-Sha256 $temp $Sha256 $Label
    Move-Item -Force -LiteralPath $temp -Destination $Target
}

# --- Helper: OpenCV build manifest -------------------------------------------
# Returns the manifest text for the installed OpenCV tree, or $null when the
# install is incomplete (a required file is missing). The manifest records the
# pinned commit/tag plus the SHA-256 of OpenCVConfig.cmake and the three
# static libraries the build links, so a restored cache that is incomplete or
# corrupted is detected and rebuilt.
#
# NOTE: OpenCV's static MinGW libraries carry the version suffix
# (libopencv_core4140.a for 4.14.0), so each required library is located by
# an exact-prefix glob that must match exactly one file - a fixed
# un-versioned name silently matches nothing and would misreport every
# completed install as incomplete.

function Get-OpenCvManifest([string]$InstallDir, [string]$Commit, [string]$Tag)
{
    if (-not (Test-Path $InstallDir)) { return $null }
    $config = Get-ChildItem -Path $InstallDir -Recurse -Filter 'OpenCVConfig.cmake' `
        -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $config) { return $null }
    $staticLibDir = Join-Path $InstallDir 'x64\mingw\staticlib'
    if (-not (Test-Path $staticLibDir)) { return $null }
    $lines = @(
        "commit=$Commit"
        "tag=$Tag"
        "OpenCVConfig.cmake=$((Get-FileHash -Algorithm SHA256 -LiteralPath $config.FullName).Hash)"
    )
    foreach ($base in @('core', 'imgproc', 'imgcodecs')) {
        $found = @(Get-ChildItem -LiteralPath $staticLibDir -Filter "libopencv_$base*.a" `
            -ErrorAction SilentlyContinue)
        if ($found.Count -ne 1) { return $null }
        $lines += "$($found[0].Name)=$((Get-FileHash -Algorithm SHA256 -LiteralPath $found[0].FullName).Hash)"
    }
    return ($lines -join "`n")
}

# --- 1. ONNX Runtime ---------------------------------------------------------

$ortDir = Join-Path $DepsRoot 'onnxruntime'
$ortReady = $true
foreach ($entry in $OrtFileSha256.GetEnumerator()) {
    $path = Join-Path $ortDir $entry.Key
    if (-not (Test-Path $path)) {
        $ortReady = $false
        break
    }
    try {
        Assert-Sha256 $path $entry.Value "onnxruntime $($entry.Key)"
    } catch {
        # A corrupted restore equals a missing install.
        $ortReady = $false
        break
    }
}
$ortDll = Join-Path $ortDir 'bin\onnxruntime.dll'
# bin\onnxruntime.dll is copied from lib\onnxruntime.dll, so the hash pinned
# for the lib copy also covers it. Without a pinned hash, fall back to an
# existence check.
$ortDllSha = $null
foreach ($entry in $OrtFileSha256.GetEnumerator()) {
    if ((Split-Path -Leaf $entry.Key) -eq 'onnxruntime.dll') {
        $ortDllSha = $entry.Value
    }
}
if (-not (Test-Path $ortDll)) {
    $ortReady = $false
} elseif ($ortDllSha) {
    try {
        Assert-Sha256 $ortDll $ortDllSha 'onnxruntime bin\onnxruntime.dll'
    } catch {
        # A corrupted restore equals a missing install.
        $ortReady = $false
    }
}

if ($ortReady) {
    Write-Step "ONNX Runtime $OnnxRuntimeVersion present and hash-verified"
} else {
    Write-Step "Downloading ONNX Runtime $OnnxRuntimeVersion"
    $zipPath = Join-Path $DepsRoot "onnxruntime-win-x64-$OnnxRuntimeVersion.zip"
    Save-VerifiedFile $OnnxRuntimeUrl $zipPath $OnnxRuntimeSha256 `
        "onnxruntime-win-x64-$OnnxRuntimeVersion.zip"

    $extractDir = Join-Path $DepsRoot "onnxruntime-extract-$OnnxRuntimeVersion"
    if (Test-Path $extractDir) { Remove-Item -Recurse -Force $extractDir }
    Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir
    $inner = Join-Path $extractDir "onnxruntime-win-x64-$OnnxRuntimeVersion"

    if (Test-Path $ortDir) { Remove-Item -Recurse -Force $ortDir }
    New-Item -ItemType Directory -Force -Path $ortDir | Out-Null
    Copy-Item (Join-Path $inner 'include') (Join-Path $ortDir 'include') -Recurse
    Copy-Item (Join-Path $inner 'lib') (Join-Path $ortDir 'lib') -Recurse
    # App and test POST_BUILD copies read ${ONNXRuntime_ROOT}/bin/onnxruntime.dll
    # (the Windows inbox System32 onnxruntime.dll must not shadow the runtime).
    New-Item -ItemType Directory -Force -Path (Join-Path $ortDir 'bin') | Out-Null
    Copy-Item (Join-Path $inner 'lib\onnxruntime.dll') $ortDll
    Remove-Item -Recurse -Force $extractDir
    Remove-Item -Force $zipPath

    foreach ($entry in $OrtFileSha256.GetEnumerator()) {
        Assert-Sha256 (Join-Path $ortDir $entry.Key) $entry.Value "onnxruntime $($entry.Key)"
    }
}

# --- 2. VietOCR models -------------------------------------------------------

$modelsDir = Join-Path $DepsRoot 'vietocr-onnx'
New-Item -ItemType Directory -Force -Path $modelsDir | Out-Null
foreach ($name in $ModelSha256.Keys) {
    $target = Join-Path $modelsDir $name
    if (Test-Path $target) {
        try {
            Assert-Sha256 $target $ModelSha256[$name] $name
            continue
        } catch {
            # A corrupted cache self-heals: drop the bad file and re-download.
            Write-Step "Cached $name failed verification; re-downloading"
            Remove-Item -Force -LiteralPath $target
        }
    }
    Write-Step "Downloading $name"
    Save-VerifiedFile "$ModelsBaseUrl/$name" $target $ModelSha256[$name] $name
}
# Final check: every model file is present and matches its pinned hash.
foreach ($name in $ModelSha256.Keys) {
    Assert-Sha256 (Join-Path $modelsDir $name) $ModelSha256[$name] $name
}

# --- 3. OpenCV (static MinGW build of the pinned commit) --------------------

$opencvInstall = Join-Path $DepsRoot 'opencv'
$opencvSrc = Join-Path $DepsRoot 'opencv-src'
$opencvBuild = Join-Path $DepsRoot 'opencv-build'

# A usable install has the config file, all three required static libraries,
# and a .build-manifest whose recorded hashes (and pinned commit/tag) still
# match the installed files. Anything else counts as incomplete -> rebuild.
$configPath = Get-ChildItem -Path $opencvInstall -Recurse -Filter 'OpenCVConfig.cmake' `
    -ErrorAction SilentlyContinue | Select-Object -First 1
$opencvManifestPath = Join-Path $opencvInstall '.build-manifest'
$opencvComplete = $false
if ($configPath -and (Test-Path $opencvManifestPath)) {
    $recorded = (Get-Content -LiteralPath $opencvManifestPath -Raw).Trim()
    $actual = Get-OpenCvManifest $opencvInstall $OpenCvCommit $OpenCvTag
    if ($actual -and ($actual.Trim() -eq $recorded)) {
        $opencvComplete = $true
    }
}

if ($opencvComplete -and -not $rebuildOpenCv) {
    Write-Step "OpenCV $OpenCvTag already installed"
} else {
    if (-not (Test-Path (Join-Path $opencvSrc '.git'))) {
        if (Test-Path $opencvSrc) { Remove-Item -Recurse -Force $opencvSrc }
        Invoke-Checked { git clone --no-checkout $OpenCvRepository $opencvSrc } `
            "Cloning opencv"
    }
    Invoke-Checked { git -C $opencvSrc fetch --depth 1 origin "refs/tags/${OpenCvTag}:refs/tags/${OpenCvTag}" -f } `
        "Fetching opencv tag $OpenCvTag"
    Invoke-Checked { git -C $opencvSrc checkout --force $OpenCvCommit } `
        "Checking out the pinned commit"

    # The tag must still resolve to the pinned commit (a moved tag is a
    # supply-chain change, not an update to apply silently).
    $resolved = (git -C $opencvSrc rev-parse HEAD | Out-String).Trim()
    if ($resolved -ne $OpenCvCommit) {
        throw "opencv tag $OpenCvTag no longer resolves to $OpenCvCommit (got $resolved)"
    }

    if (Test-Path $opencvBuild) { Remove-Item -Recurse -Force $opencvBuild }
    New-Item -ItemType Directory -Force -Path $opencvBuild | Out-Null

    Invoke-Checked {
        cmake -S $opencvSrc -B $opencvBuild -G 'MinGW Makefiles' `
            -DCMAKE_BUILD_TYPE=Release `
            -DCMAKE_INSTALL_PREFIX="$opencvInstall" `
            -DBUILD_SHARED_LIBS=OFF `
            "-DBUILD_LIST=core,imgproc,imgcodecs" `
            -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF `
            -DBUILD_opencv_apps=OFF -DBUILD_JAVA=OFF `
            -DBUILD_opencv_python2=OFF -DBUILD_opencv_python3=OFF `
            -DWITH_IPP=OFF -DWITH_ITT=OFF -DWITH_TBB=OFF `
            -DWITH_QT=OFF -DWITH_OPENGL=OFF `
            -DWITH_ADE=OFF `
            -DWITH_FFMPEG=OFF -DWITH_MSMF=OFF `
            -DWITH_OPENCL=OFF -DWITH_PROTOBUF=OFF `
            -DWITH_TIFF=OFF -DWITH_WEBP=OFF -DWITH_JASPER=OFF `
            -DWITH_OPENJPEG=OFF -DWITH_OPENEXR=OFF `
            -DWITH_DSHOW=OFF -DWITH_1394=OFF -DWITH_VFW=OFF `
            -DWITH_EIGEN=OFF -DWITH_LAPACK=OFF
    } "Configuring OpenCV $OpenCvTag (static, MinGW)"

    Invoke-Checked { cmake --build $opencvBuild --parallel $Jobs } `
        "Building OpenCV $OpenCvTag (jobs: $Jobs)"
    # Drop any previous manifest: it is only valid for a completed install.
    if (Test-Path $opencvManifestPath) { Remove-Item -Force -LiteralPath $opencvManifestPath }
    Invoke-Checked { cmake --install $opencvBuild } "Installing OpenCV to $opencvInstall"

    $configPath = Get-ChildItem -Path $opencvInstall -Recurse -Filter 'OpenCVConfig.cmake' |
        Select-Object -First 1
    if (-not $configPath) {
        throw "OpenCV install at $opencvInstall has no OpenCVConfig.cmake"
    }

    # Record the pinned commit and the installed artifact hashes so a later
    # restore can verify the tree without rebuilding it.
    $manifestBody = Get-OpenCvManifest $opencvInstall $OpenCvCommit $OpenCvTag
    if (-not $manifestBody) {
        throw "OpenCV install at $opencvInstall is incomplete (missing static libraries)"
    }
    Set-Content -LiteralPath $opencvManifestPath -Value $manifestBody
}

# --- 4. Marker ----------------------------------------------------------------

Set-Content -LiteralPath $markerPath -Value $markerBody -NoNewline

Write-Host ''
Write-Host 'CI dependencies ready:' -ForegroundColor Green
Write-Host "  ONNXRuntime_ROOT = $ortDir"
Write-Host "  models           = $modelsDir"
if ($configPath) {
    Write-Host "  OpenCV_DIR       = $((Split-Path -Parent $configPath.FullName) -replace '\\','/')"
}
