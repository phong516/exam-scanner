# Template-Based Exam Scanning — Architecture and Roadmap

Date: 2026-12-29, **revised 2027-01-02** (marking-format update, §0).
This document is the **decision record and design** for the
product-direction change agreed with the user: the application
becomes an offline **exam scanning and grading system driven by
templates parsed from the teacher's own exam documents (PDF first)**.
It supersedes `docs/EXAM-PAPER-SCANNING.md` as the primary direction;
that document's M8 assets remain in the codebase and are repurposed here
(see §3).

Everything marked *verified* was inspected in the repository at branch
point `d5b6ca2` on 2026-12-29. Everything marked *planned* does not exist
in code yet and is sequenced by the roadmap in §7. No implementation
accompanied this document (per the agreed constraint: design first).

## 0. Revision 2027-01-02 — marking-format update (user-confirmed)

The user changed how students mark their answers (confirmed 2027-01-02,
superseding the 2026-12-28 M8 facts about circling letters):

1. Students mark answers **THPT-national-exam style: fill printed
   circles** (bubbles) on a **separate answer sheet** (phiếu trả lời
   with printed A/B/C/D circles per question). The questions stay on
   the exam paper; **the scanned/graded artifact is the answer sheet**.
2. Pens: **blue, purple, or pencil** — pencil is now a supported input,
   so the colored-ink separation lever (channel spread) is no longer
   the primary detection mechanism; recognition is color-agnostic
   geometry in known bubble regions.
