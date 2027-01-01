# Dependency Report

> **HISTORICAL (2026-12-27, foundation stage M1) — kept for the record.**
> Everything below reflects the M1 plan and an early sandbox
> evaluation; it does NOT describe the current project:
> - **No SQLite / Qt SQL** — the requirements contract forbids
>   databases; persistence is INI-backed `QSettings` preferences only.
> - **No vcpkg / `vcpkg.json`** — the verified toolchain is MinGW +
>   Qt 6.8.3 (`mingw_64`) + a pinned static OpenCV build + the official
>   ONNX Runtime release, installed under `exam-scanner-deps` locally
>   and assembled hash-verified by `scripts/ci/setup-windows-ci-deps.ps1`
>   on CI (see README.md and docs/ARCHITECTURE.md §8).
> - The Debian-13 sandbox notes in §4 are an early-environment record;
>   Windows is the verified target.
>
> Current dependency documentation: README.md (runtime deps),
> docs/OCR-EVALUATION.md (OCR models + ONNX Runtime decision),
> docs/TESTING.md §5 (CI dependency assembly), and the About dialog
> for third-party attribution (Qt, OpenCV, ONNX Runtime, VietOCR).

Date: 2026-12-27 · Scope: foundation stage (M1).

## 1. Build tools

| Tool            | Required version | Purpose                          | Windows acquisition               | Linux acquisition        |
|-----------------|------------------|----------------------------------|-----------------------------------|--------------------------|
| CMake           | ≥ 3.21           | Build system, presets            | Bundled with VS 2022 or cmake.org | `apt install cmake`      |
| Compiler        | MSVC 19.30+ (VS 2022) / GCC ≥ 10 / Clang ≥ 12 | C++17  | VS 2022 C++ workload | `apt install build-essential` |
| Ninja           | ≥ 1.10 (optional on Windows) | Linux generator    | Bundled with VS                  | `apt install ninja-build` |
| Git             | ≥ 2.30           | Version control                  | git-scm.com                      | `apt install git`        |
| vcpkg           | current master   | C++ dependency manager (Windows) | github.com/microsoft/vcpkg       | not needed (apt)         |
| PowerShell       | 5.1+            | `scripts/build-windows.ps1`     | Included with Windows            | n/a                      |

## 2. Runtime libraries (required from milestone M2 onward)

| Library      | Min version | First needed in | Purpose                                  | Windows (vcpkg port) | Linux (apt / other)      |
|--------------|-------------|-----------------|------------------------------------------|-----------------------|--------------------------|
| Qt 6 (Widgets)| 6.5 (LTS)  | M2              | GUI toolkit                              | `qtbase`              | `qt6-base-dev`           |
| OpenCV       | 4.8         | M4              | Image processing, video capture          | `opencv4`             | `libopencv-dev`          |
| ONNX Runtime | 1.16        | M6              | ML model inference (OCR / handwriting)  | `onnxruntime`        | GitHub release tarball (not in apt) |
| SQLite       | 3.35        | M7              | Results/roster persistence               | bundled with Qt SQL driver | system lib           |

Notes:

- **Nothing of this is consumed yet.** The M1 foundation builds with a
  bare compiler + CMake; no `find_package(Qt6/OpenCV)` calls exist in
  the CMake files, so vcpkg is not required to verify the foundation.
  The `windows-msvc` preset already points `CMAKE_TOOLCHAIN_FILE` at
  vcpkg so later milestones need no preset changes.
- The planned `vcpkg.json` manifest (to be added in M2, when the first
  dependency is actually consumed):

  ```json
  {
      "name": "exam-scanner",
      "version-string": "0.1.0",
      "dependencies": ["qtbase", "opencv4", "onnxruntime"]
  }
  ```

- ONNX Runtime can alternatively be consumed from the official GitHub
  release zip via `cmake/FindONNXRuntime.cmake` (already present) if
  the vcpkg port is undesirable — vcpkg builds it from source, which is
  slow. Decision deferred to M6.

## 3. Licenses

| Component     | License | Compliance note                                   |
|---------------|---------|---------------------------------------------------|
| Qt 6          | LGPL-3.0 (or commercial) | Dynamic linking keeps LGPL obligations manageable; no static Qt. |
| OpenCV        | Apache-2.0 | Permissive, attribution in docs/about.         |
| ONNX Runtime  | MIT     | Permissive, attribution in docs/about.            |
| SQLite        | Public domain | No obligations.                              |

## 4. Sandbox environment status (Debian 13, this container)

### Available

- GNU Make 4.4.1
- Git 2.47.3

### Missing (blocks any in-sandbox build verification)

| Package          | Version in Debian 13 | Purpose                                      |
|------------------|----------------------|----------------------------------------------|
| `build-essential` | GCC 14.x (g++ 14)    | C++17 compiler to verify the foundation builds and tests pass |
| `cmake`          | 3.31.x               | Configure/build; also needed to run CTest   |
| `ninja-build`    | 1.12.x               | Generator used by the Linux presets          |

Proposed install (requires approval, per project rules):

```bash
sudo apt-get update && sudo apt-get install -y build-essential cmake ninja-build
```

This is enough to **verify M1** (core + app + tests need no Qt/OpenCV).
It is *not* enough for later milestones; Qt 6 and OpenCV could come
from `qt6-base-dev` / `libopencv-dev`, but ONNX Runtime has no apt
package. Sandbox-based verification of M2+ should be re-evaluated then.

### Not installable / not applicable in sandbox

- MSVC / Visual Studio 2022 — Windows-only; the native Windows build is
  performed by the project owner. Nothing in this repository has been
  built with a native Windows toolchain yet.
- vcpkg — not required at M1.

## 5. Conclusion

- M1 foundation: **zero third-party runtime dependencies**; needs only
  CMake + a C++17 compiler (pending approval to install in sandbox).
- M2 (Qt) and M4 (OpenCV) add dependencies via vcpkg on Windows / apt
  on Linux.
- M6 (ONNX Runtime) is the only dependency without an apt package; the
  vcpkg port or the official release tarball are both prepared for in
  the CMake configuration.
