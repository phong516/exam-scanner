#pragma once

#include <opencv2/core.hpp>

#include <memory>
#include <string>

namespace exam_scanner::recognition {

/// Machine-readable reason why a text line could not be recognized.
enum class OcrErrorCode {
    None,
    /// The model directory or one of its required files (vietocr.json,
    /// vietocr_encoder.onnx, vietocr_decoder.onnx) does not exist.
    ModelDirectoryNotFound,
    /// A model or configuration file exists but could not be read, parsed
    /// or loaded by ONNX Runtime.
    ModelLoadFailed,
    /// The input line image is empty, not 8-bit, or has an unsupported
    /// channel count (only grayscale, BGR and BGRA are accepted).
    BadInputImage,
    /// ONNX Runtime failed while executing the encoder or decoder.
    InferenceFailed,
};

/// Expected failure returned by the OCR recognizer. Carried by value; never
/// thrown (see docs/ARCHITECTURE.md section 5).
struct OcrError {
    OcrErrorCode code = OcrErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese messages
    /// are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == OcrErrorCode::None; }
};

/// One recognized text line (spec 4.2).
struct OcrTextResult {
    OcrError error;
    /// Recognized UTF-8 text, empty on failure.
    std::string text;
    /// Mean softmax probability of the emitted tokens (greedy decode has
    /// no sequence-level score; this is the honest per-token confidence).
    double confidence = 0.0;

    bool ok() const noexcept { return error.ok(); }
};

/// Offline Vietnamese text-line recognizer for cropped student-info
/// regions (spec 4.2, docs/OCR-EVALUATION.md): VietOCR vgg_seq2seq ONNX
/// models executed through the ONNX Runtime C API with the upstream
/// reference preprocessing and greedy decode. Deterministic; safe to
/// call from one worker thread at a time. Expected failures are values;
/// never throws.
class VietOcrTextRecognizer {
public:
    /// Loads encoder + decoder + vietocr.json from `modelDirectory`.
    /// Returns nullptr with `error` filled when anything is missing or
    /// fails to load; never throws.
    static std::unique_ptr<VietOcrTextRecognizer> open(const std::string& modelDirectory,
                                                       OcrError& error);
    ~VietOcrTextRecognizer();

    /// Recognizes one cropped text-line image (8-bit grayscale/BGR/BGRA).
    /// Blank input (no ink) is ok() with empty text and zero confidence.
    /// Deterministic; returns values on failure, never throws.
    OcrTextResult recognize(const cv::Mat& lineImage) const;

    /// The vocabulary size (debugging/diagnostics).
    int vocabularySize() const noexcept;

private:
    struct Impl;
    explicit VietOcrTextRecognizer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace exam_scanner::recognition
