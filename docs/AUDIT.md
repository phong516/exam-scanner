# Repository Audit — Exam Scanner

## Metadata

| Field | Value |
|---|---|
| Repository | `C:\Users\phong\exam-scanner` |
| Branch | `fix/ci-qt-multimedia` |
| Commit audited | `bd93c33` (`ci: also install the Qt PDF addon module`) |
| Audit date | 2027-01-01 |
| Scope | Entire repository: C++/Qt sources, tests, build presets/CMake, CI scripts and workflow, markdown documentation, and conformance against `PROJECT_SPEC.md`. |
| Method | Manual source and documentation review. No `reviewer` subagent was used. The existing build tree `out/build/windows-mingw-ci` was inspected with `ctest -N`, and its registered tests were executed: **24/24 passed** (78.93 s). The project was not rebuilt from a clean checkout during this audit. |
| Constraints | Review only; no application, test, CI, or documentation source was modified except the creation of this report. Nothing was committed. |

Severity scale used below:

- **Critical** — data loss, unrecoverable corruption, or remotely exploitable security issue in normal use.
- **High** — crash/abort, major spec feature missing, or a defect likely to affect normal workflows.
- **Medium** — visible correctness, robustness, portability, or security weakness with a workaround or limited reach.
- **Low** — minor correctness/UX/tooling issue, hardening opportunity, or documentation drift.

---

## 1. Executive summary

The codebase is generally well-structured: the layering in `PROJECT_SPEC.md` §13 is respected (`core`/`grading` are dependency-free; `cv::Mat` is confined below the UI; `ui` links only Qt and `core`), the core grading/imaging/recognition logic is deterministic and well covered, CSV export is byte-tested, and no database or cloud dependency exists despite stale documentation. All 24 registered CTest suites pass in the existing `windows-mingw-ci` build.

However, the audit identified **no Critical findings**, **5 High**, **6 Medium**, and **8 Low** findings:

- **High:** a shutdown path that lets Qt destroy a still-running `QThread` (process abort on exit); major spec features still absent: DOCX answer-key/document parsing, multi-page/exam-paper workflow integration, rescan, and the calibration step.
- **Medium:** an identity-validation hole that archives blank/whitespace students; the camera chooser ignoring Cancel and defaulting to the first camera; CSV formula injection; lowercase answer keys rejected by the config loader/session compatibility check; machine-local hardcoded paths in build/test/deploy configuration; and the expanded results table mislabeling its child columns.
- **Low:** several CI/supply-chain hardening gaps, incomplete portable-deploy prerequisite checks, incomplete Vietnamese localization of standard dialog buttons/error details, an unused `Reconnecting` status, a legacy MSVC build path that cannot resolve current dependencies, and broadly stale project documentation.

The passing test suite does **not** cover these findings; the missing regression tests are listed in §5.

---

## 2. Findings

### High

#### H-1 — `ScanController::shutdown()` can leave a running child `QThread` that Qt deletes, aborting the process

- **Location:** `app/scan_controller.cpp:101` (`thread_ = new QThread(this)`), `app/scan_controller.cpp:90-93`, `app/scan_controller.cpp:197-232`; `src/capture/src/camera_source.cpp:281-298` (10 s stall deadline), `src/capture/src/camera_source.cpp:338-342` (`close()` waits on the camera thread); `app/pipeline_worker.cpp:324-350` (`pump` calls blocking `source_->next()`); `app/main.cpp:154-158`.
- **Failure scenario:**
  1. The camera stalls or disconnects while a frame is pending, so the pipeline worker is blocked inside `CameraSource::next()` for up to 10 seconds (the stall deadline). The queued `stop` slot cannot run until `pump()` returns.
  2. The user closes the application. `ScanController::shutdown()` queues `stop`, then waits only 5 seconds (`thread_->wait(5000)`).
  3. The wait times out. The code logs a warning, then clears `worker_` and `thread_` with the comment "leak worker and thread". However, `thread_` was created with `new QThread(this)`, so it is still a child of `ScanController`.
  4. When `main()` returns and `ScanController` is destroyed, `~QObject()` deletes the still-running child `QThread`, triggering Qt's fatal `QThread: Destroyed while thread is still running` abort.
- **Impact:** Unclean process abort on exit; `main()`'s attempt to return a clean exit code never completes. The "leak worker and thread" mitigation does not work because Qt owns the thread through the parent-child relationship. Any hang in camera shutdown also hits this path regardless of the 10-second stall deadline.
- **Recommendation:** Do not parent the `QThread` to `ScanController`, or explicitly detach it (`thread_->setParent(nullptr)`) before returning from the timeout branch (and keep the worker pointer leak intentional until process exit). Better, make camera shutdown non-blocking/cancellable so `stop` can complete promptly; add a regression test using a slow/blocking fake image source and a short wait override. Never destroy a running `QThread`.

#### H-2 — DOCX answer-key parsing, optional exam-document parsing, and template derivation are not implemented

- **Location:** `app/exam_config.hpp:28-32` documents the JSON schema as an "INTERIM FORMAT"; `app/exam_config.cpp` is the only config parser; no document-parsing module or DOCX parser exists anywhere in `src/` or `app/`; no corresponding tests exist in `tests/`.
- **Spec:** §3.1 (answer key provided as a Word `.docx`; parse exam code, question numbers, correct answers), §3.2 (optional exam `.docx` for template derivation), §3.3 (parse DOCX without Microsoft Office, separate document-parsing module), §15 (tests for DOCX answer-key parsing), Phase 2/Phase 3 deliverables.
- **Failure scenario:** A teacher supplies the actual `.docx` answer key required by the specification. The application can only open `*.json` (`src/ui/src/MainWindow.cpp:627-634`), and there is no DOCX reader, ZIP/XML parser, or document module. The teacher cannot load the specified input without manually authoring a full JSON layout (including every bubble coordinate).
- **Impact:** A core input requirement is unmet; the app can only operate on hand-authored demo/interim JSON configurations rather than the specified document workflow. Question-type detection and answer-key validation do exist in `core`, but they are disconnected from the specified DOCX input.
- **Recommendation:** Add a dedicated document-parsing module (ZIP + `QXmlStreamReader`, isolated from scanning/recognition per §3.3), parse the `.docx` answer key into `core::AnswerKey`, define template derivation or an explicit user-confirmed layout mechanism per §3.2, and add the §15 DOCX tests (valid key, multi-answer, malformed DOCX, missing fields, non-Office reader).

#### H-3 — Multi-page student workflow and exam-paper mode are not integrated into the application

