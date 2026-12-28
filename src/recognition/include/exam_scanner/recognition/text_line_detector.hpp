#pragma once

#include <opencv2/core.hpp>

#include <memory>
#include <string>
#include <vector>

namespace exam_scanner::recognition {

/// Machine-readable reason why text lines could not be detected.
enum class TextLineErrorCode {
    None,
    /// The model directory does not exist.
    ModelDirectoryNotFound,
    /// det.onnx is missing from the model directory or could not be loaded
    /// by ONNX Runtime.
    ModelLoadFailed,
    /// The input page image is empty, not 8-bit, or has an unsupported
    /// channel count (only grayscale, BGR and BGRA are accepted).
    BadInputImage,
    /// ONNX Runtime failed while executing the detection model.
    InferenceFailed,
};

/// Expected failure returned by the text-line detector. Carried by value;
/// never thrown (see docs/ARCHITECTURE.md section 5).
struct TextLineError {
    TextLineErrorCode code = TextLineErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese messages
    /// are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == TextLineErrorCode::None; }
};

/// One detected text line. `box` is an axis-aligned bounding box in the
/// coordinates of the image passed to TextLineDetector::detect().
struct DetectedTextLine {
    cv::Rect box;
    /// Mean DB probability over the line's pixels (the box score).
    double confidence = 0.0;
};

/// Result of detecting text lines on one page. `lines` is empty on failure.
struct TextLineDetectionResult {
    TextLineError error;
    /// Detected lines sorted by (y, x) ascending.
    std::vector<DetectedTextLine> lines;

    bool ok() const noexcept { return error.ok(); }
};

/// Offline detector for printed text lines on a page image (M8 E1,
/// docs/EXAM-PAPER-SCANNING.md): PP-OCR DB text-line detection (det.onnx)
/// executed through the ONNX Runtime C API with the upstream post-processing
/// (binarization threshold 0.3, box score threshold 0.5, unclip ratio 2.0).
/// Deterministic; safe to call from one worker thread at a time. Expected
/// failures are values; never throws.
class TextLineDetector {
public:
    /// Loads det.onnx from `modelDirectory`. Returns nullptr with `error`
    /// filled when the directory is missing, det.onnx is missing or fails to
    /// load, or the model signature is unexpected; never throws.
    static std::unique_ptr<TextLineDetector> open(const std::string& modelDirectory,
                                                  TextLineError& error);
    ~TextLineDetector();

    /// Detects text-line boxes on one page image (8-bit grayscale/BGR/BGRA).
    /// A blank/uniform page is ok() with zero lines. Deterministic; returns
    /// values on failure, never throws.
    TextLineDetectionResult detect(const cv::Mat& page) const;

private:
    struct Impl;
    explicit TextLineDetector(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace exam_scanner::recognition
