#include "SyntheticSheet.hpp"

#include <exam_scanner/imaging/layout_mapper.hpp>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace exam_scanner::test {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

/// Ellipse in page pixel coordinates (continuous).
struct BubblePixels {
    double cx = 0.0;
    double cy = 0.0;
    double rx = 0.0;
    double ry = 0.0;
};

BubblePixels toBubblePixels(const imaging::PixelBubble& pixelBubble)
{
    return BubblePixels{pixelBubble.centerX, pixelBubble.centerY,
                        pixelBubble.radiusX, pixelBubble.radiusY};
}

double meanRadius(const BubblePixels& bubble)
{
    return 0.5 * (bubble.rx + bubble.ry);
}

/// Stroke thickness in pixels from a thickness in bubble-radius units.
int strokePixels(double units, const BubblePixels& bubble)
{
    return std::max(1, static_cast<int>(std::lround(units * meanRadius(bubble))));
}

cv::Point toPoint(double x, double y)
{
    return cv::Point(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)));
}

void drawFilledEllipse(cv::Mat& page, const BubblePixels& bubble, double factor, int gray)
{
    cv::ellipse(page, toPoint(bubble.cx, bubble.cy),
                cv::Size(static_cast<int>(std::lround(bubble.rx * factor)),
                         static_cast<int>(std::lround(bubble.ry * factor))),
                0.0, 0.0, 360.0, cv::Scalar(gray), cv::FILLED, cv::LINE_AA);
}

/// Closed wobbly ring around the bubble: radius(angle) = baseRadius + wobble
/// * (0.65 sin(2a + p1) + 0.35 sin(3a + p2)) + small jitter.
std::vector<cv::Point> ellipseRing(const BubblePixels& bubble, double baseRadius,
                                   double wobble, TestRng& rng)
{
    const double phase1 = rng.uniform(0.0, kTwoPi);
    const double phase2 = rng.uniform(0.0, kTwoPi);
    const int count = 48;
    std::vector<cv::Point> points;
    points.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const double angle = kTwoPi * static_cast<double>(i) / static_cast<double>(count);
        const double radius = baseRadius
                              + wobble * (0.65 * std::sin(2.0 * angle + phase1)
                                          + 0.35 * std::sin(3.0 * angle + phase2))
                              + rng.uniform(-0.015, 0.015);
        points.push_back(toPoint(bubble.cx + std::cos(angle) * radius * bubble.rx,
                                 bubble.cy + std::sin(angle) * radius * bubble.ry));
    }
    return points;
}

/// Line through the bubble centre at `angle`, spanning factor * radius on both
/// sides (in bubble-radius units, scaled by the ellipse radii).
void drawChord(cv::Mat& page, const BubblePixels& bubble, double angle, double factor,
               int gray, int thickness)
{
    const double cosAngle = std::cos(angle);
    const double sinAngle = std::sin(angle);
    const cv::Point first = toPoint(bubble.cx - factor * cosAngle * bubble.rx,
                                    bubble.cy - factor * sinAngle * bubble.ry);
    const cv::Point second = toPoint(bubble.cx + factor * cosAngle * bubble.rx,
                                     bubble.cy + factor * sinAngle * bubble.ry);
    cv::line(page, first, second, cv::Scalar(gray), thickness, cv::LINE_AA);
}

/// Hand-drawn X: two slightly curved, roughly perpendicular strokes that run
/// through the centre and protrude well beyond the bubble outline.
void drawCross(cv::Mat& page, const BubblePixels& bubble, TestRng& rng)
{
    const double baseAngle = kPi / 4.0 + rng.uniform(-0.05, 0.05);
    const int thickness = strokePixels(0.20, bubble);
    for (int stroke = 0; stroke < 2; ++stroke) {
        const double angle = baseAngle + static_cast<double>(stroke) * (kPi / 2.0)
                             + rng.uniform(-0.04, 0.04);
        const double cosAngle = std::cos(angle);
        const double sinAngle = std::sin(angle);
        const double extent = 1.64;
        const int segments = 8;
        const double bend = (stroke == 0 ? 1.0 : -1.0) * 0.045;
        std::vector<cv::Point> points;
        points.reserve(static_cast<std::size_t>(segments) + 1);
        for (int i = 0; i <= segments; ++i) {
            const double fraction = static_cast<double>(i) / static_cast<double>(segments);
            const double t = -extent + 2.0 * extent * fraction;
            const double lateral = bend * std::sin(kPi * fraction) + rng.uniform(-0.015, 0.015);
            const double u = t * cosAngle - lateral * sinAngle;
            const double v = t * sinAngle + lateral * cosAngle;
            points.push_back(toPoint(bubble.cx + u * bubble.rx, bubble.cy + v * bubble.ry));
        }
        cv::polylines(page, points, false, cv::Scalar(22), thickness, cv::LINE_AA);
    }
}