3. The answer sheet **varies per exam** (school-provided forms), so the
   template architecture of this document stands unchanged — but the
   imported document becomes the **answer sheet**, not the question
   paper. The question paper is not needed for grading at all (the
   answer key is the teacher's, per §4.2).
4. Student identity stays **handwritten name/class** (OCR, unchanged
   M6 flow). The exam code is read from the sheet (format per sheet
   design; presentation to confirm — §9).

Consequences for the components (updated rows in §3) and the roadmap
(§7): the recognition engine is the existing M4 **bubble classifier**
(`GeometryBubbleRecognizer` + `MarkState` Empty/Circled/Filled/Crossed/
Uncertain — built and tested for exactly this marking, pencil
included), not the M8 circled-answer detector; the M8 E4 assets become
an optional legacy mode ("circle the letter on the exam paper");
template extraction (T3) targets answer-sheet PDFs, which are sparse,
regular grids — a simpler parsing problem than the dense exam paper;
and a student's marks usually fit one sheet (1–2 sides), collapsing the
multi-page accumulation problem.

## 1. The direction change in one paragraph

**Old (M1–M7):** a standardized bubble answer sheet, designed and
printed by the application, with a hand-authored JSON layout and printed
calibration marks.

**Old (M8, in progress):** students circle answers on the real exam
paper; the application reconstructs the page layout **at scan time, per
scanned page, via full-page OCR** (det.onnx text lines → VietOCR →
`reconstructExamLayout` → `detectCircledAnswers`).

**New (this document, as revised by §0):** the teacher imports the
**source answer-sheet document (PDF)** once, before any scanning. The
application parses it and builds reusable **templates**: a *common
template* (student name / class / exam-code regions shared across the
exam's answer-sheet family) and a *sheet template* per exam code
(question numbers and their A–D printed-bubble regions, answer key
attached). At scan time the application validates image quality,
aligns the scanned answer sheet to the template, reads the exam code,
selects the matching template, samples the **known** regions (OCR for
student information, the M4 bubble classifier for filled circles),
and grades against the teacher's answer key.

The essential difference is **where layout knowledge comes from and
when it is acquired**:

| | M8 (per-scan reconstruction) | New (template-based) |
|---|---|---|
| Layout source | OCR of the photographed, handwriting-covered page | Text + exact coordinates in the source PDF |
| When | Every scan, every student, every page | Once per exam code, at import |
| Input quality | Camera noise, skew, student ink over print | Clean digital text layer (or import-time OCR on a clean render) |
| Failure cost | Every misparsed page needs operator review | One extraction, verified once by the operator, reused |
| Scan-time work | Full-page detection + OCR + layout parse | Alignment + region sampling + code reading |

This is expected to be both more robust and faster per scan — layout
knowledge is read once from a clean digital source instead of being
re-derived from every noisy, ink-covered photograph — but that
expectation is unproven until T1 (PDF extraction), T5 (alignment) and
T9 (real-paper calibration) have run; the roadmap gates it
measurably.

## 2. Target workflow (phases A–F)

```
Phase A  Import the ANSWER-SHEET document (PDF) ─▶ document module ─▶
         ExamDocument (pages: text items with exact boxes; page
         reference renders). Revised 2027-01-02 (§0): the imported
         document is the answer sheet (phieu tra loi), not the question
         paper - the question paper is not needed for grading.

Phase B  Template extraction ─▶ template module
         CommonTemplate  (name / class / exam-code regions, shared
                          across the exam's answer-sheet family)
         SheetTemplate[code] (per page: question numbers and their
                          A/B/C/D BUBBLE regions; answer key attached)

Phase C  Scan a student answer sheet (per side):
         quality gates ─▶ reject/rescan if insufficient
         paper detection + COARSE perspective warp (canonical page
         size - code/template independent)

Phase D  Establish sheet context (per side):
         first side (header present): read exam code + student
           identity from the common-template regions (OCR)
           ─▶ select SheetTemplate[code]
           ─▶ missing/ambiguous/unknown code ─▶ manual confirmation,
               never guess
         second side: inherit code + identity from the session's
           current student; identify the side by matching against
           the template's page references; presented with no student
           context ─▶ operator
         (Handwritten name/class and the exam-code field are read once
         per student, on the first side, and inherited - never re-read.)

Phase E  Refine alignment against the selected template page's
         reference (measured error gate), then sample known regions
         only: answer marks via the M4 BUBBLE CLASSIFIER on template
         bubble regions — filled printed circles in blue/purple/pencil,
         color-agnostic geometry; crossed-out overrides fill; per-option
         outcomes SELECTED / BLANK / UNCERTAIN (MarkState Filled/
         Crossed/Empty/Uncertain). Multiple selected options are NOT a
         per-option state — they are classified per question in
         Phase F. Ambiguous marks stay UNCERTAIN; never guess.

Phase F  ONCE PER STUDENT, after all expected questions/sides are
         accumulated in the session: map answers to question IDs,
         classify per QuestionType with the existing grading rules
         (multiple selections: Answered for MultipleChoice, Invalid
         for SingleChoice), compare with the teacher's answer key,
         score. Review mechanism covers UNCERTAIN and INVALID
         questions.
```

Phases A-B run once per exam; C-E run per student sheet side; F runs once
per student when the key's question set is covered (or the operator
forces finalization). Answer sheets typically fit one page or one
double-sided sheet, so the multi-page accumulation problem of the
exam-paper mode mostly disappears. The bubble-sheet mode (M1-M7) is
**retained unchanged** as a secondary mode; nothing is deleted (see §3).

## 3. Current-state assessment (verified) — retain / adapt / defer

| Component | Verdict | Why |
|---|---|---|
| `core` (answer key, results, question types) | **Retain** | Source of truth unchanged: the teacher's CSV/typed key grades; `AnswerKey` validation/normalization fits as-is. Keys are **not** extracted from the exam PDF. |
| `grading` | **Retain** | Compare + score + status classification are layout-agnostic. |
| `imaging::SheetPreprocessor` | **Adapt** | Paper detection + quad + warp is the Phase C step 1. **Revised gap (2027-01-02):** the grayscale-only output mattered for the *circled-answer* detector (BGR/BGRA required); the bubble classifier runs on grayscale, so the color-preserving warp (T5) drops from a correctness requirement to a nice-to-have (keep it planned for the legacy mode and future ink-aware features). |
| `imaging::ImageQuality` | **Retain** | Phase C quality gates; thresholds are heuristic/synthetic-only and must be recalibrated on real frames (T9). **Audit note (2027-01-01):** currently exercised only by tests, not yet wired into the app's scan path — wiring it as the pre-scan quality gate is T5/T9 scope. |
| `imaging::PageTracker` | **Adapt (T8, simplified 2027-01-02)** | Duplicate prevention stays. The near-identical continuation-page problem mostly disappears: a student's marks fit one answer sheet (1–2 sides), so tracking stays student-scoped with at most a front/back page pair. |
| `imaging::SheetLayout` + validation | **Retain as-is** | **Revised (2027-01-02): this type was designed for exactly the new format** — `BubbleRegion` ellipses per question ARE the printed fill-circles of a national-style answer sheet; `StudentInfoBox` models the handwritten name/class/exam-code regions. The pivot now targets answer-sheet layouts natively. **Audit note (2027-01-01):** the four `calibrationMarks` are currently validation-only — no code detects or aligns to them (alignment warps from the paper quad); mark-based or content-based refinement is T5 scope (§6). |
| `recognition::VietOcrTextRecognizer` | **Retain** | Handwritten name/class OCR on the answer sheet (unchanged M6 flow) and exam-code OCR. Identity confidence threshold 0.75 measured, provisional. |
| `recognition::GeometryBubbleRecognizer` + the M4 `MarkState` classifier | **PROMOTE — primary recognition engine (2027-01-02)** | Built and tested for exactly the new marking style: filled circles in known bubble regions, `Empty/Circled/Filled/Crossed/Uncertain` per option with crossed-override (spec §5), pencil-capable, color-agnostic geometry. It already consumes `(deskewed, SheetLayout)` — i.e. template regions directly, no conversion layer needed. Calibrate thresholds on real pen/pencil fills (T9). |
| `recognition::TextLineDetector` (det.onnx) + `PageTextReader` | **Repurpose** | Import-time OCR for image-only answer-sheet PDFs (deferred past MVP) and an **alignment-verification fallback** at scan time. Answer sheets are sparse, regular grids, so even that fallback is rarely needed. |
| `recognition::reconstructExamLayout` (E3) | **Adapt, retargeted** | The never-guess parsing concept moves to answer-sheet import (T3): map printed question numbers and A–D letter labels to bubble positions. Answer sheets are far more regular than the exam papers the E3 rules were written for (line-start "Câu N" markers); the rules will be simpler and stricter. |
| `recognition::detectCircledAnswers` + `buildStudentInkMask` (E4) | **Demote to optional legacy mode (2027-01-02)** | Students no longer circle letters (superseded §0). The code and its 13-case suite are retained un-deleted for a possible "circle on the exam paper" exam format; it is no longer on the grading path. The colored-ink separation lever — and its black/pencil blind spot — stops being a constraint. |
| `session::ScanSession` | **Adapt (T8, simplified)** | Single-sheet (1–2 sides) per student fits the implemented single-page session closely; needs only front/back accumulation, runtime exam-code → template resolution, and the code-confirmation workflow (reuse the proven `IdentityNeeded`/`expectedPageId` pattern). |
| `app::exam_config` (interim JSON) | **Evolve (T4)** | Becomes the template-store format v2: common template + per-sheet templates + per-code answer keys. The demo bubble configs already model the target format — keep loading them (migration, not break). |
| `export` (CSV), `app` settings/prefs, `capture` | **Retain** | Unaffected by the pivot. |
| App-printed bubble sheets (`configs/demo-12q-*`, printable PNGs) | **Retain** | No longer "the other mode": app-printed sheets are simply the degenerate case of the template flow (template known by construction). Still usable for demos and testing. |
| M8 E4-real calibration | **Dropped from the critical path (2027-01-02)** | Was blocked on photographs of circled-letter papers; superseded by the fill-circle format. The equivalent T9 calibration now needs real filled answer sheets. |

**Explicitly no longer the primary approach:** reconstructing the answer
layout from an arbitrary scanned image at scan time (M8 E1–E4 as a
*grading* path), and — since 2027-01-02 (§0) — recognizing hand-drawn
rings around option letters. Both survive as import-time/fallback and
optional-legacy tooling; nothing is deleted.

## 4. Target architecture

### 4.1 New modules

```
src/
├── document/   (new, T2)  PDF → ExamDocument
│     QtPdf-backed parser: per page, ordered text items with exact
│     boxes (from the text layer) + a reference page render.
│     Depends on: core (value types), Qt Pdf. cv::Mat stays out of the
│     public interface (portability rule §7 of docs/ARCHITECTURE.md);
│     page renders cross the boundary as module-neutral image values.
├── template/   (new, T3/T4)  ExamDocument → templates; persistence
│     CommonTemplate, SheetTemplate, extraction (question/label text +
│     bubble geometry from the rendered page; never-guess rules in the
│     spirit of E3, simpler for the regular sheet grid), validation
│     (SheetLayout rules), JSON store. Template-owned region types use
│     imaging normalized coordinates.
│     Depends on: core, document, imaging (coordinate types) — NOT
│     recognition; the normalized template converts directly into an
│     imaging::SheetLayout for the bubble classifier; the
│     ExamLayout conversion for the legacy circled-letter mode lives
│     at the session/recognition boundary (see §4.2).
```

Existing modules change as follows:

- `imaging`: add a `PageAligner` (T5) that refines the warp against the
  template reference and reports a measured alignment error. The
  coarse warp (Phase C) is code-template independent; refinement
  (Phase E) runs only after the template page is known. A
  color-preserving warp mode is optional (nice-to-have, legacy mode).
- `recognition`: add exam-code region reading (T6); feed
  `GeometryBubbleRecognizer` with template-derived SheetLayouts (T7 —
  the classifier already consumes that type).
- `session`: 1–2-side sheet accumulation with first-side-scoped
  identity and exam code, side resolution and grading trigger (T8).
- `app`/`ui`: import & template-verification UI (T3), code-confirmation
  and review flows (T6/T8).

Dependency direction stays strictly downwards
(`core` ← `grading` ← `imaging` ← `recognition` ← `session` ← `ui`/
`app`; `document` and `template` slot in beside `imaging` as
`core`-dependent leaves). `session` does **not** depend on
`document`/`template`: the composition root (`app`) resolves the
template store and hands `session` the composed per-code values
(answer key + normalized page templates), preserving the
downward-only rule. No Qt in `core`/`grading`; expected failures
remain value error-structs.

### 4.2 Data model (planned; sketch names predate the 2027-01-02
revision — `Exam*Template` reads as `Sheet*Template` in §2, the shape
is unchanged)

