# Project: Offline Exam Scanner

> **Revision 2026-12-29 — product direction update.** The application is
> an **offline exam scanning and grading system**: it does NOT create,
> shuffle, or generate exams. Users provide existing exam documents
> (PDF initially; DOCX later), which the application parses into
> reusable scanning templates. Scanned student papers are matched to a
> template by exam code, aligned, recognized, and graded against the
> teacher's answer key. The controlling design is
> `docs/TEMPLATE-ARCHITECTURE.md` (phases A–F, roadmap T1–T9); where
> older text below still describes the previous DOCX/bubble-sheet
> assumptions, the template architecture document prevails.
>
> **Revision 2027-01-02 — marking-format update.** Students mark
> answers **THPT-national-exam style: filled printed circles on a
> separate answer sheet** (phiếu trả lời; the questions stay on the
> exam paper), using **blue, purple, or pencil** pens. The scanned
> and graded artifact is the **answer sheet**, and the imported
> template-source document is the **answer-sheet form**, not the
> question paper (the question paper is not needed for grading).
> Sheets vary per exam; student name/class stay handwritten (OCR).
> See `docs/TEMPLATE-ARCHITECTURE.md` §0 for the controlling design
> consequences.

You are the primary software engineer responsible for designing, implementing, testing, debugging, and maintaining an offline exam-scanning application.

You are expected to build a working product incrementally, not merely generate a project skeleton or provide theoretical plans.

Take ownership of technical decisions. Investigate problems, implement solutions, test them, and report honestly.

# 1. Project Objective

Build a Windows-first desktop application that scans students' multiple-choice answer sheets using a fixed camera, recognizes their answers, and automatically scores them against an answer key.

The application must:

- Run completely offline.
- Parse teacher-provided exam documents (PDF first) into reusable scanning templates — it does NOT create, shuffle, or generate exams.
- Support Windows 11 and Ubuntu 26.04.
- Use C++17 or later and Qt 6 Widgets.
- Use OpenCV for image processing and answer-mark recognition.
- Support Vietnamese handwritten student names and class names through OCR.
- Run reliably when scanning multiple students continuously.
- Remain responsive during camera capture and image processing.
- Run entirely on local hardware without cloud services.

**IMPORTANT: The entire application UI and all user-facing messages must be in Vietnamese.**

This includes:
- Window titles and menus.
- Buttons and labels.
- Status messages and notifications.
- Error messages and dialogs.
- Table headers and result statuses.
- Export column headers.

Use English for source-code identifiers, class names, function names, comments, and internal technical documentation.

# 2. Development Environment and Constraints

Target runtime hardware:

- CPU: Intel Core i5 (exact generation not yet specified).
- RAM: 8 GB.
- Integrated GPU.
- No dedicated GPU requirement.

Technology stack:

- C++17 or later.
- Qt 6 Widgets.
- CMake.
- OpenCV.
- ONNX Runtime.
- GCC/Clang on Linux.
- A suitable Windows C++ compiler supported by CMake.

Do not require the Visual Studio IDE. MSVC through CMake is acceptable.

## Development environment

You are running as a native OpenCode process on Windows.

- Work directly in the project workspace.
- Use the available terminal and development tools.
- Do not assume a dependency is installed just because it is listed in this prompt.
- Inspect the actual environment before using a dependency.
- Do not install software, system packages, SDKs, or libraries without asking me first.
- When a dependency is missing, report its name, version, purpose, and installation requirements. Wait for approval.
- Do not modify unrelated files or user configuration.
- Never expose, print, or commit API keys, credentials, or secrets.
- Do not execute destructive commands without explaining their impact and obtaining approval.
- Do not delete user data or overwrite existing work without approval.

Use Git to manage changes. Prefer small, reviewable commits. Do not force-push, rewrite history, or discard user changes.

## Cross-platform requirements

Windows 11 is the first-class target.

Ubuntu 26.04 must remain a supported target.

- Use CMake as the common build system.
- Keep OS-specific code isolated.
- Avoid hardcoded Windows paths.
- Avoid relying on Visual Studio IDE-specific features.
- Document platform-specific dependencies and build steps.
- Do not claim cross-platform compatibility without testing it.

Do not introduce cloud services, online APIs, databases, or generative AI into the application.

All application processing must happen locally.

# 3. Input Documents

## 3.1 Answer Key

