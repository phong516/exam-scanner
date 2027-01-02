# HANDOFF — Exam Scanner (Offline bài thi trắc nghiệm)

Prepared 2026-12-28 for handoff. Factual snapshot of the repository at
HEAD `40aedf3` plus the agreed M8 direction. Persistent project rules
live in `AGENTS.md` (delegation policy); the requirements contract is
`PROJECT_SPEC.md`.

> **Superseded in three steps — read before relying on anything below.**
> 1. **2026-12-29 product pivot:** full-page-OCR-per-scan is no longer
>    the primary direction; the controlling design and roadmap are
>    `docs/TEMPLATE-ARCHITECTURE.md` (template-based scanning, T1–T9),
>    and `PROJECT_SPEC.md` §3 was revised accordingly (PDF-first exam
>    import, CSV-first answer key). The facts in §3 below were the
>    user-confirmed workflow ground truth at that time.
> 2. **2027-01-01 audit remediation:** the QThread-shutdown abort,
>    blank-identity archiving, camera-dialog cancel, CSV formula
>    injection, lowercase answer keys, dialog localization and several
>    CI/script hardening gaps were fixed on `fix/ci-qt-multimedia`
>    (see `docs/AUDIT.md` and the branch history). Snapshot details
>    below (hashes, suite counts) refer to `40aedf3` unless annotated.
> 3. **2027-01-02 marking-format change (supersedes §3 items 1–2):**
>    students now mark answers **THPT-national-exam style — filled
>    printed circles on a separate answer sheet**, with blue/purple/
>    **pencil** pens; sheets vary per exam; name/class stay
>    handwritten. The M4 bubble classifier is the primary recognition
>    engine again; the circled-letter assets (E4) are demoted to an
>    optional legacy mode. Controlling design: TEMPLATE-ARCHITECTURE.md
>    §0/§3/§7.

## 1. Project overview

Windows-first desktop app that scans multiple-choice answer sheets with
a fixed camera, recognizes marks, reads student identity by OCR, grades
against an answer key, exports results to CSV, and remembers its
configuration. Fully offline. All user-facing text is Vietnamese;
code/docs are English. C++17, Qt 6 Widgets, CMake ≥ 3.22, OpenCV (image
processing), ONNX Runtime (OCR).

Layered architecture (docs/ARCHITECTURE.md §4): `core` ← `grading` ←
`imaging` ← `recognition` (geometry + VietOCR OCR) ← `session` (headless
workflow) ← `ui` (Qt Widgets + core types only) / `app` (composition
root; hosts the config loader, preferences and export wiring) ←
`exporter` (CSV). Hard rules: no Qt/OpenCV/ONNX in core/grading;
`cv::Mat` never crosses into core/grading/ui; expected failures are
value error-structs; **no databases (spec §2 forbids them)**.

## 2. Implementation status

| ID | Milestone | Status |
|----|-----------|--------|
| M1–M4 | Foundation, Qt shell, domain+grading, imaging+recognition | ✅ Done, verified, reviewed |
| M5 | Capture (file + camera) + scanning workflow + UI wiring | ✅ Done, reviewed, remediated |
| M6 | OCR student identity (VietOCR + ONNX Runtime) | ✅ Done, reviewed, remediated |
| M7 | Export (CSV) + storage (INI preferences) — rescoped from SQLite (spec forbids databases) | ✅ Done, reviewed, remediated |
| M8 | **Exam-paper scanning: students circle answers on the real exam paper; full-page OCR** | 🚧 In progress: E1–E4-synthetic done (det.onnx `TextLineDetector`, `PageTextReader`, `reconstructExamLayout`, `detectCircledAnswers` + `buildStudentInkMask`); **E4 real-photo calibration awaiting the user's photographs** — see §5 and docs/EXAM-PAPER-SCANNING.md |

**The product pivot (confirmed by the user on 2026-12-28):** M1–M7 built
a standardized bubble-sheet scanner. The user's school does NOT use
bubble sheets — students receive the ordinary exam question paper and
**circle the option letter with a pen** (blue, possibly purple), writing
name and class by hand at the top of page 1. M8 makes the app understand
such papers via full-page OCR ("we need to OCR the whole page"). The
bubble mode stays as-is; exam-paper mode is added alongside it.

## 3. M8 — the user-confirmed facts (do not re-ask)

1. Students circle **just the letter** ("A."), hand-drawn — often larger
   and wobblier than the letter.
2. **Pens: blue, possibly purple/violet.** Color camera → student ink
   separates from black print by channel spread (max−min); this is the
   primary detection lever.
3. Name + class handwritten at the top of **page 1 only** ("Họ và tên:"
   line printed on the paper). Pages 2+ are continuation pages: same
   question/option formatting, no header block. 3-page exams normal.
4. Answer key arrives as **CSV, Excel or Word** — v1 CSV + typed dialog;
   XLSX/DOCX with the later DOCX parser (shared ZIP+XML work).
5. The app must work on exams printed **normally** (not printed through
   the app). App-printed mode is a possible later enhancement only.