```cpp
// template module (values only; normalized [0,1] page coordinates,
// same convention as imaging::SheetLayout)

struct CommonTemplate {          // one per answer-sheet family
    std::string familyId;       // e.g. the school's form for one exam
    double pageAspectRatio;
    // studentName / className / examCode regions, first side
    std::vector<imaging::StudentInfoBox> infoRegions;
    // provenance: source file, parser version, operator verification
};

struct ExamPageTemplate {        // one side of one exam code's sheet
    int pageIndex;
    // Template-owned region types: question number + printed A-D
    // BUBBLE regions (ellipses, imaging normalized coordinates -
    // imaging::BubbleRegion is the natural fit since the 2027-01-02
    // revision), NOT the recognition ExamLayout type: that uses
    // integer cv::Rect pixel boxes; templates are resolution-
    // independent and carry no OpenCV types.
    std::vector<ExamQuestionRegion> questions;
    // Reference render of this source-PDF page (from document module),
    // used by PageAligner for refinement and by the verification UI.
    // Stored/loaded, not re-parsed, at scan time.
    PageReference reference;
};

struct ExamTemplate {            // one exam code
    std::string examCode;
    core::AnswerKey key;         // the teacher's key: source of truth
    std::vector<ExamPageTemplate> pages;
    // provenance + status: Extracted → OperatorVerified (required
    // before any grading; never grade on an unverified template)
};

// Primary recognition path (2027-01-02 revision): the template's
// normalized BubbleRegion values convert directly into an
// imaging::SheetLayout, which GeometryBubbleRecognizer already
// consumes — no recognition-side conversion layer is needed.
// The ExamLayout conversion below remains only for the optional
// legacy "circle the letter" mode (detectCircledAnswers).
```

