# HANDOFF — Exam Scanner (Offline bài thi trắc nghiệm)

Prepared 2026-12-28 after a model/provider handoff. Factual snapshot of
the repository at HEAD `fbfcef5` (M5 tracker + session, both
independently reviewed and remediated). Persistent project rules live
in `AGENTS.md`; the requirements contract is `PROJECT_SPEC.md`.

## 1. Project overview

Windows-first desktop app that scans multiple-choice answer sheets with a
fixed camera, recognizes marks, grades against an answer key, and exports
results. Fully offline. All user-facing text is Vietnamese; code/docs are
English. Targets Windows 11 (first-class) and Ubuntu 26.04 (must remain
possible). C++17, Qt 6 Widgets, CMake ≥ 3.21, OpenCV (image processing),
ONNX Runtime (OCR only, M6).

Layered architecture (docs/ARCHITECTURE.md §4, now including `session`):
`core` (pure C++17, zero deps) ← `grading` (pure logic) ← `imaging`
(OpenCV, owns `cv::Mat`) ← `recognition` (marks → `core::MarkState`) ←
`session` (headless workflow) ← `ui` (Qt Widgets only) / `app`
(composition root). Planned: `capture` camera part, `storage`, `export`.
Hard rules: no Qt/OpenCV/ONNX includes in core/grading; `cv::Mat` never
crosses into core/grading/ui/app; expected failures are value
error-structs, never exceptions across module boundaries.

## 2. Implementation status

| ID | Milestone | Status |
|----|-----------|--------|
| M1–M4 | Foundation, Qt shell, domain+grading, imaging+recognition | ✅ Done, verified, reviewed |
| M5 | Capture: file import, then camera; scanning workflow | 🔶 M5a done (file import); ScanSession done; PageTracker done+reviewed+remediated ×2; **CameraSource + UI wiring remain** |
| M6 | ONNX OCR (student name/class) | ❌ Not started; approach decided (see §5) |
| M7 | Storage + CSV export | ❌ Not started |

Not started, tracked by spec (not yet assigned to a milestone commit):
DOCX answer-key parsing (spec §3.1/§3.3), student-identity OCR workflow
(§4.2), rescan workflow (§8), sounds, calibration UI, exam-config file
format. The `ui` module is still a shell — all actions except
Thoát/Giới thiệu are placeholders.

## 3. What just happened (commits since `db2e686`)

