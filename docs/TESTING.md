# Testing Strategy

Status: **24 CTest suites, all passing on the verified native Windows
MinGW toolchain** (the full table is §6; four suites are model-backed
and register only when `EXAM_SCANNER_VIETOCR_MODELS` is configured, so a
models-less checkout runs 20). Never verified: MSVC preset, Linux
presets, real cameras, real scanned sheets, real handwriting.

## 1. Principles

1. **Business logic is tested without infrastructure.** Grading rules,
   answer-key parsing, and recognition decisions are pure functions over
   value types — they must be testable with only a compiler and CTest.
2. **Images are fixtures, not mocks.** Imaging/recognition tests use
   checked-in fixture images plus *synthetically generated* sheets
   (rendered by a small helper from a layout description), giving exact
   ground truth and coverage of edge cases (skew, noise, ambiguous
   marks).
3. **The UI is smoke-tested, not unit-tested.** Qt Widgets code is kept
   thin (views delegate to modules); manual test checklists cover the
   workflows. A Qt Test-based GUI smoke test may be added later if
   regressions justify it.
4. **Every bug fix lands with a regression test** that fails before the
   fix.

## 2. Harness

- Tests are **plain C++ executables** using the dependency-free header
  `tests/support/TestMacros.hpp` (self-registering `EXAM_TEST_CASE`
  functions, `EXPECT_TRUE` / `EXPECT_EQ` macros) and registered with
  CTest.
- Rationale: the highest-value suites (grading, key parsing) target code
  with no Qt/OpenCV dependencies, so the harness deliberately requires
  nothing but a C++17 compiler. This also keeps the suite runnable in
  minimal CI images.
- Trade-off: no fixtures/parameterized tests/death tests. If the suite
  outgrows the macros, the agreed upgrade path is **GoogleTest via
  vcpkg** (or **Qt Test**, already implied by Qt). Migration is
  mechanical because tests are small executables; this swap requires a
  new dependency and therefore explicit approval.
- Conventions:
  - Target names: `test_<module>_<topic>` (e.g. `test_core_version`).
  - CTest names: `<module>.<topic>` (e.g. `core.version`).
  - One executable per topic keeps link times and failure isolation
    good; shared helpers go in `tests/support/`.

## 3. Test levels by module

| Module        | Level                | What is verified                                                       |
|---------------|----------------------|------------------------------------------------------------------------|
| `core`        | unit                 | value-type invariants, version plumbing (exists today)                 |
| `grading`     | unit (exhaustive)   | single/multi-choice classification rules, exact-set scoring per spec §6.1, wrong/blank/multiple marks, uncertain/invalid handling |
| `imaging`     | integration (fixtures) | deskew accuracy on synthetic skew, corner detection, layout validation, quality metrics, page tracking |
| `recognition` | integration (fixtures) | marked vs blank bubbles, threshold margins, ambiguous marks flagged, OCR golden reads, exam-paper line detection/layout/circles |
| `capture`     | unit + manual        | file import (formats, ordering); camera: manual checklist (device enumeration, frame grab) |
| `storage`     | integration          | INI-backed preferences round-trip (QSettings; **no database** — the contract forbids one) |
| `export`      | unit                 | CSV quoting (commas, quotes, newlines, unicode), formula-injection neutralization, column order, empty results |
| `ui`/`app`    | manual checklist     | workflow walkthroughs; kept in `docs/` when added                      |

Performance smoke test (M4+): processing one 12 MP sheet through
imaging + geometry recognition in < 2 s on the reference machine.

## 4. Running the tests

```bash
# Windows (from repo root, after configuring once; the verified toolchain)
cmake --preset windows-mingw
ctest --preset windows-mingw

# Linux
cmake --preset linux-debug
ctest --preset linux-debug

# Any platform, verbose single test
ctest --test-dir out/build/<preset> -R core.version --output-on-failure
```

## 5. Continuous integration (GitHub Actions)

`.github/workflows/ci.yml` runs on every push and pull request, plus manual
dispatch. One job mirrors the verified local toolchain exactly — it is a
rehearsal-confirmed pipeline, not an approximation:

- **Toolchain**: `windows-latest`, Qt 6.8.3 (`win64_mingw`) with Qt's MinGW
  13.1.0 tools, installed via `jurplel/install-qt-action` to `C:\Qt`.
  The `qtmultimedia` and `qtpdf` addon modules are installed alongside the
  base Qt archive (they are not included by default; `src/capture`
  requires `qtmultimedia`); `dir: 'C:/'` puts Qt at
  `C:\Qt\6.8.3\mingw_64` because the action appends `Qt` to `dir`.