Key rules, carried over from the spec and made stronger:

1. The **common template is only reused after its regions are verified
   consistent across the imported variants** — never assumed
   (PROJECT_SPEC §18.2 in spirit).
2. The **answer key is the teacher's**, never derived by solving
   questions.
3. An exam-specific template is bound to exactly one exam code;
   coordinate reuse across codes is forbidden unless verified.
4. Templates carry provenance (source PDF hash, parser version) so a
   re-import can be detected and diffed.

### 4.3 Data flow (one student page; grading is once per student)

 ```
camera/import frame
 ─▶ quality gates (imaging::ImageQuality)          [Phase C]
 ─▶ paper detect + COARSE warp (SheetPreprocessor — canonical
    page size, no template needed yet)             [Phase C]
 ─▶ sheet context:                                  [Phase D]
      first side (header block found):
        code + identity OCR on common-template regions
        ├─ code confident ─▶ template = SheetTemplate[code]
        └─ missing/ambiguous/unknown ─▶ manual confirm (never guess)
      second side:
        inherit code+identity from the session's current student;
        match against template page references to identify the side
        └─ no student context ─▶ operator
 ─▶ PageAligner: refine warp vs template page reference  [Phase E]
      └─ measured error above gate ─▶ operator / rescan
 ─▶ GeometryBubbleRecognizer.recognize(deskewed, template
    SheetLayout): filled circles in blue/purple/pencil [Phase E]
 ─▶ accumulate per-question marks in the session    [Phase E]
 ─▶ when the key's question set is covered (or operator force):
      grade vs AnswerKey[code]                      [Phase F]
      ─▶ StudentResult (+ uncertain/invalid review flags)
```