void drawMark(cv::Mat& page, const BubblePixels& bubble, MarkStyle style, TestRng& rng)
{
    switch (style) {
    case MarkStyle::Blank:
        break;
    case MarkStyle::FilledPencil:
        drawFilledEllipse(page, bubble, 0.90, 100);
        break;
    case MarkStyle::FilledLightPencil:
        drawFilledEllipse(page, bubble, 0.88, 178);
        break;
    case MarkStyle::FilledMarker: {
        drawFilledEllipse(page, bubble, 1.03, 15);
        BubblePixels shifted = bubble;
        shifted.cx += rng.uniform(-0.05, 0.05) * bubble.rx;
        shifted.cy += rng.uniform(-0.05, 0.05) * bubble.ry;
        drawFilledEllipse(page, shifted, 0.98, 15);
        break;
    }
    case MarkStyle::HatchFill: {
        const int thickness = strokePixels(0.20, bubble);
        const int count = 10;
        const double base = rng.uniform(0.0, kPi);
        for (int i = 0; i < count; ++i) {
            const double angle = base + kPi * static_cast<double>(i) / static_cast<double>(count)
                                 + rng.uniform(-0.08, 0.08);
            drawChord(page, bubble, angle, rng.uniform(0.80, 0.93), 105, thickness);
        }
        break;
    }
    case MarkStyle::CircledNormal: {
        const std::vector<cv::Point> ring = ellipseRing(bubble, 1.22, 0.07, rng);
        cv::polylines(page, ring, true, cv::Scalar(25), strokePixels(0.27, bubble), cv::LINE_AA);
        break;
    }
    case MarkStyle::CircledLarge: {
        const std::vector<cv::Point> ring = ellipseRing(bubble, 1.32, 0.05, rng);
        cv::polylines(page, ring, true, cv::Scalar(25), strokePixels(0.27, bubble), cv::LINE_AA);
        break;
    }
    case MarkStyle::CircledTracedThin: {
        const std::vector<cv::Point> ring = ellipseRing(bubble, 1.01, 0.015, rng);
        cv::polylines(page, ring, true, cv::Scalar(25), strokePixels(0.13, bubble), cv::LINE_AA);
        break;
    }
    case MarkStyle::CircledIncomplete: {
        // Roughly 45% of a hand-drawn ring: it never closes.
        const std::vector<cv::Point> ring = ellipseRing(bubble, 1.22, 0.05, rng);
        const std::vector<cv::Point> arc(ring.begin(), ring.begin() + 22);
        cv::polylines(page, arc, false, cv::Scalar(25), strokePixels(0.27, bubble), cv::LINE_AA);
        break;
    }
    case MarkStyle::Crossed:
        drawCross(page, bubble, rng);
        break;
    case MarkStyle::CrossedOverCircled: {
        const std::vector<cv::Point> ring = ellipseRing(bubble, 1.22, 0.07, rng);
        cv::polylines(page, ring, true, cv::Scalar(25), strokePixels(0.27, bubble), cv::LINE_AA);
        drawCross(page, bubble, rng);
        break;
    }
    case MarkStyle::CrossedOverFilled:
        drawFilledEllipse(page, bubble, 0.95, 30);
        drawCross(page, bubble, rng);
        break;
    case MarkStyle::OverFilled:
        // Solid fill bleeding ~30% past the printed outline: must stay
        // Filled, never read as a cross (review finding: the exterior
        // cross probes used to accept the fill edge).
        drawFilledEllipse(page, bubble, 1.30, 15);
        break;
    case MarkStyle::FilledPlusRing: {
        // Fill plus a ring around it, with NO cross: must stay Filled.
        drawFilledEllipse(page, bubble, 0.95, 30);
        const std::vector<cv::Point> ring = ellipseRing(bubble, 1.22, 0.07, rng);
        cv::polylines(page, ring, true, cv::Scalar(25), strokePixels(0.27, bubble), cv::LINE_AA);
        break;
    }
    case MarkStyle::RingTight: {
        // Thin ring drawn tight around the printed outline, below the
        // outer annulus: must NOT be a confident Empty (review finding:
        // ink between the interior disk and the outer annulus used to be
        // invisible to the classifier).
        const std::vector<cv::Point> ring = ellipseRing(bubble, 1.10, 0.02, rng);
        cv::polylines(page, ring, true, cv::Scalar(25), strokePixels(0.13, bubble), cv::LINE_AA);
        break;
    }
    case MarkStyle::HalfFillStroke: {
        // One thick stroke through the bubble, but clearly thinner than a
        // fill: at ~0.26 radius-units it covers roughly a third of the
        // interior disk, which must stay in the Uncertain band (interior
        // ink between empty and filled), not reach the Filled threshold.
        const double angle = 0.6 + rng.uniform(-0.25, 0.25);
        drawChord(page, bubble, angle, 1.10, 45, strokePixels(0.26, bubble));
        break;
    }
    case MarkStyle::SingleSlash: {
        const double angle = rng.uniform(0.0, kPi);
        drawChord(page, bubble, angle, 1.45, 22, strokePixels(0.20, bubble));
        break;
    }
    case MarkStyle::ErasedLight: {
        for (int i = 0; i < 4; ++i) {
            drawChord(page, bubble, rng.uniform(0.0, kPi), rng.uniform(0.75, 0.90),
                      234, strokePixels(0.13, bubble));
        }
        break;
    }
    case MarkStyle::ErasedSmudge:
        drawFilledEllipse(page, bubble, 0.85, 222);
        break;
    case MarkStyle::ErasedPartial: {
        for (int i = 0; i < 3; ++i) {
            const double angle = kPi * static_cast<double>(i) / 3.0 + rng.uniform(-0.15, 0.15);
            drawChord(page, bubble, angle, 0.70, 195, strokePixels(0.13, bubble));
        }
        break;
    }
    case MarkStyle::SmudgeFaint: {
        BubblePixels offset = bubble;
        offset.cx += 0.25 * bubble.rx;
        offset.cy -= 0.20 * bubble.ry;
        drawFilledEllipse(page, offset, 0.38, 231);
        break;
    }
    }
}

} // namespace

