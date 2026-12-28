# HANDOFF — Exam Scanner (Offline bài thi trắc nghiệm)

Prepared 2026-12-28, after M5. Factual snapshot of the repository at HEAD
`40d7d0b`. Persistent project rules live in `AGENTS.md`; the requirements
contract is `PROJECT_SPEC.md`.

## 1. Project overview

Windows-first desktop app that scans multiple-choice answer sheets with a
fixed camera, recognizes marks, grades against an answer key, and exports
results. Fully offline. All user-facing text is Vietnamese; code/docs are
English. Targets Windows 11 (first-class) and Ubuntu 26.04 (must remain
possible). C++17, Qt 6 Widgets, CMake ≥ 3.22, OpenCV (image processing),
ONNX Runtime (OCR only, M6).

Layered architecture (docs/ARCHITECTURE.md §4): `core` ← `grading` ←
`imaging` ← `recognition` ← `session` (headless workflow) ← `ui` (Qt
Widgets + core types only) / `app` (composition root). Planned:
`storage`, `export`. Hard rules: no Qt/OpenCV/ONNX includes in
core/grading; `cv::Mat` never crosses into core/grading/ui/app (the app
worker converts to QImage at the boundary); expected failures are value
error-structs, never exceptions across module boundaries.

## 2. Implementation status

| ID | Milestone | Status |
|----|-----------|--------|
| M1–M4 | Foundation, Qt shell, domain+grading, imaging+recognition | ✅ Done, verified, reviewed |
| M5 | Capture + scanning workflow + UI wiring | ✅ Done: file import, CameraSource (Qt Multimedia), ScanSession, PageTracker, MainWindow pipeline wiring. Live-camera behavior still needs the manual checklist (docs/TESTING.md §7) on hardware |
| M6 | ONNX OCR (student name/class) | ❌ Not started; approach decided (§5). **Needs user approval for downloads first** |
| M7 | Storage + CSV export | ❌ Not started; `Xuất kết quả` is a visible placeholder |

Conscious deferrals from the M5 reviews (do not re-report as bugs):
- Per-frame pipeline tests with an injected fake `ISheetImageSource`
  (the worker constructs `CameraSource` directly). The seam needs its own
  design decision; camera paths are covered by the manual checklist.
- Spec §7.1 "page/question progress" display: degenerate for single-page
  sheets; lands with multi-page support.
- Full error-code→Vietnamese mapping tables: config dialogs are
  Vietnamese-first with the English diagnostic appended as detail.
- A pause requested during the ≤10 s camera-stall window is delayed
  until the stall deadline fires (then the camera errors and reconnect
  becomes available).
- DOCX answer-key parsing (spec §3), template authoring (§3.2),
  rescan workflow (§8), calibration UI (§11), export (§7.4 → M7).

## 3. M5 in detail (commits since `db2e686`)

1. `8be04ee` PageTracker: compares only student ink (bubble interiors +
   exterior annulus + info boxes, printed outline carved out,
   1-px dilation tolerance, 512 px thumbnails, measured thresholds
   0.06/0.12). The old whole-page metric was dominated by the shared
   printed template and would have merged real students into duplicates.
   All measured numbers live in `page_tracker.hpp`.
2. `54690bb` `session::ScanSession` + suite. `57482b5` paper corners in
   `ScanOutcome` for the UI border.
3. `e619c41`/`fbfcef5` review remediation (dark-page ink-limit bug,
   input guard, config bounds; key/layout compatibility, preprocessor
   aspect, archiving guard).
4. `bb2e4a4` `capture::CameraSource` on Qt Multimedia (worker thread +
   event loop, drop-oldest, Qt-free public header, suite
   `capture.camera_source` needs no hardware).
5. `3812256` bounded 10-s stall deadline in `next()`: a silently dead
   camera becomes a `CameraFailed` the operator can reconnect from,
   instead of an invisible hang.
