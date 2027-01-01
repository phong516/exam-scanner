# Exam Scanner — Architecture

Status: **M1–M8(partial) implemented** (see the milestone table and
[TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md) for the current
direction). This document describes the target architecture and module
responsibilities; statuses in the module map below reflect what exists
in code. Hardware validation of camera flows is still outstanding
(docs/TESTING.md §7).

## 1. Purpose

Exam Scanner is a Windows-first desktop application that:

1. Imports the teacher's existing exam document (PDF first) and parses
   it into reusable scanning templates (common regions + per-exam-code
   question/option regions; the teacher's CSV/typed answer key is
   attached per code) — see
   [TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md).
2. Acquires images of students' papers (camera or file import).
3. Validates image quality, aligns each page to its template
   (deskew, perspective correction, content-based refinement).
4. Recognizes marked answers (circle marks via colored-ink geometry)
   and handwritten student information via ONNX models.
5. Grades recognized answers against the teacher's answer key.
6. Stores results and exports them (CSV, later PDF).

Linux is a supported future target; every design decision below is made
with that constraint in mind.

## 2. Goals and non-goals

**Goals**

- Deterministic, unit-testable business logic (grading, key parsing).
- Modular pipeline: each stage (capture → imaging → recognition →
  grading → export) is replaceable and independently testable.
- Windows-first UX (Qt Widgets) without leaking Qt types into domain
  logic.
- Builds with one command from a clean checkout on Windows (CMake
  presets; the verified path is MinGW + Qt + pinned prebuilt OpenCV /
  ONNX Runtime — see README.md and docs/TESTING.md §5).

**Non-goals (for now)**

- Web/mobile companion apps.
- Multi-user or networked operation.
- Real-time video *analysis*: the camera shows a live preview, but
  frames are processed one at a time (latest-frame-only buffer), not
  tracked as a video stream.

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
   |         |      |        | |tion     | |        | |(prefs)  | |        |
   +---------+      +--------+ +----------+ +--------+ +---------+ +--------+
        |                 |          |                       |
        |                 v          |                       |
        |            (OpenCV)   (OpenCV, ONNX Runtime)  (Qt Core QSettings,
        |                                              INI file; NO database)
        v
   (camera API, isolated)
```

- `ui` (Qt Widgets) sits *above* the service modules and talks to them
  through interfaces; it is drawn as part of `app` for simplicity.
- Domain logic (`core`, `grading`) has **no Qt, no OpenCV, no ONNX**
  dependency — it compiles and tests with only a C++17 compiler.
- `storage` is application preferences only (INI-backed `QSettings`,
  `app/app_settings.cpp`); the requirements contract forbids databases
  (see §4.7 below).

## 4. Module map

Dependency direction is strictly downwards. A module may only depend on
modules listed above it in the table (plus its third-party libraries).

| Module      | Status        | Depends on                  | Third-party       |
|-------------|---------------|-----------------------------|-------------------|
| `core`      | implemented   | —                           | —                 |
| `app` / `ui`| partially     | all modules                 | Qt 6 Widgets      |
| `grading`   | implemented   | `core`                      | —                 |
| `storage`   | implemented   | `core`                      | Qt Core (INI-backed QSettings) |
| `export`    | implemented   | `core`                      | — (CSV stdlib only) |
| `imaging`   | implemented   | `core`                      | OpenCV            |
| `capture`   | implemented   | `imaging`                   | OpenCV / Qt Multimedia |
| `recognition` | implemented | `core`, `imaging`          | OpenCV, ONNX Runtime |
| `session`   | implemented   | `core`, `grading`, `imaging`, `recognition` | OpenCV |
| `document`  | planned (T2)  | `core`                      | Qt Pdf (pdfium)   |
| `template`  | planned (T3/T4) | `core`, `document`, `imaging` | — (JSON persistence) |

The `document` module (PDF → pages of text items with exact boxes +
reference page renders) and the `template` module (common template +
per-exam-code templates, extraction, validation, persistence) are
specified in [TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md), the
design for the template-based product direction agreed 2026-12-29.
They feed `session` by composition; `cv::Mat` stays out of their public
interfaces.

### 4.1 `core` *(implemented)*

Domain vocabulary shared by every module: value types for exams,
questions, students, answers, and results, plus version reporting.

Design rules:

- Pure C++17, no third-party includes in public headers.
- No I/O. Types are inert data plus pure functions.
- Public headers live under `src/core/include/exam_scanner/core/`.

Actual public surface (as implemented — earlier drafts proposed a
`Numeric` question type and per-question `points`; neither exists, the
grading contract is per-question full credit per spec §6.1):

```cpp
enum class QuestionType { SingleChoice, MultipleChoice };

