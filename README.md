# Exam Scanner

A Windows-first desktop application that scans exam answer sheets,
recognizes marked answers, grades them against an answer key, and
exports the results. Built with C++17, Qt 6 Widgets, OpenCV, and ONNX
Runtime; Linux portability is preserved throughout.

> **Status: product pivot agreed 2026-12-29, marking format updated
> 2027-01-02 — template-based answer-sheet scanning.** The foundation
> (M1–M7: domain/grading, imaging, capture, VietOCR identity, export,
> preferences — all built, tested, reviewed) is retained; the M8
> exam-paper assets (text-line detection, page OCR, layout parsing,
> circled-answer detection) are kept as optional-legacy tooling.
> Students mark answers **THPT-national-exam style: filled printed
> circles on a separate answer sheet**, in blue/purple/pencil; the
> active direction: import the school's **answer-sheet PDF** once,
> parse it into common + per-code templates, then align scanned sheets
> to templates and grade against the teacher's answer key with the
> existing bubble classifier. Design and roadmap:
> [docs/TEMPLATE-ARCHITECTURE.md](docs/TEMPLATE-ARCHITECTURE.md).

## Requirements

| Tool      | Version | Notes                                          |
|-----------|---------|------------------------------------------------|
| Windows 10+ / Linux | — | Windows is the primary target        |
| Qt        | 6.8+    | Qt Widgets; the `mingw_64` kit is used on Windows |
| Compiler  | GCC 13 (MinGW-w64) or MSVC 19.30+ | Any CMake-supported C++17 compiler |
| CMake     | ≥ 3.21  |                                                |
| Git       | ≥ 2.30  |                                                |

Current runtime dependencies: **Qt 6 (Widgets + Multimedia for the
camera)**, **OpenCV** and **ONNX Runtime** (OCR; see
[docs/OCR-EVALUATION.md](docs/OCR-EVALUATION.md)). `core` and
`grading` remain pure C++17. OpenCV is built from source with the same
MinGW toolchain and installed to
`C:\Users\phong\exam-scanner-deps\opencv` (static libs,
`core,imgproc,imgcodecs,calib3d` — note the CI build script assembles
`core,imgproc,imgcodecs` only). The planned PDF import (roadmap T1)
will add the **QtPdf** module, which is not yet installed in the local
kit.

## Building on Windows (MinGW, verified)

Requires a Qt 6.8 installation with the `mingw_64` kit (e.g. at
`C:\Qt\6.8.3\mingw_64`) and GCC + CMake on `PATH` (the Qt online
installer provides both under `C:\Qt\Tools`):

```powershell
$env:Path = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\CMake_64\bin;$env:Path"
cmake --preset windows-mingw
cmake --build --preset windows-mingw
ctest --preset windows-mingw
.\out\build\windows-mingw\app\ExamScanner.exe
```

An MSVC preset (`windows-msvc`) also exists but requires a Visual Studio
2022 build tools installation and vcpkg; it has not been verified.

## Building on Linux

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

## Repository layout

```
exam-scanner/
├── app/                 # Composition root: main window wiring, scan controller,
│                        #   pipeline worker, exam-config loader, INI preferences
├── .github/, scripts/   # CI workflow; build/deploy/CI-dependency PowerShell scripts
├── cmake/               # CMake helper modules (warnings, FindONNXRuntime)
├── configs/             # Demo exam configs + printable answer sheets
├── docs/                # ARCHITECTURE, TEMPLATE-ARCHITECTURE, EXAM-PAPER-SCANNING,
│                        #   TESTING, OCR-EVALUATION, DEPENDENCIES, AUDIT
├── samples/             # Real sample exam (markdown transcription)
├── src/
│   ├── core/            # Domain library (pure C++17, no dependencies)
│   ├── grading/         # Answer classification + scoring (pure C++17)
│   ├── imaging/         # OpenCV: paper detection/warp, quality, page tracking, layouts
│   ├── recognition/     # Bubble geometry, VietOCR OCR, M8 exam-paper assets
│   ├── capture/         # Camera + file-import image sources
│   ├── session/         # Headless scan workflow (ScanSession)
│   ├── export/          # CSV export
│   └── ui/              # Qt Widgets presentation (main window)
├── tests/               # 24 CTest suites + fixtures (plain-C++ harness)
├── CMakeLists.txt       # Root build script
└── CMakePresets.json    # windows-mingw / windows-mingw-ci / windows-msvc / linux-*
```

> The `windows-msvc` preset and `scripts/build-windows.ps1` are
> **legacy/unverified**: they cannot currently resolve Qt/OpenCV/ONNX
> Runtime (no `vcpkg.json` exists). Use the MinGW presets above.

## Documentation

- [Architecture and module responsibilities](docs/ARCHITECTURE.md)
- [Template-based scanning design and roadmap (current direction)](docs/TEMPLATE-ARCHITECTURE.md)
- [Dependency report and environment status](docs/DEPENDENCIES.md)
- [Testing strategy](docs/TESTING.md)

## Development workflow

- Work happens on feature branches (`feature/<topic>`); never commit
  directly to `main`. See `AGENTS.md` for the full agent rules.
- Run the test suite (`ctest --preset ...`) before every commit.
- Keep modules loosely coupled: `core`/`grading` must never include Qt,
  OpenCV, or ONNX Runtime headers (portability rules in
  `docs/ARCHITECTURE.md` §7).

## Build verification status

Verified on native Windows 11 (2026-12-27) with the `windows-mingw`
preset (GCC 13.1.0 MinGW-w64, CMake 3.30.5, Qt 6.8.3 `mingw_64`):
clean configure + build with zero warnings, 2/2 CTest suites passing,
and the application window launches with the correct Vietnamese title
and exits cleanly. Not yet verified: the `windows-msvc` preset and
Linux builds.
