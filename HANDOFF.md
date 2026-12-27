# HANDOFF — Exam Scanner (Offline bài thi trắc nghiệm)

Prepared 2026-12-27 for a model/provider handoff. Factual snapshot of the
repository at commit `007c237` (M4 plus two independent-review remediation
rounds). Persistent project rules live in `AGENTS.md`; the full
requirements contract is `PROJECT_SPEC.md`.

## 1. Project overview

Windows-first desktop app that scans multiple-choice answer sheets with a
fixed camera, recognizes marks, grades against an answer key, and exports
results. Fully offline. All user-facing text is Vietnamese; code/docs are
English. Targets Windows 11 (first-class) and Ubuntu 26.04 (must remain
possible). C++17, Qt 6 Widgets, CMake ≥ 3.21, OpenCV (image processing),
ONNX Runtime (OCR only, M6).

Layered architecture (details in `docs/ARCHITECTURE.md`): `core` (pure C++17,
zero deps) ← `grading` (pure logic) ← `imaging` (OpenCV, owns `cv::Mat`) ←
`recognition` (marks → `core::MarkState`) ← `ui` (Qt Widgets only) / `app`
(composition root). Planned: `capture`, `storage`, `export`. Hard rules:
no Qt/OpenCV/ONNX includes in core/grading; `cv::Mat` never crosses into
core/grading/ui/app; expected failures are value error-structs, never
exceptions across module boundaries.

## 2. Implementation status

Milestone roadmap (docs/ARCHITECTURE.md §9):

| ID | Milestone | Status |
|----|-----------|--------|
| M1 | Foundation (build, presets, test harness, docs) | ✅ Done, verified |
| M2 | Qt shell: Vietnamese menus (Tệp/Camera/Trợ giúp), splitter placeholders, About dialog | ✅ Done, verified; window launches, correct Unicode title |
| M3 | Domain model + grading engine | ✅ Done, verified; spec §5/§6 rule tables fully encoded |
| M4 | Imaging pipeline + geometry bubble recognition | ✅ Done, verified; camera-simulated end-to-end green; independently reviewed (Kimi reviewer) and remediated |
| M5 | Capture: file import first, then camera | 🔶 M5a done (FileImportSource + ISheetImageSource, verified); M5c camera + page tracking not started |
| M6 | ONNX OCR (student name/class) | ❌ Not started; approach decided (see §5) |
| M7 | Storage + CSV export | ❌ Not started |

Not started, tracked by spec (not yet assigned to a milestone commit):
DOCX answer-key parsing (spec §3.1/§3.3), page tracking/duplicate
prevention (§4.1), student-identity workflow (§4.2), session state and
rescan workflow (§8), sounds, calibration UI. The `ui` module is a shell —
menus exist but all actions except Thoát/Giới thiệu are placeholder no-ops.

## 3. Current task

No work is in flight; the working tree is clean. The next task is **M5c:
camera capture** — `CameraSource` behind the existing `ISheetImageSource`
interface (src/capture), plus page tracking / duplicate prevention
(spec §4.1). Prerequisite decision: camera backend — Qt Multimedia
(`QCamera`, no OpenCV rebuild; recommended first try) vs OpenCV
`VideoCapture` (requires rebuilding OpenCV with the `videoio` module).
M5b-style wiring (source → preprocessor → recognizer → grading) is proven
in tests/capture/test_file_import.cpp and can be reused directly.

Note: during M5a the subagent models (implementer `deepseek-v4.1-flash-
flex-50`, reviewer `kimi-k3.1-pro-flex`) became unavailable (provider
outage) — implementation and review were done by the main agent. Re-test
subagent availability before relying on delegation.

## 4. Changes made (per milestone, all committed)

- **M1** (`30b9d20`): root CMakeLists, presets, cmake/ helpers (warnings,
  FindONNXRuntime), `src/core` (version), `app` stub, test harness
  (`tests/support/TestMacros.hpp`, EXPECT_TRUE/EXPECT_EQ only), 2 docs.
