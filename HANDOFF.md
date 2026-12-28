# HANDOFF — Exam Scanner (Offline bài thi trắc nghiệm)

Prepared 2026-12-28, after M6. Factual snapshot of the repository at HEAD
(the M6 review remediation). Persistent project rules live in `AGENTS.md`;
the requirements contract is `PROJECT_SPEC.md`.

## 1. Project overview

Windows-first desktop app that scans multiple-choice answer sheets with a
fixed camera, recognizes marks, reads student identity by OCR, grades
against an answer key, and exports results. Fully offline. All
user-facing text is Vietnamese; code/docs are English. Targets Windows 11
(first-class) and Ubuntu 26.04 (must remain possible). C++17, Qt 6
Widgets, CMake ≥ 3.22, OpenCV (image processing), ONNX Runtime (OCR only).

Layered architecture (docs/ARCHITECTURE.md §4): `core` ← `grading` ←
`imaging` ← `recognition` (geometry + VietOCR OCR) ← `session` (headless
workflow) ← `ui` (Qt Widgets + core types only) / `app` (composition
root). Planned: `storage`, `export`. Hard rules: no Qt/OpenCV/ONNX
includes in core/grading; `cv::Mat` never crosses into core/grading/ui
(app converts to QImage); expected failures are value error-structs,
never exceptions across module boundaries.

## 2. Implementation status

| ID | Milestone | Status |
|----|-----------|--------|
| M1–M4 | Foundation, Qt shell, domain+grading, imaging+recognition | ✅ Done, verified, reviewed |
| M5 | Capture + scanning workflow + UI wiring | ✅ Done; live-camera behavior still needs the manual checklist (docs/TESTING.md §7) on hardware |
| M6 | OCR student identity (VietOCR + ONNX Runtime) | ✅ Done: recognizer, session identity mode with operator confirmation, app/ui wiring; reviewed by Kimi and fully remediated. Real-handwriting accuracy still unmeasurable offline — the 0.75 confidence threshold is provisional (see §4) |
| M7 | Storage + CSV export | ❌ Not started; `Xuất kết quả` is a visible placeholder |

Conscious deferrals (do not re-report as bugs): per-frame pipeline tests
with an injected fake source; spec §7.1 page/question progress (degenerate
for single-page sheets); full error-code→Vietnamese mapping tables
(config dialogs are Vietnamese-first with the English diagnostic
appended as detail); printed info-box labels are read by the OCR
together with the handwriting (real templates should keep labels outside
the writable boxes — a template-authoring concern, spec §3.2); DOCX
answer-key parsing; template authoring UX; rescan workflow (§8);
calibration UI (§11).

## 3. M6 in detail (commits since `7680569`)

1. `a8b6243` `recognition::VietOcrTextRecognizer` — VietOCR vgg_seq2seq
   ONNX models through the ONNX Runtime **C API** (RAII wrapper, checked
   statuses), upstream preprocessing (PIL-style antialiased Lanczos-3:
   OpenCV INTER_LANCZOS4 aliases on downscale; Otsu ink-crop before
   resize: full-width regions shrink glyphs), greedy decode with UTF-8
   codepoint vocab, per-token softmax confidence. All four fixtures read
   exactly (0.86–0.91).
2. `94d2e65` Session OCR identity mode (spec §4.2) + app/ui wiring:
   new pages get their info boxes read; confident identity (measured
   threshold 0.75) completes automatically, uncertain identity returns
   `IdentityNeeded` and waits for `confirmIdentity()`;
   `dropPendingPage()` abandons. Worker loads models on the pipeline
   thread; the app takes `--models <dir>` (or a models/ dir beside the
   exe) and falls back to manual identity entry when unavailable.
3. `2074159` link fix (`OcrError::ok()` inline) + box-scale fixtures.
4. `2e1f392` review remediation (all 7 Kimi findings): page-id-guarded
   confirm/drop (a stale confirmation can never grade the replacement
   page), single coalesced identity dialog, blank identities rejected,
   manual suite model-free (new `session.identity` suite), WIN32-only
   DLL copies + derived paths, uniform images = no ink, strict
   unknown-key parsing. 18/18 suites, zero warnings, app smoke-tested.

