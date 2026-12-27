# Exam Scanner — Architecture

Status: **foundation stage**. This document describes the target
architecture and module responsibilities. Only the parts marked
*implemented* exist in code today; everything else is planned and
sequenced by the milestone roadmap at the end.

## 1. Purpose

Exam Scanner is a Windows-first desktop application that:

1. Acquires images of exam answer sheets (camera or file import).
2. Preprocesses them (deskew, perspective correction, region detection).
3. Recognizes marked answers (and later handwritten content via ONNX
   models).
4. Grades recognized answers against an answer key.
5. Stores results and exports them (CSV, later PDF).

Linux is a supported future target; every design decision below is made
with that constraint in mind.

## 2. Goals and non-goals

**Goals**

- Deterministic, unit-testable business logic (grading, key parsing).
- Modular pipeline: each stage (capture → imaging → recognition →
  grading → export) is replaceable and independently testable.
- Windows-first UX (Qt Widgets) without leaking Qt types into domain
  logic.
- Builds with one command from a clean checkout on Windows (vcpkg +
  CMake presets).

**Non-goals (for now)**

- Web/mobile companion apps.
- Multi-user or networked operation.
- Real-time video analysis (still-frame capture only).

## 3. High-level overview

```
                    +---------------------------------------------+
                    |                 app (root)                  |
                    |  composition: wires modules, owns lifetime   |
                    +----+---------------+---------------+--------+
                         |               |               |
        +----------------+        +------+-------+  +----+------------+
        v                v        v              v  v                 v
   +---------+      +--------+ +----------+ +--------+ +---------+ +--------+
   | capture | ---> | imaging| |recogni-  | |grading | | storage | | export |
   |         |      |        | |tion     | |        | |         | |        |
   +---------+      +--------+ +----------+ +--------+ +---------+ +--------+
        |                 |          |                       |
        |                 v          |                       |
        |            (OpenCV)   (OpenCV, ONNX Runtime)  (SQLite, Qt SQL)
        |                                                    |
        v                                                    v
   (camera API, isolated)                              (Qt SQL drivers)
```

- `ui` (Qt Widgets) sits *above* the service modules and talks to them
  through interfaces; it is drawn as part of `app` for simplicity.
- Domain logic (`core`, `grading`) has **no Qt, no OpenCV, no ONNX**
  dependency — it compiles and tests with only a C++17 compiler.

## 4. Module map

Dependency direction is strictly downwards. A module may only depend on
modules listed above it in the table (plus its third-party libraries).

| Module      | Status        | Depends on                  | Third-party       |
|-------------|---------------|-----------------------------|-------------------|
| `core`      | implemented   | —                           | —                 |
| `app` / `ui`| partially     | all modules                 | Qt 6 Widgets      |
| `grading`   | planned       | `core`                      | —                 |
| `storage`   | planned       | `core`                      | SQLite (via Qt SQL or sqlite3) |
| `export`    | planned       | `core`                      | — (CSV stdlib only) |
| `imaging`   | planned       | `core`                      | OpenCV            |
| `capture`   | planned       | `imaging`                   | OpenCV / Qt Multimedia |
| `recognition` | planned     | `core`, `imaging`           | OpenCV, ONNX Runtime |

### 4.1 `core` *(implemented)*

Domain vocabulary shared by every module: value types for exams,
questions, students, answers, and results, plus version reporting.

Design rules:

- Pure C++17, no third-party includes in public headers.
- No I/O. Types are inert data plus pure functions.
- Public headers live under `src/core/include/exam_scanner/core/`.

Planned public surface (sketch, milestone M3):

```cpp
enum class QuestionType { SingleChoice, MultiChoice, Numeric };

struct QuestionDef {
    int id;
    QuestionType type;
    int optionCount;   // for choice questions
    double points;     // credit for a correct answer
};

class AnswerKey {
public:
    void addQuestion(const QuestionDef& question);
    void setCorrect(int questionId, std::vector<int> options);
    // ...
};

struct RecognizedAnswer { /* questionId, selected options, confidence */ };
struct StudentResult   { /* student, per-question outcomes, score, grade */ };
```

### 4.2 `app` / `ui` *(partially implemented)*

`app` is the composition root: parses arguments, constructs the concrete
implementations of every interface, wires them into the `ui`, and owns
their lifetime. `ui` (Qt Widgets) contains the main window, workflow
views (scan, review, results), and settings dialogs. It depends only on
`core` types and module *interfaces*, never on OpenCV or ONNX Runtime
directly.

### 4.3 `grading` *(planned, M3)*

Compares recognized answers against an `AnswerKey`, applies scoring rules
(partial credit for multi-choice, per-question points), and produces
`StudentResult` objects plus a class-level `GradeSummary`. Pure logic, no
images, no Qt. This is the most unit-test-heavy module.

### 4.4 `imaging` *(planned, M4)*

OpenCV pipeline over `cv::Mat`:

```cpp
class SheetPreprocessor {
public:
    struct Result { cv::Mat deskewed; bool ok; std::string error; };
    Result process(const cv::Mat& raw) const;  // detect corners, warp, denoise
};

struct SheetLayout { /* regions: answer grid, student-id boxes, calibration marks */ };

class LayoutDetector {
public:
    std::optional<SheetLayout> detect(const cv::Mat& deskewed) const;
};
```

