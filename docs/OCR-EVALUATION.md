# OCR Evaluation — VietOCR Candidates (Phase 1 Research)

Date: 2026-12-27. Evaluated the three repositories listed in PROJECT_SPEC §12.
All three are Apache-2.0 licensed, which is compatible with this project.

## Findings

### 1. pbcquoc/vietocr — reference implementation (Python/PyTorch)

- 842 stars, actively referenced, trained on ~10M images including handwriting.
- `vgg_seq2seq` backbone: 0.87 full-sequence precision, 12 ms/line on GPU.
- Python + PyTorch only. **Not usable at runtime** (spec forbids a Python
  runtime dependency), but it is the *source of truth* for the models and
  preprocessing.

### 2. thigiacmaytinh/vietocr-cpp — C++ port (fork of #1)

- C++ port of VietOCR, but built around a **Visual Studio 2022 solution**
  (no CMake), requires **LibTorch 2.2.1** DLLs plus ONNX Runtime 1.17.1 via
  NuGet, and pins OpenCV 4.8.0 headers.
- 7 stars, 1 fork, no CMake support, heavy dependency footprint.
- **Rejected**: integration cost (LibTorch + VS-solution) outweighs benefit;
  conflicts with our MinGW/CMake/Qt toolchain and the "no Linux-only or
  IDE-specific build" rules.

### 3. duchoa1297/vietocr-onnx — ONNX model export (RECOMMENDED)

- Ships the actual models: `vietocr_encoder.onnx` + `vietocr_decoder.onnx`
  (VietOCR `vgg_seq2seq` exported to ONNX), `det.onnx` (PP-OCR text-line
  detection), and `vietocr.json` (vocab + preprocessing params).
  Downloadable from the repo's Releases with published SHA-256 checksums.
- **No C++ code — but the README fully specifies the inference algorithm**:
  resize line image to height 32 px, width = multiple of 10 clamped to
  [min,max], scale to [0,1], NCHW float32; then greedy autoregressive decode
  (sos/eos tokens, vocab index → char) with hidden state passed between
  encoder and single-step decoder. ~20 lines of reference Python, trivially
  portable to C++ with the ONNX Runtime C API.
- Verified accuracy: identical output to the PyTorch model on 202/202 test
  lines; ~8 s/page on a laptop CPU for full-page detection + recognition
  (we only need per-line recognition of cropped regions, which is far less).
- int8 quantization was tried and **rejected** upstream (10× slower on CPU,
  12/202 lines wrong) — matches our spec's "don't quantize until measured".

## Decision (proposed for milestone M6)

Use **duchoa1297/vietocr-onnx models** with a **hand-written ONNX Runtime C++
inference pipeline** in the `recognition`/`ocr` module, following the README's
documented preprocessing/decoding exactly:

- ONNX Runtime CPU Execution Provider, C API (links cleanly from MinGW;
  the API surface is pure C, avoiding C++ ABI issues).
- Model loaded once at startup, inference on a worker thread (spec §14).
- Per spec §4.2 we OCR only predefined cropped student-info regions, so the
  `det.onnx` text detector is likely unnecessary for v1 — recognize the
  cropped line image directly. Keep `det.onnx` as a fallback if cropped-line
  recognition proves unreliable on real handwriting.
- Risks: single-maintainer repo (mitigated: models are just files, pinned by
  SHA-256, and the algorithm is fully documented here and upstream);
  `vgg_seq2seq` trained mostly on printed/synth text — handwriting accuracy
  on student names must be validated with a labeled test set before trusting
  it (spec §4.2 already requires manual confirmation on uncertain identity).

## Acquisition record (2026-12-28, user-approved)

Installed locally under `C:/Users/phong/exam-scanner-deps`; nothing
system-wide:

- **ONNX Runtime 1.32.0** (Windows x64, CPU EP),
  `exam-scanner-deps/onnxruntime/{include, lib/onnxruntime.lib,
  bin/onnxruntime.dll}`; the release zip's SHA-256
  `aaa1d04fcf86bd31e84b90bc0cbde80e632bd0720dcc5d8ba05c4fe45c09d127`
  matches the checksum Microsoft publishes on the v1.32.0 release page.
  The preset sets `ONNXRuntime_ROOT` to this directory for the existing
  `cmake/FindONNXRuntime.cmake`.
- **VietOCR models** (github.com/duchoa1297/vietocr-onnx, release tag
  `ocr-v1`, Apache-2.0), `exam-scanner-deps/vietocr-onnx/`. Verified
  against the SHA-256s published in that repo's README:
  - `vietocr_encoder.onnx`
    `7375c11ad23d52547a344ec5f53adf89db8302f035ceb3f1e67cff2c04069ae7`
  - `vietocr_decoder.onnx`
    `73b92cd370563952b345703ecdce84d8374a9f0a7018afee062170efe04f21f5`
  - `det.onnx`
    `090f04abcd9d9a7498bc4ebf677e4cb9bdce1fe4197ddb7e529f1ef44e1ff94f`
  - `vietocr.json` is not pinned upstream; our copy hashes to
    `518345b7672fd36e534fb8ffcf6f6599c687793541259170834789fe2f7dd6e6`
    (also recorded in `SHA256SUMS.txt` next to the models).

Offline test fixtures: `tests/fixtures/ocr/*.png` (rendered with .NET
text layout, since OpenCV's Hershey fonts cannot draw Vietnamese
diacritics) — ASCII and diacritic variants of a name line and a class
line. Real-handwriting accuracy remains unmeasurable offline; the
fixtures verify the pipeline (preprocessing, tensors, decode, vocab
mapping), not handwriting robustness.
