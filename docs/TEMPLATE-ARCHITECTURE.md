# Template-Based Exam Scanning — Architecture and Roadmap

Date: 2026-12-29. This document is the **decision record and design** for
the product-direction change agreed with the user: the application
becomes an offline **exam scanning and grading system driven by
templates parsed from the teacher's own exam documents (PDF first)**.
It supersedes `docs/EXAM-PAPER-SCANNING.md` as the primary direction;
that document's M8 assets remain in the codebase and are repurposed here
(see §3).

Everything marked *verified* was inspected in the repository at branch
point `d5b6ca2` on 2026-12-29. Everything marked *planned* does not exist
in code yet and is sequenced by the roadmap in §7. No implementation
accompanied this document (per the agreed constraint: design first).

## 1. The direction change in one paragraph

**Old (M1–M7):** a standardized bubble answer sheet, designed and
printed by the application, with a hand-authored JSON layout and printed
calibration marks.

**Old (M8, in progress):** students circle answers on the real exam
paper; the application reconstructs the page layout **at scan time, per
scanned page, via full-page OCR** (det.onnx text lines → VietOCR →
`reconstructExamLayout` → `detectCircledAnswers`).

**New (this document):** the teacher imports the **source exam document
(PDF)** once, before any scanning. The application parses it and builds
reusable **templates**: a *common template* (student name / class / exam
code regions shared across exam variants) and an *exam-specific
template* per exam code (question and A–D option regions, question-to-
option mapping, answer key). At scan time the application validates
image quality, aligns the scanned page to the template, reads the exam
code, selects the matching template, samples the **known** regions
(OCR for student information, colored-ink geometry for circled
answers), and grades against the teacher's answer key.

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
Phase A  Import exam PDF ──▶ document module ──▶ ExamDocument
         (pages: text items with exact boxes; page reference renders)

Phase B  Template extraction ──▶ template module
         CommonTemplate  (name / class / exam-code regions, shared)
         ExamTemplate[code] (per page: question + option regions,
                             question→option mapping; answer key)

Phase C  Scan a student page (per page):
         quality gates ─▶ reject/rescan if insufficient
         paper detection + COARSE perspective warp (color-preserving,
         canonical page size — code/template independent)

Phase D  Establish page context (per page):
         page 1 (header block present): read exam code + student
           identity from the common-template regions (OCR)
           ──▶ select ExamTemplate[code]
           ──▶ missing/ambiguous/unknown code ─▶ manual confirmation,
               never guess
         continuation page: inherit code + identity from the session's
           current student; identify WHICH template page by matching
           against that template's page references; presented with no
           student context ─▶ operator
         (The MÃ ĐỀ box and handwritten name/class exist on page 1
         only — confirmed workflow fact; they are read once per
         student and inherited, never re-read per continuation page.)

Phase E  Refine alignment against the selected template page's
         reference (measured error gate), then sample known regions
         only: answer marks via colored-ink circle detection on
         template option regions. Per-option outcomes:
         SELECTED / BLANK / UNCERTAIN. Multiple selected options are
         NOT a per-option state — they are classified per question in
         Phase F. Ambiguous marks stay UNCERTAIN; never guess.

Phase F  ONCE PER STUDENT, after all expected questions/pages are
         accumulated in the session: map answers to question IDs,
         classify per QuestionType with the existing grading rules
         (multiple selections: Answered for MultipleChoice, Invalid
         for SingleChoice), compare with the teacher's answer key,
         score. Review mechanism covers UNCERTAIN and INVALID
         questions.
