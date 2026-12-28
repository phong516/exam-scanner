#pragma once

#include <exam_scanner/recognition/exam_layout.hpp>

#include <opencv2/core.hpp>

#include <string>
#include <vector>

namespace exam_scanner::recognition {

/// Machine-readable reason why circled-answer detection could not run
/// (M8 E4, docs/EXAM-PAPER-SCANNING.md sections 3.3-3.4).
enum class ExamCircleErrorCode {
    None,
    /// The page image is empty, not 8-bit, or not BGR/BGRA. Grayscale input
    /// is BadInputImage: colored-ink separation needs color.
    BadInputImage,
    /// The layout is unusable (no questions, an option box outside the page).
    BadLayout,
};

/// Expected failure returned by detectCircledAnswers(). Carried by value;
/// never thrown (see docs/ARCHITECTURE.md section 5).
struct ExamCircleError {
    ExamCircleErrorCode code = ExamCircleErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese messages
    /// are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == ExamCircleErrorCode::None; }
};

/// Evidence-based state of one option's circle.
enum class CircledState {
    /// No student ink found around the option.
    NotCircled,
    /// Student ink forms a ring enclosing the option letter.
    Circled,
    /// Student ink is present but does not confidently read as an enclosing
    /// ring (partial ring, heavy marking, ambiguous shape). The operator
    /// must review - never guess.
    Uncertain,
};

/// Evidence for one option's circle.
struct ExamOptionCircle {
    /// Option letter 'A'..'D', copied from the layout.
    char letter = 0;
    CircledState state = CircledState::NotCircled;
    /// 0..1 ring-quality metric: fraction of the 12 angular sectors around
    /// the option's letter core that contain student ink in the border zone
    /// (diagnostics; ringCoverage >= kCircleRingCoverageMin together with the
    /// ink bounding box covering the letter-core centre is the Circled
    /// condition).
    double ringCoverage = 0.0;
};

/// Circle states of one question's options.
struct ExamQuestionCircles {
    int number = 0;
    /// One entry per layout option, in letter order.
    std::vector<ExamOptionCircle> options;
};

/// Result of detecting circled answers on one page. On failure `error.ok()`
/// is false and the question vectors are empty (no partial results).
struct ExamCircleResult {
    ExamCircleError error;
    /// Complete questions, in layout order (mirrors ExamLayout::questions).
    std::vector<ExamQuestionCircles> questions;
    /// Mirrors ExamLayout: the page's last question marker with a partial
    /// option subset (possibly none). Its options are checked like any other
    /// question; its number appears in `uncertainQuestions` when ambiguous.
    bool hasTrailingQuestion = false;
    /// The trailing question's option circles. Valid when hasTrailingQuestion
    /// is true.
    ExamQuestionCircles trailing;
    /// Question numbers (including the trailing question's) whose selection
    /// could not be determined confidently: an Uncertain option, or more than
    /// one Circled option. Operator review.
    std::vector<int> uncertainQuestions;

