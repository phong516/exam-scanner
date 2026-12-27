#include <exam_scanner/imaging/sheet_preprocessor.hpp>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::imaging {
namespace {

constexpr double kPi = 3.14159265358979323846;

/// Smallest input image (width and height) that can contain a page at all.
constexpr int kMinInputDimension = 16;

PreprocessError makeError(PreprocessErrorCode code, std::string message)
{
    PreprocessError error;
    error.code = code;
    error.message = std::move(message);
    return error;
}

cv::Mat toGray8(const cv::Mat& image)
{
    if (image.empty() || image.depth() != CV_8U) {
        return cv::Mat();
    }
    if (image.channels() == 1) {
        return image;
    }
    cv::Mat gray;
    if (image.channels() == 3) {
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    } else if (image.channels() == 4) {
        cv::cvtColor(image, gray, cv::COLOR_BGRA2GRAY);
    }
    return gray;
}

double vertexAngleDegrees(const cv::Point2f& previous, const cv::Point2f& current,
                          const cv::Point2f& next)
{
    const double ax = static_cast<double>(previous.x) - static_cast<double>(current.x);
    const double ay = static_cast<double>(previous.y) - static_cast<double>(current.y);
    const double bx = static_cast<double>(next.x) - static_cast<double>(current.x);
    const double by = static_cast<double>(next.y) - static_cast<double>(current.y);
    const double lengthA = std::hypot(ax, ay);
    const double lengthB = std::hypot(bx, by);
    if (lengthA <= 0.0 || lengthB <= 0.0) {
        return 0.0;
    }
    double cosine = (ax * bx + ay * by) / (lengthA * lengthB);
    cosine = std::clamp(cosine, -1.0, 1.0);
    return std::acos(cosine) * 180.0 / kPi;
}

bool isValidConfig(const SheetPreprocessor::Config& config)
{
    return config.pageWidth >= 2 && config.pageHeight >= 2
           && std::isfinite(config.expectedPageAspectRatio)
           && config.expectedPageAspectRatio > 0.0
           && std::isfinite(config.aspectTolerance)
           && config.aspectTolerance > 0.0 && config.aspectTolerance < 1.0
           && std::isfinite(config.minPaperAreaFraction)
           && config.minPaperAreaFraction > 0.0 && config.minPaperAreaFraction <= 1.0
           && std::isfinite(config.minPaperContrast) && config.minPaperContrast >= 0.0
           && std::isfinite(config.polygonEpsilonFraction)
           && config.polygonEpsilonFraction > 0.0
           && std::isfinite(config.minCornerAngleDegrees)
           && config.minCornerAngleDegrees >= 0.0 && config.minCornerAngleDegrees < 90.0
           && std::isfinite(config.minEdgeLengthFraction)
           && config.minEdgeLengthFraction >= 0.0
           && config.borderTouchMargin >= 0;
}

} // namespace

std::array<cv::Point2f, 4> orderQuadCorners(const std::array<cv::Point2f, 4>& corners)
{
    double centerX = 0.0;
    double centerY = 0.0;
    for (const cv::Point2f& corner : corners) {
        centerX += static_cast<double>(corner.x);
        centerY += static_cast<double>(corner.y);
    }
    centerX /= 4.0;
    centerY /= 4.0;

    std::array<cv::Point2f, 4> sorted = corners;
    std::sort(sorted.begin(), sorted.end(),
              [centerX, centerY](const cv::Point2f& a, const cv::Point2f& b) {
                  const double angleA = std::atan2(static_cast<double>(a.y) - centerY,
                                                   static_cast<double>(a.x) - centerX);
                  const double angleB = std::atan2(static_cast<double>(b.y) - centerY,
                                                   static_cast<double>(b.x) - centerX);
                  return angleA < angleB;
              });

    // Sorting by atan2 yields the cyclic clockwise order (y points down);
    // rotate the cycle so the top-left corner (smallest x + y) comes first.
    std::size_t first = 0;
    double bestSum = static_cast<double>(sorted[0].x) + static_cast<double>(sorted[0].y);
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        const double sum = static_cast<double>(sorted[i].x) + static_cast<double>(sorted[i].y);
        if (sum < bestSum) {
            bestSum = sum;
            first = i;
        }
    }

    std::array<cv::Point2f, 4> ordered{};
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        ordered[i] = sorted[(first + i) % ordered.size()];
    }
    return ordered;
}

