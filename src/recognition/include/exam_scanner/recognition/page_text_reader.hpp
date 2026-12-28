#pragma once

#include <exam_scanner/recognition/vietocr_text_recognizer.hpp>

#include <opencv2/core.hpp>

#include <memory>
#include <string>
#include <vector>

namespace exam_scanner::recognition {

/// One recognized text line on a page.
struct PageTextLine {
    cv::Rect box;
    /// Recognized UTF-8 text. Empty when the crop has no ink (the recognizer's
    /// blank-crop convention, reported as ok()).
    std::string text;
    /// Mean VietOCR token probability for the line (zero for empty text).
    double confidence = 0.0;
};

/// Result of reading one page. `lines` is empty on failure.
struct PageTextResult {
    OcrError error;
    /// Lines in detector order (y, x ascending).
    std::vector<PageTextLine> lines;

    bool ok() const noexcept { return error.ok(); }
};

/// Reads every text line of a page (M8 E2, docs/EXAM-PAPER-SCANNING.md):
/// DB text-line detection (det.onnx) followed by VietOCR recognition of each
/// detected line crop. Deterministic; safe to call from one worker thread at
/// a time. Expected failures are values; never throws.
class PageTextReader {
public:
    /// Loads det.onnx and the VietOCR trio (vietocr.json,
    /// vietocr_encoder.onnx, vietocr_decoder.onnx) from `modelDirectory`.
    /// Returns nullptr with `error` filled when anything is missing or
    /// fails to load; never throws.
    static std::unique_ptr<PageTextReader> open(const std::string& modelDirectory,
                                                OcrError& error);
    ~PageTextReader();

    /// Detects and recognizes every text line on one page image (8-bit
    /// grayscale/BGR/BGRA). A blank/uniform page is ok() with zero lines. A
    /// failure of either stage is propagated (never silently skipped).
    /// Deterministic; returns values on failure, never throws.
    PageTextResult read(const cv::Mat& page) const;

private:
    struct Impl;
    explicit PageTextReader(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace exam_scanner::recognition