Note the ordering constraints this diagram encodes: identity and exam
code are read **only on the first side** and inherited afterwards;
alignment **refinement** needs the selected template page, so it runs
after Phase D, on top of the code-independent coarse warp; grading runs
**once per student** on the accumulated marks (the existing
`gradeStudent` requires a mark entry for every key question — grading
per side would misreport partial sheets as `MissingQuestionMarks`).

## 5. PDF parsing — investigation, options, limitations

**Verified environment facts (updated 2027-01-02):**

- The Qt 6.8.3 `mingw_64` kit **includes the QtPdf module** (installed
  by the user after the 2026-12-29 check that found it missing):
  `QtPdf/QtPdfQuick/QtPdfWidgets` headers, `lib\cmake\Qt6Pdf`,
  `libQt6Pdf*.a` import libs and `Qt6Pdf*.dll` runtime — T1's local
  prerequisite is resolved. CI installs the same addon via the
  workflow's `qtpdf` module entry.
- Qt 6.8's `QPdfDocument` API provides `getAllText(page)` → text with
  bounding polygons, `getSelection(page, start, end)`,
  `getSelectionAtIndex`, `pagePointSize`, and `render(page, imageSize)`
  (verified against the Qt 6.8 documentation). QtPdf embeds Google's
  pdfium (BSD/Apache-2.0-licensed) and is part of Qt itself
  (LGPLv3 — the same obligation model as the Qt libraries already
  linked dynamically).

**Candidate libraries:**

| Option | License | Verdict |
|---|---|---|
| **QtPdf (Qt module wrapping pdfium)** | LGPLv3 (Qt) / BSD+Apache-2.0 (pdfium) | **Preferred.** Same toolchain, kit, and CI story as Qt itself; text-with-bounds + page rendering in one API; no new third-party dependency to build or vendor. Requires adding the module via the Qt Maintenance Tool (user approval) and the CI dependency script. |
| pdfium (direct C API) | BSD 3-clause / Apache-2.0 | Fallback if QtPdf proves insufficient (e.g., per-character box granularity or extraction-order problems). Heavier to integrate (prebuilt Windows binaries are MSVC-flavored; MinGW compatibility unverified). |
| PoDoFo | LGPL-2.0+ | Viable for text+structure but no page rendering, and pulls freetype/jpeg/png/zlib into the build. Only if both QtPdf and direct pdfium fail. |
| MuPDF | AGPL-3.0 | **Rejected** (license). |
| Poppler | GPL-2+ | **Rejected** (would force GPL on the whole app; Windows build complexity). |
| qpdf | Apache-2.0 | Too low-level (no text layout extraction). |

**T1 must verify before committing** (acceptance criteria in §7):

- per-run (ideally per-character) box quality from `getAllText` /
  `getSelectionAtIndex` on a Vietnamese answer-sheet PDF with
  diacritics; reliability of bubble-circle detection on the rendered
  page (vector-graphics vs image circles);