- **Location:** `src/session/src/scan_session.cpp:277-322` (`completePage` finalizes a student from a single page immediately); `app/pipeline_worker.cpp:389-434`; `docs/EXAM-PAPER-SCANNING.md:87-96` (E5–E8 pending); `app/` only calls bubble-sheet `ScanSession::processFrame`/`confirmIdentity`; M8 functions `detectCircledAnswers`, `reconstructExamLayout`, `PageTextReader`, `TextLineDetector` have no callers in `app/` or `src/session` (only implementations and tests).
- **Spec:** §4 workflow steps 10–11 ("Collect results for the current student"; "Finalize the student when all expected questions/pages have been processed"), §4.3 completion feedback, §4.2 identity workflow for page 1 of an exam; M8 user-confirmed direction in `docs/EXAM-PAPER-SCANNING.md` (E5 identity, E6 answer-key import, E7 multi-page sessions, E8 UI integration).
- **Failure scenario:** A real 3-page exam paper with circled answers is presented. The current app pipeline is still the M1–M7 single-page bubble-sheet flow: it does not run full-page OCR/layout reconstruction/circled-answer detection, does not collect pages 1–3 into one student, and does not surface layout-failed pages for operator review. Similarly, a multi-page bubble exam completes a student after page 1.
- **Impact:** The main product workflow described in the specification/confirmed M8 direction is only partially implemented at the library/test level (E1–E4 synthetic) and cannot be used by an operator. This is a major spec and product gap, not a small missing edge case.
- **Recommendation:** Wire the M8 recognition pieces into a session/state model that tracks per-student expected pages, collects pages safely, surfaces uncertain/layout-failed pages without forcing rescan, and exposes exam-paper vs bubble modes in the app/UI. Complete E5–E8 and add integration tests (3-page completion, continuation pages, missing/duplicate page, layout-failure review).

#### H-4 — Rescan selected student workflow is not implemented

- **Location:** No rescan code exists in `src/`, `app/`, or `src/ui/` (searched for rescan/`Quét lại`); `src/session/src/scan_session.cpp` has no rescan state or transactional replacement; `src/ui/src/MainWindow.cpp` menus/context menu (`:130-174`, `:592-625`) have no `Quét lại bài` action; no rescan tests in `tests/`.
- **Spec:** §8 (select a completed student and choose `Quét lại bài`), §8.1 (dedicated rescan mode, re-scan pages, validate exam code/student identity, complete or cancel, replace only after validation, recompute score), §8.2 (transactional behavior, preserve original results on failure/cancel, same list position, expand updated row), §15 (tests for successful rescan, cancellation, failed rescan, identity mismatch, incomplete rescan).
- **Failure scenario:** A teacher needs to rescan a student whose sheet was misread or had uncertain answers. There is no menu/action, no rescan session mode, no validation/transactional replacement, and no UI banner `Đang quét lại bài của: ...`.
- **Impact:** A required user-facing feature and its automated test matrix are entirely absent.
- **Recommendation:** Implement rescan as a separate transactional session workflow (copy/replace only after complete validation), add the action to the results context menu/UI with Vietnamese labels, and add the five required failure/success tests.

#### H-5 — Calibration step (§11) is not implemented, and layout calibration marks are never used for alignment

- **Location:** `src/imaging/include/exam_scanner/imaging/image_quality.hpp:7,30` and `src/imaging/src/image_quality.cpp` implement quality metrics that are used only by `tests/imaging/test_quality.cpp` (no callers in `app/` or `src/`); `src/imaging/include/exam_scanner/imaging/sheet_layout.hpp:56-64,92-93` defines four corner calibration marks and validates them (`src/imaging/src/sheet_layout.cpp:215-232`), but no code loads/detects them outside parsing/validation (only references are `app/exam_config.cpp:247-262`); `src/imaging/src/sheet_preprocessor.cpp` warps only from the detected paper contour and expected aspect ratio; `app/` has no calibration step/state before scanning; scanning is not blocked when quality is poor.
- **Spec:** §11 (provide a calibration/check step before scanning starts; validate camera availability, resolution, sharpness, lighting, paper boundary detection, perspective correction, template alignment; explain failure in Vietnamese and prevent scanning from starting); §4 workflow step 6 / §3.3 (template alignment).
- **Failure scenario:** A camera is out of focus, poorly lit, misaligned, or the camera is not ready. The app starts scanning immediately with no preflight check; `assessImageQuality()` exists but is never called. Because calibration marks are validated but never located, template alignment is only to the outer paper boundary; a shift between printed template and paper edges is not corrected and can mis-map bubble positions.
- **Impact:** Poor framing/lighting/sharpness causes silent recognition failures or wrong marks instead of a clear Vietnamese calibration failure. Template alignment is weaker than the layout model and spec imply.
- **Recommendation:** Add a calibration preflight state/UI that uses `assessImageQuality()` plus paper detection/perspective checks and blocks scanning with Vietnamese guidance on failure; either implement calibration-mark detection and alignment to `SheetLayout::calibrationMarks` or explicitly document/remove the unused marks and define an equivalent alignment contract. Add tests for pass/fail calibration and alignment.

---

### Medium

#### M-1 — Blank or whitespace-only identity can be archived as an unidentified student

- **Location:** `src/session/src/scan_session.cpp:118-155` (manual `processFrame(rawFrame, studentName, className)` passes identity straight to `completePage` at `:153-154`); `src/session/src/scan_session.cpp:277-322` (`completePage` → `gradeStudent`); `src/grading/src/grade.cpp:104-106`; `app/pipeline_worker.cpp:389-401`; contrast `src/session/src/scan_session.cpp:243-251` (`confirmIdentity` checks only `empty()`, not trimmed whitespace); `src/ui/src/MainWindow.cpp:493-494` comment claims "the session rejects it too".
- **Failure scenario:**
  1. The app runs without OCR models (manual identity mode, or `ocr_` failed to load). The operator scans a sheet before typing a name/class, or leaves one field blank.
  2. `PipelineWorker` calls `session_->processFrame(frame.image, "", "")` (or partial strings); `ScanSession` completes the page and grades it with empty identity.
  3. The student is added to results with blank name/class and exported as an anonymous row.
  4. Separately, API callers can pass `{"   ", "   "}` to `confirmIdentity()`; it only checks `.empty()`, so whitespace-only identity is accepted and archived.
- **Impact:** Corrupted/ambiguous student records in the results table and CSV, contrary to the intended "never archive an unidentified student" invariant and spec §4.2/§6. The OCR-confirmation path rejects empty strings, but the manual and API paths do not enforce the same rule.
- **Recommendation:** Centralize identity validation (trim first, reject empty name/class) in `ScanSession` for both manual `processFrame` and `confirmIdentity`; in manual mode, do not archive the page and return an explicit identity/failure outcome instead, and make the UI require fields before scanning. Add tests for empty and whitespace-only identities in both modes.

#### M-2 — Camera chooser ignores Cancel, defaults to the first camera, and persists the accidental selection