struct AnswerKeyEntry { int number; std::vector<std::string> correctAnswers; };
struct AnswerKey      { std::string examCode; int optionCount;
                        std::vector<AnswerKeyEntry> entries; };
// validateAnswerKey() / buildQuestionKeys() normalize letters (trim,
// upper-case, sort, de-duplicate) and derive SingleChoice vs
// MultipleChoice from the number of correct answers.

struct RecognizedAnswer { /* per-option MarkState evidence (recognition) */ };
struct StudentResult   { /* name/class/examCode + per-question outcomes,
                            correct/uncertain/unanswered/invalid counts */ };
```

### 4.2 `app` / `ui` *(partially implemented)*

`app` is the composition root: parses arguments, constructs the concrete
implementations of every interface, wires them into the `ui`, and owns
their lifetime. `ui` (Qt Widgets) contains the main window, workflow
views (scan, review, results), and settings dialogs. It depends only on
`core` types and module *interfaces*, never on OpenCV or ONNX Runtime
directly.

### 4.3 `grading` *(implemented, M3)*

Compares recognized per-option marks against a `core::AnswerKey`:
selection/classification rules (single- vs multiple-choice, crossed-out
handling) and per-question full-credit scoring per spec §6.1, producing
`StudentResult` values with correct/uncertain/unanswered/invalid counts.
(An earlier draft of this section described partial credit,
per-question points and a class-level `GradeSummary`; none of that is
implemented — spec §6 deliberately keeps the score as
correct-count/total.) Pure logic, no images, no Qt. This is the most
unit-test-heavy module.

### 4.4 `imaging` *(implemented, M4)*

OpenCV pipeline over `cv::Mat`:

```cpp
class SheetPreprocessor {
public:
    struct Result { cv::Mat deskewed; bool ok; std::string error; };
    Result process(const cv::Mat& raw) const;  // detect corners, warp, denoise
};

struct SheetLayout { /* validated description of one exam code's sheet:
                        normalized bubble regions per question,
                        student-info boxes, four calibration marks */ };
```

The actual preprocessor/type surface lives in
`src/imaging/include/exam_scanner/imaging/` — there is no
`LayoutDetector` class: bubble layouts are declared per exam code
(interim JSON configs, `app/exam_config.cpp`) and validated by
`validateSheetLayout()`, not detected at run time. An earlier draft of
this section sketched a `LayoutDetector`; that design was not built.

Note: the four `calibrationMarks` are currently validation-only —
alignment warps from the detected paper quad; mark-based or
content-based refinement is T5 scope
([TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md) §6).

Also owns the fixture-based integration tests for sheet geometry.

### 4.5 `capture` *(implemented, M5)*

Image acquisition, deliberately the only module that touches camera APIs:

```cpp
class ISheetImageSource {  // interface, implemented per backend
public:
    virtual ~ISheetImageSource() = default;
    virtual std::optional<RawImage> next() = 0;   // blocking
    virtual std::string describe() const = 0;     // e.g. "Logitech C920"
};
```

Two implementations exist: `FileImportSource` (batch import of images,
M5a) and `CameraSource` (M5c). The UI never knows which is active.

Backend decision for `CameraSource` (settled 2026-12): the static
OpenCV build in `exam-scanner-deps` has no `videoio` module and
rebuilding it costs ~30 min, while Qt 6.8.3 Multimedia
(`QMediaCaptureSession` + `QVideoSink`, ffmpeg/WMF plugins) is already
in the verified kit — Qt Multimedia is the first backend. OpenCV
`VideoCapture` remains the fallback if a Linux backend is needed later.

### 4.6 `recognition` *(implemented: geometry M4, OCR M6, exam-paper assets M8 E1–E4)*

Turns a preprocessed sheet + layout into `RecognizedAnswer`s.

- Bubble-sheet marking detection: geometry + thresholding on the
  regions from `SheetLayout`. Deterministic, testable.
- Handwritten student identity OCR (VietOCR via ONNX Runtime, M6),
  behind a narrow interface so models can be swapped or disabled
  without touching callers.
- Exam-paper assets (M8 E1–E4, retained through the template pivot —
  see [TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md) §3):
  `TextLineDetector` + `PageTextReader`, `reconstructExamLayout`,
  `detectCircledAnswers` + `buildStudentInkMask`.

```cpp
class GeometryBubbleRecognizer {  // the concrete recognizer (M4)
public:
    recognition::RecognizeResult recognize(const cv::Mat& deskewed,
                                            const imaging::SheetLayout& layout) const;
};
```

(The concrete class replaced an earlier-sketched `IAnswerRecognizer`
interface; a single deterministic implementation made the interface
speculative. The M8 exam-paper detectors — `detectCircledAnswers`
etc. — are free functions with value error-structs instead.)

### 4.7 `storage` *(implemented, M7)*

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

### 4.8 `export` *(implemented, M7)*

CSV export of results (stdlib-only CSV writer with quoting rules, RFC
4180; UTF-8 with BOM for Excel). PDF export (per-sheet annotated
image) is a later extension and will be evaluated separately.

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
    // OCR identity mode (requires setIdentityRecognizer()):
    ScanOutcome processFrame(const cv::Mat& rawFrame);
    void setIdentityRecognizer(
        std::shared_ptr<const recognition::VietOcrTextRecognizer> recognizer,
        double identityMinConfidence = 0.75);
    ScanOutcome confirmIdentity(const StudentIdentity& identity, int expectedPageId);
    ScanOutcome dropPendingPage(int expectedPageId);
    int completedCount() const noexcept;
    bool hasPendingPage() const noexcept;
};
```

