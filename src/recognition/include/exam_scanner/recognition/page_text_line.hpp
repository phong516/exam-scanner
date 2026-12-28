#pragma once

#include <opencv2/core.hpp>

#include <string>

namespace exam_scanner::recognition {

/// One recognized text line on a page (moved here so the model-free layout
/// reconstruction can consume PageTextReader output without linking ONNX).
struct PageTextLine {
    cv::Rect box;
    /// Recognized UTF-8 text. Empty when the crop has no ink (the recognizer's
    /// blank-crop convention, reported as ok()).
    std::string text;
    /// Mean VietOCR token probability for the line (zero for empty text).
    double confidence = 0.0;
};

} // namespace exam_scanner::recognition