- **M2** (`c2aa76e`): `src/ui` (MainWindow), `app/main.cpp` → QApplication.
- **M3** (`96577d6`): `src/core`: `question.hpp` (MarkState/QuestionType/
  QuestionStatus/QuestionResult), `answer_key.{hpp,cpp}` (validation +
  normalization, QuestionType derivation), `result.{hpp,cpp}` (StudentResult
  computed aggregates). `src/grading`: `classify` (§5.1/§5.2 selection
  rules), `grade` (scoreQuestion, gradeStudent with error channel).
  64 new tests.
- **M4** (`7add793` + review-remediation commit): `src/imaging`: `sheet_layout` (normalized template +
  12-rule validation), `layout_mapper`, `sheet_preprocessor` (Otsu → quad →
  warp, 90°-orientation rejection), `image_quality` (sharpness/brightness/
  contrast p99−p1). `src/recognition`: `answer_recognizer`
  (IAnswerRecognizer), `geometry_bubble_recognizer` (deterministic
  classifier, documented thresholds in `BubbleClassifierConfig`).
  Tests: synthetic sheet renderer
  (`tests/support/SyntheticSheet.{hpp,cpp}`, 21 mark styles, deterministic
  xorshift RNG), simulated camera, 5 new suites.

## 5. Technical decisions (settled — do not reopen without new evidence)

1. **Toolchain = MinGW GCC 13.1 (Qt 6.8.3 installer) + CMake 3.30.5**, not
   MSVC/vcpkg. MSVC is not installed; the `windows-msvc` preset is
   unverified. Toolchain paths: `C:\Qt\Tools\mingw1310_64\bin`,
   `C:\Qt\Tools\CMake_64\bin`, Qt kit `C:/Qt/6.8.3/mingw_64`.
2. **OpenCV 4.14.0 static**, built from source with the same MinGW into
   `C:/Users/phong/exam-scanner-deps/opencv` (modules: core, imgproc,
   imgcodecs, calib3d; source kept in `exam-scanner-deps/opencv-src`).
   The `windows-mingw` preset sets `CMAKE_PREFIX_PATH` to Qt + this prefix
   and `OpenCV_STATIC=ON` (required: the pack-layout config only selects
   `x64/mingw/staticlib` with it).
3. **OCR (M6)**: use `duchoa1297/vietocr-onnx` models (Apache-2.0, SHA-256
   pinned, VietOCR vgg_seq2seq encoder+decoder ONNX) with a hand-written
   ONNX Runtime C++ pipeline using the ORT **C API** (links cleanly from
   MinGW; avoids C++ ABI issues). Full rationale and reference inference
   algorithm in `docs/OCR-EVALUATION.md`. Rejected:
   `thigiacmaytinh/vietocr-cpp` (VS-solution-only, LibTorch, no CMake).
   Only cropped student-info regions are OCR'd; `det.onnx` likely unneeded.
4. **Test harness = minimal dependency-free macros**, not GTest/Qt Test
   (grading/core tests must run with only a compiler). Upgrade path in
   `docs/TESTING.md`.
5. **Classifier design (M4)**, after empirical failure of the original and
   one independent review round: Circled = dark ink in the annulus outside
   the printed outline (r ∈ [1.18, 1.45] in bubble-radius units), NOT
   radial thickness; Filled = interior ink ≥ 0.60 **and** angular
   coverage ≥ 0.80 (a fill covers all directions from center; a single
   stroke does not); Crossed = two ≥60°-apart interior strokes that BOTH
   protrude outside the bubble through the full exterior probe window
   **with ink at the outermost sample** (a real cross stroke reaches past
   r = 1.5; an overfilled fill stops at ~0.78 coverage, a fill merged
   with a ring never inks the outer end — measured) **plus a directionality
   cap** (at most half the probe orientations may qualify as protruding
   strokes: uniform blobs are not crosses); Empty = clean interior +
   clean outer annulus + clean gap band (r ∈ [1.13, 1.18] at an ink
   limit 80 gray levels below paper — measured under warp: blank and
   traced-thin ≤ 0.61, a tight ring ≥ 0.86, threshold 0.75) + faint ink
   < 0.30. Anything else → Uncertain; the classifier never guesses.
   Configurations are bounds-checked (canonicalSize ≤ 1024,
   crossSampleStep ≥ 0.01) — oversized/degenerate configs throw from the
   constructor.