- **Dependencies**: `scripts/ci/setup-windows-ci-deps.ps1` downloads,
  SHA-256-verifies and assembles everything under `out/ci-deps` (cached by
  `actions/cache`): the official ONNX Runtime 1.32.0 win-x64 release, the
  VietOCR `ocr-v1` models (det/encoder/decoder/json), and a static OpenCV
  4.14.0 MinGW build (`core,imgproc,imgcodecs`; source pinned to the
  4.14.0 tag + commit). Note `-DWITH_ADE=OFF`: with gapi excluded by
  the build list, OpenCV still exports an `ade` target whose library it
  never installs, and any consumer's `find_package(OpenCV)` then fails on
  the dangling reference.
- **Build/test**: the `windows-mingw-ci` CMake preset (dependency locations
  come from `CI_QT_PREFIX`/`CI_OPENCV_DIR`/`CI_ONNXRUNTIME_ROOT`/
  `CI_MODELS_ROOT` env vars instead of machine-local paths) with
  `EXAM_SCANNER_WARNINGS_AS_ERRORS=ON`; then the full CTest suite,
  including the model-backed suites — so all 24 suites run in CI.
- **CD**: on `v*` tags and manual dispatch the job also builds the portable
  bundle (`scripts/deploy-portable.ps1`, parameterized) and uploads it as an
  artifact; tags additionally publish a GitHub release with the zipped
  bundle.

The pipeline was rehearsed locally end-to-end (bootstrap from scratch into a
clean directory, configure/build/ctest with the CI preset) before the first
CI run. Linux runners are deliberately not covered: the linux presets have
never been verified (Windows-first platform strategy).

## 6. Current suite

| CTest name         | Executable              | Verifies                                        |
|--------------------|-------------------------|-------------------------------------------------|
| `core.version`     | `test_core_version`     | version string/number match the CMake project version |
| `support.framework`| `test_support_framework` | the test harness itself: failure counting, macro evaluation order |
| `core.answer_key`  | `test_core_answer_key`  | answer-key validation and normalization rules |
| `core.result`      | `test_core_result`      | StudentResult aggregates over per-question results |
| `grading.classify` | `test_grading_classify` | §5.1/§5.2 selection/classification rules |
| `grading.scoring`  | `test_grading_scoring`  | scoreQuestion and gradeStudent, error channel |
| `imaging.layout`   | `test_imaging_layout`  | SheetLayout validation (12 rules) |
| `imaging.preprocess` | `test_imaging_preprocess` | paper detection, quad ordering, warp, rejections |
| `imaging.quality`  | `test_imaging_quality`  | sharpness/brightness/contrast metrics and gates |
| `imaging.page_tracker` | `test_imaging_page_tracker` | page tracking: new/same/duplicate/uncertain verdicts, dark pages, handwriting |
| `session.scan`     | `test_session_scan`    | ScanSession manual identity workflow: completion, duplicates, failures, key/layout compatibility (model-free); identity validation — blank/whitespace manual identity is parked for confirmation and never archived, confirmation rejections keep the page pending, identities are trimmed before grading, lowercase answer keys construct successfully |
| `session.identity` | `test_session_identity` | ScanSession OCR identity mode: confident reads auto-complete, uncertain ones wait, stale/empty confirmations rejected (needs the VietOCR models; registered only when configured) |
| `recognition.classifier` | `test_recognition_mark_classifier` | mark-style classification against the fixture matrix |
| `recognition.pipeline` | `test_recognition_pipeline` | render → distort → preprocess → recognize → grade |
| `capture.file_import` | `test_capture_file_import` | file enumeration, error paths, full pipeline from files |
| `capture.camera_source` | `test_capture_camera_source` | camera listing and open-time error paths (no hardware required) |
| `recognition.ocr` | `test_recognition_ocr` | VietOCR line recognition: exact fixture reads, ink-crop, blank/uniform images, malformed configs (needs the models; registered only when configured) |
| `recognition.exam_layout` | `test_recognition_exam_layout` | M8 E3 layout reconstruction, model-free: marker/option parsing on synthetic pages (punctuation/case variance, anchored "Câu N" boundary, side-by-side options, noise lines) and every rejection rule (non-sequential numbers, missing/duplicate options, options before the first marker or above their marker, trailing-question rules; markers accept the OCR "Cau" no-diacritic variant) |
| `recognition.exam_circles` | `test_recognition_exam_circles` | M8 E4 circled-answer detection, model-free: colored-ink separation (blue/purple pens pass, black pen and blank pages produce nothing), construction-region geometry, wobbly-ring sweeps (40 seeds/colors/sizes), partial arcs → Uncertain, double circles → Uncertain, stray strokes → Uncertain, trailing-question handling, error paths |
| `recognition.detector` | `test_recognition_detector` | M8 E1 det.onnx text-line detection: open/bad-input errors, blank page, and the exam-fixture gate — ≥ 40 lines, valid boxes, ≥ 95% text-ink row and ≥ 90% pixel coverage, grayscale-vs-color parity (needs the models; registered only when configured) |
| `recognition.page_ocr` | `test_page_text_reader` | M8 E2 page text reader: detector boxes + VietOCR per line on the exam fixture — all "Câu 1–8" stems (anchored), header lines and pinned option texts with diacritics intact, exactly 8 option lines per letter A–D; plus the E3 end-to-end layout reconstruction (8 questions × A–D) and the E4 end-to-end circled-answer detection (8/8 answers, no uncertain questions; ink-erasure re-parse recorded as a measurement) (needs the models; registered only when configured) |
| `app.config`      | `test_app_config`      | the interim JSON exam-config loader: demo config round-trip, malformed JSON, key/layout incompatibilities, lowercase answer letters normalized to uppercase (out-of-range letters still rejected) |
| `app.settings`   | `test_app_settings`    | INI-backed preferences: empty defaults, cross-instance round-trip, raw INI format, defaults after removal |
| `exporter.csv`    | `test_exporter_csv`    | CSV export bytes: UTF-8 BOM, Vietnamese headers, RFC 4180 quoting, CRLF line endings, formula-injection neutralization (leading `= + - @` tab CR → `'` prefix), both error paths |

