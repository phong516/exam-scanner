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
| `grading`   | implemented   | `core`                      | —                 |
| `storage`   | planned       | `core`                      | Qt Core (INI-backed QSettings) |
| `export`    | planned       | `core`                      | — (CSV stdlib only) |
| `imaging`   | implemented   | `core`                      | OpenCV            |
| `capture`   | partially     | `imaging`                   | OpenCV / Qt Multimedia |
| `recognition` | implemented | `core`, `imaging`          | OpenCV, ONNX Runtime |
| `session`   | implemented   | `core`, `grading`, `imaging`, `recognition` | OpenCV |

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

### 4.3 `grading` *(implemented, M3)*

Compares recognized answers against an `AnswerKey`, applies scoring rules
(partial credit for multi-choice, per-question points), and produces
`StudentResult` objects plus a class-level `GradeSummary`. Pure logic, no
images, no Qt. This is the most unit-test-heavy module.

### 4.4 `imaging` *(implemented, M4)*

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

### 4.5 `capture` *(partially implemented, M5)*

Image acquisition, deliberately the only module that touches camera APIs:

```cpp
class ISheetImageSource {  // interface, implemented per backend
public:
    virtual ~ISheetImageSource() = default;
    virtual std::optional<RawImage> next() = 0;   // blocking
    virtual std::string describe() const = 0;     // e.g. "Logitech C920"
};
```

Two implementations planned: `FileImportSource` (batch import of images,
implemented, M5a) and `CameraSource` (M5c). The UI never knows which is
active.

Backend decision for `CameraSource` (settled 2026-12): the static
OpenCV build in `exam-scanner-deps` has no `videoio` module and
rebuilding it costs ~30 min, while Qt 6.8.3 Multimedia
(`QMediaCaptureSession` + `QVideoSink`, ffmpeg/WMF plugins) is already
in the verified kit — Qt Multimedia is the first backend. OpenCV
`VideoCapture` remains the fallback if a Linux backend is needed later.

### 4.6 `recognition` *(implemented for geometry, M4; OCR planned, M6)*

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

Application preferences, persisted as INI-backed `QSettings` (registry
free, so user data stays portable and offline): the remembered camera
device (a fixed-camera station reconnects automatically on launch), the
OCR model directory, and the last exam-configuration path.

**No database.** The requirements contract forbids it: "Do not
introduce cloud services, online APIs, databases, or generative AI into
the application" (PROJECT_SPEC.md section 2), and section 16 keeps
local file exports as the only data-out path. An earlier revision of
this section planned SQLite for results history; that plan is withdrawn
as contradicting the contract, and scope control (section 16) rules out
result history beyond the CSV exports anyway.

### 4.8 `export` *(planned, M7)*

CSV export of results (stdlib-only CSV writer with quoting rules, RFC
4180). PDF export (per-sheet annotated image) is a later extension and
will be evaluated separately.

### 4.9 `session` *(implemented, M5c part 2)*

Headless orchestration of the whole scanning workflow over one exam
code: frames from any `capture` source go through preprocessing, page
tracking (duplicate prevention), recognition and grading, and the caller
receives a value describing what happened — no callbacks, no Qt:

```cpp
class ScanSession {
public:
    ScanSession(core::AnswerKey answerKey, imaging::SheetLayout layout);
    ScanOutcome processFrame(const cv::Mat& rawFrame,
                             const std::string& studentName,
                             const std::string& className);
    int completedCount() const noexcept;
};
```

`ScanOutcome` kinds: `StudentCompleted` (a `core::StudentResult` is
attached and the page is archived in the tracker), `DuplicatePage`,
`PageInProgress`, `PageUncertain`, `PreprocessFailed`,
`RecognitionFailed`. The constructor rejects an answer key that cannot
grade the layout's sheet (setup error); per-frame problems are values
with English diagnostics. Student identity is caller-supplied until the
OCR milestone (M6) replaces it.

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
| M8 | Exam-paper scanning: students circle answers on the real exam; full-page OCR | `recognition`, `session` |