    bool ok() const noexcept { return error.ok(); }
};

// ---------------------------------------------------------------------------
// E4-synthetic calibration constants (docs/EXAM-PAPER-SCANNING.md sections
// 3.3-3.4). Synthetic-circle calibration values; real photographed papers
// recalibrate them later.
// ---------------------------------------------------------------------------

/// "Dark" limit of the student-ink rule, applied to the MINIMUM of the B, G
/// and R channels. A saturated pen color (blue (200,60,20), purple
/// (170,60,190)) has one bright channel, so a max-channel test would reject
/// the named pen colors; ink has at least one dark channel, paper does not.
/// Black print also passes this darkness test and is rejected by the channel
/// spread rule instead.
inline constexpr int kCircleInkDarkMax = 170;

/// Minimum channel spread (max - min over B, G, R) for colored ink. Black
/// print has spread ~0; blue ink has B >> R,G; purple has B,R > G.
inline constexpr int kCircleColorSpreadMin = 45;

/// Construction region for LETTER-LIKE option boxes (width <= 2 heights, the
/// box is approximately the letter itself): the option box expanded by this
/// factor in width and height, centred on the box. Clipped to the page.
inline constexpr double kCircleBoxExpand = 1.8;

/// Construction region for LINE-LIKE option boxes (the recognized option
/// line, whose width can span most of the page for long option text): a
/// square centred on the letter core with half extents of this many
/// line-height HALF extents (radius = kCircleCoreRegionScale * height / 2).
/// Line-height based, never box-width based: a 1500 px wide option line must
/// not drag neighbouring options' ink into the region.
inline constexpr double kCircleCoreRegionScale = 2.6;

/// Letter core width as a fraction of the option box width (the letter
/// "A." sits at the start of the option line; the rest is option text).
inline constexpr double kCircleCoreWidthFraction = 0.35;

/// Cap of the letter core width in line heights. The letter itself is
/// roughly one line height wide, so the core never grows past this many box
/// heights.
inline constexpr double kCircleCoreMaxHeightFactor = 1.0;

/// Inner zone: the letter core inflated by this factor about its centre.
/// Ink inside the inner zone is not ring evidence (it is ink on the letter
/// itself).
inline constexpr double kCircleInnerZoneInflate = 1.15;

/// A connected component of colored ink whose pixels are at least this
/// fraction inside the layout's printed glyph zones (option letter cores,
/// question-marker boxes) is PRINTED ink, not student ink - exam papers may
/// print letters in colored ink (the sample exam prints "Câu N."/"A." in
/// navy #1f4e9e). Hand-drawn rings, which surround the glyph zones, stay far
/// below this fraction.
inline constexpr double kPrintComponentInsideFraction = 0.6;

/// Minimum student-ink pixels in the construction region's border zone for
/// any evidence; below this the option is NotCircled.
inline constexpr int kCircleMinInkPixels = 25;

/// Number of angular sectors around the letter-core centre used to score
/// ring coverage.
inline constexpr int kCircleSectorCount = 12;

/// Minimum fraction of the sectors containing border-zone student ink for a
/// confident ring (together with the ink bounding box covering the letter
/// core's centre). Below it, ink-bearing options are Uncertain.
inline constexpr double kCircleRingCoverageMin = 0.6;

/// Minimum number of sectors covered by the LARGEST SINGLE connected ink
/// component for a confident ring. Distributed unrelated marks (dashes in
/// different sectors) must not union into a "ring": without this, eight
/// disconnected fragments could cover all sectors and enclose the centre
/// while forming no contour. A ring broken into halves (6 + 6 sectors) still
/// passes; four quarter-arcs (3 each) are conservatively Uncertain.
inline constexpr int kCircleMinConnectedSectors = kCircleSectorCount / 2;

/// Builds the student-ink mask of a page: colored ink (dark + channel
/// spread) minus printed ink. Printed ink is identified per connected
/// component: components at least kPrintComponentInsideFraction inside the
/// layout's printed glyph zones (option letter cores, question-marker boxes)
/// are print; everything else colored is student ink. `page` must be 8-bit
/// BGR or BGRA of the same page the layout was reconstructed from.
///
/// Returns a CV_8UC1 mask of the page size (255 = student ink), empty with
/// `error` filled on invalid input. Deterministic; never throws. Use it to
/// erase student ink before re-OCR (docs/EXAM-PAPER-SCANNING.md section 3.3).
cv::Mat buildStudentInkMask(const cv::Mat& page, const ExamLayout& layout,
                            ExamCircleError& error);

/// Detects which option letters the student circled, per question of the
/// reconstructed exam layout (M8 E4, docs/EXAM-PAPER-SCANNING.md sections
/// 3.3-3.4). `page` must be 8-bit BGR or BGRA of the same page the layout
/// was reconstructed from (color is required: student pen ink is separated
/// from print by channel spread plus the printed-glyph-zone rule above).
/// Deterministic; never throws; expected failures are values.
///
/// Color separation: a dark pixel with channel spread is colored ink; colored
/// ink at the layout's printed glyph positions is print (see
/// buildStudentInkMask). Blue and purple/violet pens separate cleanly;
/// **black or pencil marks cannot be detected by color** and such pages
/// surface as all-NotCircled (a later milestone may add a shape-based
/// fallback; it is not attempted here). Never guesses: student ink that does
/// not confidently form an enclosing ring is Uncertain (operator review),
/// and a question with an Uncertain option or more than one Circled option
/// is listed in `uncertainQuestions` while every option's evidence is still
/// reported.
///
/// The trailing question of the layout (if any) is handled like any other
/// question and reported in `hasTrailingQuestion` / `trailing`, mirroring
/// ExamLayout.
ExamCircleResult detectCircledAnswers(const cv::Mat& page,
                                      const ExamLayout& layout,
                                      ExamCircleError& error);

} // namespace exam_scanner::recognition
