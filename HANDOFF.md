# HANDOFF — Exam Scanner (Offline bài thi trắc nghiệm)

Prepared 2026-12-28, after M7. Factual snapshot of the repository at HEAD
(the M7 commits). Persistent project rules live in `AGENTS.md`; the
requirements contract is `PROJECT_SPEC.md`.

## 1. Project overview

Windows-first desktop app that scans multiple-choice answer sheets with a
fixed camera, recognizes marks, reads student identity by OCR, grades
against an answer key, exports results to CSV, and remembers its
configuration. Fully offline. All user-facing text is Vietnamese;
code/docs are English. Targets Windows 11 (first-class) and Ubuntu 26.04
(must remain possible). C++17, Qt 6 Widgets, CMake ≥ 3.22, OpenCV (image
processing), ONNX Runtime (OCR only).

Layered architecture (docs/ARCHITECTURE.md §4): `core` ← `grading` ←
`imaging` ← `recognition` (geometry + VietOCR OCR) ← `session` (headless
workflow) ← `ui` (Qt Widgets + core types only) / `app` (composition
root; also hosts the config loader, preferences and CSV export wiring).
Hard rules: no Qt/OpenCV/ONNX includes in core/grading; `cv::Mat` never
crosses into core/grading/ui; expected failures are value error-structs,
never exceptions across module boundaries; **no databases (spec §2
forbids them — see §4.3)**.

## 2. Implementation status — the roadmap is COMPLETE

| ID | Milestone | Status |
|----|-----------|--------|
| M1–M4 | Foundation, Qt shell, domain+grading, imaging+recognition | ✅ Done, verified, reviewed |
| M5 | Capture (file + camera) + scanning workflow + UI wiring | ✅ Done, reviewed, remediated; hardware pass pending |
| M6 | OCR student identity (VietOCR + ONNX Runtime) | ✅ Done, reviewed, remediated; threshold provisional pending real handwriting |
| M7 | Export (CSV) + storage (INI preferences) | ✅ Done, reviewed, remediated; **rescoped from SQLite to QSettings because the spec forbids databases (§4.3)** |

Remaining work is the "along the way" list, none of it blocking:
DOCX answer-key parsing (spec §3.1/§3.3, ZIP + QXmlStreamReader), template
authoring UX (§3.2 — never guess coordinates; keep printed labels outside
writable boxes), rescan workflow (§8), calibration UI (§11), per-frame
pipeline tests with an injected fake `ISheetImageSource`, full
error-code→Vietnamese mapping tables (export paths already map; config
dialogs still append the English diagnostic as detail). Also pending:
the manual live-camera checklist on hardware (docs/TESTING.md §7) and a
real-handwriting measurement of the 0.75 OCR threshold.

## 3. M7 in detail (commits since the M6 docs update)

1. `4ce536d` `exporter` module — stdlib-only CSV writer (RFC 4180, UTF-8
   BOM, CRLF, spec §7.4 headers/wording), byte-exact suite.
2. `74a068b` UI/app wiring — `Xuất kết quả` save dialog, results-tree
   context menu `Xuất chi tiết học sinh`, controller writes + Vietnamese
   feedback.
3. `7dd30a7` review remediation (all 7 Kimi findings): Windows-safe
   Unicode destination paths (`std::filesystem::path` end to end),
   five-column detail schema (`Trạng thái` + `Kết quả` separate, per
   spec §7.4), detail export snapshots the clicked student BEFORE any
   nested event loop, `WriteFailed` code, Vietnamese-only dialogs
   (English → qWarning), transient status messages, status-first
   wording, embedded-newline/empty-answers/Unicode-path regressions.
4. `aaaea8a` architecture correction: **storage has no database** — the
   spec forbids it; the old SQLite plan is withdrawn (ARCHITECTURE §4.7).
5. `8a8c513` `AppSettings` — INI-backed QSettings next to the exe:
   remembered camera (auto-reconnect at launch for the fixed-camera
   station), OCR models directory, last exam-config path; suite
   `app.settings`; two-launch smoke verified.