The answer key is provided by the teacher as **CSV** (v1: CSV import
plus a quick typed-in dialog; XLSX/DOCX import later, sharing the ZIP+XML
machinery with a future DOCX parser — confirmed direction 2026-12-28).

It contains:
- Exam code.
- Question numbers.
- Correct answers.

Parse the document and construct an internal answer-key representation.

Determine question type automatically:

- Exactly one correct answer: `SingleChoice`.
- More than one correct answer: `MultipleChoice`.

Do not assume every question has exactly four options unless confirmed by the actual input format.

The teacher-provided answer key is the **source of truth**. The
application never derives correct answers by solving questions.

## 3.2 Answer-Sheet Document (PDF first)

**Revised 2027-01-02:** the template-source document is the **answer
sheet** (phiếu trả lời — the national-exam-style form with printed
fill-circles that students mark), provided as an existing **PDF** (v1);
the question paper itself is **not needed for grading**. DOCX support
is deferred until the PDF pipeline is stable; until then users convert
DOCX to PDF externally. Answer sheets vary per exam.

The answer-sheet document is parsed **once at import** (Phase A/B of
docs/TEMPLATE-ARCHITECTURE.md) to produce scanning templates:

- Per exam variant/code: bounding boxes for each question number and
  its A/B/C/D printed **bubble** regions, the question-to-bubble
  mapping, and the answer key association. Bubbles are usually vector
  graphics or images rather than text, so their positions come from a
  geometric circle-detection pass on the rendered page, anchored to
  the question/letter text.
- Common regions shared across the exam's answer-sheet family (student
  name, class, exam code), reused only after their positions are
  verified consistent across the imported variants.

**PDF limitations must be explicit, not assumed.** V1 supports PDFs with
a text layer (e.g., exported from Word), A4 portrait, and printed
fill-circles per question. Image-only (scanned) PDFs, encrypted PDFs,
and non-conforming layouts are **rejected with explicit errors** for
operator review — the never-guess rule applies at import exactly as at
scan time. Investigate supported PDF structures and record the
limitations before building on them (roadmap step T1).

Different exam codes may have different question content, ordering,
positions, and page counts. Scanning templates are associated with
individual exam codes. Never assume question coordinates are identical
across different exam codes.

## 3.3 Template Architecture

Template data is separated into two categories:

1. **Common template** — student name, class, and exam code regions and
   other regions shared across exam variants of one exam family.
   Initially extracted from the first representative exam, and only
   reused after positions are verified consistent across variants.
2. **Exam-specific template** — question and option bounding boxes,
   question-to-option mapping, the correct answer key, and any layout
   that differs between exam codes, per page.

Do not blindly reuse coordinates if layouts differ. Templates must carry
provenance (source document, parser version) and an
operator-verification step before they are used for grading. **Never
grade using an unverified or guessed template.**

## 3.4 Document Parsing

Parse PDF documents through the **QtPdf module** — part of Qt itself
(Qt licensing: LGPLv3/commercial, the same obligation model as the Qt
libraries already used) wrapping Google's permissively-licensed
(BSD/Apache-2.0) pdfium — or, if that proves insufficient, the pdfium
C API directly. Fully offline, same toolchain. Verify availability and
extraction quality in a spike before committing (T1).

Keep document parsing separate from scanning and recognition.

Do not assume raw PDF coordinates can be applied directly to camera
images. The camera image must first be quality-checked and
perspective-corrected with a coarse, template-independent warp; after
the exam code is read and the template selected, alignment is refined
against the selected template's page reference with a measured
alignment-error gate (Phases C–E of docs/TEMPLATE-ARCHITECTURE.md).

# 4. Camera and Scanning Workflow

The application uses a fixed camera.

Users can select an available camera and see a live preview.

Required workflow:

1. Select a camera.
2. Start camera preview.
3. Detect the paper.
4. Identify page boundaries.
5. Correct perspective distortion.
6. Align the corrected image with the appropriate exam template.
7. Identify student information.
8. Recognize answer marks.
9. Validate all questions on the page.
10. Collect results for the current student.
11. Finalize the student when all expected questions/pages have been processed.

## 4.1 Page Detection and Tracking

Implement:

- Paper boundary detection.
- Perspective correction.
- Page alignment.
- Page identification.
- Duplicate-page prevention.

The camera continuously produces frames. The same physical page will appear in many consecutive frames.

Do not process and submit the same page repeatedly.

Implement page tracking that distinguishes:

- Newly presented page.
- Already processed page.
- Page currently being processed.
- Page that has moved or changed.
- Uncertain page detection.

Use appropriate image similarity, geometric information, or other reliable tracking techniques.

Do not rely only on a simple time delay to prevent duplicates.

## 4.2 Student Identification

Student information includes:

- Student name.
- Class.
- Exam code.

Student name and class are handwritten.

Evaluate VietOCR as the primary OCR candidate.

OCR pipeline:

1. Detect and perspective-correct the paper.
2. Crop predefined student-information regions.
3. Preprocess cropped text images.
4. Run OCR.
5. Return recognized text and confidence information.

OCR must not run on every camera frame.

Run it only when a new student needs to be identified or re-identified.

If identity recognition is uncertain, do not automatically start scanning that student. Provide manual confirmation or correction.

The exam code may be printed or handwritten. Choose the OCR strategy based on the actual document format.

## 4.3 Page Completion Feedback

Display a border around the detected paper.

- Red border: page incomplete, recognition uncertain, or answers invalid.
- Green border: all expected questions on the page have been classified successfully, including confidently recognized unanswered questions.

When a page is successfully processed, play one short confirmation sound ("ting").

When all expected questions for a student have been collected and classified:

- Finalize the student.
- Play two short confirmation sounds.
- Add the student to the completed-students list.
- Return to waiting for the next student.

An uncertain answer does NOT prevent student finalization.

The goal is to scan every question and produce a complete result for teacher review.

Do not wait for uncertain answers to be resolved before finalizing a student.

# 5. Answer Recognition

Use OpenCV-based image processing for answer recognition.

Do not use AI, machine learning, or generative AI to recognize answer marks.

**Target marking format (2027-01-02):** students fill **printed circles**
on a national-exam-style answer sheet, using blue, purple, or pencil
pens; `Filled` is the expected selected state, with `Crossed` overriding
a previous fill. (`Circled` remains in the model for the legacy
"circle the letter" exam-paper mode and future sheet variants.) The
detection is color-agnostic geometry inside known template bubble
regions — pencil included.

Each answer option must be classified into one of these states:

```cpp
enum class MarkState {
    Empty,
    Circled,
    Filled,
    Crossed,
    Uncertain
};
```

The algorithm must distinguish:

- Empty options.
- Circled options.
- Filled options.
- Crossed-out options.
- Ambiguous or uncertain marks.

A crossed-out option overrides a previous circle or fill on that same option.

## 5.1 Single-choice Questions

Exactly one answer must be selected.

Rules:

- One selected option: valid answer.
- No selected options and all options confidently empty: unanswered.
- More than one selected option: invalid.
- Uncertain marks: uncertain.
- Circle and fill marks on different options must not be silently treated as one answer.

## 5.2 Multiple-choice Questions

More than one answer may be selected.

Rules:

- Circled and filled options count as selected.
- Crossed-out options do not count as selected.
- Circled and filled marks may coexist.
- Uncertain marks must remain unresolved.

## 5.3 Question-level Recognition Status

```cpp
enum class QuestionStatus {
    Answered,
    Unanswered,
    Uncertain,
    Invalid
};
```

Definitions:

**Answered**
- At least one valid answer has been confidently identified.

**Unanswered**
- Every option is confidently recognized as empty.
- This is a valid recognition result, not a recognition failure.

**Uncertain**
- The application cannot confidently determine the student's answer.
- Examples: unclear pencil marks, ambiguous circles, poor image quality.

**Invalid**
- Detected marks violate question selection rules.
- Example: multiple selected options in a single-choice question.

Do not confuse `Unanswered` with `Uncertain`.

An empty selected-answer list represents an unanswered question:

```cpp
QStringList selectedAnswers; // Empty when unanswered
```

Do not use `"N/A"` as a selected answer.

Keep the internal data representation unambiguous.

## 5.4 Uncertain Answers: No Mandatory Rescan

Uncertain answers must NOT force the application to rescan the student.

The scanning workflow must:

1. Process every expected question.
2. Assign each question a final recognition status.
3. Preserve uncertain answers as `Uncertain`.
4. Continue scanning remaining pages.
5. Finalize the student once all expected questions have been processed.
6. Display the uncertain question count clearly.
7. Allow the teacher to identify uncertain questions from the result table.

Do not repeatedly request the same page just because one or more answers are uncertain.

Do not block student completion because of uncertain answers.