- **Location:** `src/ui/src/MainWindow.cpp:535-561` (`dialog.exec()` return value discarded at `:555`; `combo->currentIndex()` emitted unconditionally at `:557-560`); `app/scan_controller.cpp:234-244` persists `settings_->setCameraDeviceId(deviceId)` on every `cameraSelectRequested`; `src/ui/src/MainWindow.cpp:441-445` stores only lists, with no current device to preselect.
- **Failure scenario:** With two cameras attached, the operator opens `Camera → Chọn camera` and clicks Cancel (or closes the dialog with X). The dialog's `exec()` result is ignored, so the currently highlighted index (initially 0) is emitted. `ScanController` saves that device id and reopens that camera. Even clicking OK without changing the combo switches to the first camera because the current camera is never preselected.
- **Impact:** Cancel does not cancel; the active camera can change mid-session, and the remembered camera preference is overwritten. With multiple cameras this is an operator-visible regression from the fixed-camera station workflow (spec §4/§9).
- **Recommendation:** Check `if (dialog.exec() != QDialog::Accepted) return;`; pass the current/remembered device id into `setCameraDevices`/`chooseCamera` and preselect its combo row before showing the dialog. Add a UI/presenter test or testable helper for cancel and preselection behavior.

#### M-3 — CSV export is vulnerable to spreadsheet formula injection

- **Location:** `src/export/src/csv_export.cpp:30-46` (`csvCell` only quotes commas/quotes/line breaks; no leading-character neutralization), `src/export/src/csv_export.cpp:129-141` (exports `student.name`, `student.className`, `student.examCode` verbatim). The detail export (`:156-165`) only writes controlled numeric/option/status values, so it is not affected.
- **Failure scenario:** A student name/class read by OCR (or provided by configuration/manual entry) begins with `=`, `+`, `-`, or `@`, for example `=HYPERLINK(...)` or `+1+1`. Opening the exported CSV in Excel/LibreOffice evaluates the cell as a formula instead of displaying text. UTF-8 BOM does not prevent this; RFC 4180 quoting does not prevent it either when the cell starts with those characters.
- **Impact:** Formula execution/clickable malicious links or data corruption when the teacher opens exports in a spreadsheet, triggered by untrusted handwritten/OCR text. Spec §7.4 requires Excel-compatible CSV export, so this is directly in the export workflow.
- **Recommendation:** Neutralize cells beginning with `=`, `+`, `-`, `@` (and tab/CR/leading space variants per spreadsheet rules), e.g. prefix with a single quote `'` or a space and document the chosen convention; keep the neutralized value consistent with RFC 4180 escaping. Add regression tests for each leading character in name/class/examCode and for a safe existing Vietnamese cell.

#### M-4 — Lowercase answer letters accepted by `core` are rejected by the config loader and session compatibility check

- **Location:** `app/exam_config.cpp:187-193` splits answers into characters without uppercasing; `app/exam_config.cpp:337-345` computes `answer[0] - 'A'` and rejects lowercase (`'a' - 'A' = 32 >= options`); `src/session/src/scan_session.cpp:53-58` has the same raw-first-character range check; `src/core/src/answer_key.cpp:38-45,120-149` explicitly supports trimming, uppercasing and normalizing lowercase answers.
- **Failure scenario:** A user authors an interim JSON config with `"answers": { "1": "a" }` (or `"1": "a, c"`). `core::validateAnswerKey()` accepts it because it normalizes to `A`/`C`, but `loadExamConfig()` then fails at the compatibility loop with "correct answer of question 1 is outside the question's options". If the loader were bypassed, `ScanSession`'s `validateCompatibility()` would reject the same key at construction.
- **Impact:** Valid answer keys are rejected with a misleading range error; behavior differs between the core answer-key contract and the app/session validation. This will also affect any future DOCX/CSV parser that passes lowercase input unless it pre-normalizes.
- **Recommendation:** Normalize answer letters once (use `core::buildQuestionKeys()` or an explicit uppercase-trim helper) before compatibility range checks in both `app/exam_config.cpp` and `src/session/src/scan_session.cpp`, and store the normalized answers in `ExamConfig::key`. Add tests for lowercase single- and multi-answer configs.

#### M-5 — Machine-local hardcoded paths remain in build, test, and deploy configuration

- **Location:** `CMakePresets.json:19-22` (`windows-mingw` preset hardcodes `C:/Users/phong/exam-scanner-deps/...`); `tests/CMakeLists.txt:381-383,409-411,434-436` hardcode `PATH=path_list_prepend:C:/Qt/6.8.3/mingw_64/bin` for three Qt-linked tests; `scripts/deploy-portable.ps1:20` defaults to `C:\Users\phong\exam-scanner-deps\vietocr-onnx`.
- **Failure scenario:** On another Windows machine (different Qt install or dependency location) or on Linux, `cmake --preset windows-mingw` points at a nonexistent dependency directory; the three Qt tests cannot find Qt6 DLLs even if Qt was installed elsewhere or the build toolchain's PATH is correct; `scripts/deploy-portable.ps1` fails unless the model-directory parameter is overridden. The hardcoded `C:/...` PATH entry does not resolve on Linux.
- **Impact:** Violates `PROJECT_SPEC.md` §2 ("Avoid hardcoded Windows paths") and makes the documented verified preset and test suite non-portable outside this workstation; increases setup friction and can make tests fail for environment reasons rather than code defects.
- **Recommendation:** Replace machine-local paths with cache variables/preset environment variables or derive Qt's bin directory from imported `Qt6::Core`/Qt prefix; derive deploy model defaults from a configurable root; keep `windows-mingw` and `windows-mingw-ci` consistent so no test hardcodes a Qt path. Add a CI/Linux configure check.

#### M-6 — Expanded student answer rows are placed under the wrong column headers

- **Location:** `src/ui/src/MainWindow.cpp:220-223` sets the tree headers to `Học sinh, Lớp, Mã đề, Kết quả, Không xác định`; `src/ui/src/MainWindow.cpp:351-396` writes child rows as `Câu N` into column 0, selected answer into column 1, correct answer into column 2, and status/result into column 3 (column 4 unused); `PROJECT_SPEC.md` §7.2 requires an answer table with `Câu`, `Bài làm`, `Đáp án`, `Kết quả` columns and Vietnamese status values.
- **Failure scenario:** The teacher expands a student. The child row displays `Câu 1` under `Học sinh`, selected answer `A` under `Lớp`, correct answer `A` under `Mã đề`, and `Đúng/Sai/...` under `Kết quả`, with the uncertain column blank. There are no child headers for `Câu/Bài làm/Đáp án/Kết quả`.
- **Impact:** The results table mislabels the answer data; teachers can misread selected vs correct answers and class/header relationships, especially on a large result list. This is a user-facing spec §7.2 deviation.
- **Recommendation:** Use a dedicated answer table/child view with its own headers (`Câu`, `Bài làm`, `Đáp án`, `Kết quả`), or add a per-student detail widget/columns that clearly label the child row values; keep student summary columns as specified. Add a manual/UI test for the expanded layout.