SheetPreprocessor::SheetPreprocessor()
    : SheetPreprocessor(Config())
{
}

SheetPreprocessor::SheetPreprocessor(Config config)
    : config_(std::move(config))
{
}

PreprocessResult SheetPreprocessor::process(const cv::Mat& raw) const
{
    PreprocessResult result;

    if (!isValidConfig(config_)) {
        result.error = makeError(PreprocessErrorCode::InvalidConfig,
                                 "preprocessor configuration is invalid");
        return result;
    }
    if (raw.empty()) {
        result.error = makeError(PreprocessErrorCode::EmptyImage, "input image is empty");
        return result;
    }
    const cv::Mat gray = toGray8(raw);
    if (gray.empty() || gray.depth() != CV_8U) {
        result.error = makeError(PreprocessErrorCode::UnsupportedImage,
                                 "input image must be 8-bit grayscale, BGR or BGRA");
        return result;
    }

    const int columns = gray.cols;
    const int rows = gray.rows;
    if (columns < kMinInputDimension || rows < kMinInputDimension) {
        result.error = makeError(PreprocessErrorCode::PaperTooSmall,
                                 "input image is too small to contain a page");
        return result;
    }

    // 1. Smooth, then split the frame into a bright and a dark class.
    cv::Mat blurred;
    const int blurSize = (std::min(columns, rows) >= 64) ? 5 : 3;
    cv::GaussianBlur(gray, blurred, cv::Size(blurSize, blurSize), 0.0);

    cv::Mat bright;
    cv::threshold(blurred, bright, 0.0, 255.0, cv::THRESH_BINARY | cv::THRESH_OTSU);

    const double totalPixels = static_cast<double>(columns) * static_cast<double>(rows);
    const double brightPixels = static_cast<double>(cv::countNonZero(bright));

    // A frame that is (almost) entirely one class has no visible paper
    // boundary to detect.
    if (brightPixels <= 0.0 || brightPixels >= totalPixels * 0.995) {
        result.error = makeError(PreprocessErrorCode::NoPaperFound,
                                 "no bright paper region with a visible boundary found");
        return result;
    }

    // 2. Paper must stand out from the background.
    cv::Mat dark;
    cv::bitwise_not(bright, dark);
    const double meanBright = cv::mean(blurred, bright)[0];
    const double meanDark = cv::mean(blurred, dark)[0];
    if (meanBright - meanDark < config_.minPaperContrast) {
        result.error = makeError(PreprocessErrorCode::LowContrast,
                                 "paper and background are too similar in brightness");
        return result;
    }

    // 3. Clean the mask and find the outer contour of the largest bright region.
    cv::Mat mask;
    cv::morphologyEx(bright, mask, cv::MORPH_OPEN,
                     cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3)));
    cv::morphologyEx(mask, mask, cv::MORPH_CLOSE,
                     cv::getStructuringElement(cv::MORPH_RECT, cv::Size(5, 5)));

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    if (contours.empty()) {
        result.error = makeError(PreprocessErrorCode::NoPaperFound,
                                 "no bright paper region found");
        return result;
    }

    const auto largestIt = std::max_element(
        contours.begin(), contours.end(),
        [](const std::vector<cv::Point>& a, const std::vector<cv::Point>& b) {
            return cv::contourArea(a) < cv::contourArea(b);
        });
    const std::vector<cv::Point>& largest = *largestIt;
    const double area = cv::contourArea(largest);
    const cv::Rect bounds = cv::boundingRect(largest);

    // 4. A paper region touching the frame border means part of the page is
    // outside the picture.
    const int margin = config_.borderTouchMargin;
    if (bounds.x <= margin || bounds.y <= margin
        || bounds.x + bounds.width >= columns - margin
        || bounds.y + bounds.height >= rows - margin) {
        result.error = makeError(PreprocessErrorCode::PaperTruncated,
                                 "paper touches the image border; part of the sheet is outside the frame");
        return result;
    }

    if (area < config_.minPaperAreaFraction * totalPixels) {
        result.error = makeError(PreprocessErrorCode::PaperTooSmall,
                                 "detected paper region is too small in the frame");
        return result;
    }

    // 5. The page must be a convex quadrilateral.
    std::vector<cv::Point> approximation;
    cv::approxPolyDP(largest,
                     approximation,
                     config_.polygonEpsilonFraction * cv::arcLength(largest, true),
                     true);
    if (approximation.size() != 4u || !cv::isContourConvex(approximation)) {
        result.error = makeError(PreprocessErrorCode::NoPaperFound,
                                 "bright paper region is not a quadrilateral");
        return result;
    }

    std::array<cv::Point2f, 4> rawCorners{};
    for (std::size_t i = 0; i < rawCorners.size(); ++i) {
        rawCorners[i] = cv::Point2f(static_cast<float>(approximation[i].x),
                                    static_cast<float>(approximation[i].y));
    }
    const std::array<cv::Point2f, 4> ordered = orderQuadCorners(rawCorners);

    // 6. Reject degenerate quads: collapsed edges or very sharp/flat corners.
    const double minEdge = config_.minEdgeLengthFraction
                           * static_cast<double>(std::min(columns, rows));
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        const cv::Point2f& current = ordered[i];
        const cv::Point2f& next = ordered[(i + 1) % ordered.size()];
        const cv::Point2f& previous = ordered[(i + ordered.size() - 1) % ordered.size()];
        const double edgeLength = std::hypot(static_cast<double>(next.x) - current.x,
                                             static_cast<double>(next.y) - current.y);
        const double angle = vertexAngleDegrees(previous, current, next);
        if (edgeLength < minEdge
            || angle < config_.minCornerAngleDegrees
            || angle > 180.0 - config_.minCornerAngleDegrees) {
            result.error = makeError(PreprocessErrorCode::DegenerateQuad,
                                     "detected page quadrilateral is degenerate");
            return result;
        }
    }

    // 7. Orientation check: a page presented roughly sideways has its
    // edge-length aspect swapped and cannot be deskewed correctly. In-plane
    // rotation does not change edge lengths, so this is rotation-angle
    // independent. A 180-degree rotation is NOT detectable this way (or
    // at all, with symmetric calibration marks) and must be prevented by
    // the caller presenting sheets roughly upright.
    {
        const auto edgeLength = [](const cv::Point2f& a, const cv::Point2f& b) {
            return std::hypot(static_cast<double>(b.x) - a.x,
                              static_cast<double>(b.y) - a.y);
        };
        const double horizontal =
            0.5 * (edgeLength(ordered[0], ordered[1]) + edgeLength(ordered[3], ordered[2]));
        const double vertical =
            0.5 * (edgeLength(ordered[1], ordered[2]) + edgeLength(ordered[0], ordered[3]));
        if (horizontal > 0.0 && vertical > 0.0) {
            const double aspect = horizontal / vertical;
            const double expected = config_.expectedPageAspectRatio;
            const double tolerance = config_.aspectTolerance;
            const bool upright = std::fabs(aspect - expected)
                                 <= tolerance * expected;
            const bool sideways = std::fabs(aspect - 1.0 / expected)
                                  <= tolerance / expected;
            if (!upright && !sideways) {
                result.error = makeError(
                    PreprocessErrorCode::PageOrientation,
                    "detected page aspect does not match the expected sheet orientation");
                return result;
            }
            if (sideways && !upright) {
                result.error = makeError(
                    PreprocessErrorCode::PageOrientation,
                    "page appears rotated about 90 degrees; present the sheet upright");
                return result;
            }
        }
    }

    // 8. Perspective-correct the page to the canonical size.
    const std::array<cv::Point2f, 4> destination = {
        cv::Point2f(0.0f, 0.0f),
        cv::Point2f(static_cast<float>(config_.pageWidth - 1), 0.0f),
        cv::Point2f(static_cast<float>(config_.pageWidth - 1),
                    static_cast<float>(config_.pageHeight - 1)),
        cv::Point2f(0.0f, static_cast<float>(config_.pageHeight - 1)),
    };
    const cv::Mat homography = cv::getPerspectiveTransform(ordered.data(), destination.data());
    cv::Mat deskewed;
    cv::warpPerspective(gray, deskewed, homography,
                        cv::Size(config_.pageWidth, config_.pageHeight),
                        cv::INTER_LINEAR, cv::BORDER_REPLICATE);
    if (deskewed.empty()) {
        result.error = makeError(PreprocessErrorCode::WarpFailed,
                                 "perspective warp produced no output");
        return result;
    }

    result.deskewed = deskewed;
    result.corners = ordered;
    return result;
}

} // namespace exam_scanner::imaging
