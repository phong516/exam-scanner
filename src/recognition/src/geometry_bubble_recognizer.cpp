#include <exam_scanner/recognition/geometry_bubble_recognizer.hpp>

#include <exam_scanner/imaging/layout_mapper.hpp>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::recognition {
namespace {

constexpr double kPi = 3.14159265358979323846;

/// Measurements of one canonical bubble ROI. Private to the implementation.
struct BubbleMetrics {
    double interiorInk = 0.0;
    double faintInteriorInk = 0.0;
    double outerAnnulusInk = 0.0;
    /// Fraction of angular directions that are mostly ink from the centre
    /// out to interiorRadius. A real fill covers every direction; a single
    /// thick stroke through the centre covers only directions close to its
    /// own.
    double angularCoverage = 0.0;
    /// Dark-ink fraction of the gap band between the printed outline's
    /// expected tail and the outer annulus.
    double gapBandInk = 0.0;
    bool cross = false;
};

RecognizeError makeError(RecognizeErrorCode code, std::string message,
                         int questionNumber = 0, int optionIndex = -1)
{
    RecognizeError error;
    error.code = code;
    error.message = std::move(message);
    error.questionNumber = questionNumber;
    error.optionIndex = optionIndex;
    return error;
}

bool isValidConfig(const BubbleClassifierConfig& config)
{
    return std::isfinite(config.roiScale) && config.roiScale > 1.0
           && config.canonicalSize >= 8 && config.canonicalSize <= 1024
           && std::isfinite(config.minRoiPixels) && config.minRoiPixels >= 1.0
           && config.inkFloor >= 0 && config.inkFloor <= 254
           && config.darkDelta > 0 && config.faintDelta > 0
           && std::isfinite(config.interiorRadius) && config.interiorRadius < 1.0
           && config.interiorRadius >= 2.0 * config.roiScale / static_cast<double>(config.canonicalSize)
           && std::isfinite(config.outerAnnulusInner)
           && config.outerAnnulusInner > 1.0
           && std::isfinite(config.outerAnnulusOuter)
           && config.outerAnnulusOuter > config.outerAnnulusInner
           && config.outerAnnulusOuter <= config.roiScale + 1e-9
           && config.outerAnnulusOuter - config.outerAnnulusInner
                  >= 2.0 * config.roiScale / static_cast<double>(config.canonicalSize)
           && config.circledMinOuterInk > 0.0 && config.circledMinOuterInk <= 1.0
           && std::isfinite(config.gapBandInner)
           && config.gapBandInner > 1.0
           && std::isfinite(config.gapBandOuter)
           && config.gapBandOuter > config.gapBandInner
           && config.gapBandOuter <= config.outerAnnulusInner + 1e-9
           // The discretized band must contain sample pixel centres: its
           // width has to span at least one canonical pixel spacing.
           && config.gapBandOuter - config.gapBandInner
                  >= 2.0 * config.roiScale / static_cast<double>(config.canonicalSize)
           && config.gapInkDelta > 0 && config.gapInkDelta <= 254
           && std::isfinite(config.emptyMaxGapInk)
           && config.emptyMaxGapInk >= 0.0 && config.emptyMaxGapInk <= 1.0
           && config.crossOrientationCount >= 2
           && config.crossInRadius > 0.0 && config.crossInRadius < config.crossOuterInner
           && std::isfinite(config.crossOuterInner)
           && config.crossOuterInner < config.crossOuterRadius
           && std::isfinite(config.crossOuterRadius)
           && config.crossOuterRadius <= config.roiScale + 1e-9
           && std::isfinite(config.crossSampleStep)
           && config.crossSampleStep >= 0.01
           && config.crossOuterRadius / config.crossSampleStep <= 4096.0
           && config.crossMaxExteriorProbeFraction > 0.0
           && config.crossMaxExteriorProbeFraction <= 1.0
           && config.crossMinSeparationDegrees > 0.0
           && config.crossMinSeparationDegrees <= 90.0;
}

bool toGray8(const cv::Mat& image, cv::Mat& gray)
{
    if (image.empty() || image.depth() != CV_8U) {
        return false;
    }
    switch (image.channels()) {
    case 1:
        gray = image;
        return true;
    case 3:
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
        return true;
    case 4:
        cv::cvtColor(image, gray, cv::COLOR_BGRA2GRAY);
        return true;
    default:
        return false;
    }
}

/// Resamples the bubble ellipse of `bubble` (pixel coordinates) onto the
/// canonical canonicalSize x canonicalSize grid. Destination pixel (i, j)
/// centre maps to bubble-radius coordinates
///   u = (i + 0.5) * 2 * roiScale / canonicalSize - roiScale   (same for v)
/// and from there to source pixel (centerX + u * radiusX, centerY + v * radiusY).
cv::Mat extractCanonicalRoi(const cv::Mat& gray, const imaging::PixelBubble& bubble,
                            const BubbleClassifierConfig& config)
{
    const int size = config.canonicalSize;
    const double scale = config.roiScale;
    const double stepX = 2.0 * scale * bubble.radiusX / static_cast<double>(size);
    const double stepY = 2.0 * scale * bubble.radiusY / static_cast<double>(size);
    const double originX = bubble.centerX - scale * bubble.radiusX + 0.5 * stepX;
    const double originY = bubble.centerY - scale * bubble.radiusY + 0.5 * stepY;
    cv::Mat transform = cv::Mat::zeros(2, 3, CV_64F);
    transform.at<double>(0, 0) = stepX;
    transform.at<double>(0, 2) = originX;
    transform.at<double>(1, 1) = stepY;
    transform.at<double>(1, 2) = originY;

    cv::Mat roi;
    cv::warpAffine(gray, roi, transform, cv::Size(size, size),
                   cv::INTER_LINEAR | cv::WARP_INVERSE_MAP,
                   cv::BORDER_CONSTANT, cv::Scalar(255.0));
    return roi;
}

BubbleMetrics measureBubble(const cv::Mat& canonicalRoi, const BubbleClassifierConfig& config)
{
    BubbleMetrics metrics;
    const int size = canonicalRoi.cols;
    const double scale = config.roiScale;
    const double pixelsPerUnit = static_cast<double>(size) / (2.0 * scale);

    cv::Mat blurred;
    cv::GaussianBlur(canonicalRoi, blurred, cv::Size(3, 3), 0.0);

    // Local paper level: 80th percentile of the blurred ROI histogram.
    std::array<int, 256> histogram{};
    for (int row = 0; row < size; ++row) {
        const uchar* line = blurred.ptr<uchar>(row);
        for (int column = 0; column < size; ++column) {
            ++histogram[static_cast<std::size_t>(line[column])];
        }
    }
    const int total = size * size;
    int accumulated = 0;
    int paperLevel = 255;
    for (int value = 0; value < 256; ++value) {
        accumulated += histogram[static_cast<std::size_t>(value)];
        if (accumulated * 100 >= total * 80) {
            paperLevel = value;
            break;
        }
    }
    const int inkLimit = std::max(paperLevel - config.darkDelta, config.inkFloor);
    const int faintLimit = std::max(paperLevel - config.faintDelta, config.inkFloor);
    // The gap band uses a darker limit: the printed outline's anti-aliased
    // tail must not count as ring ink there.
    const int gapLimit = std::max(paperLevel - config.gapInkDelta, config.inkFloor);

    const auto grayAt = [&blurred](int column, int row) {
        return static_cast<int>(blurred.at<uchar>(row, column));
    };
    const auto sampleInk = [&](double u, double v) {
        const int column = static_cast<int>(std::lround((u + scale) * pixelsPerUnit - 0.5));
        const int row = static_cast<int>(std::lround((v + scale) * pixelsPerUnit - 0.5));
        if (column < 0 || column >= size || row < 0 || row >= size) {
            return false;
        }
        return grayAt(column, row) <= inkLimit;
    };

    // Interior ink fractions (r < interiorRadius), the outer annulus
    // (r in [outerAnnulusInner, outerAnnulusOuter]) and the gap band
    // (r in [gapBandInner, gapBandOuter]).
    const double interiorRadius = config.interiorRadius;
    const double outerInner = config.outerAnnulusInner;
    const double outerOuter = config.outerAnnulusOuter;
    const double gapInner = config.gapBandInner;
    const double gapOuter = config.gapBandOuter;
    int interiorTotal = 0;
    int darkCount = 0;
    int faintCount = 0;
    int annulusTotal = 0;
    int annulusDark = 0;
    int gapTotal = 0;
    int gapDark = 0;
    for (int row = 0; row < size; ++row) {
        const double v = (static_cast<double>(row) + 0.5) / pixelsPerUnit - scale;
        for (int column = 0; column < size; ++column) {
            const double u = (static_cast<double>(column) + 0.5) / pixelsPerUnit - scale;
            const double radiusSquared = u * u + v * v;
            const int gray = grayAt(column, row);
            const bool dark = gray <= inkLimit;
            if (radiusSquared <= interiorRadius * interiorRadius) {
                ++interiorTotal;
                if (dark) {
                    ++darkCount;
                }
                if (gray <= faintLimit) {
                    ++faintCount;
                }
            } else if (radiusSquared >= outerInner * outerInner
                       && radiusSquared <= outerOuter * outerOuter) {
                ++annulusTotal;
                if (dark) {
                    ++annulusDark;
                }
            } else if (radiusSquared >= gapInner * gapInner
                       && radiusSquared <= gapOuter * gapOuter) {
                ++gapTotal;
                if (gray <= gapLimit) {
                    ++gapDark;
                }
            }
        }
    }
    if (interiorTotal > 0) {
        metrics.interiorInk = static_cast<double>(darkCount) / static_cast<double>(interiorTotal);
        metrics.faintInteriorInk = static_cast<double>(faintCount) / static_cast<double>(interiorTotal);
    }
    if (annulusTotal > 0) {
        metrics.outerAnnulusInk =
            static_cast<double>(annulusDark) / static_cast<double>(annulusTotal);
    } else {
        // Defensive: an unsampled annulus means the configuration is
        // degenerate (validation should prevent this). A mid-range value
        // blocks both the Empty and the Circled gate, so the bubble can
        // only be classified as Uncertain.
        metrics.outerAnnulusInk = 0.5;
    }
    if (gapTotal > 0) {
        metrics.gapBandInk = static_cast<double>(gapDark) / static_cast<double>(gapTotal);
    } else {
        // Defensive, same reasoning: no samples must not read as "no ink".
        metrics.gapBandInk = 1.0;
    }

    // Angular coverage: fraction of directions from the centre that are
    // mostly ink out to interiorRadius (a fill covers all directions, a
    // single stroke through the centre does not).
    constexpr int kAngularDirections = 24;
    constexpr double kAngularStep = 0.06;
    const double angularStart = 0.15;
    int coveredDirections = 0;
    for (int direction = 0; direction < kAngularDirections; ++direction) {
        const double angle =
            2.0 * kPi * static_cast<double>(direction) / static_cast<double>(kAngularDirections);
        const double cosAngle = std::cos(angle);
        const double sinAngle = std::sin(angle);
        int inkSamples = 0;
        int totalSamples = 0;
        for (double radius = angularStart; radius <= interiorRadius; radius += kAngularStep) {
            ++totalSamples;
            if (sampleInk(radius * cosAngle, radius * sinAngle)) {
                ++inkSamples;
            }
        }
        if (totalSamples > 0 && inkSamples * 2 >= totalSamples) {
            ++coveredDirections;
        }
    }
    metrics.angularCoverage =
        static_cast<double>(coveredDirections) / static_cast<double>(kAngularDirections);

    // Cross probes: oriented lines through the bubble centre.
    struct Probe {
        bool interiorStroke = false;
        bool exteriorStroke = false;
    };
    std::vector<Probe> probes(static_cast<std::size_t>(config.crossOrientationCount));
    const int halfSteps = static_cast<int>(
        std::floor(config.crossOuterRadius / config.crossSampleStep + 1e-9));
    for (int k = 0; k < config.crossOrientationCount; ++k) {
        const double angle = kPi * static_cast<double>(k)
                             / static_cast<double>(config.crossOrientationCount);
        const double cosAngle = std::cos(angle);
        const double sinAngle = std::sin(angle);
        int interiorTotalSamples = 0;
        int interiorInkSamples = 0;
        int positiveTotal = 0;
        int positiveInk = 0;
        bool positiveLastInk = false;
        double positiveLastDistance = -1.0;
        int negativeTotal = 0;
        int negativeInk = 0;
        bool negativeLastInk = false;
        double negativeLastDistance = -1.0;
        for (int step = -halfSteps; step <= halfSteps; ++step) {
            const double t = static_cast<double>(step) * config.crossSampleStep;
            const double distance = std::fabs(t);
            const bool ink = sampleInk(t * cosAngle, t * sinAngle);
            if (distance <= config.crossInRadius + 1e-9) {
                ++interiorTotalSamples;
                if (ink) {
                    ++interiorInkSamples;
                }
            } else if (distance >= config.crossOuterInner - 1e-9
                       && distance <= config.crossOuterRadius + 1e-9) {
                if (t > 0.0) {
                    ++positiveTotal;
                    if (ink) {
                        ++positiveInk;
                    }
                    if (distance > positiveLastDistance) {
                        positiveLastDistance = distance;
                        positiveLastInk = ink;
                    }
                } else {
                    ++negativeTotal;
                    if (ink) {
                        ++negativeInk;
                    }
                    if (distance > negativeLastDistance) {
                        negativeLastDistance = distance;
                        negativeLastInk = ink;
                    }
                }
            }
        }
        const double interiorFraction = interiorTotalSamples > 0
                                            ? static_cast<double>(interiorInkSamples) / interiorTotalSamples
                                            : 0.0;
        const double positiveFraction = positiveTotal > 0
                                            ? static_cast<double>(positiveInk) / positiveTotal
                                            : 0.0;
        const double negativeFraction = negativeTotal > 0
                                            ? static_cast<double>(negativeInk) / negativeTotal
                                            : 0.0;
        const bool positiveReaches = positiveLastInk;
        const bool negativeReaches = negativeLastInk;
        Probe& probe = probes[static_cast<std::size_t>(k)];
        probe.interiorStroke = interiorFraction >= config.crossInteriorMin;
        probe.exteriorStroke = std::min(positiveFraction, negativeFraction) >= config.crossExteriorMin
                               && positiveReaches && negativeReaches;
    }

    // A cross needs two sufficiently separated interior strokes that BOTH
    // protrude beyond the printed bubble: short interior strokes (erased
    // residuals, one stray stroke through the bubble) must not read as a
    // cross, and a cross drawn over a fill still shows its protruding
    // stroke ends. Additionally, protruding ink must be directional: if
    // most orientations qualify as protruding strokes, the ink is a
    // uniform blob (a fill merged with a ring), not an X.
    const int maxExteriorProbes = static_cast<int>(std::floor(
        config.crossMaxExteriorProbeFraction * static_cast<double>(config.crossOrientationCount) + 1e-9));
    int exteriorProbeCount = 0;
    for (const Probe& probe : probes) {
        if (probe.exteriorStroke) {
            ++exteriorProbeCount;
        }
    }
    if (exteriorProbeCount <= maxExteriorProbes) {
        for (int first = 0; first < config.crossOrientationCount && !metrics.cross; ++first) {
            const Probe& probeA = probes[static_cast<std::size_t>(first)];
            if (!probeA.interiorStroke || !probeA.exteriorStroke) {
                continue;
            }
            for (int second = first + 1; second < config.crossOrientationCount; ++second) {
                const Probe& probeB = probes[static_cast<std::size_t>(second)];
                if (!probeB.interiorStroke || !probeB.exteriorStroke) {
                    continue;
                }
                const double separation = 180.0 * static_cast<double>(second - first)
                                          / static_cast<double>(config.crossOrientationCount);
                const double angleBetween = std::min(separation, 180.0 - separation);
                if (angleBetween + 1e-9 < config.crossMinSeparationDegrees) {
                    continue;
                }
                metrics.cross = true;
                break;
            }
        }
    }

    return metrics;
}

core::MarkState classifyBubble(const BubbleMetrics& metrics, const BubbleClassifierConfig& config)
{
    if (metrics.cross) {
        return core::MarkState::Crossed;
    }
    if (metrics.interiorInk >= config.filledMinInteriorInk
        && metrics.angularCoverage >= config.filledMinAngularCoverage) {
        return core::MarkState::Filled;
    }
    if (metrics.interiorInk <= config.circleMaxInteriorInk
        && metrics.outerAnnulusInk >= config.circledMinOuterInk) {
        return core::MarkState::Circled;
    }
    if (metrics.interiorInk <= config.emptyInteriorMax
        && metrics.outerAnnulusInk <= config.emptyMaxOuterInk
        && metrics.gapBandInk <= config.emptyMaxGapInk
        && metrics.faintInteriorInk < config.faintResidualMax) {
        return core::MarkState::Empty;
    }
    return core::MarkState::Uncertain;
}

} // namespace