---

### Low

#### L-1 — Empty-identity confirmation from `PipelineWorker` leaves the page pending with no re-prompt

- **Location:** `app/pipeline_worker.cpp:121-139`; `src/session/src/scan_session.cpp:243-251` returns `Kind::IdentityNeeded` for empty identity; the worker only emits `statusReady(IdentityNeeded)` and never re-emits `identityNeeded(pageId, ...)`. The dialog has already closed (`MainWindow.cpp:507-514`). UI validation (`MainWindow.cpp:495-501`) normally prevents empty submission, so this is reachable mainly via API/edge cases.
- **Failure scenario:** A caller invokes `confirmIdentity` with an empty name/class (e.g., future/alternate UI, automation, race, or whitespace-only API input). The session keeps the page pending, the worker emits only an informational status, and the operator sees "Cần xác nhận thông tin học sinh" with no dialog; the page remains pending until another sheet replaces it.
- **Impact:** Recovery requires presenting a different sheet or restarting; a page can be stranded without an obvious path to finish.
- **Recommendation:** When `confirmIdentity` returns `IdentityNeeded`, re-emit `identityNeeded` for the same pending page (with the current guess/confidence) so the dialog can reopen, or keep the dialog open/validate in the worker; add a worker-level test.

#### L-2 — UI is not fully Vietnamese: default dialog buttons and appended English diagnostics