1. `8be04ee` **fix(imaging): compare only student ink in page tracking.**
   The two failing suites from the previous handoff were fixed, but the
   diagnosis in that handoff was incomplete. Measured with a scratch tool
   (temporary, removed): the old whole-page ink comparison was dominated
   by the shared printed template (~93% of ink pixels), so two *realistic*
   sheets (one pencil fill per question) differed by only 0.03–0.09 —
   overlapping the same-page noise band — meaning a second student would
   be reported Uncertain/Duplicate and **never processed**. The
   all-styles test fixture (every bubble marked) had masked this. The
   tracker now requires the `SheetLayout` and compares ink only in the
   bubble interiors (r ≤ 0.78), the exterior annulus (1.20–1.60 radii,
   = the recognizer's probe box) and the student-info boxes, with the
   printed outline carved out; a 1-px dilation tolerance absorbs warp
   jitter; thumbnails are 512 px wide, regions drawn fixed-point.
   Measured (synthetic sheets through simulated camera + real
   preprocessor): same page ≤ 0.048; students answering independently at
   random ≥ 0.26/0.39/0.37 (10/20/40q); sheets differing in 1/2/3 answers
   0.10/0.20/0.28 (10q), proportionally less on longer sheets.
   Thresholds: same ≤ 0.06, different ≥ 0.12. Also includes the previous
   Kimi-review remediation (per-page ink threshold, hysteresis on
   processed pages, ink-less pages → Uncertain, `markCurrentProcessed(
   pageId)` stale-completion guard).
2. `54690bb` **feat(session): ScanSession** — headless workflow, suite
   `session.scan`. The previous handoff's `marksFor()` test bug was
   fixed (`marksFor(int shift)`).
3. Independent review round (see §7.5 for what failed), then:
   - `e619c41` **fix(imaging)**: the ink limit was floored at 90, which
     inverts for dark pages (paper ≤ 90 → whole page "ink" → any two dark
     pages match); now follows the page's own brightness. Input-format
     guard in `consider()`; config bounds (thumbnailWidth ≤ 4096,
     memorySize ≤ 64, 64-bit histogram math); doc corrections; new tests
     incl. different-handwriting-separates-identical-answers.
   - `fbfcef5` **fix(session)**: constructor rejects an answer key that
     cannot grade the layout (exam code, question count, option counts,
     answer letters); preprocessor configured from the layout's aspect;
     `markCurrentProcessed` guarded; retry policy documented.
4. `docs/ARCHITECTURE.md`: module table statuses corrected, `session`
   §4.9 added, capture §4.5 records the CameraSource backend decision.

All four commits verified: configures, builds with **zero warnings**,
**14/14 suites pass** on the Windows MinGW toolchain.

## 4. Page-tracker facts the next agent must know

- The metric and thresholds are **measured, not guessed**. The numbers
  live in `page_tracker.hpp` (Config comments) and are pinned by
  verdict-level tests in `tests/imaging/test_page_tracker.cpp`.
- The all-styles fixture (`assignMarkStyles`) is a poor proxy for
  duplicate detection: every bubble is marked, so template dilution
  hides. When touching the tracker, also test with realistic sheets
  (one fill per question) through `captured()` (simulated camera +
  real preprocessor).
- Two sheets whose answers differ in only a few questions are
  physically near-identical: 1 answer → Uncertain (10q); on 20/40q
  sheets 1–2 differing answers fall in the band or read as the same
  page. **Different handwriting in the student-info boxes is what
  separates them** (tested: `differentHandwritingSeparatesIdentical
  Answers`). OCR identity (M6) will be the authoritative duplicate
  check; the UI should surface "trùng bài?" warnings until then.
- Ink-less pages give no evidence → Uncertain, never Duplicate.
- All pages of a session must share pixel geometry (the preprocessor
  outputs a fixed size); a different size is maximally different.

## 5. Technical decisions (settled — do not reopen without new evidence)

1. **Toolchain = MinGW GCC 13.1 (Qt 6.8.3 installer) + CMake 3.30.5**,
   not MSVC/vcpkg. Paths: `C:\Qt\Tools\mingw1310_64\bin`,
   `C:\Qt\Tools\CMake_64\bin`, kit `C:/Qt/6.8.3/mingw_64`.
2. **OpenCV 4.14.0 static** built from source into
   `C:/Users/phong/exam-scanner-deps/opencv` (core, imgproc, imgcodecs,
   calib3d — **no videoio**; see §6 of ARCHITECTURE §4.5 for the
   OpenCVModules quirk if it is ever rebuilt).
3. **Camera backend = Qt Multimedia** (settled 2026-12, recorded in
   ARCHITECTURE §4.5): the installed kit has Qt6Multimedia +
   MultimediaWidgets and ffmpeg/WMF plugins; OpenCV videoio is absent
   from the static build (~30 min rebuild). `QMediaCaptureSession` +
   `QVideoSink`, frames converted `QVideoFrame::toImage()` → `cv::Mat`
   (BGR) inside `capture`. OpenCV `VideoCapture` stays the fallback for
   a future Linux backend.
4. **OCR (M6)**: `duchoa1297/vietocr-onnx` models (Apache-2.0, SHA-256
   pinned), ONNX Runtime **C API** from MinGW. Reference algorithm in
   `docs/OCR-EVALUATION.md`.
5. **Test harness** = minimal dependency-free macros (EXPECT_TRUE/
   EXPECT_EQ), not GTest/Qt Test.
6. **Classifier design (M4)**: annulus/cross/fill features — do not
   touch without reading `geometry_bubble_recognizer.hpp` first.
7. **Error handling**: value error-structs with enum codes; English
   diagnostics; Vietnamese text produced by the UI layer from codes.
8. **Git identity** is repo-local `OpenCode Agent <agent@opencode.invalid>`.

## 6. Build and test status (verified 2026-12-28, at HEAD `fbfcef5`)

```powershell
$env:Path = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\CMake_64\bin;$env:Path"
cmake --preset windows-mingw
cmake --build --preset windows-mingw
ctest --preset windows-mingw
```

Zero warnings, 14/14 suites (core.version, support.framework,
core.answer_key, core.result, grading.classify, grading.scoring,
imaging.layout, imaging.preprocess, imaging.quality,
imaging.page_tracker (16 cases), session.scan (4 cases),
recognition.classifier, recognition.pipeline, capture.file_import).

**Qt runtime note**: `ExamScanner.exe` imports Qt6Core/Gui/Widgets.dll
from `C:\Qt\6.8.3\mingw_64\bin`, which is **not on PATH**. Launching
the app (and any future Qt-linked test) needs that directory on PATH or
deployed DLLs next to the exe. Handle via CMake test
`ENVIRONMENT`/windeployqt during M5c.

Not verified anywhere: `windows-msvc` preset, Linux presets, real camera
frames, real scanned sheets, real handwriting, Vietnamese OCR accuracy,
and the tracker's thresholds under real-camera lighting (recalibrate
per HANDOFF §4 before trusting them in production).

## 7. Known issues and failed approaches

1. **The whole-page ink metric failed for realistic sheets** (§3.1) —
   fixed by region-restricted comparison. Do not re-add whole-page
   comparison.
2. **Integer-rounded region drawing leaked outline ink** into the
   regions (+20% stable ink, diluting the mismatch). The tracker draws
   fixed-point (`shift = 4`). Keep fixed-point if the geometry changes.
3. **Ray-thickness "Circled" detection failed** (M4) — see the previous
   handoff's reasoning; the annulus feature is the fix. Do not
   reintroduce.