std::uint64_t TestRng::next()
{
    state_ ^= state_ >> 12;
    state_ ^= state_ << 25;
    state_ ^= state_ >> 27;
    return state_ * 2685821657736338717ull;
}

double TestRng::uniform()
{
    return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0);
}

double TestRng::uniform(double low, double high)
{
    return low + (high - low) * uniform();
}

double TestRng::normal(double mean, double stddev)
{
    const double first = std::max(uniform(), 1e-12);
    const double second = uniform();
    return mean + stddev * std::sqrt(-2.0 * std::log(first)) * std::cos(kTwoPi * second);
}

std::uint64_t mixSeed(std::uint64_t base, std::uint64_t first, std::uint64_t second)
{
    std::uint64_t mixed = base ^ (first * 0x9E3779B97F4A7C15ull)
                          ^ (second * 0xBF58476D1CE4E5B9ull);
    mixed ^= mixed >> 30;
    mixed *= 0xBF58476D1CE4E5B9ull;
    mixed ^= mixed >> 27;
    mixed *= 0x94D049BB133111EBull;
    mixed ^= mixed >> 31;
    return mixed;
}

core::MarkState expectedMarkState(MarkStyle style)
{
    switch (style) {
    case MarkStyle::Blank:
    case MarkStyle::ErasedLight:
    case MarkStyle::SmudgeFaint:
    case MarkStyle::CircledTracedThin:
        // CircledTracedThin: a thin ring traced over the printed outline
        // measures like a blank bubble under camera warp (gap-band ink
        // <= 0.61 vs a tight ring's >= 0.86) and is reported as Empty;
        // see the recognizer header for the documented trade-off.
        return core::MarkState::Empty;
    case MarkStyle::FilledPencil:
    case MarkStyle::FilledLightPencil:
    case MarkStyle::FilledMarker:
    case MarkStyle::HatchFill:
        return core::MarkState::Filled;
    case MarkStyle::CircledNormal:
    case MarkStyle::CircledLarge:
        return core::MarkState::Circled;
    case MarkStyle::Crossed:
    case MarkStyle::CrossedOverCircled:
    case MarkStyle::CrossedOverFilled:
        return core::MarkState::Crossed;
    case MarkStyle::OverFilled:
    case MarkStyle::FilledPlusRing:
        return core::MarkState::Filled;
    case MarkStyle::RingTight:
    case MarkStyle::CircledIncomplete:
    case MarkStyle::HalfFillStroke:
    case MarkStyle::SingleSlash:
    case MarkStyle::ErasedSmudge:
    case MarkStyle::ErasedPartial:
        return core::MarkState::Uncertain;
    }
    return core::MarkState::Uncertain;
}