- reading order and line grouping on the real sample layout;
- whether markers ("Câu 1.", "A.") arrive as contiguous runs or split;
- rendered page images usable as alignment references.

**Supported documents (v1, explicit — revised 2027-01-02, §0):**

- **Answer-sheet PDFs with a text layer** (e.g., exported from
  Word/Excel by the school). The printed circles themselves are usually
  vector graphics or images, NOT text — so bubble positions come from a
  two-channel extraction: text items give question numbers and A–D
  letter labels with exact boxes; a geometric circle/contour detection
  pass over the clean page **render** gives the exact bubble ellipses,
  anchored to the nearest label. A digital render is a far cleaner
  input than any photograph, making this detection reliable and
  testable (T1 measures it).
- A4 portrait, Vietnamese, printed fill-circles per question
  (national-exam style).

**Explicitly unsupported / deferred (v1):**

- **Image-only (scanned) answer-sheet PDFs** — no text layer. Deferred:
  an import-time OCR path exists in principle (TextLineDetector +
  PageTextReader on `render()` output), but it is out of the MVP.
- **DOCX** — deferred until the PDF pipeline is stable; users convert
  to PDF externally in the meantime.
- Encrypted PDFs, non-A4 page sizes, rotated pages, free-form answer
  areas without printed circles. These **reject with an explicit error
  for operator review** — the never-guess rule applies to import
  exactly as to scanning.

## 6. Alignment design (Phase C) — investigation notes

The app-printed demo sheets had printed calibration marks;
school-provided answer sheets have **none**, so alignment must be
content-based:

1. **Step 1 (exists):** `SheetPreprocessor` detects the paper quad and
   warps to a canonical page. Normalized template coordinates survive
   scale. This coarse warp is **code- and template-independent** — it
   must run before the exam code is read, because the code region lives
   in common-template (normalized) coordinates on the coarsely warped
   page. (A color-preserving warp is nice-to-have since the 2027-01-02
   revision — the bubble classifier runs on grayscale — but keep it
   planned for the legacy circled-letter mode.)
2. **Step 2 (new, T5):** after the template page is selected (Phase D),
   refine the warp against that template page's reference render (from
   the source PDF). Candidates:
   - **Text-line correspondence:** run the existing det.onnx
     `TextLineDetector` on the warped page, match detected line boxes
     to the template's known text-line boxes (the PDF gives exact
     positions), estimate a residual homography from ≥4 correspondences
     (`cv::findHomography`; note calib3d is in the local OpenCV build
     but **not** in the CI build, which is `core,imgproc,imgcodecs` —
     either align the builds or solve the DLT least-squares in ~50
     lines of our own code).
   - **Feature matching** (ORB + RANSAC): would need `features2d`
     added to the OpenCV build — a dependency change requiring
     approval; only if text-line correspondence underperforms.
   - Ink from students partially occludes print, but line *boxes* and
     printed bubble outlines (not glyphs) are robust targets, and the
     coarse warp already removes most of the distortion.

**Acceptance is a measured gate, not a feeling**: on synthetic warped
sheet fixtures (the existing fixture-render machinery), ≥95% of bubble
region centers must land within a fixed tolerance (≤ half a bubble
radius) after refinement; sheets below the gate reject for operator review.

## 7. Roadmap (T-series) with acceptance criteria

Old→new mapping first (updated 2027-01-02 for the marking-format change):

| Old milestone | New home |
|---|---|
| M1–M7 (foundation → bubble mode) | **The recognition core is now the PRIMARY engine again (§0)**: GeometryBubbleRecognizer + MarkState classifier drive Phase E; app-printed sheets are the degenerate template case |
| M8 E1 det.onnx detector | Retained: import-time OCR path (post-MVP) + alignment verification |
| M8 E2 PageTextReader | Retained: same |
| M8 E3 layout reconstruction | Adapted: never-guess parsing concept moves to answer-sheet import (T3), with simpler/sterner rules for the regular sheet grid |
| M8 E4 circled-answer detection | **Demoted to optional legacy mode (§0/§3)** — students fill circles now; code and suite retained un-deleted |
| M8 E5 identity from "Họ và tên" | T7 (identity stays handwritten on the answer sheet) |
| M8 E6 answer-key CSV import | T4 |
| M8 E7 multi-page students | T8, much simplified (1–2 sides per student sheet) |
| M8 E8 integration/hardware pass | T8/T9 |

