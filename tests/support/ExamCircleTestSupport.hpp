#pragma once

// Synthetic exam-page drawing helpers for the M8 E4 circled-answer tests
// (`recognition.exam_circles` and the model-backed end-to-end case in
// `recognition.page_ocr`).
//
// Everything is deterministic: the random numbers come from a small
// platform-independent LCG seeded by the caller (never rand() or time), so
// the same seed draws the same pixels on every compiler and run.

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace exam_scanner::test {

/// Deterministic 64-bit linear congruential generator (LCG). Documented
/// seeds are passed per call site; never uses rand()/time.
class CircleTestLcg {
public:
    explicit CircleTestLcg(std::uint64_t seed)
        : state_(seed * 6364136223846793005ull + 1442695040888963407ull)
    {
    }

    /// Next 32-bit value from the high bits of the LCG state.
    std::uint32_t next()
    {
        state_ = state_ * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<std::uint32_t>(state_ >> 32);
    }

    /// Uniform value in [low, high).
    double uniform(double low, double high)
    {
        const double unit = static_cast<double>(next()) / 4294967296.0;
        return low + (high - low) * unit;
    }

private:
    std::uint64_t state_;
};

/// Default synthetic exam page size (A4-ish at 150 dpi, pixels).
inline constexpr int kExamPageWidth = 1240;
inline constexpr int kExamPageHeight = 1754;

/// Option label font: cv::FONT_HERSHEY_SIMPLEX at scale 1.7 with thickness 2
/// draws a "A." text block about 43-46 px tall (measured by cv::getTextSize).
inline constexpr double kOptionFontScale = 1.7;
inline constexpr int kOptionFontThickness = 2;

/// Pen colors in BGR. Blue and purple have a large channel spread
/// (>= kCircleColorSpreadMin); the low-spread dark color mimics a black pen
/// and must never be detected by the color rule.
inline const cv::Scalar kBluePenBgr(200, 60, 20);
inline const cv::Scalar kPurplePenBgr(170, 60, 190);
inline const cv::Scalar kLowSpreadPenBgr(30, 25, 20);
inline const cv::Scalar kPrintedBlackBgr(20, 20, 20);

/// Draws the option label `letter` + "." with its text box top-left at
/// (x, y) and returns the exact box recorded for the layout (the same rect
/// the text was drawn into).
inline cv::Rect drawOptionLabel(cv::Mat& page, int x, int y, char letter,
                                const cv::Scalar& colorBgr = kPrintedBlackBgr)
{
    const std::string text = std::string(1, letter) + ".";
    int baseline = 0;
    const cv::Size textSize = cv::getTextSize(text, cv::FONT_HERSHEY_SIMPLEX,
                                              kOptionFontScale, kOptionFontThickness,
                                              &baseline);
    const cv::Rect box(x, y, textSize.width, textSize.height + baseline);
    cv::putText(page, text, cv::Point(x, y + textSize.height), cv::FONT_HERSHEY_SIMPLEX,
                kOptionFontScale, colorBgr, kOptionFontThickness);
    return box;
}

/// Points of a hand-like wobbly ellipse ring around (cx, cy): 40-60 points
/// around an ellipse of half extents (rx, ry) with per-point radius wobble
/// (+-15..25% from the LCG), slight rotation (+-0.25 rad) and centre jitter
/// up to +-10% of the radii.
inline std::vector<cv::Point> wobblyRingPoints(double cx, double cy, double rx, double ry,
                                               double startAngle, double sweep,
                                               CircleTestLcg& rng)
{
    const int pointCount = 40 + static_cast<int>(rng.next() % 21u); // 40..60
    const double wobble = rng.uniform(0.15, 0.25);
    const double rotation = rng.uniform(-0.25, 0.25);
    const double centerX = cx + rng.uniform(-0.10, 0.10) * rx;
    const double centerY = cy + rng.uniform(-0.10, 0.10) * ry;
    const double cosRotation = std::cos(rotation);
    const double sinRotation = std::sin(rotation);

    std::vector<cv::Point> points;
    points.reserve(static_cast<std::size_t>(pointCount) + 1);
    for (int index = 0; index < pointCount; ++index) {
        const double t = startAngle + sweep * static_cast<double>(index)
                / static_cast<double>(pointCount - 1);
        const double factor = 1.0 + rng.uniform(-wobble, wobble);
        const double localX = rx * factor * std::cos(t);
        const double localY = ry * factor * std::sin(t);
        const double worldX = centerX + cosRotation * localX - sinRotation * localY;
        const double worldY = centerY + sinRotation * localX + cosRotation * localY;
        points.emplace_back(static_cast<int>(std::lround(worldX)),
                            static_cast<int>(std::lround(worldY)));
    }
    return points;
}

/// Draws a hand-like CLOSED wobbly ring around (cx, cy) with half extents
/// (rx, ry), stroke thickness 3 +- 1, in `colorBgr`.
inline void drawWobblyCircle(cv::Mat& page, double cx, double cy, double rx, double ry,
                             const cv::Scalar& colorBgr, std::uint64_t seed)
{
    constexpr double kPi = 3.14159265358979323846;
    CircleTestLcg rng(seed);
    const int thickness = 2 + static_cast<int>(rng.next() % 3u); // 2..4
    std::vector<cv::Point> points =
        wobblyRingPoints(cx, cy, rx, ry, 0.0, 2.0 * kPi, rng);
    points.pop_back(); // last point repeats the first when sweep == 2*pi
    const std::vector<std::vector<cv::Point>> curves{points};
    cv::polylines(page, curves, true, colorBgr, thickness, cv::LINE_8);
}

/// Draws an OPEN wobbly arc of the ring around (cx, cy), sweeping `sweep`
/// radians from `startAngle` (used for partial-ring cases).
inline void drawWobblyArc(cv::Mat& page, double cx, double cy, double rx, double ry,
                          double startAngle, double sweep, const cv::Scalar& colorBgr,
                          std::uint64_t seed)
{
    CircleTestLcg rng(seed);
    const int thickness = 2 + static_cast<int>(rng.next() % 3u);
    const std::vector<cv::Point> points =
        wobblyRingPoints(cx, cy, rx, ry, startAngle, sweep, rng);
    const std::vector<std::vector<cv::Point>> curves{points};
    cv::polylines(page, curves, false, colorBgr, thickness, cv::LINE_8);
}

} // namespace exam_scanner::test