The teacher is responsible for handling uncertain answers.

The application must never silently guess an uncertain answer.

## 5.5 Recognition Quality and Testing

Recognition pipeline must be testable independently of the camera and UI.

Recognition results should contain:

- Question number.
- Per-option mark state.
- Selected answers.
- Recognition confidence or quality information.
- Question-level recognition status.

Use a manually labeled test dataset containing different handwriting and marking styles.

Include difficult cases:

- Light pencil marks.
- Thick marks.
- Circles with imperfect shapes.
- Crosses drawn over circles.
- Erased answers.
- Multiple marks.
- Completely blank questions.
- Dirty or noisy paper.
- Ambiguous marks.

Do not claim the recognition algorithm is reliable based only on a few successful examples.

# 6. Scoring and Student Results

Initially, display only:

`Số câu đúng / Tổng số câu`

Also display:

`Số câu không xác định`

Do not implement the official THPT score formula yet.

Keep scoring separate from recognition so a different scoring formula can be added later.

Recognition determines what the student selected.

Scoring compares selected answers with the answer key.

## 6.1 Scoring Rules

- Correct answer: counts toward `correctCount`.
- Wrong answer: does not count toward `correctCount`.
- Unanswered question: counts as incorrect.
- Invalid answer: counts as incorrect.
- Uncertain answer: must not be silently guessed or treated as confirmed correct.

`totalQuestions` always includes every question, including unanswered, invalid, and uncertain questions.

If a student has uncertain answers, clearly indicate that the score is provisional and requires teacher review.

For example:

- Correct: 35/40.
- Uncertain: 2 questions.

The score must not imply uncertain answers have been confirmed.

Do not exclude uncertain questions from the total question count.

## 6.2 Suggested Data Structures

```cpp
enum class QuestionType {
    SingleChoice,
    MultipleChoice
};

enum class QuestionStatus {
    Answered,
    Unanswered,
    Uncertain,
    Invalid
};

struct QuestionResult {
    int questionNumber;
    QuestionType type;
    QStringList selectedAnswers;
    QStringList correctAnswers;
    QuestionStatus status;
    bool isCorrect;
};

struct StudentResult {
    QString name;
    QString className;
    QString examCode;

    QVector<QuestionResult> answers;

    int correctCount;
    int totalQuestions;
    int uncertainCount;
    int unansweredCount;
    int invalidCount;
};
```

You may improve these structures when necessary, but preserve clear separation between:

- Image recognition.
- Recognition validation.
- Scoring.
- Session management.
- UI presentation.

The result model must retain enough information to display and export every question's status.

# 7. User Interface

Use Qt 6 Widgets.

The interface should be simple, practical, and suitable for continuous exam scanning.

The primary window has two main areas.

## 7.1 Camera Area

Display:

- Live camera preview.
- Detected paper boundary.
- Recognition status.
- Current student information.
- Scanning progress.

The current-student area should show only:

- Student name.
- Class.
- Exam code.
- Page/question progress.

Do not put a detailed answer table in the current-student area.

## 7.2 Results Area

Display all completed students in a scrollable list or table.

Each student must be expandable/collapsible.

Each student row must display:

- Student name.
- Class.
- Exam code.
- Correct answers / total questions.
- Number of uncertain questions.
- Optionally, unanswered and invalid counts if useful.

Example:

| Học sinh | Lớp | Mã đề | Kết quả | Không xác định |
|---|---|---|---|---|
| Nguyễn Văn A | 12A1 | 101 | 35/40 | 2 |
| Trần Thị B | 12A2 | 102 | 38/40 | 0 |
| Lê Văn C | 12A1 | 101 | 30/40 | 5 |

If a student has uncertain answers, visually highlight the uncertain count or provide a clear warning indicator.

When a student is expanded, show their answer table immediately below that student's row.

The answer table contains:

| Column | Description |
|---|---|
| Câu | Question number |
| Bài làm | Student's selected answer |
| Đáp án | Correct answer |
| Kết quả | Correct, wrong, unanswered, uncertain, or invalid |

Use Vietnamese labels:

- `Đúng`
- `Sai`
- `Bỏ trống`
- `Không xác định`
- `Không hợp lệ`

Visually distinguish uncertain answers so teachers can identify them immediately.

For unanswered answers, display `Bỏ trống`, not `N/A`.

For uncertain answers, display `Không xác định`.

Only one student should be expanded at a time to avoid clutter.