Also owns the fixture-based integration tests for sheet geometry.

### 4.5 `capture` *(planned, M5)*

Image acquisition, deliberately the only module that touches camera APIs:

```cpp
class ISheetImageSource {  // interface, implemented per backend
public:
    virtual ~ISheetImageSource() = default;
    virtual std::optional<RawImage> next() = 0;   // blocking
    virtual std::string describe() const = 0;     // e.g. "Logitech C920"
};
```

Two implementations planned: `CameraSource` (OpenCV `VideoCapture`
first; Qt Multimedia only if it proves insufficient) and
`FileImportSource` (batch import of images/PDFs). The UI never knows
which is active.

### 4.6 `recognition` *(planned, M4/M6)*

Turns a preprocessed sheet + layout into `RecognizedAnswer`s.

- Bubble-sheet marking detection first: geometry + thresholding on the
  regions from `SheetLayout`. Deterministic, testable.
- ONNX models later (e.g., handwritten student ID): behind a narrow
  interface so models can be swapped or disabled without touching
  callers.

```cpp
class IAnswerRecognizer {
public:
    virtual ~IAnswerRecognizer() = default;
    virtual std::vector<core::RecognizedAnswer>
        recognize(const cv::Mat& deskewed, const SheetLayout& layout) = 0;
};
```

### 4.7 `storage` *(planned, M7)*

SQLite persistence for answer keys, student rosters, results history,
and scan sessions. Settings via `QSettings` (registry-free, INI-backed —
keeps user data portable and avoids Windows registry entanglement).

### 4.8 `export` *(planned, M7)*

CSV export of results (stdlib-only CSV writer with quoting rules, RFC
4180). PDF export (per-sheet annotated image) is a later extension and
will be evaluated separately.

## 5. Data flow (one sheet)

```
raw image ─▶ imaging.process ─▶ deskewed sheet
          ─▶ imaging.detectLayout ─▶ SheetLayout
          ─▶ recognition.recognize(deskewed, layout) ─▶ [RecognizedAnswer]
          ─▶ grading.grade(answers, answerKey) ─▶ StudentResult
          ─▶ storage.save(result)  +  export.toCsv(results)
```

Every stage produces either a value or an explicit error struct — the
pipeline never throws across module boundaries for expected failures
(unreadable image, layout not found, ambiguous mark). Exceptions are
reserved for programming errors (broken invariants).

## 6. Threading model (planned)

- UI thread: Qt event loop only; no blocking work.
- A single pipeline worker thread consumes images from `capture` and
  runs imaging + recognition; grading is fast enough to run inline.
  Results are delivered to the UI through a thread-safe queue +
  queued signal connections.
- ONNX Runtime sessions are created once at startup and shared
  read-only across calls (they are thread-safe for `Run()`).

## 7. Portability rules

1. `core` and `grading` compile with only a C++17 compiler — no Qt,
   OpenCV, or ONNX includes, ever.
2. OpenCV types (`cv::Mat`) do not cross into `ui`, `storage`, `export`,
   or `core`. They are converted to module-neutral types at the
   `imaging`/`recognition` boundary.
3. Platform-specific code (camera backends, file dialogs, deployment)
   lives behind an interface with per-platform implementations.
4. No Linux-only dependencies in any module; Windows-only APIs (e.g.
   `windeployqt` deployment) are confined to build scripts.
5. Source encoding is UTF-8; MSVC builds pass `/utf-8` (see
   `cmake/CompilerWarnings.cmake`).

## 8. Build system conventions

- CMake ≥ 3.21, target-based design (`target_link_libraries`, no
  directory-global `include_directories`).
- Every first-party target links `exam_scanner::warnings` PRIVATE.
- Targets are named `exam_scanner_<module>` with alias
  `exam_scanner::<module>`.
- Public headers of a module live in
  `src/<module>/include/exam_scanner/<module>/` and are included as
  `<exam_scanner/<module>/header.hpp>`.
- Third-party dependencies come from vcpkg on Windows
  (`CMAKE_TOOLCHAIN_FILE` in the `windows-msvc` preset). The vcpkg
  manifest (`vcpkg.json`) is added when the first dependency is actually
  consumed — until then the foundation builds with just MSVC + CMake.
- Presets: `windows-msvc` (VS 2022 generator, x64), `linux-debug`,
  `linux-release` (Ninja). Build/test presets mirror them.

## 9. Milestones

| ID | Milestone                                    | Modules touched |
|----|----------------------------------------------|-----------------|
| M1 | Project foundation (this document, build, tests) | `core`, `app` (stub) |
| M2 | Qt application shell + main window           | `app`, `ui` (new, pulls in Qt) |
| M3 | Domain model + grading engine with tests     | `core`, `grading` |
| M4 | Imaging pipeline + bubble recognition         | `imaging`, `recognition` (geometry only) |
| M5 | Capture: file import first, then camera       | `capture` |
| M6 | ONNX model inference (student ID OCR)        | `recognition` |
| M7 | Persistence + CSV export                     | `storage`, `export` |
