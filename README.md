# Exam Scanner

A Windows-first desktop application that scans exam answer sheets,
recognizes marked answers, grades them against an answer key, and
exports the results. Built with C++17, Qt 6 Widgets, OpenCV, and ONNX
Runtime; Linux portability is preserved throughout.

> **Status: M2 complete (Qt application shell).** The build system, test
> harness, core library, and the Vietnamese Qt Widgets main window exist
> and are verified building and passing tests on native Windows. None of
> the scanning, recognition, or grading functionality is implemented yet —
> see the [roadmap](docs/ARCHITECTURE.md#9-milestones).

## Requirements

| Tool      | Version | Notes                                          |
|-----------|---------|------------------------------------------------|
| Windows 10+ / Linux | — | Windows is the primary target        |
| Qt        | 6.8+    | Qt Widgets; the `mingw_64` kit is used on Windows |
| Compiler  | GCC 13 (MinGW-w64) or MSVC 19.30+ | Any CMake-supported C++17 compiler |
| CMake     | ≥ 3.21  |                                                |
| Git       | ≥ 2.30  |                                                |

Current runtime dependencies: **Qt 6 Widgets only** (OpenCV and ONNX
Runtime are needed from milestones M3/M6 on — see
[docs/DEPENDENCIES.md](docs/DEPENDENCIES.md)).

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
├── app/                 # Application entry point (composition root)
├── cmake/               # CMake helper modules (warnings, FindONNXRuntime)
├── docs/                # ARCHITECTURE.md, DEPENDENCIES.md, TESTING.md, OCR-EVALUATION.md
├── scripts/             # build-windows.ps1
├── src/
│   ├── core/            # Domain library (pure C++17, no dependencies)
│   └── ui/              # Qt Widgets presentation (main window)
├── tests/               # Test executables + minimal harness (CTest)
├── CMakeLists.txt       # Root build script
└── CMakePresets.json    # windows-mingw / windows-msvc / linux-*
```

## Documentation

- [Architecture and module responsibilities](docs/ARCHITECTURE.md)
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