6. Sample exam: `samples/de-thi-hoa-10-hk1-2022-2023.md` (Grade-10
   Chemistry, THPT Võ Nguyên Giáp, mã đề 301, 3 pages; the file contains
   the header + Câu 1–8; the full question count is unconfirmed —
   likely ~20 TN at 0.25đ). **Ask the user for the complete file and,
   for E4 calibration, photographs of real filled-in pages under the
   camera.**

The full design (architecture, build order E1–E8, risk ranking) is in
`docs/EXAM-PAPER-SCANNING.md` (superseded as primary direction by
`docs/TEMPLATE-ARCHITECTURE.md`). Key existing assets: `det.onnx`
(text-line detection, downloaded + SHA-256-verified, **integrated since
M8 E1 as `TextLineDetector` and exercised by the
`recognition.detector` / `recognition.page_ocr` suites**), the proven
`VietOcrTextRecognizer`, ring-detection geometry from the M4 classifier,
and BGR color frames end to end (note: the preprocessor's deskew output
is grayscale today; the color-preserving warp is T5 work).

## 4. Facts the next agent must know

1. **No databases, ever** (spec §2). CSV export is the only data-out;
   INI preferences the only persistence.
2. The identity confidence threshold **0.75 is measured** (clean ~0.83,
   one-char misread 0.69, scribbles 0.17) but provisional pending real
   handwriting.
3. Acknowledged, page-id-guarded flows everywhere: `sessionReset`,
   identity confirm/drop by `expectedPageId`, detail-export snapshots by
   value BEFORE nested event loops. Never act optimistically.
4. The tracker's metric/thresholds are measured (`page_tracker.hpp`);
   the all-styles fixture is a poor duplicate-detection proxy.
5. Windows inbox `onnxruntime.dll` (1.17.1, System32) shadows PATH — the
   matching DLL is copied next to every exe that links the recognizer
   (app + both OCR suites, WIN32-guarded).
6. `session.scan` is model-free; `session.identity` + `recognition.ocr`
   register only when `EXAM_SCANNER_VIETOCR_MODELS` is configured (the
   windows-mingw preset does).
7. The exam-config format is interim JSON (`app/exam_config.hpp`,
   `configs/demo-12q-101.json`, printable sheets
   `configs/demo-12q-101-{blank,example}.png`).
8. Portable deployment: `scripts/deploy-portable.ps1` builds a
   self-contained 215 MB bundle (windeployqt + models + demo exam +
   sheets), verified launching with NO Qt on PATH.
9. The history was rewritten once by the user (author identity); commit
   hashes in older messages may be stale — always use `git log`.

## 5. Next actions (ordered)

1. **M8 E1–E4(synthetic): DONE (2026-12-28)** — `TextLineDetector`
   (det.onnx, DB post-processing per upstream `boxes_from_bitmap`),
   `PageTextReader`, `reconstructExamLayout` (model-free layout parser,
   markers anchored to line start accepting the OCR "cau" no-diacritic
   variant), `detectCircledAnswers` + `buildStudentInkMask` (model-free
   colored-ink separation with printed-navy handling) in
   `src/recognition/`. Gated by `recognition.detector`,
   `recognition.page_ocr` (E2 strings, E3 layout end-to-end, E4
   circled-answer end-to-end 8/8), model-free `recognition.exam_layout`
   (21 cases) and `recognition.exam_circles` (13 cases) on the rendered
   fixture (`scripts/render-exam-fixture.ps1`, now with grayscale AA —
   see docs/OCR-EVALUATION.md §M8 for the ClearType finding). Known risk
   recorded: rings crossing "Câu N" markers can break first-pass layout
   (operator review; E7 must surface it).
2. **M8 E4 (real)**: calibrate every E4 constant on REAL photographed
   filled-in pages — **waiting on the user for photographs** (the
   primary agent cannot view images — use image-capable subagents to
   inspect them).
3. **M8 E5–E7**: identity from the "Họ và tên" line, CSV key import +
   typed dialog, multi-page students (E7 consumes the layout parser's
   `trailing` semantics and must surface layout-failed pages for
   operator review).