6. `40d7d0b` UI wiring: `app` (PipelineWorker + ScanController +
   interim JSON config loader + runtime-generated completion sounds) and
   `ui` (preview + paper border, status, results tree with expandable
   per-question rows, camera selection, acknowledged session reset).
   Independently reviewed twice (Kimi + second pass); all confirmed
   findings remediated.

Build/test (verified at `40d7d0b`): configures, builds with **zero
warnings**, **16/16 suites pass** on native Windows MinGW. The app starts
with `--config configs/demo-12q-101.json`, stays responsive and exits
cleanly. Qt runtime note: `C:\Qt\6.8.3\mingw_64\bin` must be on PATH to
launch the exe (tests get it via `ENVIRONMENT_MODIFICATION`).

## 4. Facts the next agent must know

- The tracker's metric and thresholds are **measured**; numbers in
  `page_tracker.hpp`, pinned by verdict tests. Two sheets whose answers
  differ in only 1–2 questions are physically near-identical:
  handwriting in the info boxes separates them (tested); M6 OCR
  identity becomes the authoritative duplicate check.
- The all-styles fixture (`assignMarkStyles`) is a poor proxy for
  duplicate detection — always also test with realistic sheets through
  `captured()` (simulated camera + real preprocessor).
- Session/UI resets are **acknowledged**: the worker emits
  `sessionReset(examCode, questionCount)` after rebuilding the session;
  the controller updates exam info and clears results/identity only on
  that signal. Do not clear optimistically (races with in-flight
  completions).
- `applyConfig` failure drops the old session entirely (no stale
  grading behind a changed UI); the loader (`app/exam_config.cpp`)
  already rejects key/layout-incompatible configs, so that path is
  defensive.
- Camera state and per-frame recognition status are tracked separately
  in `MainWindow` (`cameraState_`); recognition outcomes never touch
  the camera menu actions.
- The camera "stall" error (no frames for 10 s) is `CameraFailed` —
  the UI offers `Kết nối lại camera`, which retries the operator's
  *selected* device (`requestedDeviceId_`), not the last working one.
- `ScanController::shutdown()` is bounded (5 s) and leaks the pipeline
  thread on timeout rather than hanging the exit; the CameraSource
  stall deadline normally makes that unreachable.

## 5. Technical decisions (settled — do not reopen without new evidence)

1. **Toolchain = MinGW GCC 13.1 (Qt 6.8.3 installer) + CMake 3.30.5**
   (`cmake_minimum_required` 3.22). Paths: `C:\Qt\Tools\mingw1310_64\bin`,
   `C:\Qt\Tools\CMake_64\bin`, kit `C:/Qt/6.8.3/mingw_64`.
2. **OpenCV 4.14.0 static** in `C:/Users/phong/exam-scanner-deps/opencv`
   (core, imgproc, imgcodecs, calib3d; **no videoio**; rebuild quirk in
   ARCHITECTURE §4.5 note).
3. **Camera backend = Qt Multimedia** (QMediaCaptureSession + QVideoSink;
   ffmpeg/WMF plugins in the kit). OpenCV `VideoCapture` stays the
   fallback for a future Linux backend.
4. **OCR (M6)**: `duchoa1297/vietocr-onnx` models (Apache-2.0, SHA-256
   pinned), ONNX Runtime **C API**; reference algorithm in
   `docs/OCR-EVALUATION.md`. ONNX Runtime is NOT yet installed — see §6.
5. **Test harness** = dependency-free macros; camera/app tests that link
   Qt get the Qt bin dir via `ENVIRONMENT_MODIFICATION`.
6. **Interim exam-config format** = JSON (schema documented in
   `app/exam_config.hpp`, sample `configs/demo-12q-101.json`), replaced
   by DOCX parsing (spec §3) later.
7. **Error handling**: value error-structs, English diagnostics;
   Vietnamese produced at the UI boundary (Vietnamese-first dialogs with
   the English diagnostic appended as detail).
8. **Git identity** is repo-local `OpenCode Agent <agent@opencode.invalid>`.

## 6. Next actions (ordered)