Division of labor note (per the updated AGENTS.md policy): M7a wiring,
the M7a remediation and M7b were all delegated to the implementer with
explicit scope/acceptance criteria; the coordinator (me) kept the spec
reading, the detail-CSV schema decision, the architecture correction, one
two-line correctness fix (the pre-event-loop snapshot, where the
remediation's placement reintroduced a refill race), and all verification
(build, full ctest, diff reads, smoke tests). Subagent reports were never
treated as proof — every claim above was re-verified locally.

## 4. Facts the next agent must know

1. **No databases, ever.** PROJECT_SPEC.md §2: "Do not introduce cloud
   services, online APIs, databases, or generative AI into the
   application." An early ARCHITECTURE revision planned SQLite; that plan
   is withdrawn (`aaaea8a`). CSV export is the only data-out path; INI
   preferences are the only persistence.
2. The identity confidence threshold **0.75 is measured** (clean ~0.83,
   one-char misread 0.69, scribbles 0.17 through the full camera
   pipeline) but provisional pending real handwriting; expose it as a
   setting if field use demands.
3. Acknowledged, page-id-guarded flows: `sessionReset` (config/new
   session), `expectedPageId` (identity confirm/drop), snapshot-by-value
   (detail export). Never clear, grade or export optimistically — a
   queued event can land inside any nested event loop.
4. The tracker's metric/thresholds are measured (`page_tracker.hpp`);
   the all-styles fixture is a poor duplicate-detection proxy — test
   with realistic sheets through `captured()`.
5. Windows inbox `onnxruntime.dll` (1.17.1, System32) shadows PATH —
   the matching DLL is copied next to every exe that links the
   recognizer (app + both OCR suites, WIN32-guarded).
6. `session.scan` is model-free; `session.identity` + `recognition.ocr`
   need the models and register only when `EXAM_SCANNER_VIETOCR_MODELS`
   is configured (the windows-mingw preset does).
7. The exam-config format is interim JSON (`app/exam_config.hpp`,
   sample `configs/demo-12q-101.json`) until the DOCX parser lands.

## 5. Technical decisions (settled — do not reopen without new evidence)

1. **Toolchain = MinGW GCC 13.1 (Qt 6.8.3 installer) + CMake 3.30.5**
   (`cmake_minimum_required` 3.22). Paths: `C:\Qt\Tools\mingw1310_64\bin`,
   `C:\Qt\Tools\CMake_64\bin`, kit `C:/Qt/6.8.3/mingw_64`.
2. **OpenCV 4.14.0 static** in `exam-scanner-deps/opencv` (no videoio).
3. **Camera backend = Qt Multimedia**; OpenCV `VideoCapture` stays the
   Linux fallback.
4. **OCR = VietOCR vgg_seq2seq ONNX + ONNX Runtime C API**; models
   pinned by SHA-256 (docs/OCR-EVALUATION.md holds the acquisition
   record); `det.onnx` downloaded but unused (ink-crop replaces it).
5. **Export = stdlib-only CSV module** (`exam_scanner::exporter`; the
   directory is `src/export`, `export` being a C++ keyword).
6. **Storage = INI-backed QSettings next to the exe; no database.**
7. **Test harness** = dependency-free macros; Qt/ORT-backed suites get
   PATH via ENVIRONMENT_MODIFICATION and (on Windows) DLL copies.
8. **Error handling**: value error-structs, English diagnostics;
   Vietnamese at the UI boundary (export paths map codes → Vietnamese;
   config dialogs are Vietnamese-first with the English appended as
   detail — finish the mapping when touching those paths).
9. **Git identity** is repo-local `OpenCode Agent <agent@opencode.invalid>`.

## 6. Build and test status (verified 2026-12-28, at HEAD `8a8c513`)

```powershell
$env:Path = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\CMake_64\bin;$env:Path"
cmake --preset windows-mingw
cmake --build --preset windows-mingw
ctest --preset windows-mingw
```

Zero warnings, **20/20 suites**: core.version, support.framework,
core.answer_key, core.result, grading.classify, grading.scoring,
imaging.layout, imaging.preprocess, imaging.quality, imaging.page_tracker
(16 cases), session.scan (4, model-free), session.identity (8,
model-backed), recognition.classifier, recognition.pipeline,
capture.file_import, capture.camera_source, app.config (7), app.settings
(4), exporter.csv (8), recognition.ocr (10, model-backed).

Launch: `ExamScanner.exe --config configs/demo-12q-101.json --models
C:/Users/phong/exam-scanner-deps/vietocr-onnx` once (Qt bin on PATH);
after that the remembered settings drive startup with no arguments —
config auto-loads, the camera reconnects when present. Not verified
anywhere: MSVC preset, Linux presets, real cameras, real scanned sheets,
real handwriting, and the manual checklist (docs/TESTING.md §7) on
hardware.

## 7. Next actions (post-roadmap, in rough value order)

1. **Hardware pass**: run the manual live-camera checklist
   (docs/TESTING.md §7) with a real camera + printed sheets of the demo
   config; measure the OCR threshold on real handwriting and recalibrate
   if needed.
2. **DOCX answer-key parsing** (spec §3.1/§3.3): ZIP + QXmlStreamReader,
   replacing the interim JSON format; template strategy alongside
   (§3.2).
3. **Rescan workflow** (spec §8) + **calibration UI** (§11).
4. Fake-source pipeline tests (inject an `ISheetImageSource` into the
   worker) to cover camera paths in CI.
5. Full error-code → Vietnamese mapping for the config dialogs.

## 8. Known issues and failed approaches

1. Whole-page ink comparison failed for realistic sheets; OpenCV
   INTER_LANCZOS4 aliases on downscale; without the ink-crop short text
   degrades — keep the current recognizer pipeline.
2. SQLite storage was planned and is **forbidden by the spec** — do not
   reintroduce (§4.1).
3. Ray-thickness "Circled" detection failed (M4); p95−p5 contrast
   failed — do not reintroduce.
4. **Subagent reports are unreliable**: one implementer reported success
   without building; one review round returned no report (retry); one
   remediation placed a snapshot inside the race window it was fixing.
   Always re-verify: read the diff, rebuild, run ctest, re-run smoke
   tests.
5. Background shell commands with an explicit timeout get killed — run
   long builds in the foreground.
6. Camera frames rotated ~12° + 0.14 perspective → PaperTruncated by
   design; 180° upside-down pages are geometrically undetectable with
   symmetric calibration marks.

## 9. Git state

- Branch: `feature/project-foundation` (`main` at `d0d07ec`, never
  merged). Recent: `8a8c513` preferences, `aaaea8a` storage correction,
  `7dd30a7` M7a remediation, `74a068b` export wiring, `4ce536d` exporter
  module, `8240305` M6 docs, `2e1f392` M6 remediation, `2074159`,
  `94d2e65`, `a8b6243` M6, then the M5 chain.
- **Working tree**: `.opencode/agents/*.md` and `AGENTS.md` modified
  (user-authored policy/provider updates — leave unstaged unless the
  user says otherwise). Untracked: `.opencode/skills/{grill-me,grilling,
  handoff}/` (harness-injected, leave untracked). No stashes.

## 10. Important files (inspect first)

1. `PROJECT_SPEC.md` — the requirements contract (note §2: no
   databases; §7.4: export columns; §4.2: identity OCR).
2. `docs/ARCHITECTURE.md` — module map (§4.7 storage: no database),
   threading §6, milestones §9.
3. `docs/OCR-EVALUATION.md` — M6 approach + dependency record.
4. `src/export/src/csv_export.cpp` + `app/app_settings.cpp` — the M7
   surface.
5. `src/session/src/scan_session.cpp` — the identity state machine;
   `app/pipeline_worker.cpp` + `app/scan_controller.cpp` — the app
   threading core.
6. `app/exam_config.hpp` — the interim config schema;
   `configs/demo-12q-101.json` — the sample exam.
7. `tests/support/SyntheticSheet.hpp` + `tests/fixtures/ocr/` —
   fixtures (`assignMarkStyles` seeds are rotations mod 21).
8. `docs/TESTING.md` — suite table + the manual checklist (§7).
9. `AGENTS.md` — persistent agent rules (delegation policy).