4. Outstanding from before the pivot: hardware pass of the M5–M7
   bubble mode (docs/TESTING.md §7) if the bubble mode is still wanted;
   DOCX answer-key parsing; template authoring UX (may be superseded by
   M8's layout reconstruction); rescan workflow (§8); calibration UI
   (§11); fake-source pipeline tests.
5. **CI/CD (2026-12-28)**: `.github/workflows/ci.yml` mirrors the
   verified MinGW toolchain on GitHub Actions — Qt 6.8.3 + Qt MinGW
   13.1.0, SHA-pinned deps assembled by
   `scripts/ci/setup-windows-ci-deps.ps1` (OpenCV 4.14.0 static build,
   ONNX Runtime 1.32.0, VietOCR ocr-v1 models) into a cached
   `out/ci-deps`, the `windows-mingw-ci` preset with
   warnings-as-errors, all 24 suites; `v*` tags publish the portable
   bundle as a GitHub release. See docs/TESTING.md §5.

## 6. Build and test status (verified 2026-12-28, with M8 E1–E4-synthetic)

```powershell
$env:Path = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\CMake_64\bin;$env:Path"
cmake --preset windows-mingw
cmake --build --preset windows-mingw
ctest --preset windows-mingw
```

Zero warnings, **24/24 suites**: core.version, support.framework,
core.answer_key, core.result, grading.classify, grading.scoring,
imaging.layout, imaging.preprocess, imaging.quality, imaging.page_tracker
(16 cases), session.scan (4, model-free), session.identity (8,
model-backed), recognition.classifier, recognition.pipeline,
recognition.exam_layout (21, model-free, M8 E3), recognition.exam_circles
(13, model-free, M8 E4), capture.file_import, capture.camera_source,
app.config (7), app.settings (4), exporter.csv (8), recognition.ocr (10,
model-backed), recognition.detector (7, model-backed, M8 E1),
recognition.page_ocr (5, model-backed, M8 E2 + E3/E4 end-to-end).
GitHub Actions runs the same command set with the `windows-mingw-ci`
preset (env vars CI_QT_PREFIX / CI_OPENCV_DIR / CI_ONNXRUNTIME_ROOT /
CI_MODELS_ROOT; warnings are errors there) — the workflow and its
dependency bootstrap are described in docs/TESTING.md §5.

Launch: `out\build\windows-mingw\app\ExamScanner.exe` (Qt bin on PATH) —
remembers config/camera/models from `settings.ini`. Portable bundle:
`out\deploy\ExamScanner\` via `scripts\deploy-portable.ps1`.
Not verified anywhere: MSVC preset, Linux presets, real cameras, real
scanned sheets, real handwriting.

## 7. Known issues and failed approaches

1. Whole-page ink comparison failed for realistic sheets; OpenCV
   INTER_LANCZOS4 aliases on downscale; no ink-crop → short text
   degrades. Keep the current recognizer pipeline.
2. SQLite was planned and is **forbidden by the spec**.
3. Ray-thickness "Circled" detection failed (M4); p95−p5 contrast
   failed. Do not reintroduce.
4. **Subagent reports are unreliable** (historical): success claimed
   without building; one review returned no report; one remediation
   placed a fix inside the race window it was closing. Always
   re-verify: read the diff, rebuild, run ctest, re-run smoke tests.
5. Background shell commands with an explicit timeout get killed — run
   long builds in the foreground.
6. Camera frames rotated ~12° + 0.14 perspective → PaperTruncated by
   design; 180° upside-down pages are geometrically undetectable.
7. In the M8 exam-paper mode, expect NEW unknowns: dense-page OCR
   quality, circles larger than letters, colored-ink thresholds — all
   gated by the E1–E4 measurement plan before product use.

## 8. Git state

- (Historical, at handoff time 2026-12-28.) Branch:
  `feature/project-foundation`, HEAD after M8 E1–E2. The user rewrote
  history once (author identity), so hashes in old conversations are
  stale — always use `git log`.
- **Update 2027-01-01:** the active branch is
  `fix/ci-qt-multimedia` (CI/CD pipeline + Qt Multimedia/Qt Pdf addon
  install + portable-bundle rebuild, pushed to `origin`), which now
  also carries the 2026-12-29 template-pivot documentation
  (cherry-picked from `feature/template-based-scanning`) and the
  audit-remediation commits responding to `docs/AUDIT.md`.
  `feature/template-based-scanning` (docs-only) still exists locally.
  The old "push the branch" warning is resolved: `origin` mirrors the
  branches.

## 9. Important files (inspect first)

1. `PROJECT_SPEC.md` — requirements contract (§2: no databases; §4.2:
   identity; §7.4: export; §4: multi-page student workflow).
2. `docs/EXAM-PAPER-SCANNING.md` — **the M8 design: user facts,
   architecture, build order E1–E8, risks.**
3. `docs/ARCHITECTURE.md` — module map (§4.7 storage: no database;
   §9 milestones incl. M8), threading §6.
4. `docs/OCR-EVALUATION.md` — the M6 approach + dependency acquisition
   record (incl. det.onnx, unused until M8).
5. `samples/de-thi-hoa-10-hk1-2022-2023.md` — the real sample exam (M8
   fixture source; truncated at Câu 8 — ask for the full file).
6. `src/recognition/src/vietocr_text_recognizer.cpp` — the OCR pipeline
   (read before touching OCR); `src/session/src/scan_session.cpp` — the
   identity/page state machine.
7. `app/pipeline_worker.cpp` + `app/scan_controller.cpp` — the app
   threading core; `app/app_settings.cpp` — preferences.
8. `tests/support/SyntheticSheet.hpp` + `tests/fixtures/ocr/` —
   fixtures (`assignMarkStyles` seeds are rotations mod 21).
9. `docs/TESTING.md` — suite table + manual checklists.
10. `AGENTS.md` — persistent agent rules (delegation policy: delegate
    by default, review independently, verify everything yourself).