```

Phases A–B run once per exam; C–E run per student page; F runs once
per student when the key's question set is covered (or the operator
forces finalization). The bubble-sheet mode (M1–M7) is **retained
unchanged** as a secondary mode; nothing is deleted (see §3).

## 3. Current-state assessment (verified) — retain / adapt / defer

| Component | Verdict | Why |
|---|---|---|
| `core` (answer key, results, question types) | **Retain** | Source of truth unchanged: the teacher's CSV/typed key grades; `AnswerKey` validation/normalization fits as-is. Keys are **not** extracted from the exam PDF. |
| `grading` | **Retain** | Compare + score + status classification are layout-agnostic. |
| `imaging::SheetPreprocessor` | **Adapt** | Paper detection + quad + warp is the Phase C step 1. **Verified gap:** it outputs 8-bit *grayscale* (`sheet_preprocessor.hpp`), while `detectCircledAnswers` requires BGR/BGRA (`exam_circle_detector.hpp`: grayscale is `BadInputImage`). The exam pipeline needs a color-preserving warp output (T5). |
| `imaging::ImageQuality` | **Retain** | Phase C quality gates; thresholds are heuristic/synthetic-only and must be recalibrated on real frames (T9). **Audit note (2027-01-01):** currently exercised only by tests, not yet wired into the app's scan path — wiring it as the pre-scan quality gate is T5/T9 scope. |
| `imaging::PageTracker` | **Adapt (T8)** | Duplicate prevention stays, but continuation pages of different students are near-identical in print and differ only in ink; tracking must become student-scoped. The all-styles fixture was already a poor proxy (HANDOFF §4.4). |
| `imaging::SheetLayout` + validation | **Retain/extend** | The normalized-coordinate contract ([0,1] page space, aspect ratio, 12 validation rules) is exactly the right vocabulary for templates; `StudentInfoBox` already models name/class/code regions. **Audit note (2027-01-01):** the four `calibrationMarks` are currently validation-only — no code detects or aligns to them (alignment warps from the paper quad); mark-based or content-based refinement is T5 scope (§6). |
| `recognition::VietOcrTextRecognizer` | **Retain** | Page-1 student-info OCR (name, class) and exam-code OCR. Identity confidence threshold 0.75 measured, provisional. |
| `recognition::TextLineDetector` (det.onnx) + `PageTextReader` | **Repurpose** | Primary use becomes **import-time OCR for image-only PDFs** (deferred past MVP) and an **alignment-verification fallback** at scan time. Per-scan full-page OCR is no longer the primary grading path. |
| `recognition::reconstructExamLayout` (E3) | **Adapt** | The marker rules (line-start "Câu N", 1–3 digits, A–D + '.', never-guess rejection) are the Phase A/B parsing rules — run on **PDF text items** (cleaner than OCR text, exact boxes) instead of OCR lines. Same semantics, better input. |
| `recognition::detectCircledAnswers` + `buildStudentInkMask` (E4) | **Retain** | The core of Phase E. It consumes a pixel-space `ExamLayout` (integer `cv::Rect` boxes); the template module stores **normalized** regions and a composition step converts them to an `ExamLayout` scaled to the warped page (see §4.2), so the detector and its 13-case suite carry over with a new layout source. Calibration constants remain synthetic-only until T9 (real photos still awaited). |
| `session::ScanSession` | **Adapt (T8)** | Verified limitations: single-page-per-student scope; constructed per `(AnswerKey, SheetLayout)` pair. Needs: multi-page accumulation (was M8 E7 anyway), runtime exam-code → template resolution, code-confirmation workflow (reuse the proven `IdentityNeeded`/`expectedPageId` pattern). |
| `app::exam_config` (interim JSON) | **Evolve (T4)** | Becomes the template-store format v2: common template + per-code templates + per-code answer keys. The demo bubble configs must keep loading (migration, not break). |
| `export` (CSV), `app` settings/prefs, `capture` | **Retain** | Unaffected by the pivot. |
| Bubble-sheet mode (`GeometryBubbleRecognizer`, demo configs, printable sheets) | **Retain as secondary** | Working, tested, reviewed. Not deleted; UI placement is an open decision (§9). |
| M8 E4-real calibration | **Folds into T9** | Still blocked on the user's photographs of real filled-in pages. |

**Explicitly no longer the primary approach:** reconstructing the answer
layout from an arbitrary scanned image at scan time (M8 E1–E4 as a
*grading* path). The same code survives as import-time/fallback tooling.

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
│     CommonTemplate, ExamTemplate, extraction (marker rules adapted
│     from E3), validation (extended SheetLayout rules), JSON store.
│     Template-owned region types use imaging normalized coordinates.
│     Depends on: core, document, imaging (coordinate types) — NOT
│     recognition; the normalized-template → pixel ExamLayout
│     conversion for detectCircledAnswers lives at the session/
│     recognition boundary (see §4.2).
```

Existing modules change as follows:

- `imaging`: add a color-preserving warp mode to `SheetPreprocessor`
  (T5) and a `PageAligner` (T5) that refines the warp against the
  template reference and reports a measured alignment error. The
  coarse warp (Phase C) is code-template independent; refinement
  (Phase E) runs only after the template page is known.
