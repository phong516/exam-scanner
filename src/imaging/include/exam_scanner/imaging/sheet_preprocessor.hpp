#pragma once

#include <opencv2/core.hpp>

#include <array>
#include <string>

namespace exam_scanner::imaging {

/// Machine-readable reason why a raw frame could not be turned into a deskewed
/// page.
enum class PreprocessErrorCode {
    None,
    /// SheetPreprocessor::Config contains an unusable value.
    InvalidConfig,
    /// The input image has no pixels.
    EmptyImage,
    /// The input image is not 8-bit grayscale/BGR/BGRA.
    UnsupportedImage,
    /// No bright paper region with a usable boundary was found.
    NoPaperFound,
    /// The frame is too flat to separate paper from background reliably.
    LowContrast,
    /// The paper region touches the image border: part of the page is cut off.
    PaperTruncated,
    /// A quadrilateral page was found but it is too small in the frame.
    PaperTooSmall,
    /// Four corners were found but the quadrilateral is geometrically unusable
    /// (degenerate edge or corner angle).
    DegenerateQuad,
    /// The perspective warp produced no output.
    WarpFailed,
    /// The detected page is rotated roughly 90 degrees relative to the
    /// expected orientation (its edge-length aspect is swapped). The
    /// sheet must be presented roughly upright.
    PageOrientation,
};

/// Expected failure returned by SheetPreprocessor::process(). Carried by
/// value; never thrown (see docs/ARCHITECTURE.md section 5).
struct PreprocessError {
    PreprocessErrorCode code = PreprocessErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese messages
    /// are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == PreprocessErrorCode::None; }
};

/// Result of SheetPreprocessor::process().
struct PreprocessResult {
    /// Deskewed, perspective-corrected page: 8-bit grayscale, exactly
    /// Config::pageWidth x Config::pageHeight pixels. Set only when ok().
    cv::Mat deskewed;
    /// Detected page corners in the raw image, ordered TL, TR, BR, BL (the
    /// same clockwise order as SheetLayout::calibrationMarks). Valid only
    /// when ok(); intended for drawing the detected page border in the UI.
    std::array<cv::Point2f, 4> corners{};
    PreprocessError error;

    bool ok() const noexcept { return error.ok(); }
};

/// Turns a raw camera frame into a canonical, upright page image (spec 4.1).
///
/// Pipeline (all steps deterministic, OpenCV only):
///  1. grayscale conversion (8-bit input; BGR/BGRA is converted)
///  2. Gaussian blur, global Otsu threshold -> bright paper mask
///  3. reject flat frames (LowContrast) and frames with no bright region
///     (NoPaperFound)
///  4. morphology (open 3x3, close 5x5), external contours -> largest region
///  5. reject regions touching the image border (PaperTruncated), too small
///     regions (PaperTooSmall) and non-quadrilaterals (NoPaperFound)
///  6. reject degenerate quadrilaterals (DegenerateQuad)
///  7. order the corners TL, TR, BR, BL and warpPerspective to the configured
///     page size (grayscale, border pixels replicated)
///
/// Assumption: the paper is brighter than the surface behind it and does not
/// touch the frame border. A page filling the whole frame has no detectable
/// boundary and is reported as NoPaperFound.
class SheetPreprocessor {
public:
    struct Config {
        /// Size of the deskewed output in pixels. Default: A4 portrait at
        /// roughly 150 DPI (1240 x 1754). Layouts are normalized, so any size
        /// works as long as recognition receives an image of at least
        /// ~40 px per bubble radius. Both dimensions must be at least 2
        /// (a 1-pixel destination cannot define a perspective transform).
        int pageWidth = 1240;
        int pageHeight = 1754;
        /// Expected page aspect (width / height of the physical sheet) used
        /// to reject pages presented sideways: a 90-degree-rotated page has
        /// its edge-length aspect swapped and cannot be deskewed into a
        /// correct result. A page rotated 180 degrees, however, is
        /// geometrically indistinguishable from an upright one when the
        /// corner calibration marks are symmetric (they are, by default):
        /// callers must present sheets roughly upright; content-based
        /// orientation detection is future work.
        double expectedPageAspectRatio = 1240.0 / 1754.0;
        /// Relative tolerance for the aspect comparison (0, 1).
        double aspectTolerance = 0.25;
        /// Minimum paper area as a fraction of the whole frame (0, 1].
        double minPaperAreaFraction = 0.10;
        /// Minimum difference between the mean gray of the bright Otsu class
        /// and the dark Otsu class, in gray levels. Frames below it are
        /// reported as LowContrast.
        double minPaperContrast = 25.0;
        /// approxPolyDP tolerance as a fraction of the contour perimeter.
        double polygonEpsilonFraction = 0.02;
        /// Every corner angle of the page quad must lie in
        /// [minCornerAngleDegrees, 180 - minCornerAngleDegrees].
        double minCornerAngleDegrees = 20.0;
        /// Every quad edge must be at least this fraction of the smaller image
        /// dimension.
        double minEdgeLengthFraction = 0.02;
        /// A paper contour whose bounding box is within this many pixels of
        /// the image border counts as truncated.
        int borderTouchMargin = 1;
    };

    /// Uses the default configuration.
    SheetPreprocessor();
    explicit SheetPreprocessor(Config config);

    PreprocessResult process(const cv::Mat& raw) const;

    const Config& config() const noexcept { return config_; }

private:
    Config config_;
};

/// Orders four quad corners clockwise starting at the top-left corner:
/// index 0 = TL, 1 = TR, 2 = BR, 3 = BL. The top-left corner is the one with
/// the smallest x + y; the remaining corners follow clockwise around the
/// centroid. Deterministic for any convex quadrilateral.
std::array<cv::Point2f, 4> orderQuadCorners(const std::array<cv::Point2f, 4>& corners);

} // namespace exam_scanner::imaging