Dependencies (user-approved 2026-12-28, all under
`C:/Users/phong/exam-scanner-deps`, SHA-256-verified, recorded in
docs/OCR-EVALUATION.md): ONNX Runtime 1.32.0 (`onnxruntime/{include,lib,
bin}`) and the duchoa1297/vietocr-onnx release `ocr-v1` models
(`vietocr-onnx/`). **The Windows inbox `onnxruntime.dll` (1.17.1) in
System32 shadows PATH** — the runtime DLL is copied next to every
executable that links the recognizer (app + both OCR test suites).

## 4. Facts the next agent must know

- **The 0.75 identity threshold is measured, not guessed**: clean
  legible printed identity reads ~0.83 through the full
  simulated-camera pipeline, a one-character misread lands at 0.69,
  unreadable scribbles at 0.17. It is still provisional pending real
  handwriting; the app could expose it as a setting.
- OCR runs only on NEW pages (spec §4.2), never per repeated frame.
- Session resets and identity confirmations are **page-id-guarded
  acknowledgements**: `sessionReset` for config/new-session,
  `expectedPageId` for confirm/drop. Never clear or grade optimistically.
- The tracker's metric and thresholds are measured (page_tracker.hpp);
  the all-styles fixture is a poor duplicate-detection proxy — also test
  with realistic sheets through `captured()`.
- `session.scan` is model-free; `session.identity` + `recognition.ocr`
  need the models and are registered only when
  `EXAM_SCANNER_VIETOCR_MODELS` is set (the windows-mingw preset does).
- The `ui` layer depends only on Qt Widgets + core; all OpenCV/OCR work
  happens in the app's pipeline worker (ARCHITECTURE §6/§14).

## 5. Technical decisions (settled — do not reopen without new evidence)

1. **Toolchain = MinGW GCC 13.1 (Qt 6.8.3 installer) + CMake 3.30.5**
   (`cmake_minimum_required` 3.22). Paths: `C:\Qt\Tools\mingw1310_64\bin`,
   `C:\Qt\Tools\CMake_64\bin`, kit `C:/Qt/6.8.3/mingw_64`.
2. **OpenCV 4.14.0 static** in `exam-scanner-deps/opencv` (no videoio;
   rebuild quirk in ARCHITECTURE §4.5).
3. **Camera backend = Qt Multimedia**; OpenCV `VideoCapture` stays the
   Linux fallback.
4. **OCR = VietOCR vgg_seq2seq ONNX + ONNX Runtime C API** (the pure C
   surface avoids MinGW C++ ABI issues); models pinned by SHA-256
   (docs/OCR-EVALUATION.md); `det.onnx` (line detection) is downloaded
   but unused — the ink-crop replaces it for cropped regions.
5. **Test harness** = dependency-free macros; Qt/ORT-backed suites get
   PATH via ENVIRONMENT_MODIFICATION and (on Windows) a DLL copy.
6. **Interim exam-config format** = JSON (`app/exam_config.hpp`,
   sample `configs/demo-12q-101.json`); DOCX parsing replaces it later.
7. **Error handling**: value error-structs, English diagnostics;
   Vietnamese at the UI boundary.
8. **Git identity** is repo-local `OpenCode Agent <agent@opencode.invalid>`.

## 6. Build and test status (verified 2026-12-28, at the M6 remediation HEAD)

```powershell
$env:Path = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\CMake_64\bin;$env:Path"
cmake --preset windows-mingw
cmake --build --preset windows-mingw
ctest --preset windows-mingw
```

Zero warnings, **18/18 suites** (core.version, support.framework,
core.answer_key, core.result, grading.classify, grading.scoring,
imaging.layout, imaging.preprocess, imaging.quality,
imaging.page_tracker (16 cases), session.scan (4, model-free),
session.identity (8, model-backed), recognition.classifier,
recognition.pipeline, capture.file_import, capture.camera_source,
app.config, recognition.ocr (10, model-backed)).