const char* markStyleName(MarkStyle style)
{
    switch (style) {
    case MarkStyle::Blank: return "Blank";
    case MarkStyle::FilledPencil: return "FilledPencil";
    case MarkStyle::FilledLightPencil: return "FilledLightPencil";
    case MarkStyle::FilledMarker: return "FilledMarker";
    case MarkStyle::HatchFill: return "HatchFill";
    case MarkStyle::CircledNormal: return "CircledNormal";
    case MarkStyle::CircledLarge: return "CircledLarge";
    case MarkStyle::CircledTracedThin: return "CircledTracedThin";
    case MarkStyle::CircledIncomplete: return "CircledIncomplete";
    case MarkStyle::Crossed: return "Crossed";
    case MarkStyle::CrossedOverCircled: return "CrossedOverCircled";
    case MarkStyle::CrossedOverFilled: return "CrossedOverFilled";
    case MarkStyle::OverFilled: return "OverFilled";
    case MarkStyle::FilledPlusRing: return "FilledPlusRing";
    case MarkStyle::RingTight: return "RingTight";
    case MarkStyle::HalfFillStroke: return "HalfFillStroke";
    case MarkStyle::SingleSlash: return "SingleSlash";
    case MarkStyle::ErasedLight: return "ErasedLight";
    case MarkStyle::ErasedSmudge: return "ErasedSmudge";
    case MarkStyle::ErasedPartial: return "ErasedPartial";
    case MarkStyle::SmudgeFaint: return "SmudgeFaint";
    }
    return "Unknown";
}

const std::vector<MarkStyle>& allMarkStyles()
{
    static const std::vector<MarkStyle> styles = {
        MarkStyle::Blank,
        MarkStyle::FilledPencil,
        MarkStyle::FilledLightPencil,
        MarkStyle::FilledMarker,
        MarkStyle::HatchFill,
        MarkStyle::CircledNormal,
        MarkStyle::CircledLarge,
        MarkStyle::CircledTracedThin,
        MarkStyle::CircledIncomplete,
        MarkStyle::Crossed,
        MarkStyle::CrossedOverCircled,
        MarkStyle::CrossedOverFilled,
        MarkStyle::OverFilled,
        MarkStyle::FilledPlusRing,
        MarkStyle::RingTight,
        MarkStyle::HalfFillStroke,
        MarkStyle::SingleSlash,
        MarkStyle::ErasedLight,
        MarkStyle::ErasedSmudge,
        MarkStyle::ErasedPartial,
        MarkStyle::SmudgeFaint,
    };
    return styles;
}