4. **p95−p5 contrast failed**; p99−p1 is the fix.
5. **`opencode/agents/reviewer.md` points at model `opencode/kimi-k3.1-pro`,
   which is unavailable on the current provider** — the review round was
   performed by the read-only `explorer` agent instead. The user should
   update that agent config (it is an uncommitted, user-authored change;
   do not commit it without asking).
6. **Subagent reports are unreliable** (historical): verify every claim
   by reading the diff, rebuilding and running ctest yourself.
7. **Background shell commands with an explicit timeout get killed** —
   run long builds in the foreground (they auto-move to background
   after the wait).
8. A camera frame rotated 12° + 0.14 perspective puts page corners
   outside the canvas → preprocessor correctly rejects with
   PaperTruncated; test scenarios keep the page in-frame (≤ ~10° /
   ≤ 0.06 on the default 1500×2000 canvas).
9. **180° upside-down pages are geometrically undetectable** with
   symmetric calibration marks; content-based orientation detection is
   future work.

## 8. Next actions (ordered)

1. **M5c remainder — `CameraSource`** in `src/capture` behind
   `ISheetImageSource` (`next()` blocking pull, `describe()`), Qt
   Multimedia backend per ARCHITECTURE §4.5: own `QThread` + event
   loop, `QMediaCaptureSession` + `QVideoSink`, convert frames to BGR
   `cv::Mat`, keep only the latest frame (drop-oldest), `listCameras()`
   returning plain strings, camera errors → sticky exhausted + error
   struct, pause/resume must not look like failures (spec §9). Keep the
   public header Qt-free (pimpl). Split CMake targets so
   `capture.file_import` stays Qt-free; camera tests need a
   QCoreApplication + Qt bin on PATH (test `ENVIRONMENT`).
2. **M5c UI wiring of ScanSession**: worker thread (ARCHITECTURE §6: no
   blocking on the UI thread; queued signals; drop outdated frames),
   preview widget with the red/green paper border from
   `PreprocessResult::corners` (exposed via ScanOutcome — needs a small
   session API addition), camera menu actions (Chọn camera / Tạm dừng /
   Tiếp tục / Kết nối lại), results table per spec §7.2, status text per
   §4.3, `Phiên làm việc mới` per §10. Sounds (spec §4.3) need assets —
   synthesize WAVs at runtime or ship files.
3. **Exam-config gap**: the app has no way to obtain an `AnswerKey` +
   `SheetLayout`. Nearest honest step: a JSON exam-config loader in
   `app` (Qt Core JSON, plain coordinates) + `Mở cấu hình đề thi…`
   menu action; DOCX parsing (spec §3) comes later.
4. **M6 — OCR** per `docs/OCR-EVALUATION.md`; replaces caller-supplied
   student identity in ScanSession and becomes the authoritative
   duplicate check.
5. **M7 — storage (SQLite/QSettings) + CSV export (RFC 4180, UTF-8 BOM).**
6. Along the way: DOCX answer-key parsing, template authoring UX
   (spec §3.2 — never guess coordinates), rescan workflow (§8).

## 9. Git state

- Branch: `feature/project-foundation` (never merged to `main`; `main`
  at `d0d07ec` "init").
- HEAD: `fbfcef5`. Recent: `e619c41` tracker review fixes, `54690bb`
  ScanSession, `8be04ee` tracker redesign+remediation, `db2e686` docs
  (older handoff), `f4f4271` PageTracker M5c-1, `23a128d`/`2660c8f` M5a,
  M4 review chain before that.
- **Working tree**: `HANDOFF.md` modified (this rewrite) and
  `.opencode/agents/*.md` modified (**user-authored provider migration;
  leave unstaged unless the user says otherwise**). Untracked:
  `.opencode/skills/{grill-me,grilling,handoff}/` (harness-injected,
  leave untracked).
- No stashes.

## 10. Important files (inspect first)

1. `PROJECT_SPEC.md` — requirements contract (Vietnamese UI rules,
   MarkState semantics, scoring, workflow, feedback sounds §4.3,
   camera error handling §9, new-session §10, threading §14).
2. `docs/ARCHITECTURE.md` — module map (incl. `session` §4.9), capture
   §4.5 (backend decision), threading §6, milestone table §9.
3. `src/imaging/include/exam_scanner/imaging/page_tracker.hpp` — the
   measured metric/threshold design; read before touching tracking.
4. `src/session/include/exam_scanner/session/scan_session.hpp` — the
   workflow API the M5c UI will drive.
5. `tests/support/SyntheticSheet.hpp` — fixtures; note
   `assignMarkStyles` cycles styles, so the seed is a rotation offset
   mod 21 (adjacent seeds look alike).
6. `CMakePresets.json` — the verified `windows-mingw` preset.
7. `docs/OCR-EVALUATION.md` — M6 approach.
8. `AGENTS.md` — persistent agent rules (no sandboxes, repo-only edits,
   delegation policy, git rules).