6. **Fixture semantics**: `CircledTracedThin` (a ring retracing the printed
   outline at the same weight) is physically indistinguishable from Blank
   → expected `Empty` (documented in SyntheticSheet.cpp and the recognizer
   header). `HalfFillStroke` renders at 0.26 radius-units — 0.47 genuinely
   covered ~58% of the interior disk and read as a fill.
7. **Error handling**: value error-structs with machine-readable enum codes
   + English diagnostics; Vietnamese messages are produced by the UI layer
   from the code. No exceptions for expected failures (constructor config
   errors may throw std::invalid_argument — programming errors).
8. **Quality metrics**: contrast = p99−p1 histogram range (p95−p5 reads ~0
   on a mostly-blank answer sheet). Default thresholds
   (maxMeanBrightness 240, minContrast 40) are tuned on synthetic images
   only — recalibrate before trusting calibration gates on real cameras.
9. **Git identity** is repo-local `OpenCode Agent <agent@opencode.invalid>`
   (placeholder; user may want to change it).

## 6. Build and test status (verified 2026-12-27, this handoff)

```powershell
$env:Path = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\CMake_64\bin;$env:Path"
cmake --preset windows-mingw
cmake --build --preset windows-mingw
ctest --preset windows-mingw
```

Result (re-run for this handoff): configures, builds with **zero warnings**,
**11/11 test suites pass** (core.version, support.framework, core.answer_key,
core.result, grading.classify, grading.scoring, imaging.layout,
imaging.preprocess, imaging.quality, recognition.classifier,
recognition.pipeline). `ExamScanner.exe` launches and exits cleanly with
window title `Phần mềm quét bài thi`.

Not verified anywhere: `windows-msvc` preset, Linux presets, real camera
frames, real scanned sheets, real handwriting, Vietnamese OCR accuracy.

## 7. Known issues and failed approaches

- **Ray-thickness "Circled" detection failed**: anti-aliasing + 3×3 blur +
   resampling inflate the printed outline (nominal 0.13 units) to ~0.34
   measured, past any threshold that also accepts hand-drawn rings — every
   blank bubble classified as Circled. Fixed via the annulus feature (§5.5).
   Do not reintroduce radial-thickness classification.
- **`interiorNotFilled` cross shortcut failed**: two interior strokes ≥60°
   apart (erased pencil residuals, a single thick stroke) read as Crossed.
   Fixed by requiring protruding exterior strokes on both probes.
- **p95−p5 contrast failed**: dark content is <5% of a page; both
   percentiles sat on paper gray. Fixed to p99−p1.
- **HalfFillStroke at 0.47 units was a de-facto fill** (58% interior ink).
   Fixed to 0.26. If a future style tests "thick stroke" ambiguity, keep it
   ≤ ~0.30 radius-units.
- **OpenCV BUILD_LIST install quirk**: installing with
   `-DBUILD_LIST=core,imgproc,imgcodecs,calib3d` omits `libprotobuf` and
   `ade` artifacts that the generated `OpenCVModules.cmake` still
   references → `find_package(OpenCV)` fails with "imported target
   references file ... liblibprotobuf.a". Fix applied: build those targets
   (`cmake --build <build> --target libprotobuf ade`) and copy
   `build/3rdparty/lib/liblibprotobuf.a` + `libade.a` into
   `opencv/x64/mingw/staticlib/`. If OpenCV is ever rebuilt, redo this.
- **Manual g++ links of OpenCV static libs** need `-lole32 -luuid` and
   zlib *after* IlmImf (link order). Via CMake targets this is handled
   automatically.
- **Background shell commands with an explicit timeout get killed** — run
   long builds in the foreground (they auto-move to background after the
   wait) or without a timeout parameter.
- **A camera frame rotated 12° + 0.14 perspective puts page corners outside
   the canvas** — preprocessor correctly rejects with PaperTruncated. Test
   scenarios must keep the page in-frame (≤ ~10° / ≤ 0.06 on the default
   1500×2000 canvas).