- `recognition`: add exam-code region reading (T6); feed
  `detectCircledAnswers` from template-derived layouts (T7).
- `session`: multi-page accumulation with page-1-scoped identity and
  exam code, template-page resolution and grading trigger (T8).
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

### 4.2 Data model (planned)

```cpp
// template module (values only; normalized [0,1] page coordinates,
// same convention as imaging::SheetLayout)

struct CommonTemplate {          // one per exam family
    std::string familyId;        // e.g. "de-thi-hoa-10-hk1-2022-2023"
    double pageAspectRatio;
    // studentName / className / examCode regions, page 1
    std::vector<imaging::StudentInfoBox> infoRegions;
    // provenance: source file, parser version, operator verification
};

struct ExamPageTemplate {        // one page of one exam code
    int pageIndex;
    // Template-owned region types: question number + marker box +
    // options, all in imaging normalized coordinates
    // (imaging::NormalizedRect). NOT the recognition ExamLayout type:
    // ExamQuestionLayout uses integer cv::Rect pixel boxes; templates
    // are resolution-independent and carry no OpenCV types.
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

// At the session/recognition boundary, a helper converts one
// ExamPageTemplate into a recognition::ExamLayout for the CURRENT
// warped page (boxes scaled by the page pixel size), so
// detectCircledAnswers runs unchanged on template-derived layouts.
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
 ─▶ paper detect + COARSE COLOR warp (SheetPreprocessor — canonical
    page size, no template needed yet)             [Phase C]
 ─▶ page context:                                  [Phase D]
      page 1 (header block found):
        code + identity OCR on common-template regions
        ├─ code confident ─▶ template = ExamTemplate[code]
        └─ missing/ambiguous/unknown ─▶ manual confirm (never guess)
      continuation page:
        inherit code+identity from the session's current student;
        match against template page references to identify the page
        └─ no student context ─▶ operator
 ─▶ PageAligner: refine warp vs template page reference  [Phase E]
      └─ measured error above gate ─▶ operator / rescan
 ─▶ detectCircledAnswers(color page, ExamLayout converted from the
    template page)                                 [Phase E]
 ─▶ accumulate per-question marks in the session    [Phase E]
 ─▶ when the key's question set is covered (or operator force):
      grade vs AnswerKey[code]                      [Phase F]
      ─▶ StudentResult (+ uncertain/invalid review flags)
```

Note the ordering constraints this diagram encodes: identity and exam
code are read **only on page 1** and inherited afterwards; alignment
**refinement** needs the selected template page, so it runs after
Phase D, on top of the code-independent coarse warp; grading runs
**once per student** on the accumulated marks (the existing
`gradeStudent` requires a mark entry for every key question — grading
per page would misreport partial pages as `MissingQuestionMarks`).

## 5. PDF parsing — investigation, options, limitations

**Verified environment facts (2026-12-29):**

- The installed Qt 6.8.3 `mingw_64` kit does **not** include the QtPdf
  module (no `QtPdf` headers, no `Qt6Pdf*` libs).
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

- per-text-run (ideally per-character) box quality from `getAllText` /
  `getSelectionAtIndex` on a Vietnamese exam PDF with diacritics;
- reading order and line grouping on the real sample layout;
- whether markers ("Câu 1.", "A.") arrive as contiguous runs or split;
- rendered page images usable as alignment references.

**Supported documents (v1, explicit):**

- PDFs **with a text layer** (e.g., exported from Microsoft Word) —
  the normal case for school exams.
- A4 portrait, Vietnamese, "Câu N." question markers and A–D option
  lines per the sample-exam family
  (`samples/de-thi-hoa-10-hk1-2022-2023.md`).

**Explicitly unsupported / deferred (v1):**

- **Image-only (scanned) PDFs** — no text layer. Deferred: an
  import-time OCR path exists in principle (TextLineDetector +
  PageTextReader on `render()` output — a clean render, far better
  input than a photographed page), but it is out of the MVP.
- **DOCX** — deferred until the PDF pipeline is stable; users convert
  to PDF externally in the meantime (the shared ZIP+XML machinery
  remains a possible later milestone).