GeometryBubbleRecognizer::GeometryBubbleRecognizer(BubbleClassifierConfig config)
    : config_(std::move(config))
{
    if (!isValidConfig(config_)) {
        throw std::invalid_argument("invalid bubble classifier configuration");
    }
}

RecognizeResult GeometryBubbleRecognizer::recognize(const cv::Mat& deskewed,
                                                    const imaging::SheetLayout& layout) const
{
    RecognizeResult result;

    const imaging::SheetLayoutError layoutError = imaging::validateSheetLayout(layout);
    if (!layoutError.ok()) {
        result.error = makeError(RecognizeErrorCode::InvalidLayout,
                                 "invalid sheet layout: " + layoutError.message,
                                 layoutError.questionNumber, layoutError.optionIndex);
        result.error.layoutError = layoutError;
        return result;
    }

    cv::Mat gray;
    if (!toGray8(deskewed, gray)) {
        result.error = makeError(RecognizeErrorCode::InvalidImage,
                                 deskewed.empty()
                                     ? "deskewed image is empty"
                                     : "deskewed image must be 8-bit grayscale, BGR or BGRA");
        return result;
    }

    const imaging::LayoutMapper mapper(gray.cols, gray.rows);

    std::vector<RecognizedQuestion> questions;
    questions.reserve(layout.questions.size());
    for (const imaging::QuestionRegion& question : layout.questions) {
        RecognizedQuestion recognized;
        recognized.questionNumber = question.questionNumber;
        recognized.optionStates.reserve(question.options.size());
        for (std::size_t optionIndex = 0; optionIndex < question.options.size(); ++optionIndex) {
            const imaging::PixelBubble bubble = mapper.toPixel(question.options[optionIndex]);
            const double roiWidth = 2.0 * config_.roiScale * bubble.radiusX;
            const double roiHeight = 2.0 * config_.roiScale * bubble.radiusY;
            if (roiWidth < config_.minRoiPixels || roiHeight < config_.minRoiPixels) {
                result.error = makeError(RecognizeErrorCode::RegionTooSmall,
                                         "bubble region of question "
                                             + std::to_string(question.questionNumber)
                                             + " option " + std::to_string(optionIndex)
                                             + " is smaller than the minimum ROI size",
                                         question.questionNumber,
                                         static_cast<int>(optionIndex));
                result.questions.clear();
                return result;
            }
            const cv::Mat roi = extractCanonicalRoi(gray, bubble, config_);
            const BubbleMetrics metrics = measureBubble(roi, config_);
            recognized.optionStates.push_back(classifyBubble(metrics, config_));
        }
        questions.push_back(std::move(recognized));
    }

    result.questions = std::move(questions);
    return result;
}

} // namespace exam_scanner::recognition
