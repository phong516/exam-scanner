# Exam-Paper Scanning — M8 Design

> **Status (2026-12-29): superseded as the primary direction.** The
> product pivoted to template-based scanning: exam documents (PDF) are
> imported and parsed into reusable templates before scanning, and
> scanned pages are aligned to those templates instead of having their
> layout reconstructed per page by full-page OCR. The new design and
> roadmap live in
> [TEMPLATE-ARCHITECTURE.md](TEMPLATE-ARCHITECTURE.md).
>
> **Second update (2027-01-02): the marking style changed** — students
> now mark answers THPT-national-exam style: **filled printed circles
> on a separate answer sheet**, with blue/purple/pencil pens. §1 items
> 1–2 below (circling the option letter; blue/purple pens as the
> detection lever) are **superseded** by that change; the colored-ink
> machinery is demoted to an optional legacy mode. See
> TEMPLATE-ARCHITECTURE.md §0 for the full consequences. §1 items 3–5
> (handwritten name/class, CSV answer key, normally-printed papers)
> remain ground truth.
>
> What survives from this document:
>
> - The **user-confirmed workflow facts** (§1 items 1–5) remain the
>   ground truth for exam-paper mode: pen-circled option letters,
>   blue/purple ink, handwritten name/class and the MÃ ĐỀ box on page
>   1 only, continuation pages 2+, normally-printed papers. §1 item 6
>   — "the product mode is full-page understanding / whole-page OCR" —
>   is **superseded**: real exam papers printed normally remain the
>   target, but per-scan full-page OCR is no longer the recognition
>   strategy; templates parsed from the source PDF are.
> - **E1–E4 assets are retained and repurposed**: det.onnx
>   `TextLineDetector` + `PageTextReader` become the import-time OCR
>   path for image-only PDFs (post-MVP) and an alignment-verification
>   fallback; the E3 marker rules become the template-extraction parser
>   (run on PDF text instead of OCR lines); `detectCircledAnswers` /
>   `buildStudentInkMask` are the Phase E answer-mark recognizer, fed
>   by template layouts.
> - **Correction to §2 below:** "Color frames end to end … nothing in
>   the pipeline forces grayscale before recognition" was inaccurate
>   for the exam pipeline — `SheetPreprocessor` outputs 8-bit
>   *grayscale* deskewed pages, and `detectCircledAnswers` requires
>   BGR/BGRA, so the pipeline as built could not have run end to end.
>   Camera capture is BGR; the color-preserving warp is planned work
>   (T5 in the new roadmap).
> - E4-real calibration, E5 (identity), E6 (answer key), E7
>   (multi-page) and E8 (integration) are re-homed as T9, T7, T4, T8
>   and T8/T9 respectively in the T-series roadmap.

Date: 2026-12-28. This document defines milestone M8: scanning REAL exam
papers on which students circle answers with a pen, replacing the
assumption (M1–M7) of a standardized bubble answer sheet. Everything in
here is confirmed product direction from the user, not speculation.

## 1. The user's actual workflow (confirmed facts)

1. Students receive the exam question paper (đề thi) — an ordinary
   printed document with questions and options A–D, **no separate answer
   sheet**. They read each question and **circle the letter** (e.g. a
   hand-drawn ring around "A."). The circle is hand-written, so it is
   often larger and wobblier than the printed letter it surrounds.
2. They write their **name and class** by hand at the top of page 1
   (the paper prints a "Họ và tên: …" line; the exam header block with
   school/exam info and the MÃ ĐỀ box exists only on page 1).
3. **Pages 2+ of an exam are continuation pages**: same question/option
   formatting, no header block. A 3-page exam is normal.
4. **Pens are blue, possibly purple/violet.** A color camera therefore
   separates student ink from black printed text almost perfectly
   (colored ink: strong channel asymmetry; black print: R≈G≈B low).
   This is the primary lever for mark detection; shape analysis is the
   fallback for black/pencil.
5. The teacher supplies the **answer key** as CSV, Excel or Word
   ("whatever"). V1: CSV import + a quick type-it-in dialog (A–D per
   question). XLSX/DOCX import lands together with the DOCX parser
   (shared ZIP+XML machinery; answer-key formats per spec §3.1,
    2026-12-29 revision).