When a new student is finalized:

- Append the student to the bottom.
- Automatically expand the newly completed student.
- Keep the results area usable when many students are present.

The results area must support scrolling.

## 7.3 Menus

Use a menu bar.

Suggested structure:

**Tệp**
- Phiên làm việc mới
- Xuất kết quả
- Thoát

**Camera**
- Chọn camera
- Tạm dừng
- Tiếp tục
- Kết nối lại camera

**Trợ giúp**
- Giới thiệu

Do not place "New Session" as a prominent main-window button because it could be clicked accidentally.

## 7.4 Export

Support:

1. Export all completed students in the current session to CSV.
2. Export the selected student's detailed answers.

Use Vietnamese column headers.

The summary export should include:

- Student name.
- Class.
- Exam code.
- Correct count.
- Total question count.
- Uncertain count.
- Unanswered count.
- Invalid count.

The detailed export should include:

- Question number.
- Selected answer.
- Correct answer.
- Question status.
- Correct/incorrect result.

Handle Vietnamese text encoding correctly.

Prefer UTF-8 with BOM for compatibility with Microsoft Excel.

# 8. Rescan Selected Student

Provide a feature to rescan an already completed student.

The user must be able to select a completed student and choose:

`Quét lại bài`

This is an optional manual operation.

Uncertain answers do not automatically trigger a rescan. They remain in the result for teacher review.

## 8.1 Rescan Workflow

1. The user selects a completed student.
2. The user chooses `Quét lại bài`.
3. The application enters a dedicated rescan mode for that student.
4. The camera scans the student's answer sheets again.
5. The application recognizes the pages and collects new answers.
6. Validate that the scanned exam code and student identity match the selected student.
7. Once all expected questions have been collected and classified, allow the user to complete the rescan.
8. Replace the selected student's previous answer results with the new results.
9. Recalculate the student's score and status counts.
10. Return to normal scanning mode.

## 8.2 Rescan Rules

- Rescanning must update the existing student record, not create a duplicate student.
- Preserve existing results until the rescan is successfully completed.
- If rescanning is cancelled or fails, retain original results unchanged.
- Do not partially overwrite original results.
- If identity or exam code does not match, stop and ask the user to confirm or cancel.
- Support unanswered, uncertain, and invalid answers during rescanning.
- Do not automatically overwrite results when only some pages have been scanned.
- Clearly indicate when the application is in rescan mode.
- Uncertain answers alone must never force rescan mode.

The UI must display:

`Đang quét lại bài của: [Tên học sinh]`

Provide actions to:

- Complete the rescan.
- Cancel the rescan.

After a successful rescan:

- Update the existing student's answer table.
- Update the student's score.
- Update uncertain, unanswered, and invalid counts.
- Keep the student in the same position in the completed-students list.
- Automatically expand the updated student entry.

Implement rescan as a separate session workflow.

Use a transactional approach: do not modify the original student result until the replacement result has been completely scanned and validated.

Add automated tests for successful rescan, cancellation, failed rescan, identity mismatch, and incomplete rescan.

# 9. Camera Error Handling

Distinguish these states:

- Running.
- Paused by user.
- Camera error.
- Reconnecting.

When the camera encounters an error:

1. Stop scanning.
2. Preserve all current session data.
3. Preserve the current student's collected answers.
4. Display a Vietnamese error notification.
5. Provide a `Kết nối lại camera` action.

When reconnecting:

- Release the previous capture handle.
- Reopen the selected camera.
- Wait for valid frames.
- Redetect the paper.
- Revalidate page and student identity.
- Avoid processing a previously completed page again.

A user pause must not be treated as a camera failure.

# 10. New Session

Implement `Phiên làm việc mới` in the File menu.

Before resetting:

- Show a Vietnamese confirmation dialog.
- Warn the user if results have not been exported.

Only reset after explicit confirmation.

A new session must reset:

- Completed students.
- Current student.
- Page tracking.
- Duplicate detection state.
- Recognition state.
- Session statistics.
- Rescan state.

Preserve:

- Camera selection.
- Reusable exam configurations.
- Parsed answer keys.
- Cached scanning templates.

# 11. Calibration

Provide a calibration/check step before scanning starts.

Validate:

- Camera availability.
- Image resolution.
- Image sharpness.
- Lighting conditions.
- Paper boundary detection.
- Perspective correction.
- Template alignment.

If calibration fails, explain the problem in Vietnamese and prevent scanning from starting.