imaging::SheetLayout makeSyntheticLayout(const SyntheticSheetGeometry& geometry,
                                         int questionCount, int optionCount)
{
    if (questionCount < 1 || optionCount < 1) {
        throw std::invalid_argument("synthetic layout needs at least one question and option");
    }
    imaging::SheetLayout layout;
    layout.examCode = "101";
    layout.pageAspectRatio = static_cast<double>(geometry.pageWidth)
                             / static_cast<double>(geometry.pageHeight);

    // Corner calibration marks in TL, TR, BR, BL order.
    const double markRadiusX = static_cast<double>(geometry.calibrationMarkRadiusPixels)
                               / static_cast<double>(geometry.pageWidth);
    const double markRadiusY = static_cast<double>(geometry.calibrationMarkRadiusPixels)
                               / static_cast<double>(geometry.pageHeight);
    const std::array<imaging::NormalizedPoint, 4> markCenters = {
        imaging::NormalizedPoint{0.055, 0.045},
        imaging::NormalizedPoint{0.945, 0.045},
        imaging::NormalizedPoint{0.945, 0.955},
        imaging::NormalizedPoint{0.055, 0.955},
    };
    for (std::size_t i = 0; i < markCenters.size(); ++i) {
        layout.calibrationMarks[i].center = markCenters[i];
        layout.calibrationMarks[i].radiusX = markRadiusX;
        layout.calibrationMarks[i].radiusY = markRadiusY;
    }

    // Student information boxes along the top edge.
    layout.studentInfoBoxes.push_back(imaging::StudentInfoBox{"studentName", {0.12, 0.022, 0.30, 0.028}});
    layout.studentInfoBoxes.push_back(imaging::StudentInfoBox{"className", {0.46, 0.022, 0.16, 0.028}});
    layout.studentInfoBoxes.push_back(imaging::StudentInfoBox{"examCode", {0.66, 0.022, 0.12, 0.028}});

    // Two columns of question rows; options in a horizontal row per question.
    const double radiusX = static_cast<double>(geometry.bubbleRadiusPixels)
                           / static_cast<double>(geometry.pageWidth);
    const double radiusY = static_cast<double>(geometry.bubbleRadiusPixels)
                           / static_cast<double>(geometry.pageHeight);
    const int columns = 2;
    const int rowsPerColumn = (questionCount + columns - 1) / columns;
    const double columnStartX[2] = {0.16, 0.59};
    const double optionSpacingX = 0.068;
    const double firstRowY = 0.30;
    const double rowSpacingY = (rowsPerColumn > 1)
                                   ? std::min(0.062, 0.55 / static_cast<double>(rowsPerColumn - 1))
                                   : 0.062;

    for (int index = 0; index < questionCount; ++index) {
        const int column = index / rowsPerColumn;
        const int row = index % rowsPerColumn;
        imaging::QuestionRegion question;
        question.questionNumber = index + 1;
        for (int option = 0; option < optionCount; ++option) {
            imaging::BubbleRegion bubble;
            bubble.center.x = (column < columns ? columnStartX[column] : columnStartX[0])
                              + static_cast<double>(option) * optionSpacingX;
            bubble.center.y = firstRowY + static_cast<double>(row) * rowSpacingY;
            bubble.radiusX = radiusX;
            bubble.radiusY = radiusY;
            question.options.push_back(bubble);
        }
        layout.questions.push_back(std::move(question));
    }
    return layout;
}

std::array<cv::Point2f, 4> printedBorderCorners(const SyntheticSheetGeometry& geometry)
{
    const float left = static_cast<float>(geometry.borderInset);
    const float top = static_cast<float>(geometry.borderInset);
    const float right = static_cast<float>(geometry.pageWidth - 1 - geometry.borderInset);
    const float bottom = static_cast<float>(geometry.pageHeight - 1 - geometry.borderInset);
    return {cv::Point2f(left, top), cv::Point2f(right, top),
            cv::Point2f(right, bottom), cv::Point2f(left, bottom)};
}

MarkGrid assignMarkStyles(int questionCount, int optionCount, std::uint64_t seed)
{
    const std::vector<MarkStyle>& styles = allMarkStyles();
    const std::size_t stride = 5;
    const std::size_t count = styles.size();
    MarkGrid grid(static_cast<std::size_t>(questionCount),
                  std::vector<MarkStyle>(static_cast<std::size_t>(optionCount), MarkStyle::Blank));
    std::size_t counter = 0;
    for (int question = 0; question < questionCount; ++question) {
        for (int option = 0; option < optionCount; ++option) {
            const std::size_t index = (counter * stride + static_cast<std::size_t>(seed)) % count;
            grid[static_cast<std::size_t>(question)][static_cast<std::size_t>(option)] = styles[index];
            ++counter;
        }
    }
    return grid;
}

