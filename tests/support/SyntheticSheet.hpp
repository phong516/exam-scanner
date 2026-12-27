#pragma once

// Synthetic answer-sheet renderer for the imaging and recognition tests
// (spec 5.5: the recognition pipeline must be testable without a camera).
//
// The renderer draws a complete page from a SheetLayout - printed border,
// calibration marks, student-info boxes, question numbers, option letters,
// printed bubble outlines - and then applies a deterministic MarkStyle to
// every option bubble. A separate helper places the page in a larger canvas
// under perspective distortion (a simulated camera frame).
//
// Everything is deterministic: the random number generator is a small
// platform-independent xorshift, each bubble's jitter is seeded from
// (markSeed, question index, option index), so the same inputs produce the
// same pixels on every compiler.

#include <exam_scanner/core/question.hpp>
#include <exam_scanner/imaging/sheet_layout.hpp>

#include <opencv2/core.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace exam_scanner::test {

/// Deterministic xorshift64* generator (identical results on every platform).
class TestRng {
public:
    explicit TestRng(std::uint64_t seed)
        : state_(seed == 0 ? 0x9E3779B97F4A7C15ull : seed)
    {
    }

    std::uint64_t next();
    /// Uniform value in [0, 1).
    double uniform();
    /// Uniform value in [low, high).
    double uniform(double low, double high);
    /// Roughly normal value with the given mean and standard deviation
    /// (Box-Muller transform of two uniforms).
    double normal(double mean, double stddev);

private:
    std::uint64_t state_;
};

/// Mixes a base seed with two indices into a well-spread seed.
std::uint64_t mixSeed(std::uint64_t base, std::uint64_t first, std::uint64_t second);

/// Printed geometry of the synthetic sheet, in pixels of the canonical page.
struct SyntheticSheetGeometry {
    int pageWidth = 1240;
    int pageHeight = 1754;
    int borderInset = 24;
    int borderThickness = 3;
    int bubbleRadiusPixels = 15;
    int calibrationMarkRadiusPixels = 10;
    int paperGray = 245;
    int printedGray = 30;
};

/// Marking style applied by the renderer to one option bubble.
enum class MarkStyle {
    Blank,             ///< untouched bubble
    FilledPencil,      ///< solid medium-gray pencil fill
    FilledLightPencil, ///< solid light-gray pencil fill (low contrast)
    FilledMarker,      ///< solid black marker fill with a little bleed
    HatchFill,         ///< dense scribbled pencil hatching across the bubble
    CircledNormal,     ///< hand-drawn wobbly ring around the bubble
    CircledLarge,      ///< large hand-drawn ring well outside the bubble
    CircledTracedThin, ///< thin ring traced over the printed outline (measured indistinguishable from Blank; expected Empty)
    CircledIncomplete, ///< hand-drawn ring that never closes (ambiguous)
    Crossed,           ///< X through an empty bubble
    CrossedOverCircled, ///< X drawn over a hand-drawn ring
    CrossedOverFilled, ///< X drawn over a filled bubble
    OverFilled,        ///< solid fill bleeding well past the printed outline (no X)
    FilledPlusRing,    ///< solid fill plus a hand-drawn ring around it (no X)
    RingTight,         ///< thin ring drawn tight around the outline (ambiguous)
    HalfFillStroke,    ///< one thick stroke through the bubble (ambiguous)
    SingleSlash,       ///< one thin diagonal slash (ambiguous)
    ErasedLight,       ///< very faint erased streaks (treated as empty)
    ErasedSmudge,      ///< faint full-bubble ghost of an erased fill (ambiguous)
    ErasedPartial,     ///< dark partial residual of an erased fill (ambiguous)
    SmudgeFaint,       ///< small faint smudge on an empty bubble
};

/// The MarkState each style is expected to be recognized as.
core::MarkState expectedMarkState(MarkStyle style);
const char* markStyleName(MarkStyle style);
const std::vector<MarkStyle>& allMarkStyles();

inline constexpr int kSyntheticQuestionCount = 20;
inline constexpr int kSyntheticOptionCount = 4;

/// Builds the layout the renderer draws: `questionCount` questions in two
/// columns of `optionCount` options, student-info boxes along the top and
/// four corner calibration marks.
imaging::SheetLayout makeSyntheticLayout(const SyntheticSheetGeometry& geometry = {},
                                         int questionCount = kSyntheticQuestionCount,
                                         int optionCount = kSyntheticOptionCount);

/// Corners of the printed page border in page pixels, TL, TR, BR, BL.
std::array<cv::Point2f, 4> printedBorderCorners(const SyntheticSheetGeometry& geometry);

/// Per-option mark styles: styles[questionIndex][optionIndex].
using MarkGrid = std::vector<std::vector<MarkStyle>>;

/// Deterministic style grid that cycles through allMarkStyles() with stride 5
/// (coprime with the style count) so every style appears at every grid size
/// of interest and no style is tied to one option position.
MarkGrid assignMarkStyles(int questionCount, int optionCount, std::uint64_t seed);

struct RenderOptions {
    SyntheticSheetGeometry geometry;
    /// Draw printed content: border, calibration marks, info boxes, labels.
    bool drawPrintedContent = true;
    /// Seed for per-bubble hand-drawing jitter.
    std::uint64_t markSeed = 7;
};

/// Renders the page: 8-bit grayscale, geometry.pageWidth x geometry.pageHeight.
/// `marks` must match the layout dimensions.
cv::Mat renderSheet(const imaging::SheetLayout& layout,
                    const MarkGrid& marks,
                    const RenderOptions& options = {});

/// Adds deterministic Gaussian-like sensor noise (gray-level stddev `sigma`)
/// in place to an 8-bit grayscale image.
void addSensorNoise(cv::Mat& image, double sigma, std::uint64_t seed);

/// A simulated camera frame: the page placed in a larger canvas.
struct PerspectiveDistortion {
    int canvasWidth = 1500;
    int canvasHeight = 2000;
    int backgroundGray = 70;
    double noiseSigma = 4.0;
    /// Destination corners of the page in canvas pixels, TL, TR, BR, BL.
    std::array<cv::Point2f, 4> cornersPixels{};
};

/// Builds a plausible camera view: the page fills most of the canvas, rotated
/// by rotationDegrees and tapered by perspectiveStrength (0 = no taper, top
/// edge narrower and bottom edge wider as perspectiveStrength grows).
PerspectiveDistortion makeCameraDistortion(double rotationDegrees,
                                           double perspectiveStrength,
                                           int canvasWidth = 1500,
                                           int canvasHeight = 2000,
                                           double pageAspectRatio = 1240.0 / 1754.0);

/// Warps `page` into the canvas described by `distortion` and adds sensor
/// noise seeded with `seed`.
cv::Mat distortSheet(const cv::Mat& page,
                     const PerspectiveDistortion& distortion,
                     std::uint64_t seed);

} // namespace exam_scanner::test