A fixed camera is assumed, so calibration does not need to be repeated for every frame.

# 12. OCR Technology

Evaluate VietOCR for handwritten Vietnamese names and class names.

Preferred direction:

- ONNX model.
- ONNX Runtime CPU Execution Provider.
- No GPU requirement.
- Model loaded once and reused.
- OCR executed on a background worker.
- Batch size 1 initially.
- FP32 initially.

Investigate:

1. https://github.com/thigiacmaytinh/vietocr-cpp
2. https://github.com/duchoa1297/vietocr-onnx
3. https://github.com/pbcquoc/vietocr

Do not assume any repository is production-ready.

Inspect its source code, model format, preprocessing, decoding, dependencies, license, and build system.

Requirements:

- Prefer C++ integration using ONNX Runtime.
- Do not introduce Python as a runtime dependency.
- Do not require the Visual Studio IDE.
- Ensure the chosen implementation can be built and run on Windows and Ubuntu.
- If an existing C++ implementation is unsuitable, implement the ONNX Runtime inference pipeline directly.

The ONNX model may require custom preprocessing and decoding. Do not assume simply loading the model is sufficient.

Benchmark OCR latency and memory usage on actual target hardware before making optimization decisions.

Do not quantize the model until accuracy and performance have been measured.

# 13. Architecture

Use modular architecture.

Suggested initial project structure:

```text
ExamScanner/
├── CMakeLists.txt
├── README.md
├── CMakePresets.json
├── src/
│   ├── app/
│   ├── camera/
│   ├── document/
│   ├── template/
│   ├── imaging/
│   ├── recognition/
│   ├── ocr/
│   ├── scoring/
│   ├── session/
│   ├── export/
│   └── ui/
├── resources/
│   ├── sounds/
│   └── icons/
├── models/
│   └── vietocr/
├── configs/
├── tests/
└── third_party/
```

You may adjust the structure as the project evolves.

Suggested responsibilities:

- `camera`: camera enumeration, capture, lifecycle, reconnect.
- `document`: PDF parsing into pages of text items with exact boxes and reference page renders (Phase A).
- `template`: common + exam-specific template extraction, validation, persistence, and composition into recognition layouts (Phase B).
- `imaging`: page detection, perspective correction, quality validation, template alignment.
- `recognition`: answer-mark recognition and validation.
- `ocr`: student identity and exam-code OCR.
- `scoring`: answer-key comparison and scoring.
- `session`: current student, exam-code/template selection, rescan, and session state management.
- `export`: CSV generation.
- `ui`: Qt Widgets interface.
- `app`: application initialization and orchestration.

Avoid giant classes combining camera capture, image processing, scoring, and UI logic.

# 14. Threading and Performance

The UI must remain responsive during scanning.

Use separate execution paths for:

- Camera capture.
- Image processing and page detection.
- OCR.
- Answer recognition.
- UI updates.

Do not perform heavy image processing or OCR directly on the UI thread.

Use Qt threading mechanisms appropriately, such as:

- `QThread`.
- Worker objects.
- Queued signals and slots.

Avoid unbounded frame queues.

If processing is slower than camera capture, discard outdated frames where appropriate instead of allowing latency to grow indefinitely.

Ensure thread-safe access to shared state.

Do not block the UI while reconnecting the camera or loading OCR models.

# 15. Testing

Testing is a core requirement, not an optional final step.

Implement tests for:

- PDF document parsing (text items with boxes; unsupported formats rejected explicitly).
- Template extraction and validation (marker rules, common-region consistency, provenance).
- Template persistence round-trip and migration from the interim exam-config format.
- Answer-key parsing (CSV) and question-type detection.
- Image-quality gates.
- Alignment refinement with measured error gates on warped fixtures.
- Exam-code identification and template selection (including never-guess proofs).
- Perspective correction.
- Page detection.
- Page identification and duplicate prevention (including near-identical continuation pages).
- Mark recognition.
- Single-choice validation.
- Multiple-choice validation.
- Crossed-out answer handling.
- Unanswered question recognition.
- Uncertain recognition handling.
- Invalid answer handling.
- Scoring.
- Student session lifecycle.
- Student result aggregation.
- Rescan workflow.
- CSV export.

Keep image-recognition tests independent of the live camera.

Create a test-image dataset and document how to add new labeled samples.

Test both Windows and Ubuntu builds.

# 16. Scope Control

