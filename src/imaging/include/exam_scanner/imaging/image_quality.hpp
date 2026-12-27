#pragma once

#include <opencv2/core.hpp>

namespace exam_scanner::imaging {

/// Measured image quality indicators used by the calibration check (spec 11).
struct ImageQuality {
    /// Variance of the Laplacian of the grayscale image. Higher means sharper;
    /// defocused or motion-blurred images score low.
    double sharpness = 0.0;
    /// Mean gray level, 0..255.
    double meanBrightness = 0.0;
    /// Spread of gray levels: 99th minus 1st percentile of the histogram,
    /// 0..255. The outer percentiles are used because on an answer sheet
    /// the dark content is only a few percent of all pixels.
    double contrast = 0.0;
};

/// Acceptance thresholds for calibration. The defaults are heuristic starting
/// points tuned on synthetic images only (not yet on real camera frames) and
/// are therefore configurable.
struct QualityThresholds {
    double minSharpness = 100.0;
    double minMeanBrightness = 60.0;
    double maxMeanBrightness = 240.0;
    double minContrast = 40.0;
};

/// Outcome of the calibration quality check (spec 11).
struct QualityReport {
    ImageQuality measured;
    bool sharpnessOk = false;
    bool brightnessOk = false;
    bool contrastOk = false;

    bool ok() const noexcept { return sharpnessOk && brightnessOk && contrastOk; }
};

/// Measures sharpness, brightness and contrast of `image`. Accepts an 8-bit
/// grayscale, BGR or BGRA image (color input is converted to gray). An empty
/// or unsupported image yields all-zero measurements, which fail every default
/// threshold.
ImageQuality measureImageQuality(const cv::Mat& image);

/// Measures `image` and compares the measurements with `thresholds`.
QualityReport assessImageQuality(const cv::Mat& image,
                                 const QualityThresholds& thresholds = {});

} // namespace exam_scanner::imaging