6. The product mode is **full-page understanding** ("we need to OCR the
   whole page"): the app scans exams printed normally, NOT printed
   through the app. An optional app-printed high-accuracy mode remains
   a possible later enhancement, but is not the design target.

## 2. Assets already available

- `det.onnx` (PP-OCR text-line detection, Apache-2.0, SHA-256 verified,
  downloaded in `exam-scanner-deps/vietocr-onnx/`, integrated 2026-12-28 as
  `TextLineDetector`) —
  finds every text line's box on the page. Upstream README notes the
  DB post-processing parameters that worked best for Vietnamese:
  threshold 0.3, box threshold 0.5, unclip ratio 2.0.
- `VietOcrTextRecognizer` (proven: exact reads at 0.86–0.91 on clean
  lines; ink-crop + PIL-style resampling already solved).
- Hand-drawn ring detection geometry (the M4 bubble classifier's
  annulus/extrusion analysis — adapts to rings around letters).
- Color frames end to end (CameraSource delivers BGR; nothing in the
  pipeline forces grayscale before recognition — the recognizer accepts
  BGR/BGRA).
- Camera/deskew/tracking/grading/session/UI/preferences/export: all of
  M5–M7 carries over unchanged.

## 3. Architecture (new `recognition` capabilities + session upgrade)

1. **Page text reader** (`recognition`): deskewed page → detected text
   lines (det.onnx boxes) → recognized text (VietOCR per line). Output:
   lines with text + bounding boxes.
2. **Exam layout reconstruction** (`recognition` or `session`): parse
   the lines into questions ("Câu N.") and their options (A./B./C./D.
   with positions). Sanity rules so a misread cannot silently shift
   answers: question numbers must be sequential (per exam, spanning
   pages), every question has exactly four options found spatially
   after it, and any anomaly rejects the page for operator review
   rather than guessing (the project's never-guess rule).
3. **Student-ink separation** (colored ink): on dark pixels, colored
   ink shows a channel spread (max−min above a threshold, blue/purple
   high-blue or blue+red); black print does not. Build a student-ink
   mask from color, and use it for both circle detection and
   identity-region ink.
4. **Circle-around-letter detection**: around each option-letter
   position from (2), look for an enclosing ring in the student-ink
   mask from (3). Handle rings larger than the letter (confirmed
   hand-drawn behavior), partial rings conservatively (Uncertain, the
   project's standing rule). Calibrate on synthetic circled exams,
   then on REAL photographed papers.
5. **Identity**: locate the printed "Họ và tên" line on page 1, OCR the
   handwritten text after it (name + class). Reuses the M6 identity
   flow and the 0.75-confidence/confirmation-dialog pattern.
6. **Multi-page students** (spec §4's real workflow): a student's pages
   arrive one after another; the session accumulates answers across
   pages (identity comes from page 1 only) and finalizes the student
   when the answer key's question set is covered (or the operator
   forces finalization — e.g. the next student's page 1 arrives).
   PageTracker still prevents the same page being processed twice.

## 4. Build order (riskiest first, validated at each step)

| Step | Deliverable | Gate | Status |
|------|-------------|------|--------|
| E1 | det.onnx integration: text-line boxes on a rendered exam page | boxes cover every printed line on the sample exam render | ✅ Done 2026-12-28: 65 lines, 99.67% text-ink row / 99.09% pixel coverage (ruled table borders excluded; grayscale-AA fixture), grayscale 64/64 boxes IoU-matched — `recognition.detector` |
| E2 | VietOCR over detected lines | questions/options read correctly, diacritics intact | ✅ Done 2026-12-28: all 8 "Câu" stems (anchored, number-boundary safe), 32/32 option lines (exactly 8 per letter A–D), header/name lines with diacritics; measured misreads recorded in docs/OCR-EVALUATION.md §M8 — `recognition.page_ocr` |
| E3 | Exam layout reconstruction | "Câu N → A–D positions" parsed correctly, sanity rules reject corrupted pages | ✅ Done 2026-12-28: `reconstructExamLayout` (model-free, `src/recognition/src/exam_layout.cpp`); fixture end-to-end 65 lines → 8 questions × A–D; 21-case model-free suite + never-guess rejection rules (markers anchored to line start with strict number-token boundaries, so digit-leading stems and prose "câu N" references cannot shift question numbers; accepts the OCR "cau" no-diacritic variant) — `recognition.exam_layout` |
| E4 | Colored-ink separation + circle detection | synthetic circled exams classified correctly; then REAL photographed papers | 🟡 Synthetic phase done 2026-12-28: `detectCircledAnswers` + `buildStudentInkMask` (model-free); 13-case synthetic suite + fixture end-to-end 8/8 answers (BACDABCD) with zero uncertain questions; fixture reparse risk recorded (rings crossing "Câu N" markers can still break first-pass layout — operator review per never-guess). **Real-photo calibration pending: awaiting the user's photographs** — `recognition.exam_circles` |
| E5 | Identity from the "Họ và tên" line | name/class read from page 1 | — |
| E6 | Answer key import (CSV + typed dialog) | key round-trips into the session | — |
| E7 | Multi-page student sessions | 3-page exam completes one student, duplicates still rejected | — |
| E8 | Integration, UI status for exam mode, hardware pass | the manual checklist on real exam papers | — |

Offline fixture strategy: render the sample exam
(`samples/de-thi-hoa-10-hk1-2022-2023.md`) to page images (its
print-styled HTML can be rendered; for synthetic fixtures .NET text
layout can reproduce the structure), simulate student circles
(deterministic wobbly ellipses in blue/purple), then camera distortion.
Real validation requires the user to print the exam, have a few people
fill it in with their real pens, and photograph pages under the camera.

## 5. Risks, ranked

1. **Circle detection on real handwriting** (E4) — the make-or-break
   step. Mitigated by colored-ink separation; must be calibrated on
   real samples before any exam use.
2. **Full-page Vietnamese OCR quality** (E1–E2) — dense pages, tables,
   orbital diagrams; det.onnx + VietOCR proven only on clean lines.
   Gate E1/E2 measures this on the real exam content first.
3. **Multi-page bookkeeping** (E7) — sequential-per-student workflow
   ambiguity when pages interleave; operator-forced finalization and
   "next page 1" heuristics per the spec workflow.
4. Handwritten name/class OCR accuracy — already handled conservatively
   by the confirmation dialog; recalibrate the 0.75 threshold on real
   handwriting.

## 6. Known sample

`samples/de-thi-hoa-10-hk1-2022-2023.md` — a real Grade-10 Chemistry
semester-1 exam (THPT Võ Nguyên Giáp, Quảng Nam, 2022–2023), mã đề 301,
3 pages, "PHẦN TRẮC NGHIỆM (5 điểm)" + a written part. The file the user
provided contains the header and Câu 1–8; the full question count is
unconfirmed (likely ~20 at 0.25đ each). Pages 2+ repeat the
question/option formatting without the header block. **Ask the user for
the complete file** before building fixtures from it.