| ID | Deliverable | Acceptance criteria (measurable) | Needs user |
|----|-------------|----------------------------------|------------|
| T0 | This decision record + doc updates (revised 2027-01-02 for §0) | Docs consistent; no code changed | — (done) |
| T1 | QtPdf spike: parse + render the sample **answer-sheet** PDF | Question numbers and A–D letter labels located with exact boxes; diacritics intact; page render produced; bubble circles detected on the render and anchored to labels (vector-vs-image circle behavior measured); per-run/per-char box quality measured; go/no-go recorded vs direct pdfium | Approve Qt Maintenance Tool change (add QtPdf); provide a real answer-sheet PDF |
| T2 | `document` module: `ExamDocument` model + parser + fixture tests | Suite `document.parse`: good/multi-page/image-only/encrypted fixtures; image-only and encrypted produce explicit unsupported errors; boxes round-trip into the model |
| T3 | `template` module: extraction + verification overlay | Extraction from the T1 fixture yields a validated template (SheetLayout rules; every question gets exactly A–D bubble regions); wrong-format sheets reject with explicit errors; **operator visual verification overlay required before a template becomes usable**; common-template regions flagged inconsistent across codes when they differ |
| T4 | Template store v2 + answer-key import | JSON round-trip suite; per-code keys attach; demo bubble configs still load (migration); CSV key import + typed dialog (E6 scope) |
| T5 | `PageAligner` (+ optional color warp) | Alignment suite on synthetic warped sheet fixtures with the numeric gate from §6; the existing grayscale path stays the default; color mode optional for the legacy circled-letter mode |
| T6 | Exam-code identification + template selection | Region OCR reads codes on synthetic scans of ≥2 codes of one exam; correct template selected; missing/ambiguous/unknown routes to a manual confirmation dialog; **never grades on an unverified/guessed template** (test proves it) |
| T7 | Template-driven extraction | Identity OCR from template regions (first side only, inherited for the second side); **GeometryBubbleRecognizer on template bubble regions** — the existing classifier suites stay green on template-derived layouts; per-option SELECTED/BLANK/UNCERTAIN outcomes all reachable; multi-selection classified by QuestionType via the existing grading rules (valid for MultipleChoice, Invalid for SingleChoice) and preserved to the result model |
| T8 | Session/UI integration | 1–2-sided sheet accumulation with first-side-scoped identity/code inheritance; student-scoped duplicate tracking; review workflow for uncertain and invalid questions; grading strictly once per student on the accumulated marks; fake-source pipeline test (outstanding since M5); results + CSV export re-verified; manual checklist drafted |
| T9 | Real-sample calibration + hardware pass | Bubble-classifier thresholds (fill ratio, pencil vs pen ink), identity confidence, quality gates and alignment tolerance recalibrated on the user's real filled answer sheets; honest error-rate report; manual checklist executed on real sheets | Provide photos of real filled answer sheets under the camera + the real answer-sheet PDFs |

**MVP scope (T1–T8):** one exam family's answer-sheet form, text-layer
PDF, few exam codes, **filled printed circles in blue/purple/pencil**,
A4 portrait, 1–2 sides, camera + file import, grading with uncertain
review, CSV export.

**Deferred beyond MVP (still final-product requirements where the spec
names them, sequenced after the template MVP):** DOCX import;
image-only PDF import-OCR; the legacy "circle the letter" exam mode
(E4 assets, kept compiling and tested); rescan workflow (spec §8);
calibration UI (spec §11); official THPT score formula. Deferral is a
sequencing decision, not a scope cut.

## 8. Risks (ranked) and mitigations (revised 2027-01-02)

1. **Bubble extraction from answer-sheet PDFs** — the printed circles
   are usually vector graphics or images, not text: text extraction
   gives labels but not bubble geometry. Mitigation: detect circles on
   the clean digital render (T1 measures reliability); anchored to
   question/letter labels; never-guess rejection for sheets whose
   circles cannot be located confidently.