The M8 exam fixture `tests/fixtures/exam/sample-exam-page.png` is a 2x-scale
headless-Edge render of `samples/de-thi-hoa-10-hk1-2022-2023.md`, cropped to
content, rendered with **grayscale anti-aliasing** (`--disable-lcd-text`):
subpixel (ClearType) AA gives every text edge R≠G≠B fringes that no color
threshold can separate from pen ink, while a photographed printed page has
no such fringes. Regenerate after editing the sample with
`scripts/render-exam-fixture.ps1` (needs only the preinstalled Edge); the
expected strings pinned in `recognition.page_ocr` must be re-checked against
the new render.

## 7. Manual checklist — live camera (M5c)

Prerequisites: `configs/demo-12q-101-blank.png` (the print-ready blank
answer sheet of the demo exam; `demo-12q-101-example.png` shows the
perfect-score reference) printed on A4 at 100% / actual size, and the app
built (or the portable bundle from `scripts/deploy-portable.ps1`, which
includes the demo exam, the OCR models and both sheets). The camera
looks down at a desk; the paper is brighter than the surface, roughly
upright, and does not touch the frame border.

What the operator writes on the sheet: student name in the "Ho ten" box,
class in the "Lop" box (the demo layout prints the labels inside the
boxes — the OCR reads label + handwriting together, so the confirmation
dialog may open even for clean handwriting; that is the documented
demo-layout limitation), one filled pencil mark per question. The demo
answer key is A, B, C, D cycling over the 12 questions.

The camera suite cannot require hardware, so live delivery is verified by
hand against this list on a machine with a webcam (needs
`C:/Qt/6.8.3/mingw_64/bin` on `PATH` next to the app, or deployed Qt
DLLs):

1. `listCameras()` shows the attached camera; opening it via the UI
   reaches the first frame within a few seconds.
2. Live preview flows smoothly while a sheet is out of frame, in frame,
   and removed again.
3. Presenting a printed sheet of the loaded exam config: the paper
   border turns from red to green on classification, one confirmation
   sound per completed page, and the student appears in the results
   table.
4. Presenting the same sheet again shows the "already scanned" status
   and no second result row.
5. Tạm dừng freezes delivery; Tiếp tục resumes with the freshest frame;
   neither is reported as a camera error.
6. Unplugging the camera mid-session exhausts the source with a camera
   error; Kết nối lại camera with the device reattached resumes the
   same session without reprocessing completed pages.
7. The UI stays responsive throughout (no blocking on the event loop).
8. OCR identity (needs `--models`): a sheet with clearly legible
   handwriting completes without a dialog; hard-to-read handwriting
   opens the "Xác nhận thông tin học sinh" dialog (prefilled, OK stays
   disabled while a field is blank); confirming completes the student,
   cancelling drops the page and re-presenting the same sheet is then
   ignored until a different sheet passes. Swapping sheets behind an
   open dialog never grades the replacement page under the old
   identity.
9. Preferences: launch once, select a camera and load an exam config;
   launch again with no arguments — the remembered camera reconnects
   on its own and the remembered exam loads without the `--config`
   option. Export the summary CSV (Tệp → Xuất kết quả) and one
   student's detail CSV (context menu on a results row) and open both
   in a spreadsheet tool: Vietnamese headers render, UTF-8 BOM intact.