cv::Mat renderSheet(const imaging::SheetLayout& layout, const MarkGrid& marks,
                    const RenderOptions& options)
{
    const SyntheticSheetGeometry& geometry = options.geometry;
    if (marks.size() != layout.questions.size()) {
        throw std::invalid_argument("mark grid does not match layout question count");
    }
    for (std::size_t i = 0; i < marks.size(); ++i) {
        if (marks[i].size() != layout.questions[i].options.size()) {
            throw std::invalid_argument("mark grid does not match layout option count");
        }
    }

    cv::Mat page(geometry.pageHeight, geometry.pageWidth, CV_8UC1,
                 cv::Scalar(geometry.paperGray));
    const imaging::LayoutMapper mapper(geometry.pageWidth, geometry.pageHeight);

    if (options.drawPrintedContent) {
        cv::rectangle(page, cv::Point(geometry.borderInset, geometry.borderInset),
                      cv::Point(geometry.pageWidth - 1 - geometry.borderInset,
                                geometry.pageHeight - 1 - geometry.borderInset),
                      cv::Scalar(geometry.printedGray), geometry.borderThickness, cv::LINE_8);

        for (const imaging::CalibrationMark& mark : layout.calibrationMarks) {
            const imaging::PixelBubble markPixels = mapper.toPixel(
                imaging::BubbleRegion{mark.center, mark.radiusX, mark.radiusY});
            cv::ellipse(page, toPoint(markPixels.centerX, markPixels.centerY),
                        cv::Size(static_cast<int>(std::lround(markPixels.radiusX)),
                                 static_cast<int>(std::lround(markPixels.radiusY))),
                        0.0, 0.0, 360.0, cv::Scalar(geometry.printedGray), cv::FILLED, cv::LINE_AA);
        }

        for (const imaging::StudentInfoBox& box : layout.studentInfoBoxes) {
            const imaging::PixelRect rect = mapper.toPixel(box.bounds);
            cv::rectangle(page, toPoint(rect.x, rect.y), toPoint(rect.x + rect.width, rect.y + rect.height),
                          cv::Scalar(150), 1, cv::LINE_8);
            const std::string label = box.id == "studentName" ? "Ho ten:"
                                      : box.id == "className" ? "Lop:" : "Ma de:";
            cv::putText(page, label,
                        toPoint(rect.x + 4.0, rect.y + rect.height * 0.72),
                        cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(90), 1, cv::LINE_AA);
        }

        for (const imaging::QuestionRegion& question : layout.questions) {
            if (question.options.empty()) {
                continue;
            }
            const imaging::PixelBubble first = mapper.toPixel(question.options[0]);
            const double numberScale = std::clamp(first.radiusX * 0.032, 0.2, 0.6);
            cv::putText(page, std::to_string(question.questionNumber) + ".",
                        toPoint(first.centerX - 5.6 * first.radiusX,
                                first.centerY + 0.35 * first.radiusY),
                        cv::FONT_HERSHEY_SIMPLEX, numberScale, cv::Scalar(geometry.printedGray),
                        1, cv::LINE_AA);
            for (std::size_t optionIndex = 0; optionIndex < question.options.size(); ++optionIndex) {
                const imaging::PixelBubble bubble = mapper.toPixel(question.options[optionIndex]);
                const std::string letter(1, static_cast<char>('A' + static_cast<int>(optionIndex)));
                const double letterScale = std::clamp(bubble.radiusX * 0.028, 0.2, 0.6);
                cv::putText(page, letter,
                            toPoint(bubble.centerX - 2.65 * bubble.radiusX,
                                    bubble.centerY + 0.38 * bubble.radiusY),
                            cv::FONT_HERSHEY_SIMPLEX, letterScale, cv::Scalar(geometry.printedGray),
                            1, cv::LINE_AA);
            }
        }
    }

    for (std::size_t questionIndex = 0; questionIndex < layout.questions.size(); ++questionIndex) {
        const imaging::QuestionRegion& question = layout.questions[questionIndex];
        for (std::size_t optionIndex = 0; optionIndex < question.options.size(); ++optionIndex) {
            const BubblePixels bubble = toBubblePixels(mapper.toPixel(question.options[optionIndex]));
            if (options.drawPrintedContent) {
                cv::ellipse(page, toPoint(bubble.cx, bubble.cy),
                            cv::Size(static_cast<int>(std::lround(bubble.rx)),
                                     static_cast<int>(std::lround(bubble.ry))),
                            0.0, 0.0, 360.0, cv::Scalar(geometry.printedGray),
                            strokePixels(0.13, bubble), cv::LINE_AA);
            }
            TestRng rng(mixSeed(options.markSeed, static_cast<std::uint64_t>(questionIndex),
                                static_cast<std::uint64_t>(optionIndex)));
            drawMark(page, bubble, marks[questionIndex][optionIndex], rng);
        }
    }

    return page;
}