Do not add unnecessary features.

Out of scope for the initial version:

- Cloud services.
- Online APIs.
- Generative AI.
- Remote databases.
- Multi-user networking.
- Web interface.
- Advanced dashboards.
- Arbitrary document-layout support.
- Complex analytics.
- Official THPT score formula.
- Automatic resolution of uncertain answers.

Focus on a reliable local scanning workflow.

Do not overengineer the application.

Prefer straightforward C++ and Qt solutions over introducing frameworks without a clear need.

# 17. Development Process

Work incrementally, but do not stop after writing a plan.

**Current roadmap (2026-12-29):** the phased plan below describes the
original generic process; the **active milestone plan is the T-series
(T1–T9) in `docs/TEMPLATE-ARCHITECTURE.md` §7**, which sequences the
template-based pivot riskiest-first with measurable acceptance criteria.
M1–M8 history and the old→new mapping are recorded there as well.

## Phase 1: Feasibility and Technical Design

Before implementing the complete application:

1. Inspect the actual project files and Git state.
2. Inspect the native development environment.
3. Evaluate OCR repositories and their licenses.
4. Verify cross-platform dependency availability.
5. Identify technical risks.
6. Resolve the answer-sheet template strategy, especially when the exam DOCX is unavailable.
7. Propose the architecture and implementation milestones.

Do not spend excessive time writing documentation before validating critical technologies.

## Phase 2: Core Prototypes

Build small, independently testable prototypes for:

- Camera capture.
- Paper detection and perspective correction.
- Template alignment.
- Answer-mark recognition.
- DOCX answer-key parsing.
- OCR inference.

Validate these before integrating them into the main application.

## Phase 3: Application Core

Implement:

- Data models.
- Session management.
- Recognition pipeline.
- Question status classification.
- Scoring.
- Student result aggregation.
- Rescan workflow.
- Export.

## Phase 4: UI Integration

Implement the Vietnamese Qt Widgets interface and connect it to the application core.

## Phase 5: Reliability

Implement:

- Duplicate-page prevention.
- Camera recovery.
- Uncertain recognition handling.
- Calibration.
- Session reset.
- Performance improvements.

## Phase 6: Cross-platform Validation

Build and test on:

- Windows 11.
- Ubuntu 26.04.

Document exact dependencies and build commands.

# 18. Important Engineering Rules

1. Do not silently invent missing requirements.
2. Do not assume different exam codes share the same answer coordinates.
3. Do not assume the answer key contains physical answer-sheet positions.
4. Do not silently accept uncertain OCR or answer recognition.
5. Do not force rescanning because of uncertain answers.
6. Do not prevent student completion when all questions have been processed, even if some are uncertain.
7. Do not confuse unanswered questions with uncertain questions.
8. Do not couple UI code with image-processing algorithms.
9. Do not run heavy work on the UI thread.
10. Do not add unnecessary dependencies.
11. Do not claim a feature works without testing it.
12. Prefer small, testable modules.
13. Explain important architectural decisions and trade-offs.
14. If a requirement is technically ambiguous or impossible with available input, explain why and propose the simplest reliable solution.
15. Keep the application UI entirely in Vietnamese.
16. Inspect existing code before changing it.
17. Preserve working functionality when adding new features.
18. Report test results honestly, including untested platforms.
19. Ask before installing dependencies or making destructive changes.
20. Do not turn every small implementation decision into a question. Make reasonable engineering decisions and explain them.

# 19. First Task

Start with Phase 1.

Inspect the actual Windows development environment and existing project.

Investigate critical dependencies and technical risks, paying particular attention to:

- VietOCR ONNX inference from C++.
- Cross-platform CMake integration.
- DOCX parsing.
- Exam-template generation and alignment.
- Answer-sheet recognition feasibility.
- Handling unanswered and uncertain questions.
- Student result aggregation and rescan workflow.

Then provide:

1. Proposed architecture.
2. Dependency list with installed/missing status.
3. Phased implementation plan.
4. Unresolved questions or requirements.
5. Technical risks and proposed mitigations.
6. Recommended first prototype.

After presenting the findings, do not wait indefinitely for approval on routine decisions. Identify decisions that genuinely require my input, then proceed with independently actionable work.

Once the design is sufficiently clear, implement phase by phase. Do not stop after producing the plan.

The ultimate goal is a working, tested, maintainable offline application, not a collection of documents or an empty project skeleton.