- **Location:** `src/ui/src/MainWindow.cpp:550-552` (`QDialogButtonBox` in camera chooser has no Vietnamese button text), `src/ui/src/MainWindow.cpp:565-568` (`QMessageBox::question` uses default Yes/No), other `QMessageBox` calls (`src/ui/src/MainWindow.cpp:538,580`, `app/scan_controller.cpp:180,311,327,345,384`, `app/main.cpp:142`); `app/main.cpp` never installs a `QTranslator`; `app/scan_controller.cpp:173-180,343-348,382-389` and `app/main.cpp:141-145` append English loader/OCR diagnostics to Vietnamese dialogs; `src/ui/src/MainWindow.cpp:67` and `app/main.cpp:142-151` use `QStringLiteral` rather than `tr()`.
- **Failure scenario:** With English Qt defaults, the camera dialog shows `OK`/`Cancel`, confirmation dialogs show `Yes`/`No`, and message boxes show `OK`; config/OCR error dialogs show English diagnostic fragments after the Vietnamese sentence. `PROJECT_SPEC.md` §1 and §18 item 15 require the entire UI and all user-facing messages in Vietnamese.
- **Impact:** Direct but limited localization/spec-conformance issue; core workflow remains usable.
- **Recommendation:** Set Vietnamese text on all standard dialog buttons (or install Qt's Vietnamese translations), map error codes to Vietnamese messages and keep English diagnostics in logs/tooltips, and wrap user-facing literals in `tr()` for consistency. Add a UI text audit/manual checklist item.

#### L-3 — `Reconnecting` camera state is defined but never emitted

- **Location:** `src/ui/include/exam_scanner/ui/MainWindow.hpp:29-37`; `src/ui/src/MainWindow.cpp:273-277`; `app/pipeline_worker.cpp:295-303` (`reopenCamera` emits `OpeningCamera`, never `Reconnecting`); `app/scan_controller.cpp:272-278`.
- **Failure scenario:** After `Kết nối lại camera` is chosen, the UI shows the generic `Đang mở camera…` status rather than `Đang kết nối lại camera…`, even though `ScanStatus::Reconnecting` and its Vietnamese label exist.
- **Impact:** Low; operator sees a less specific status, and the spec §9 distinction between opening and reconnecting is not actually surfaced. No functional break.
- **Recommendation:** Emit `Reconnecting` from `reopenCamera()`/controller when retrying a previously failed camera, then transition to `OpeningCamera`/`Running`/`CameraError`; or remove the unused enumerator/status if intentionally collapsed.

#### L-4 — Portable deploy checks only one of the required VietOCR model files

- **Location:** `scripts/deploy-portable.ps1:33-41` checks only `vietocr_encoder.onnx`; `scripts/deploy-portable.ps1:65-67` copies the whole `VietocrDir`; `app/pipeline_worker.cpp:99-105` reports OCR unavailable at runtime if model open fails.
- **Failure scenario:** `VietocrDir` contains the encoder but is missing `vietocr_decoder.onnx`, `vietocr.json`, or (for future exam-paper mode) `det.onnx`. The deploy script reports success, but OCR fails on the target machine with a runtime warning and manual-identity fallback instead of failing the build/deploy.
- **Impact:** A broken portable bundle can be published/zipped without the OCR model completeness problem being caught until runtime.
- **Recommendation:** Require and verify all runtime model files (and hashes/versions where available) before building the bundle, including `vietocr_decoder.onnx` and `vietocr.json`; optionally copy only needed files and fail fast with a clear message.

#### L-5 — GitHub Actions are referenced by mutable major tags rather than commit SHAs

- **Location:** `.github/workflows/ci.yml:50` (`actions/checkout@v4`), `:60` (`jurplel/install-qt-action@v4`), `:72` (`actions/cache@v4`), `:112` (`actions/upload-artifact@v4`), `:131` (`actions/download-artifact@v4`); release job holds `contents: write` at `:126-127`.
- **Failure scenario:** A compromised or retagged action major version could alter build/package behavior or exfiltrate the privileged release token. The workflow is otherwise least-privilege and checks out with `persist-credentials: false`, but the actions themselves are not immutably pinned.
- **Impact:** Supply-chain hardening gap; docs call out hash-pinned downloaded dependencies, which can give a false sense that all CI inputs are pinned.
- **Recommendation:** Pin each action to a full commit SHA with a tag comment and update via Dependabot/Renovate; especially protect the privileged release job.

#### L-6 — Release fallback masks `gh release create` failures

- **Location:** `.github/workflows/ci.yml:140-145` (`gh release create ... || gh release upload ... --clobber`).
- **Failure scenario:** The `create` command fails for a reason other than "release already exists" (permissions, invalid tag, API/network error). The shell immediately runs `upload --clobber`; the release still does not exist, so the upload fails with a secondary error and the original root cause is obscured in logs.
- **Impact:** Harder to diagnose failed releases because the real `gh release create` error is not the final failure.
- **Recommendation:** Check whether the release exists explicitly (or inspect `gh release view`), then create or upload in separate checked steps with explicit error propagation; do not rely on `||` for control flow.

#### L-7 — CI dependency cache recovery/verification gaps

- **Location:** `scripts/ci/setup-windows-ci-deps.ps1:177-185` (hashed model mismatch throws instead of re-downloading, unlike ORT at `:127-171`), `:141-142` (restored `bin/onnxruntime.dll` only existence-checked, not hash-checked), `:193-207` (OpenCV restore checks only `OpenCVConfig.cmake` and three `.a` file names, not hashes), `:209-210` (structurally present OpenCV is trusted even if contents are corrupted).
- **Failure scenario:** A partially corrupted/truncated GitHub Actions cache entry causes every subsequent run to fail on the model `Assert-Sha256` instead of self-healing by re-downloading, or causes a corrupted OpenCV/DLL to be used unnoticed. ORT files are re-downloaded on hash mismatch, but VietOCR model files are not.
- **Impact:** Sticky CI failures requiring manual cache invalidation; reduced integrity of restored dependency caches.
- **Recommendation:** On hash mismatch, delete the bad artifact and re-download/re-extract it (matching the ORT treatment); verify `bin/onnxruntime.dll` hash too; record/verify OpenCV artifact hashes or at least a marker plus build manifest hash.

#### L-8 — Legacy MSVC build script/preset cannot resolve current required dependencies

- **Location:** `CMakePresets.json:48-64` (`windows-msvc` sets only the vcpkg toolchain path; no `vcpkg.json` exists in the repository), `scripts/build-windows.ps1:5-16,55,85-98` (advertises an MSVC/vcpkg build); root `CMakeLists.txt:33-41` unconditionally adds modules that call `find_package(Qt6 REQUIRED ...)`, `find_package(OpenCV REQUIRED ...)`, `find_package(ONNXRuntime REQUIRED)`; `README.md:46-47` admits `windows-msvc` is unverified.
- **Failure scenario:** A user follows `scripts/build-windows.ps1` or the `windows-msvc` preset on a machine with vcpkg installed but without a manifest/classic-installed Qt/OpenCV/ONNX Runtime; CMake fails on the first missing package. The script still reports requirements as if the path should work.
- **Impact:** Misleading stale build entry point; users may waste time on an unmaintained path instead of the verified MinGW presets.
- **Recommendation:** Either provide a `vcpkg.json`/triplet and actually verify the MSVC preset, or clearly mark the script legacy/unsupported and remove it from current build docs; keep `README.md` aligned with verified presets.

---

## 3. Spec conformance matrix

Status legend: **Met** = implemented and covered by code/tests; **Partial** = implemented with gaps or unverified in real conditions; **Missing** = required behavior not present; **Unverified** = implementation may exist but was not verified on the specified target.

| Spec requirement | Status | Evidence / notes |
|---|---|---|
| §1 Offline, local-only; no cloud/online APIs | **Met** | No network code in app; dependencies acquired only at build/CI time. |
| §1 No databases (see §2/§16; earlier SQLite plan withdrawn) | **Met in code** | No SQLite/database code; INI preferences only (`app/app_settings.cpp`); CSV is the only export path. `docs/ARCHITECTURE.md` and `docs/DEPENDENCIES.md` still mention SQLite/SQL despite the withdrawal (see §4). |
| §1 Windows 11 primary target | **Partial / verified for MinGW build** | Existing `windows-mingw-ci` build passes 24/24 tests; CI runs `windows-latest`; real camera/hardware pass not run during audit (manual checklist only). |
| §1/§2 Ubuntu 26.04 supported, no hardcoded Windows paths, cross-platform validation | **Unverified / Partial** | Linux presets exist (`CMakePresets.json:66-92`) but Linux build/tests have never been verified; CI is Windows-only (`ci.yml:35-37`). Hardcoded machine-local paths remain in `CMakePresets.json`, `tests/CMakeLists.txt`, and `deploy-portable.ps1` (M-5). |
| §1/§2 C++17, Qt 6 Widgets, CMake, OpenCV, ONNX Runtime, no VS IDE requirement | **Met** | Root CMake + CMakePresets + module CMakeLists; verified MinGW toolchain; no VS-specific build requirement in verified path. |
| §1 Entire UI and user-facing messages Vietnamese | **Partial** | Main labels/menus/results/export headers are Vietnamese; default Qt dialog buttons and appended English diagnostics violate literal reading (L-2). Some literals not wrapped in `tr()` (`main.cpp:142-151`, `MainWindow.cpp:67`). |
| §3.1 Answer key from `.docx` (exam code, questions, answers), question type auto-detected | **Missing input format; Partial internal model** | `core` answer-key validation/question-type detection exists (`answer_key.cpp:120-158`, tests); DOCX parsing absent; only interim JSON loader (`app/exam_config.hpp:30-32`). |
| §3.2 Optional exam `.docx` template derivation / per-exam-code layout | **Missing DOCX derivation; Partial layout mechanism** | Explicit user-authored JSON layouts exist per exam code (`configs/demo-12q-101.json`) and layout validation enforces per-code coordinates; no `.docx` exam parsing/rendering/template generation. |
| §3.3 DOCX parsing without Office, separate module | **Missing** | No document-parsing module or DOCX/ZIP/XML code/tests. |
| §4 Camera selection, live preview, paper detect, perspective correction, tracking, duplicate prevention | **Met for bubble-sheet flow; Partial for exam-paper flow** | `MainWindow` choose/preview, `SheetPreprocessor`, `PageTracker`, `CameraSource`; M2 shows live preview. `chooseCamera` cancel bug is M-2. M8 exam-paper recognition is not integrated (H-3). |
| §4.1 Page detection, perspective correction, alignment, page identification, duplicate prevention (no time-delay-only) | **Met for bubble sheets; Partial alignment** | `SheetPreprocessor`, `PageTracker` with similarity tests (16 cases); alignment uses outer paper quad, not calibration marks (H-5). |
| §4.2 Student identity: handwritten name/class OCR, OCR only on new student, uncertain identity requires manual confirmation, exam code strategy | **Partial** | VietOCR cropped-box OCR in `ScanSession::readIdentity`; OCR runs only for new pages; confirmation dialog exists; threshold 0.75 provisional and real handwriting unverified; exam code is never OCR'd (config only, `scan_session.cpp:337` skips `examCode` box); empty-identity gaps (M-1). |
| §4.3 Red/green paper border, completion sound(s), finalize student, uncertain answers do not block finalization | **Partial** | Border logic in `PreviewWidget`/`PipelineWorker` (`pageAccepted` checks StudentCompleted + no uncertain/invalid); red/green behavior matches rules; `CompletionSounds` plays two sounds on student completion only (no separate one-sound-per-successful-page path/multi-page); single-page finalization works; uncertain answers do not block. |
| §4 workflow steps 10–11: collect results for current student, finalize after all expected pages | **Missing for multi-page; works only for single-page bubble sheets** | `ScanSession` completes on first page; M8 E5–E7 pending (H-3). |
| §5 Answer recognition: geometric/OpenCV, no AI/ML for marks; states Empty/Circled/Filled/Crossed/Uncertain; crossed overrides | **Met (synthetic/rendered); Partial real-photo validation** | `GeometryBubbleRecognizer`, `MarkState` classifier, cross/uncertain tests; M8 circle detector uses color geometry, not ML. Real photographed papers not calibrated (E4 pending). |
| §5.1/§5.2 Single-choice/multiple-choice rules, uncertain marks, circle+fill handling | **Met** | `classify.cpp`, tests in `tests/grading/test_classify.cpp` cover all listed combinations. |
| §5.3/§5.4 Question statuses; uncertain preserved, no mandatory rescan, uncertain count displayed, teacher can identify uncertain questions | **Met** | `QuestionStatus`, `isProvisional()`, results count colored red and detail status; no automatic rescan; per-question row highlight for Uncertain/Invalid. |
| §5.5 Recognition tests independent of camera/UI; result confidence/quality info; manually labeled dataset with difficult cases; do not claim reliability from few examples | **Partial** | Camera-free tests and synthetic renderer exist; OCR printed fixtures exist; no manually labeled real-handwriting/real-photo dataset; E4 real calibration/docs explicitly pending. `RecognizedQuestion` carries only question number and per-option `MarkState`; no recognition-confidence/quality information is carried. |
| §6/§6.1 Scoring rules and provisional indication | **Met** | `grade.cpp`, `result.cpp`, `isProvisional()`, tests; `totalQuestions` includes all statuses; uncertain never counted correct; results/CSV show counts. `StudentResult` computed counts match suggestions. |
| §7.1 Camera area: live preview, detected boundary, status, current student info, scanning progress; no detailed answer table in camera area | **Met** | `MainWindow.cpp:176-234,236-329`; status/student fields/exam code/scan counter; no answer table in camera area. |
| §7.2 Results area: scrollable expandable student rows, counts/uncertain highlight, expanded answer table with Vietnamese labels/statuses | **Partial** | Student rows/expandable/single expansion/new student expanded/scroll work (`MainWindow.cpp:220-234,330-412`); child answer columns are misaligned under student headers (M-6); Vietnamese status words present. |
| §7.3 Menus: Tệp/Camera/Trợ giúp with specified actions; no prominent New Session button | **Met** | `MainWindow.cpp:130-174`; all specified actions present; New Session only in menu. Extra `Mở cấu hình đề thi…`/`Dừng camera` are reasonable. |
| §7.4 CSV export summary + selected student detail, Vietnamese headers, UTF-8 BOM, Excel compatibility | **Met with caveat** | `csv_export.cpp`, byte-exact tests including BOM/CRLF/quoting/Vietnamese headers/detail; formula injection weakness (M-3). |
| §8/§8.1/§8.2 Rescan selected student, transactional workflow, rescan UI/actions, tests | **Missing** | No implementation or tests (H-4). |
| §9 Camera error handling: states Running/Paused/CameraError/Reconnecting, preserve data, Vietnamese error, reconnect action, revalidate/avoid duplicates | **Partial** | States/actions/data preservation/generation reset exist; `Reconnecting` never emitted (L-3); live camera hardware behavior not verified; camera errors use Vietnamese messages. |
| §10 New Session: Vietnamese confirmation, warning, reset session state, preserve camera/config/key/templates | **Met** | `MainWindow::startNewSession` confirmation; worker creates fresh `ScanSession` (resets tracker/session) and UI clears results/identity; camera/config remain; tests for `ScanSession` reset indirectly via new instance (no dedicated UI test). |
| §11 Calibration/check before scanning, validation items, Vietnamese failure, prevent scanning | **Missing** | `image_quality` exists tested but unused; no UI preflight; calibration marks unused for alignment (H-5). |
| §12 OCR technology: VietOCR ONNX, CPU EP, model loaded once reused, background worker, no Python runtime, Windows/Ubuntu buildability, no premature quantization | **Partial / Unverified cross-platform** | C++ ONNX Runtime pipeline (`vietocr_text_recognizer.cpp`, `onnx_session.cpp`), loaded once in `PipelineWorker::initOcr`, worker thread; no Python; real handwriting accuracy and target-hardware benchmark not measured; Ubuntu unverified. |
| §13 Modular architecture, avoid giant classes, separate UI/algorithms | **Met** | Module split with CMake targets; `ocr`/document split partly adjusted (OCR inside `recognition`), no document module yet (H-2); no giant class found. |
| §14 UI responsiveness, separate capture/processing/OCR/recognition/UI paths, bounded frame queues, thread-safe shared state | **Partial** | `CameraSource` camera worker thread + `ScanController` pipeline worker thread + UI queued signals; latest-frame-only buffer avoids unbounded queue; mutexes around config/identity/OCR; `QThread` shutdown bug (H-1) is the main reliability gap. |
| §15 Testing: DOCX parsing, question types, template loading/validation, perspective, page detection, duplicate prevention, mark recognition, single/multi validation, crossed-out, unanswered, uncertain, invalid, scoring, session lifecycle, aggregation, rescan, CSV, camera-independent images, dataset docs, Windows + Ubuntu | **Partial / Missing pieces** | 24/24 suites pass and cover many items; missing DOCX tests, rescan tests, calibration/workflow tests, real handwritten dataset, Ubuntu tests; UI is manual checklist only; no tests for `ScanController`/`PipelineWorker`/`MainWindow`. |
| §16 Scope control (no cloud/DB/AI marks, no official THPT formula, avoid overengineering) | **Met** | No out-of-scope services/database/score formula; module design straightforward. |
| §18 Engineering rules: no guessing uncertain/OCR, no forced rescan, honest claims | **Met with docs caveats** | Uncertain preserved/never guessed; OCR uncertainty requires confirmation; docs contain stale or overstated claims (see §4), and real-hardware/Ubuntu limitations are mostly stated in HANDOFF/TESTING. |

---

## 4. Documentation drift

The documentation set is substantially out of date relative to commit `bd93c33`. The most consequential drift is that `README.md`, `docs/ARCHITECTURE.md`, `docs/TESTING.md`, `docs/DEPENDENCIES.md`, `HANDOFF.md`, and `docs/OCR-EVALUATION.md` still describe an M1/M3/foundation-stage project, planned features, SQLite/vcpkg architecture, and old test counts, while the code contains M1–M7 plus partial M8. This is also summarized as a cross-cutting accuracy issue (the table below is the authoritative list).

| Document / lines | Stale or incorrect claim | Current reality / impact |
|---|---|---|
| `docs/ARCHITECTURE.md:3-6` | "Status: foundation stage"; only implemented parts exist | Project has core/grading/imaging/recognition/capture/session/export/ui/app implemented through M7 plus M8 E1–E4 synthetic. Misleads contributors about maturity. |
| `docs/ARCHITECTURE.md:50-59,252` | Diagram includes `storage` → `(SQLite, Qt SQL)` / `Qt SQL drivers`; data flow ends with `storage.save(result)` | §4.7 of the same doc states **no database** and code has no storage/SQLite module; preferences are `app/app_settings.cpp`. Contradicts the requirements contract (§2/§16) and implementation. |
| `docs/ARCHITECTURE.md:72-82` | Module status: `app/ui partially`, `storage planned`, `export planned` | `export` implemented and tested; app/UI integrated workflow; no `storage` module (INI prefs in `app`). |
| `docs/ARCHITECTURE.md:95-116,134-153,179-196` | Planned sketches: `QuestionType { SingleChoice, MultiChoice, Numeric }`/points, `LayoutDetector`, `IAnswerRecognizer`, OCR "planned M6"; `recognition` claimed OCR planned | Actual types are `QuestionType { SingleChoice, MultipleChoice }`; no `LayoutDetector`/`IAnswerRecognizer` classes; `GeometryBubbleRecognizer`/`ExamCircleDetector`/OCR exist; sketches mislead API readers. |
| `docs/ARCHITECTURE.md:127-132` | Grading doc claims "partial credit for multi-choice, per-question points, GradeSummary" | Actual `grade.cpp` implements exact-set full credit per question, no points, no `GradeSummary`; spec §6.1 rules match another interpretation. |
| `docs/ARCHITECTURE.md:198-218` | `storage` planned M7; no-database note only in §4.7; export "planned" | `storage` is not a module; `export` is implemented; section headings/status tags stale. |
| `docs/ARCHITECTURE.md:226-243` | `ScanSession` signature lists only manual `processFrame` and lists outcome kinds excluding `IdentityNeeded`/`NoPendingPage`; says identity caller-supplied until M6 | Actual header has OCR `processFrame(const cv::Mat&)`, `setIdentityRecognizer`, `confirmIdentity`, `dropPendingPage`, `IdentityNeeded`, `NoPendingPage` (`scan_session.cpp:118-275`). |
| `docs/ARCHITECTURE.md:260` | "Threading model (planned)" and describes future queue; §6 elsewhere | Threading is implemented (`ScanController`, `PipelineWorker`, `CameraSource` Qt Multimedia worker); "planned" mislabels existing architecture. |
| `docs/ARCHITECTURE.md:31-32,38,294-299` | Build goal "vcpkg + CMake presets"; non-goal "real-time video analysis (still-frame capture only)"; third-party deps via vcpkg/`windows-msvc`; presets list only `windows-msvc`, `linux-*` | Verified build uses MinGW + Qt 6.8.3 + static OpenCV + ONNX Runtime without vcpkg (`CMakePresets.json:6-46`); live camera preview/streaming is implemented; `windows-mingw`/`windows-mingw-ci` presets omitted; no `vcpkg.json`. |
| `README.md:8-13` | "Status: M3 complete", only core/grading/UI, "64 tests", M4 next | M1–M7 complete and M8 E1–E4 synthetic; 24 CTest suites, not 64 tests/2 suites. Misleading project status. |
| `README.md:25-30` | "Current runtime dependencies: Qt 6 Widgets only"; OpenCV needed from M4; ONNX needed at M6 | App also requires Qt Multimedia (capture/camera), OpenCV core/imgproc/imgcodecs at runtime/build, ONNX Runtime, and model files; `app/CMakeLists.txt:67-79` links all. |
| `README.md:57-71,88-95` | Repository layout shows only `app`, `cmake`, `docs`, `scripts/build-windows.ps1`, `src/core`, `src/ui`; verification says "2/2 CTest suites passing" | Missing `src/{grading,imaging,recognition,capture,session,export}`, `scripts/ci`, `configs`, `samples`, fixtures, multi-module layout; verification status is obsolete (24 suites now). |
| `docs/TESTING.md:3-5` | "Status: foundation stage ... exercised by two tests; module-specific suites arrive with their milestones" | Full 24-suite table follows in the same file; stale status contradicts it. |
| `docs/TESTING.md:50` | Grading level claims "partial credit, points arithmetic, tie-breaks in summary" | Tests/code have no partial credit/points/summary; actual spec §6.1 scoring is exact-match per question. |
| `docs/TESTING.md:54` | `storage` row describes schema round-trip/migrations | No storage module or DB (spec forbids databases); preferences are INI `QSettings` in `app` (`app_settings.cpp`); this row describes a nonexistent component. |
| `docs/DEPENDENCIES.md:3,13-14,23,27-47,55` | Dated M1; lists vcpkg, SQLite, "Nothing consumed yet", planned `vcpkg.json`, ONNX decision deferred to M6 | Qt/OpenCV/ONNX Runtime are consumed and pinned; no SQLite (forbidden); no `vcpkg.json`; verified workflow is MinGW presets, not vcpkg; stale dependency guidance. |
| `docs/DEPENDENCIES.md:57-98` | Sandbox environment status (Debian 13 container), missing compiler/cmake, "nothing built with a native Windows toolchain yet", future M1 conclusion | Historical M1 scratchpad, not current Windows status; contradicts `HANDOFF.md`/`README.md` verified builds and current CI. |
| `HANDOFF.md:3-4` | Snapshot at HEAD `40aedf3` | Current branch `fix/ci-qt-multimedia` HEAD is `bd93c33`; handoff snapshot is stale. |
| `HANDOFF.md:53-54` | Answer-key v1 plan is CSV + typed dialog (with DOCX later), while `PROJECT_SPEC.md` §3.1 makes DOCX the answer-key input | Current implementation only has interim JSON config (`exam_config.cpp`); E6 (CSV import/typed dialog) is explicitly pending at `HANDOFF.md:117-120`, and DOCX parsing remains future work. |
| `HANDOFF.md:65-66,208` | `det.onnx` "currently unused" / "unused until M8" | M8 E1/E2 are implemented and tests use `det.onnx` (`TextLineDetector`, `PageTextReader`, `recognition.detector`, `recognition.page_ocr`); stale within the same handoff document. |
| `HANDOFF.md:187-197` | Branch `feature/project-foundation`; "branch lives only on this machine — push it" | Working branch is `fix/ci-qt-multimedia` (HEAD `bd93c33`); local-only/remote claim not verifiable here and branch name is stale. |
| `docs/OCR-EVALUATION.md:44-61` | "Decision (proposed for milestone M6)" says `det.onnx` likely unnecessary for v1 | Later M8 sections (`:95-143`) integrate and rely on `det.onnx`; the earlier decision block reads as current guidance and is misleading without a superseded note. |
| `scripts/build-windows.ps1:5-16,55,85-98` | Describes MSVC/vcpkg build as the Windows build path (with `-SkipVcpkgCheck` workaround) | Verified path is MinGW presets; `windows-msvc` lacks dependency resolution (`vcpkg.json` absent); README labels it unverified. Script is stale/legacy (L-8). |
| `docs/DEPENDENCIES.md:52-54` vs `src/ui/src/MainWindow.cpp:523-533` | Claims OpenCV/ONNX Runtime attribution "in docs/about" | About dialog shows only app version/Vietnamese description; no third-party notices or license files are included by the app or deploy script. Compliance/attribution claim is inaccurate. |

---

## 5. Test coverage gaps

Existing coverage is strong for pure C++ modules and synthetic recognition (24 suites passed locally; 20 unconditional + 4 model-backed conditional suites). The following concrete gaps were observed:

1. **No tests for app/UI orchestration classes.** `ScanController`, `PipelineWorker`, `MainWindow`, `CompletionSounds`, and `main.cpp` have no automated tests. Consequently H-1 (shutdown timeout/QThread destruction), M-2 (camera dialog cancel/preselection), L-1 (empty confirmation no re-prompt), and L-3 (`Reconnecting` status) are untested. `docs/TESTING.md:17-20` explicitly leaves UI to manual checklists; add at least injectable/fake-source tests for controller/worker lifecycle and a Qt Test/offscreen UI test for the dialog defects.
2. **Identity validation holes.** `tests/session/test_scan_session.cpp` tests only non-empty manual identities; no test passes empty/whitespace identity to manual `processFrame`. `test_session_identity.cpp:297-322` exercises `{"   ", ""}` (name whitespace, class empty), not a whitespace-only pair such as `{"   ", "   "}`, and does not test the `PipelineWorker::confirmIdentity` reroute. Add cases asserting blank/whitespace identity never archives a student and re-prompts/returns the correct outcome.
3. **Lowercase answer keys.** `tests/app/test_exam_config.cpp` and `tests/session/test_scan_session.cpp` lack lowercase-answer cases despite `test_answer_key.cpp` covering core normalization; add lowercase single/multi-answer config and session compatibility tests (M-4).
4. **CSV injection.** `tests/exporter/test_csv.cpp` checks BOM, quoting, CRLF, Unicode, and error paths, but not leading `=`, `+`, `-`, `@` cells (M-3). Add byte-exact tests for neutralization.
5. **Shutdown/camera stall.** `tests/capture/test_camera_source.cpp` explicitly tests only enumeration/open errors without hardware (`:1-4`). There is no fake/blocking `ISheetImageSource` test for `PipelineWorker` stop during a blocked `next()` or `ScanController` timeout cleanup (H-1). Add a deterministic blocking fake source test.
6. **Missing feature test suites required by spec §15:** DOCX answer-key parsing (H-2), rescan workflow success/cancel/failure/identity mismatch/incomplete (H-4), calibration preflight pass/fail and template alignment (H-5), and multi-page student completion (H-3).
7. **Real-data/handwriting validation absent.** All recognition tests use synthetically rendered or printed fixtures; no manually labeled real photo/handwriting dataset with difficult cases (light/thick circles, imperfect shapes, crosses over circles, erasures, multiple marks, dirty/noisy paper) exists (spec §5.5). E4 real calibration is documented as awaiting user photos; this should remain explicit in test reporting.
8. **Cross-platform tests absent.** No Linux build/test job or recorded Linux test run (spec §15/§17 Phase 6); Ubuntu support remains unverified. Also `windows-msvc` path has no tests/verification.
9. **Model-backed suites are conditional.** `session.identity`, `recognition.ocr`, `recognition.detector`, `recognition.page_ocr` register only when `EXAM_SCANNER_VIETOCR_MODELS` is set (`tests/CMakeLists.txt:234-263,467-562`); configurations without models silently run 20 suites. This is intentional, but docs/CI reporting should make the reduced coverage explicit.
10. **UI presentation/localization checks absent.** No test or automated check covers the expanded results columns (M-6) or that all user-facing dialog strings/buttons are Vietnamese (L-2).

---

## 6. Not verified

The following were not executed, reproduced, or were only reviewed statically; no claim of correctness should rely on this audit for them:

- **Linux / Ubuntu 26.04:** no configure, build, test, or runtime execution; Linux presets and `#if defined(_WIN32)` branches were only inspected.
- **MSVC build path (`windows-msvc` / `scripts/build-windows.ps1`):** not run; likely cannot configure current dependencies without a manifest/installed packages (L-8).
- **Clean-checkout configure/build:** the audit ran tests from the existing `out/build/windows-mingw-ci` directory (24/24 passed); it did not re-run CMake configure or compile from scratch, and did not re-verify that the binaries correspond exactly to HEAD (`bd93c33`).
- **GitHub Actions itself:** `.github/workflows/ci.yml` and `scripts/ci/setup-windows-ci-deps.ps1` were reviewed statically; no workflow run, dependency bootstrap, hash verification download, cache restore, artifact upload, or `gh release` execution was performed. Network downloads and third-party hashes were not re-checked.
- **Real camera hardware and live video:** enumeration/open-error tests pass, and camera code was reviewed, but no physical webcam, live frame flow, pause/resume/reconnect, or shutdown-under-stall behavior was executed.
- **Real photographed exam papers / real handwriting:** E1–E4 tests use the rendered fixture and synthetic circles; real-photo calibration, real handwriting OCR accuracy (0.75 threshold is provisional), and target-hardware OCR latency/memory are unverified (spec §5.5/§12).
- **Portable bundle and release pipeline:** `scripts/deploy-portable.ps1` was not run; the produced bundle, windeployqt output, model completeness, and release asset were not exercised.
- **GUI manual walkthrough:** no GUI run or visual inspection of dialogs/table layout/localization was performed; UI findings are from source review. The manual checklist in `docs/TESTING.md` §7 was not executed.
- **Full sample exam:** `samples/de-thi-hoa-10-hk1-2022-2023.md` is documented as truncated at Câu 8; the complete real exam file and full question count were not available for verification.
- **Third-party legal/license compliance:** license obligations/attribution in the portable bundle were not verified beyond noting the documentation claim and About dialog mismatch.

---

## 7. Suggested next actions (prioritized)

1. Fix **H-1** (QThread ownership/shutdown timeout) and add a blocking-source regression test.
2. Fix **M-1** (identity validation on all paths) and **M-2** (camera chooser cancel/preselect) with tests.
3. Fix **M-3** (CSV formula neutralization) and **M-4** (answer-key normalization consistency) with byte-exact/unit tests.
4. Implement missing spec features in order: **H-2** DOCX parsing/document module, **H-5** calibration/alignment, **H-4** rescan, **H-3** multi-page/exam-paper integration (E5–E8).
5. Remove hardcoded paths (**M-5**), update the stale documentation set (§4), fix the results table columns (**M-6**), and close the CI/localization/deploy gaps (**L-2**–**L-8**).
6. Re-run clean configure/build/CTest on Windows (and Linux when possible) after fixes, including the new regression tests, and record the results honestly.