2. **QtPdf availability** (installer module for the local kit + CI) —
   needs user approval and a CI dependency-script change; direct
   pdfium is the fallback.
3. **Fill-detection thresholds on real marking** — the classifier is
   tuned on synthetic/rendered marks; real blue/purple/pencil fills,
   partial fills and erasures must be calibrated on real sheets (T9)
   before product claims.
4. **Alignment precision without calibration marks** — measured gates
   (T5); label/bubble correspondence preferred over new dependencies;
   operator review below the gate.
5. **Exam-code presentation on the answer sheet** (printed vs
   handwritten, digit count, where) — to confirm from a real sheet;
   T6 needs it.
6. **Print fidelity**: physical sheets must be printed from the same
   PDF at 100% scale; "fit to page" distortion must stay within the
   alignment tolerance — document as an operator requirement;
   alignment refinement absorbs small residuals.
7. **Answer-sheet variety** ("varies per exam") — each new form needs
   its own template import + operator verification; the common
   template is only reused after regions are verified consistent
   (T3), never assumed.
8. **PageTracker on same-form sheets** — different students' answer
   sheets of one exam are identical in print and differ only in ink;
   duplicate prevention must be student-scoped (T8), as before but on
   a single-sheet basis.
9. **Multi-page interleaving** (front/back of a double-sided sheet) —
   bounded to 2 sides; operator-forced finalization covers ambiguity.

## 9. Open design decisions (user input required; revised 2027-01-02)

1. ~~Approve adding the QtPdf module~~ **RESOLVED 2027-01-02**: the user
   installed the Qt Pdf addon into the Qt 6.8.3 `mingw_64` kit
   (verified: headers, CMake config, import libs, DLLs); CI installs
   it via the workflow's `qtpdf` module. No approval outstanding.
2. **Provide a real answer-sheet PDF** (the form the school actually
   uses, ideally all variants of one exam) plus the answer-key files —
   T1/T3/T9 input. The user will send it later. **Stopgap agreed:** T1
   can start against a synthetic national-style answer-sheet PDF
   generated offline, and swap in the real form when it arrives.
3. **Provide photos of real filled sheets** — T9 calibration input.
   (Note: image attachments do not reach the agent in this chat; save
   them as files into the repository, e.g. `samples/photos/` or
   `tests/fixtures/sheets/`, and give the paths — they become
   calibration fixtures and can be inspected by image-capable
   subagents.)
4. **Confirm the exam-code presentation on the answer sheet**: printed
   or handwritten, digit count, and where the field sits on the form.
5. **Confirm the name/class fields on the sheet** — printed label lines
   ("Họ và tên: ...") like the exam paper, or boxed fields; this shapes
   the common-template regions.
6. **How many sides** the school's form has for a full exam (single A4
   side vs double-sided) — bounds the T8 accumulation.
7. Whether image-only PDF support (import-time OCR) should be
   prioritized after the MVP or left indefinitely deferred.

(The answer-key input format is already decided — CSV plus a typed
dialog first, XLSX/DOCX later — confirmed 2026-12-28 and recorded in
PROJECT_SPEC §3.1; it is not an open decision. The former
"bubble-sheet mode fate" question is resolved by the 2027-01-02
revision: the bubble recognizer IS the primary engine, and
app-printed sheets are a supported special case.)

## 10. Testing additions (to docs/TESTING.md when implemented)

- `document.parse` — parser + model, fixture PDFs (T2).
- `template.extract` / `template.store` — extraction rules, validation,
  JSON round-trip, migration (T3/T4).
- `imaging.align` — numeric alignment gates on warped fixtures (T5).
- `session.exam_code` — code reading, selection, never-guess proofs (T6).
- `recognition.classifier` / `recognition.pipeline` extension —
  template-derived layouts through the existing bubble classifier
  (T7); pen/pencil fill fixtures beyond the existing pencil set.
- `session.scan` extension — 1–2-side accumulation, student-scoped
  duplicates (T8).
- All image-recognition tests remain camera-free; fixtures are rendered
  offline exactly as today.
