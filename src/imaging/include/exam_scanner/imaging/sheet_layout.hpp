#pragma once

#include <exam_scanner/core/answer_key.hpp>

#include <array>
#include <string>
#include <vector>

namespace exam_scanner::imaging {

/// Point in normalized page coordinates. x grows to the right and is measured
/// in page WIDTHS in [0, 1]; y grows downward and is measured in page HEIGHTS
/// in [0, 1]. The origin is the top-left corner of the deskewed page image.
struct NormalizedPoint {
    double x = 0.0;
    double y = 0.0;
};

/// Axis-aligned rectangle in normalized page coordinates (top-left origin).
struct NormalizedRect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

/// Elliptical (or circular) bubble region in normalized page coordinates.
///
/// `radiusX` is a fraction of the page WIDTH and `radiusY` a fraction of the
/// page HEIGHT, measured from the centre along the respective axis. A printed
/// circle therefore has radiusY == radiusX * SheetLayout::pageAspectRatio.
/// The ellipse is the printed outline of one answer bubble; the recognition
/// ROI is its bounding box scaled by kBubbleRoiScale about the centre.
struct BubbleRegion {
    NormalizedPoint center;
    double radiusX = 0.0;
    double radiusY = 0.0;
};

/// One question of the sheet: its number and the bubble region of every option
/// in option order (index 0 = option "A", 1 = "B", ...).
struct QuestionRegion {
    int questionNumber = 0;
    std::vector<BubbleRegion> options;
};

/// Handwritten-text region for student information (OCR, milestone M6).
/// Mark recognition ignores these boxes; they are carried here so a template
/// stays the single description of the sheet.
struct StudentInfoBox {
    /// Stable identifier, e.g. "studentName", "className", "examCode".
    std::string id;
    NormalizedRect bounds;
};

/// Printed calibration mark (solid dot / cross) near a page corner. The four
/// marks of a layout are ordered clockwise starting at the top-left corner:
/// index 0 = top-left, 1 = top-right, 2 = bottom-right, 3 = bottom-left. The
/// same order is used for the corners returned by SheetPreprocessor.
struct CalibrationMark {
    NormalizedPoint center;
    double radiusX = 0.0;
    double radiusY = 0.0;
};

/// Recognizer precondition: every bubble is sampled inside a box scaled by
/// kBubbleRoiScale about its centre (recognition's BubbleClassifierConfig
/// defaults its roiScale to this value). validateSheetLayout() rejects layouts
/// whose bubbles are too close for that box to be free of neighbouring
/// bubbles (InsufficientBubbleSpacing).
inline constexpr double kBubbleRoiScale = 1.6;

/// Accepted range of SheetLayout::pageAspectRatio (page width / page height).
inline constexpr double kMinPageAspectRatio = 0.2;
inline constexpr double kMaxPageAspectRatio = 5.0;

/// Description of one exam code's answer sheet (spec 3.2): every exam code has
/// its own layout; nothing assumes coordinates are shared between codes.
/// All coordinates are normalized to the deskewed page in [0, 1], so a layout
/// is independent of the camera resolution and of the preprocessor output
/// size (SheetPreprocessor::Config).
struct SheetLayout {
    /// Exam code this template belongs to (spec 3.2). Non-empty.
    std::string examCode;
    /// Page width divided by page height in physical units (A4 portrait:
    /// 0.7069...). Used to keep radius and overlap checks isotropic.
    double pageAspectRatio = 1240.0 / 1754.0;
    /// One entry per question, numbered 1..N in ascending order.
    std::vector<QuestionRegion> questions;
    /// Handwritten student-information boxes (not used by mark recognition).
    std::vector<StudentInfoBox> studentInfoBoxes;
    /// The four corner calibration marks in TL, TR, BR, BL order.
    std::array<CalibrationMark, 4> calibrationMarks{};
};

/// Machine-readable reason why a layout is unusable.
enum class SheetLayoutErrorCode {
    None,
    EmptyExamCode,
    InvalidPageAspectRatio,
    NoQuestions,
    InvalidQuestionNumber,
    DuplicateQuestionNumber,
    NonContiguousQuestionNumbers,
    NoOptions,
    TooManyOptions,
    InvalidBubbleRegion,
    InvalidCalibrationMark,
    InvalidStudentInfoBox,
    DuplicateStudentInfoId,
    OverlappingRegions,
    InsufficientBubbleSpacing,
};

/// Expected failure returned by validateSheetLayout(). Carried by value; never
/// thrown (see docs/ARCHITECTURE.md section 5).
struct SheetLayoutError {
    SheetLayoutErrorCode code = SheetLayoutErrorCode::None;
    /// Question the error refers to; 0 when not question-specific (also 0 for
    /// calibration marks and student-info regions).
    int questionNumber = 0;
    /// 0-based option index inside `questionNumber`; -1 when not option-specific.
    int optionIndex = -1;
    /// Second region of an OverlappingRegions / InsufficientBubbleSpacing
    /// error, same conventions as questionNumber / optionIndex.
    int otherQuestionNumber = 0;
    int otherOptionIndex = -1;
    /// English diagnostic for logs and tests. User-facing Vietnamese messages
    /// are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == SheetLayoutErrorCode::None; }
};

/// Validates a sheet layout and returns the first problem found, in this order:
///
///  1. examCode contains a non-whitespace character        -> EmptyExamCode
///  2. pageAspectRatio is finite and in [0.2, 5.0]         -> InvalidPageAspectRatio
///  3. at least one question                               -> NoQuestions
///  4. every question number >= 1                          -> InvalidQuestionNumber
///  5. question numbers are unique                         -> DuplicateQuestionNumber
///  6. question numbers are exactly 1..N in order          -> NonContiguousQuestionNumbers
///  7. per question, in question order:
///       - at least one option                            -> NoOptions
///       - at most core::kMaxOptionsPerQuestion options   -> TooManyOptions
///       - every bubble: finite radiusX/radiusY > 0 and the whole ellipse
///         inside the page ([0,1] x [0,1])                -> InvalidBubbleRegion
///  8. per calibration mark: finite radiusX/radiusY > 0 and inside the page
///                                                        -> InvalidCalibrationMark
///  9. per student-info box: non-empty id and a positive rectangle inside the
///     page                                               -> InvalidStudentInfoBox
/// 10. student-info ids are unique                        -> DuplicateStudentInfoId
/// 11. no two regions (bubbles, calibration marks, student-info boxes) have
///     overlapping axis-aligned bounding boxes in isotropic page units
///     (x scaled by pageAspectRatio, page height == 1); regions may touch
///     edge to edge                                       -> OverlappingRegions
/// 12. bubble clearance: for every ordered pair of bubbles A, B the box of A
///     scaled by kBubbleRoiScale about its centre must not contain any part of
///     B's printed ellipse, i.e. |dx| >= kBubbleRoiScale*rxA + rxB or
///     |dy| >= kBubbleRoiScale*ryA + ryB (isotropic units)
///                                                        -> InsufficientBubbleSpacing
///
/// Comparisons against the page edge allow a 1e-9 tolerance for
/// floating-point round-off. Overlap and clearance errors report the first
/// conflicting ordered pair in layout order; for non-bubble regions the
/// question/option fields are 0/-1 and the message names the region index.
SheetLayoutError validateSheetLayout(const SheetLayout& layout);

} // namespace exam_scanner::imaging