void addSensorNoise(cv::Mat& image, double sigma, std::uint64_t seed)
{
    if (image.empty() || sigma <= 0.0 || image.type() != CV_8UC1) {
        return;
    }
    TestRng rng(seed);
    for (int row = 0; row < image.rows; ++row) {
        uchar* line = image.ptr<uchar>(row);
        for (int column = 0; column < image.cols; ++column) {
            const double value = static_cast<double>(line[column]) + rng.normal(0.0, sigma);
            line[column] = static_cast<uchar>(std::lround(std::clamp(value, 0.0, 255.0)));
        }
    }
}

PerspectiveDistortion makeCameraDistortion(double rotationDegrees, double perspectiveStrength,
                                           int canvasWidth, int canvasHeight,
                                           double pageAspectRatio)
{
    PerspectiveDistortion distortion;
    distortion.canvasWidth = canvasWidth;
    distortion.canvasHeight = canvasHeight;

    const double pageHeight = 0.82 * static_cast<double>(canvasHeight);
    const double pageWidth = pageHeight * pageAspectRatio;
    const double centerX = 0.5 * static_cast<double>(canvasWidth);
    const double centerY = 0.5 * static_cast<double>(canvasHeight);

    std::array<cv::Point2f, 4> corners = {
        cv::Point2f(static_cast<float>(-0.5 * pageWidth), static_cast<float>(-0.5 * pageHeight)),
        cv::Point2f(static_cast<float>(0.5 * pageWidth), static_cast<float>(-0.5 * pageHeight)),
        cv::Point2f(static_cast<float>(0.5 * pageWidth), static_cast<float>(0.5 * pageHeight)),
        cv::Point2f(static_cast<float>(-0.5 * pageWidth), static_cast<float>(0.5 * pageHeight)),
    };

    // Perspective taper: top edge squeezed, bottom edge stretched.
    const double topScale = 1.0 - perspectiveStrength;
    const double bottomScale = 1.0 + perspectiveStrength;
    corners[0].x = static_cast<float>(corners[0].x * topScale);
    corners[1].x = static_cast<float>(corners[1].x * topScale);
    corners[2].x = static_cast<float>(corners[2].x * bottomScale);
    corners[3].x = static_cast<float>(corners[3].x * bottomScale);

    const double radians = rotationDegrees * kPi / 180.0;
    const double cosAngle = std::cos(radians);
    const double sinAngle = std::sin(radians);
    for (cv::Point2f& corner : corners) {
        const double x = static_cast<double>(corner.x) * cosAngle
                         - static_cast<double>(corner.y) * sinAngle;
        const double y = static_cast<double>(corner.x) * sinAngle
                         + static_cast<double>(corner.y) * cosAngle;
        corner = cv::Point2f(static_cast<float>(centerX + x), static_cast<float>(centerY + y));
    }
    distortion.cornersPixels = corners;
    return distortion;
}

cv::Mat distortSheet(const cv::Mat& page, const PerspectiveDistortion& distortion,
                     std::uint64_t seed)
{
    const int width = page.cols;
    const int height = page.rows;
    const std::array<cv::Point2f, 4> source = {
        cv::Point2f(0.0f, 0.0f),
        cv::Point2f(static_cast<float>(width - 1), 0.0f),
        cv::Point2f(static_cast<float>(width - 1), static_cast<float>(height - 1)),
        cv::Point2f(0.0f, static_cast<float>(height - 1)),
    };
    const cv::Mat homography = cv::getPerspectiveTransform(source.data(),
                                                           distortion.cornersPixels.data());
    cv::Mat canvas;
    cv::warpPerspective(page, canvas, homography,
                        cv::Size(distortion.canvasWidth, distortion.canvasHeight),
                        cv::INTER_LINEAR, cv::BORDER_CONSTANT,
                        cv::Scalar(distortion.backgroundGray));
    addSensorNoise(canvas, distortion.noiseSigma, seed);
    return canvas;
}

} // namespace exam_scanner::test