`ScanOutcome` kinds: `StudentCompleted` (a `core::StudentResult` is
attached and the page is archived in the tracker), `DuplicatePage`,
`PageInProgress`, `PageUncertain`, `PreprocessFailed`,
`RecognitionFailed`, `IdentityNeeded` (an uncertain OCR read — or a
blank/whitespace manual identity — waits for the operator's
confirmation dialog; the page stays pending), `NoPendingPage` (a stale
confirmation/cancellation). The constructor rejects an answer key that
cannot grade the layout's sheet (setup error); per-frame problems are
values with English diagnostics. `expectedPageId` guards every
pending-page operation against stale requests — a sheet swapped behind
the dialog is never graded under the old identity.

Scope: single-page sheets — every new page completes one student.
Multi-page accumulation is T8 scope
([TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md) §7).

## 5. Data flow (one sheet)

```
exam config (interim JSON per exam code)
                      ─▶ validateAnswerKey + validateSheetLayout
raw frame ─▶ imaging.process (paper quad + warp) ─▶ deskewed sheet
           ─▶ imaging tracker (duplicate prevention)
           ─▶ recognition.recognize(deskewed, layout) ─▶ per-question marks
           ─▶ grading.gradeStudent(marks, answerKey) ─▶ StudentResult
           ─▶ ui results table  +  export.writeStudentsCsv(results)
```

There is no result-persistence stage: results live in the UI's session
model and leave through CSV export (the requirements contract forbids
databases — see §4.7). Every stage produces either a value or an explicit
error struct - the pipeline never throws across module boundaries for
expected failures (unreadable image, layout not found, ambiguous mark).
Exceptions are reserved for programming errors (broken invariants).

## 6. Threading model (implemented, M5-M6)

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
- Third-party dependencies on Windows are prebuilt and pinned, NOT
  resolved by a package manager: Qt 6.8.3 (`mingw_64`) from the Qt
  online installer; a static OpenCV MinGW build and the official ONNX
  Runtime release installed under `exam-scanner-deps` locally
  (see README.md), assembled and hash-verified by
  `scripts/ci/setup-windows-ci-deps.ps1` on CI. The `windows-msvc`
  preset's vcpkg toolchain is a legacy stub: no `vcpkg.json` exists
  and the preset cannot currently resolve Qt/OpenCV/ONNX Runtime
  (treat it as unverified; the MSVC helper script carries the same
  warning).
- Presets: `windows-mingw` (verified local toolchain),
  `windows-mingw-ci` (same toolchain, dependency locations via
  `CI_*` env vars, warnings-as-errors), `windows-msvc` (legacy,
  unverified), `linux-debug`, `linux-release` (Ninja; never verified).
  Build/test presets mirror them.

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

**Direction change 2026-12-29:** the product pivoted to template-based
scanning — exam PDFs are parsed once at import into common + per-code
templates, and scans are aligned to and graded against those templates
instead of reconstructing the layout per scanned page.
[TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md) holds the decision
record, the old→new milestone mapping (M8 E1–E8 → T-series), and the
roadmap T1–T9 with acceptance criteria. M1–M7 and the M8 E1–E4 assets
are retained; the bubble-sheet mode remains as a secondary mode.