- **Orientation limits (from the independent review)**: a page presented
   ~90° sideways is rejected with `PageOrientation` (edge-length aspect
   check, rotation-angle independent). A page presented **180° upside-down
   is geometrically undetectable** with the default symmetric corner
   calibration marks and is warped to an upside-down "successful" result —
   callers must present sheets roughly upright; content-based orientation
   detection (or asymmetric calibration marks in future templates) is
   future work. Crosses drawn entirely inside the bubble (strokes not
   protruding) classify as Uncertain, not Crossed — conservative by design.
- **Subagent reports are unreliable**: one claimed tests passed that were
   never registered in `tests/CMakeLists.txt` (M3), two ended with
   truncated/garbled reports (M4). Always verify: read the diff, build,
   run ctest yourself before committing.

## 8. Next actions (ordered)

1. **M5a — `src/capture` skeleton**: `ISheetImageSource` interface per
   ARCHITECTURE.md §4.5 + `FileImportSource` (enumerate image files from a
   directory, yield frames; PDF import can be deferred). Unit tests with
   the existing synthetic renderer writing temp PNGs (link
   `opencv_imgcodecs`; already built).
2. **M5b — wire a minimal end-to-end path**: file image → SheetPreprocessor
   → GeometryBubbleRecognizer → grading (`toQuestionMarks` field-copy, see
   `tests/recognition/test_pipeline.cpp` for the pattern). This can be a
   headless test first; UI wiring after.
3. **Camera backend decision (needs a real camera present)**: OpenCV
   `VideoCapture` requires rebuilding OpenCV with `videoio` (re-run the
   source build with the module added — remember the libprotobuf/ade fix)
   vs Qt Multimedia `QCamera` (no OpenCV rebuild; new Qt module
   dependency). Recommend trying Qt Multimedia first since OpenCV rebuild
   is ~30 min.
4. **M5c — `CameraSource`** + page tracking/duplicate prevention (spec
   §4.1: image-similarity or geometry-based tracking, not just delays).
5. **M6 — OCR** per `docs/OCR-EVALUATION.md`: download pinned models,
   ONNX Runtime via the C API (FindONNXRuntime.cmake exists), implement
   encoder/decoder greedy decode from the reference loop in the doc.
6. **M7 — storage (SQLite/QSettings) + CSV export (RFC 4180, UTF-8 BOM)**.
7. Along the way: DOCX answer-key parsing (§3.3 suggests ZIP + QXmlStreamReader),
   answer-sheet template authoring (§3.2 requires a user-facing layout
   configuration mechanism when the exam DOCX is unavailable — do not guess
   coordinates), session/rescan workflows (§8), UI results table (§7.2).

## 9. Git state

- Branch: `feature/project-foundation` (has never been merged to `main`;
  `main` sits at `d0d07ec` "init").
- HEAD: `007c237` "fix(recognition): close residual config-validation
  gaps from review verification". M4 review history: `7add793` (M4),
  `0f5ca15` (first review round), `007c237` (verification round).
- Working tree clean except untracked harness-injected
  `.opencode/skills/{grill-me,grilling,handoff}/` — leave them untracked.
- No stashes.

## 10. Important files (inspect first)

1. `PROJECT_SPEC.md` — the requirements contract (Vietnamese UI rules,
   MarkState semantics, scoring rules, workflow details).
2. `docs/ARCHITECTURE.md` — module map, dependency rules, milestone table,
   interface sketches (§4.5 capture, §4.6 recognition).
3. `docs/OCR-EVALUATION.md` — M6 approach + reference inference algorithm.
4. `CMakePresets.json` — the verified `windows-mingw` preset (paths,
   OpenCV_STATIC).
5. `src/recognition/include/.../geometry_bubble_recognizer.hpp` — the
   classifier's documented feature/threshold design (read before touching
   classification).
6. `tests/support/SyntheticSheet.hpp` — mark-style matrix and expected
   states; the ground truth for recognition tests.
7. `tests/recognition/test_pipeline.cpp` — the render→distort→preprocess→
   recognize→grade pattern that M5 should reuse.
8. `AGENTS.md` — persistent agent rules (no sandboxes, repo-only edits,
  delegation policy).