Launch: `ExamScanner.exe --config configs/demo-12q-101.json --models
C:/Users/phong/exam-scanner-deps/vietocr-onnx` (Qt bin on PATH or
deployed DLLs; without `--models` the app falls back to manual identity
fields). Not verified anywhere: MSVC preset, Linux presets, real camera
frames, real scanned sheets, real handwriting, and the manual
live-camera checklist (docs/TESTING.md §7) on hardware.

## 7. Next actions (ordered)

1. **M7 — storage + export** per PROJECT_SPEC §7.4: CSV export of all
   completed students (RFC 4180, UTF-8 with BOM, Vietnamese headers) and
   a selected student's detailed answers; persistence via SQLite or
   QSettings (ARCHITECTURE §4.7); wires the existing
   `exportResultsRequested` signal.
2. Along the way: DOCX answer-key parsing (ZIP + QXmlStreamReader),
   template authoring UX (§3.2 — never guess coordinates; keep printed
   labels outside writable boxes, see §2 deferrals), rescan workflow
   (§8), calibration UI (§11), fake-source pipeline tests.
3. Before production use: run the manual live-camera checklist; measure
  the OCR threshold on real handwriting.

## 8. Known issues and failed approaches

1. Whole-page ink comparison failed for realistic sheets (fixed in M5)
   — do not re-add; keep fixed-point region drawing.
2. OpenCV `INTER_LANCZOS4` aliases on downscale — the recognizer uses a
   PIL-style resampler; do not switch back.
3. Without the ink-crop, short text in full-width regions degrades —
   keep the ink-crop before resize.
4. Ray-thickness "Circled" detection failed (M4); p95−p5 contrast
   failed — do not reintroduce.
5. **Subagent reports are unreliable**: one implementer reported
   success without building; one review round ended with no report at
   all (retry). Always verify: read the diff, rebuild, run ctest.
6. Background shell commands with an explicit timeout get killed — run
   long builds in the foreground.
7. Camera frames rotated ~12° + 0.14 perspective → PaperTruncated by
   design; test scenarios stay ≤ ~10° / ≤ 0.06. 180° upside-down pages
   are geometrically undetectable with symmetric calibration marks.

## 9. Git state

- Branch: `feature/project-foundation` (`main` at `d0d07ec`, never
  merged). Recent: `2e1f392` M6 review fixes, `2074159` link fix,
  `94d2e65` OCR identity mode, `a8b6243` VietOCR recognizer, `7680569`
  docs, then the M5 chain (`40d7d0b` UI wiring, `3812256` stall
  deadline, `bb2e4a4` CameraSource, `fbfcef5`/`e619c41` review fixes,
  `57482b5` paper corners, `54690bb` ScanSession, `8be04ee` tracker).
- **Working tree**: `.opencode/agents/*.md` modified (user-authored
  provider migration — leave unstaged unless the user says otherwise).
  Untracked: `.opencode/skills/{grill-me,grilling,handoff}/`
  (harness-injected, leave untracked). No stashes.

## 10. Important files (inspect first)

1. `PROJECT_SPEC.md` — requirements contract (§4.2 identity OCR,
   §4.3 feedback, §7 UI, §9 errors, §10 new session, §14 threading).
2. `docs/ARCHITECTURE.md` — module map, capture §4.5 (backend
   decision), threading §6, milestones §9.
3. `docs/OCR-EVALUATION.md` — the M6 approach + the dependency
   acquisition record (versions, SHA-256s, layouts).
4. `src/recognition/src/vietocr_text_recognizer.cpp` — the inference
   pipeline (preprocessing, decode, confidence); read before touching
   OCR. `src/session/src/scan_session.cpp` — the identity state
   machine (page-id-guarded confirmations).
5. `app/pipeline_worker.cpp` + `app/scan_controller.cpp` — the
   threading core of the app.
6. `app/exam_config.hpp` — the interim JSON config schema.
7. `tests/support/SyntheticSheet.hpp` — fixtures;
   `assignMarkStyles` seeds are rotations mod 21 (adjacent seeds look
   alike). `tests/fixtures/ocr/` — OCR fixtures (box-scale variants
   exist for identity tests).
8. `docs/TESTING.md` — suite table + the manual live-camera checklist.
9. `AGENTS.md` — persistent agent rules.