- Encrypted PDFs, non-A4 page sizes, rotated pages, two-column
  layouts, option formats that don't match the marker rules. These
  **reject with an explicit error for operator review** — the
  never-guess rule applies to import exactly as to scanning.

## 6. Alignment design (Phase C) — investigation notes

The bubble sheets had printed calibration marks; real exam papers have
**none**, so alignment must be content-based:

1. **Step 1 (exists):** `SheetPreprocessor` detects the paper quad and
   warps to a canonical page. Normalized template coordinates survive
   scale. This coarse warp is **code- and template-independent** — it
   must run before the exam code is read, because the code region lives
   in common-template (normalized) coordinates on the coarsely warped
   page. **But the warp must keep color** (verified gap, §3) because
   answer-mark recognition is color-based.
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
   - Ink from students partially occludes print, but line *boxes* (not
     glyphs) are robust targets, and hand-drawn circles are larger
     than letters, giving geometric tolerance.

**Acceptance is a measured gate, not a feeling**: on synthetic warped
fixtures (the existing fixture-render machinery), ≥95% of option-letter
core centers must land within a fixed tolerance (≤ half a line height)
after refinement; pages below the gate reject for operator review.

## 7. Roadmap (T-series) with acceptance criteria

Old→new mapping first:

| Old milestone | New home |
|---|---|
| M1–M7 (foundation → bubble mode) | Retained as-is; bubble mode is the secondary mode |
| M8 E1 det.onnx detector | Retained: import-time OCR path (post-MVP) + alignment verification |
| M8 E2 PageTextReader | Retained: same |
| M8 E3 layout reconstruction | Adapted: marker rules become the T3 template-extraction parser (input = PDF text) |
| M8 E4 circle detection | Retained: core of Phase E (T7), fed by template layouts; real-photo calibration → T9 |
| M8 E5 identity from "Họ và tên" | T7 |
| M8 E6 answer-key CSV import | T4 |
| M8 E7 multi-page students | T8 |
| M8 E8 integration/hardware pass | T8/T9 |

| ID | Deliverable | Acceptance criteria (measurable) | Needs user |
|----|-------------|----------------------------------|------------|
| T0 | This decision record + doc updates | Docs consistent; no code changed | — (done) |
| T1 | QtPdf spike: parse + render the sample exam PDF | All "Câu N" markers and A–D option lines located with boxes on every page; diacritics intact; page render produced; per-run/per-char box quality measured; go/no-go recorded vs direct pdfium | Approve Qt Maintenance Tool change (add QtPdf); provide the full real exam PDF |
| T2 | `document` module: `ExamDocument` model + parser + fixture tests | Suite `document.parse`: good/multi-page/image-only/encrypted fixtures; image-only and encrypted produce explicit unsupported errors; boxes round-trip into the model |
| T3 | `template` module: extraction + verification overlay | Extraction from the T1 fixture yields a validated template (extended SheetLayout rules); wrong-format PDFs reject with explicit errors; **operator visual verification overlay required before a template becomes usable**; common-template regions flagged inconsistent across codes when they differ |
| T4 | Template store v2 + answer-key import | JSON round-trip suite; per-code keys attach; demo bubble configs still load (migration); CSV key import + typed dialog (E6 scope) |
| T5 | Color-preserving warp + `PageAligner` | Preprocessor color mode (suite extension); alignment suite on synthetic warped fixtures with the numeric gate from §6; grayscale-only path still passes its old tests |
| T6 | Exam-code identification + template selection | Region OCR reads codes on synthetic scans of ≥2 codes of one exam; correct template selected; missing/ambiguous/unknown routes to a manual confirmation dialog; **never grades on an unverified/guessed template** (test proves it) |
| T7 | Template-driven extraction | Identity OCR from template regions (page 1 only, inherited for continuation pages); `detectCircledAnswers` fed by template-converted layouts: existing 13-case suite green + new template-fed cases; per-option SELECTED/BLANK/UNCERTAIN outcomes all reachable; multi-selection classified by QuestionType via the existing grading rules (valid for MultipleChoice, Invalid for SingleChoice) and preserved to the result model |
| T8 | Session/UI integration | Multi-page student accumulation with page-1-scoped identity/code inheritance; student-scoped duplicate tracking; review workflow for uncertain and invalid questions; grading strictly once per student on the accumulated marks; fake-source pipeline test (outstanding since M5); results + CSV export re-verified; manual checklist drafted |
| T9 | Real-sample calibration + hardware pass | Constants (ink thresholds, identity confidence, quality gates, alignment tolerance) recalibrated on the user's real photos/papers; honest error-rate report; manual checklist executed on real papers | Provide photos of real filled pages under the camera + real multi-code exam PDFs |

