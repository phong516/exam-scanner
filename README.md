# Exam Scanner

A Windows-first desktop application that scans exam answer sheets,
recognizes marked answers, grades them against an answer key, and
exports the results. Built with C++17, Qt 6 Widgets, OpenCV, and ONNX
Runtime; Linux portability is preserved throughout.

> **Status: foundation stage (M1).** The build system, test harness,
> documentation, and a minimal core library + application entry point
> exist. None of the scanning, recognition, or grading functionality is
> implemented yet — see the [roadmap](docs/ARCHITECTURE.md#9-milestones).

## Requirements

| Tool      | Version | Notes                                          |
|-----------|---------|------------------------------------------------|
| Windows 10+ / Linux | — | Windows is the primary target        |
| Visual Studio 2022  | with *Desktop development with C++* | Provides MSVC 19.30+, CMake, Ninja |
| CMake     | ≥ 3.21  | Bundled with VS 2022                           |
| vcpkg     | current | Set `VCPKG_ROOT`; needed from milestone M2 on  |
| Git       | ≥ 2.30  |                                                |

At the current stage the project has **no third-party runtime
dependencies** — it builds with just a compiler and CMake.

## Building on Windows

Preferred: the build script (do not run it from the Linux sandbox — it
targets a native Windows PowerShell):

```powershell
.\scripts\build-windows.ps1 -Configuration Release -RunTests
```

Manual, equivalent:

```powershell
cmake --preset windows-msvc
cmake --build --preset windows-msvc-release
.\out\build\windows-msvc\Release\ExamScanner.exe
ctest --preset windows-msvc-release
```

Use `-SkipVcpkgCheck` until vcpkg is set up (vcpkg is not consumed yet).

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
├── docs/                # ARCHITECTURE.md, DEPENDENCIES.md, TESTING.md
├── scripts/             # build-windows.ps1
├── src/
│   └── core/            # Domain library (pure C++17, no dependencies)
├── tests/               # Test executables + minimal harness (CTest)
├── CMakeLists.txt       # Root build script
└── CMakePresets.json    # windows-msvc / linux-debug / linux-release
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

Honest disclaimer: this foundation has **not yet been compiled or
tested anywhere**. The development sandbox contains no C++ compiler or
CMake (see `docs/DEPENDENCIES.md` §4), and no native Windows build has
been performed. First verification happens either after toolchain
installation in the sandbox (Linux only, pending approval) or on the
first native Windows build.