1. **M6 — OCR** per `docs/OCR-EVALUATION.md`. **Blocked on user
   approval** (AGENTS.md dependency rule): (a) download ONNX Runtime
   Windows x64 into `exam-scanner-deps/onnxruntime` (verified via the
   existing `cmake/FindONNXRuntime.cmake`, `ONNXRuntime_ROOT`); (b)
   download the pinned VietOCR ONNX models. Ask the user before
   downloading either. OCR runs on cropped student-info regions only,
   when a new student must be identified (spec §4.2); it replaces the
   caller-supplied identity in ScanSession and becomes the authoritative
   duplicate check (HANDOFF §4).
2. **M7 — storage (SQLite/QSettings) + CSV export** (RFC 4180, UTF-8
   BOM); wires the existing `Xuất kết quả` signal.
3. Along the way: DOCX answer-key parsing (ZIP + QXmlStreamReader),
   template authoring UX (§3.2), rescan workflow (§8), calibration UI
   (§11), fake-source pipeline tests (§2 deferrals), the manual
   live-camera checklist on hardware (docs/TESTING.md §7).

## 7. Known issues and failed approaches

1. Whole-page ink comparison failed for realistic sheets (fixed,
   §3.1) — do not re-add. Integer-rounded region drawing leaked outline
   ink — keep fixed-point drawing.
2. Ray-thickness "Circled" detection failed (M4) — annulus feature is
   the fix; do not reintroduce. p95−p5 contrast failed; p99−p1 is right.
3. `opencode/agents/reviewer.md`'s model had an availability outage on
   2026-12-27/28; reviews fell back to the read-only explorer agent
   until Kimi returned. If the reviewer fails again, that fallback
   worked well.
4. **Subagent reports are unreliable**: one implementer reported code
   complete without building it; another left a `-Wconversion` warning.
   Always verify: read the diff, rebuild, run ctest yourself.
5. Background shell commands with an explicit timeout get killed — run
   long builds in the foreground.
6. Camera frames rotated ~12° + 0.14 perspective → PaperTruncated by
   design; test scenarios stay ≤ ~10° / ≤ 0.06.
7. 180° upside-down pages are geometrically undetectable with symmetric
   calibration marks; content-based orientation detection is future work.

## 8. Git state

- Branch: `feature/project-foundation` (`main` at `d0d07ec`, never
  merged). HEAD: `40d7d0b`; recent: `3812256` stall deadline,
  `bb2e4a4` CameraSource, `fbfcef5`/`e619c41` review fixes, `57482b5`
  paper corners, `54690bb` ScanSession, `8be04ee` tracker, then the M4
  chain.
- **Working tree**: `.opencode/agents/*.md` modified (user-authored
  provider migration — leave unstaged unless the user says otherwise).
  Untracked: `.opencode/skills/{grill-me,grilling,handoff}/`
  (harness-injected, leave untracked). No stashes.

## 9. Important files (inspect first)

1. `PROJECT_SPEC.md` — requirements contract (Vietnamese UI rules §1,
   feedback §4.3, camera area/results §7, errors §9, new session §10,
   threading §14).
2. `docs/ARCHITECTURE.md` — module map (incl. `session` §4.9), capture
   §4.5 (backend decision), threading §6, milestones §9.
3. `src/imaging/include/exam_scanner/imaging/page_tracker.hpp` — the
   measured metric; read before touching tracking.
4. `app/pipeline_worker.cpp` + `app/scan_controller.cpp` — the M5c
   threading core; read before changing UI/pipeline interactions.
5. `app/exam_config.hpp` — the interim JSON config schema.
6. `tests/support/SyntheticSheet.hpp` — fixtures; `assignMarkStyles`
   seeds are rotations mod 21 (adjacent seeds look alike).
7. `docs/TESTING.md` — suite table + the manual live-camera checklist.
8. `docs/OCR-EVALUATION.md` — M6 approach.
9. `AGENTS.md` — persistent agent rules.