**MVP scope (T1–T8):** one exam family, text-layer PDF, few exam codes,
blue/purple pens, A4 portrait, ≤3 pages, camera + file import, grading
with uncertain review, CSV export. Circle marks are the recognized
mark style; a filled or crossed-out option in exam mode presents as
ink without a confident ring → **Uncertain** → operator review
(honest, never-guessed), not a silent selection.

**Deferred beyond MVP (still final-product requirements from the spec,
sequenced after the template MVP):** DOCX import; image-only PDF
import-OCR; black/pencil ink (color separation cannot see it —
documented limitation of the E4 detector); filled/crossed-out mark
*classification* in exam mode (spec §5 requires it for the product;
bubble mode already classifies it); rescan workflow (spec §8);
calibration UI (spec §11); official THPT score formula; bubble-mode
hardware pass. Deferral is a sequencing decision, not a scope cut.

## 8. Risks (ranked) and mitigations

1. **PDF text-layer fidelity** (markers split across runs, reading
   order, diacritics, chemistry tables/vector figures) — gated by T1 on
   the *real* sample before anything is built on top; never-guess
   rejection with explicit operator review.
2. **QtPdf availability** (installer module for the local kit + CI) —
   needs user approval and a CI dependency-script change; direct
   pdfium is the fallback.
3. **Alignment precision without calibration marks** — measured gates
   (T5); text-line correspondence preferred over new dependencies;
   operator review below the gate.
4. **Color-preserving warp** (verified preprocessor gap) — T5; small,
   well-tested change but it touches the most battle-tested component.
5. **Exam-code presentation on real papers** (printed vs handwritten,
   digit count, where) — unknown; T6 needs a user answer.
6. **Print fidelity**: physical papers must be printed from the same
   PDF at 100% scale; "fit to page" distortion must stay within the
   alignment tolerance — document as an operator requirement; alignment
   refinement absorbs small residuals.
7. **Colored-ink-only recognition** (blue/purple) — standing E4
   limitation; black/pencil unsupported until a shape-based fallback is
   proven necessary (the no-ML-without-evidence rule applies).
8. **PageTracker on near-identical continuation pages** — student-
   scoped tracking design in T8; synthetic proxy known to be weak.
9. **Common-template consistency across variants** — verified per
   family at import (T3), never assumed.
10. **Multi-page student interleaving** (carried over from M8 E7) —
    operator-forced finalization; "next page 1" heuristic.

## 9. Open design decisions (user input required)

1. **Approve adding the QtPdf module** to the Qt 6.8.3 kit (Qt
   Maintenance Tool) and to CI — required for T1.
2. **Provide the complete real exam PDF** (ideally all codes of one
   exam) and the answer-key files — T1/T3/T9 input; the current sample
   file is truncated at Câu 8.
3. **Confirm the exam-code format** on real papers: printed or
   handwritten, digit count, location (the "MÃ ĐỀ" box on page 1?).
4. **Bubble-sheet mode fate** — keep reachable in the UI as a secondary
   mode, or retire it from the UI (code stays either way)?
5. Whether image-only PDF support (import-time OCR) should be
   prioritized after the MVP or left indefinitely deferred.

(The answer-key input format is already decided — CSV plus a typed
dialog first, XLSX/DOCX later — confirmed 2026-12-28 and recorded in
PROJECT_SPEC §3.1; it is not an open decision.)

## 10. Testing additions (to docs/TESTING.md when implemented)

- `document.parse` — parser + model, fixture PDFs (T2).
- `template.extract` / `template.store` — extraction rules, validation,
  JSON round-trip, migration (T3/T4).
- `imaging.align` — numeric alignment gates on warped fixtures (T5).
- `session.exam_code` — code reading, selection, never-guess proofs (T6).
- `recognition.exam_circles` extension — template-fed layout cases (T7).
- `session.scan` extension — multi-page accumulation, student-scoped
  duplicates (T8).
- All image-recognition tests remain camera-free; fixtures are rendered
  offline exactly as today.
