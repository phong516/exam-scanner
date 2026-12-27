// Unit tests for SheetLayout validation (spec 3.2: one layout per exam code,
// normalized coordinates) and LayoutMapper (normalized <-> pixel mapping).

#include <exam_scanner/imaging/layout_mapper.hpp>
#include <exam_scanner/imaging/sheet_layout.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using exam_scanner::imaging::BubbleRegion;
using exam_scanner::imaging::CalibrationMark;
using exam_scanner::imaging::LayoutMapper;
using exam_scanner::imaging::NormalizedPoint;
using exam_scanner::imaging::NormalizedRect;
using exam_scanner::imaging::PixelBubble;
using exam_scanner::imaging::PixelPoint;
using exam_scanner::imaging::PixelRect;
using exam_scanner::imaging::QuestionRegion;
using exam_scanner::imaging::SheetLayout;
using exam_scanner::imaging::SheetLayoutError;
using exam_scanner::imaging::SheetLayoutErrorCode;
using exam_scanner::imaging::StudentInfoBox;
using exam_scanner::imaging::validateSheetLayout;
using exam_scanner::test::makeSyntheticLayout;

namespace {

BubbleRegion makeBubble(double x, double y, double rx, double ry)
{
    BubbleRegion bubble;
    bubble.center = NormalizedPoint{x, y};
    bubble.radiusX = rx;
    bubble.radiusY = ry;
    return bubble;
}

/// Minimal valid layout in which tests can break one thing at a time.
SheetLayout makeMinimalLayout()
{
    SheetLayout layout;
    layout.examCode = "101";
    layout.pageAspectRatio = 1240.0 / 1754.0;

    QuestionRegion question;
    question.questionNumber = 1;
    question.options.push_back(makeBubble(0.25, 0.50, 0.012, 0.0085));
    question.options.push_back(makeBubble(0.40, 0.50, 0.012, 0.0085));
    layout.questions.push_back(question);

    const double markRadiusX = 10.0 / 1240.0;
    const double markRadiusY = 10.0 / 1754.0;
    layout.calibrationMarks[0] = CalibrationMark{NormalizedPoint{0.055, 0.045}, markRadiusX, markRadiusY};
    layout.calibrationMarks[1] = CalibrationMark{NormalizedPoint{0.945, 0.045}, markRadiusX, markRadiusY};
    layout.calibrationMarks[2] = CalibrationMark{NormalizedPoint{0.945, 0.955}, markRadiusX, markRadiusY};
    layout.calibrationMarks[3] = CalibrationMark{NormalizedPoint{0.055, 0.955}, markRadiusX, markRadiusY};

    layout.studentInfoBoxes.push_back(StudentInfoBox{"studentName", NormalizedRect{0.15, 0.10, 0.30, 0.04}});
    return layout;
}

bool nearlyEqual(double a, double b)
{
    return std::fabs(a - b) < 1e-9;
}

} // namespace

// ---------------------------------------------------------------------------
// Valid layouts
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(minimalLayoutIsValid)
{
    const SheetLayoutError error = validateSheetLayout(makeMinimalLayout());
    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::None);
    EXPECT_TRUE(error.message.empty());
}

EXAM_TEST_CASE(syntheticSheetLayoutIsValid)
{
    const SheetLayout layout = makeSyntheticLayout();
    const SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.ok());

    EXPECT_EQ(layout.examCode, std::string("101"));
    EXPECT_TRUE(nearlyEqual(layout.pageAspectRatio, 1240.0 / 1754.0));
    EXPECT_EQ(layout.questions.size(), 20u);
    for (std::size_t i = 0; i < layout.questions.size(); ++i) {
        // Question numbers match 1..N in layout order so a layout index and a
        // grading QuestionMarks entry line up.
        EXPECT_EQ(layout.questions[i].questionNumber, static_cast<int>(i) + 1);
        EXPECT_EQ(layout.questions[i].options.size(), 4u);
    }
    EXPECT_EQ(layout.studentInfoBoxes.size(), 3u);
    EXPECT_EQ(layout.examCode, std::string("101"));
    for (const CalibrationMark& mark : layout.calibrationMarks) {
        EXPECT_TRUE(mark.radiusX > 0.0);
        EXPECT_TRUE(mark.radiusY > 0.0);
    }

    // Different geometry (smaller page, fewer questions) is valid as well.
    exam_scanner::test::SyntheticSheetGeometry small;
    small.pageWidth = 744;
    small.pageHeight = 1052;
    small.bubbleRadiusPixels = 9;
    const SheetLayout smallLayout = makeSyntheticLayout(small, 5, 4);
    EXPECT_TRUE(validateSheetLayout(smallLayout).ok());
}

// ---------------------------------------------------------------------------
// Validation errors
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(emptyExamCodeIsRejected)
{
    SheetLayout layout = makeMinimalLayout();
    layout.examCode = "";
    SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::EmptyExamCode);
    EXPECT_EQ(error.questionNumber, 0);
    EXPECT_TRUE(!error.message.empty());

    layout.examCode = "   \t";
    error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::EmptyExamCode);
}

EXAM_TEST_CASE(invalidPageAspectRatioIsRejected)
{
    SheetLayout layout = makeMinimalLayout();
    layout.pageAspectRatio = 0.0;
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidPageAspectRatio);

    layout.pageAspectRatio = 10.0;
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidPageAspectRatio);

    layout.pageAspectRatio = -0.7;
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidPageAspectRatio);

    layout.pageAspectRatio = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidPageAspectRatio);

    // Both ends of the accepted range are valid.
    layout.pageAspectRatio = 0.2;
    EXPECT_TRUE(validateSheetLayout(layout).ok());
    layout.pageAspectRatio = 5.0;
    EXPECT_TRUE(validateSheetLayout(layout).ok());
}

EXAM_TEST_CASE(layoutWithoutQuestionsIsRejected)
{
    SheetLayout layout = makeMinimalLayout();
    layout.questions.clear();
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::NoQuestions);
}

EXAM_TEST_CASE(questionNumberingMustBeContiguousFromOne)
{
    SheetLayout layout = makeMinimalLayout();
    layout.questions[0].questionNumber = 0;
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidQuestionNumber);

    layout = makeMinimalLayout();
    QuestionRegion second = layout.questions[0];
    second.questionNumber = 1;
    for (BubbleRegion& bubble : second.options) {
        bubble.center.x += 0.5; // keep regions disjoint so numbering is the error
    }
    layout.questions.push_back(second);
    SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::DuplicateQuestionNumber);
    EXPECT_EQ(error.questionNumber, 1);

    layout = makeMinimalLayout();
    layout.questions[0].questionNumber = 3;
    error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::NonContiguousQuestionNumbers);
    EXPECT_EQ(error.questionNumber, 3);

    // Two questions numbered 2, 1: unique and positive, but not 1..N in order.
    layout = makeMinimalLayout();
    layout.questions[0].questionNumber = 2;
    QuestionRegion reordered = layout.questions[0];
    reordered.questionNumber = 1;
    for (BubbleRegion& bubble : reordered.options) {
        bubble.center.x += 0.5;
    }
    layout.questions.push_back(reordered);
    EXPECT_TRUE(validateSheetLayout(layout).code
                == SheetLayoutErrorCode::NonContiguousQuestionNumbers);
}

EXAM_TEST_CASE(questionWithoutOptionsIsRejected)
{
    SheetLayout layout = makeMinimalLayout();
    layout.questions[0].options.clear();
    const SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::NoOptions);
    EXPECT_EQ(error.questionNumber, 1);
}

EXAM_TEST_CASE(tooManyOptionsIsRejected)
{
    SheetLayout layout = makeMinimalLayout();
    layout.questions[0].options.clear();
    for (int option = 0; option <= 26; ++option) {
        layout.questions[0].options.push_back(makeBubble(0.05 + 0.03 * option, 0.5, 0.004, 0.003));
    }
    const SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::TooManyOptions);
    EXPECT_EQ(error.questionNumber, 1);
}

EXAM_TEST_CASE(bubbleOutsideThePageIsRejected)
{
    // Centre too close to the right edge: the ellipse leaves the page.
    SheetLayout layout = makeMinimalLayout();
    layout.questions[0].options[0] = makeBubble(0.995, 0.50, 0.012, 0.0085);
    SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::InvalidBubbleRegion);
    EXPECT_EQ(error.questionNumber, 1);
    EXPECT_EQ(error.optionIndex, 0);

    // Non-positive radii.
    layout = makeMinimalLayout();
    layout.questions[0].options[1].radiusY = 0.0;
    error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::InvalidBubbleRegion);
    EXPECT_EQ(error.optionIndex, 1);

    layout = makeMinimalLayout();
    layout.questions[0].options[1].radiusX = -0.01;
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidBubbleRegion);

    // NaN coordinates are not inside the page.
    layout = makeMinimalLayout();
    layout.questions[0].options[0].center.x = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidBubbleRegion);

    // A bubble that touches the page edge exactly is still inside.
    layout = makeMinimalLayout();
    layout.questions[0].options[0] = makeBubble(0.012, 0.5, 0.012, 0.0085);
    EXPECT_TRUE(validateSheetLayout(layout).ok());
}

EXAM_TEST_CASE(invalidCalibrationMarkIsRejected)
{
    SheetLayout layout = makeMinimalLayout();
    layout.calibrationMarks[2].radiusX = 0.0;
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidCalibrationMark);

    layout = makeMinimalLayout();
    // The mark plus its radius (10/1240 ~ 0.008) crosses the right edge.
    layout.calibrationMarks[0].center = NormalizedPoint{0.999, 0.045};
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidCalibrationMark);
}

EXAM_TEST_CASE(invalidStudentInfoBoxIsRejected)
{
    SheetLayout layout = makeMinimalLayout();
    layout.studentInfoBoxes[0].id = " ";
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidStudentInfoBox);

    layout = makeMinimalLayout();
    layout.studentInfoBoxes[0].bounds.width = 0.0;
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidStudentInfoBox);

    layout = makeMinimalLayout();
    layout.studentInfoBoxes[0].bounds.x = 0.9;
    layout.studentInfoBoxes[0].bounds.width = 0.2; // runs past the right edge
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::InvalidStudentInfoBox);

    layout = makeMinimalLayout();
    layout.studentInfoBoxes.push_back(StudentInfoBox{"studentName", NormalizedRect{0.15, 0.90, 0.10, 0.04}});
    EXPECT_TRUE(validateSheetLayout(layout).code == SheetLayoutErrorCode::DuplicateStudentInfoId);
}

EXAM_TEST_CASE(overlappingBubblesAreRejected)
{
    SheetLayout layout = makeMinimalLayout();
    // Option 1 sits on top of option 0.
    layout.questions[0].options[1] = makeBubble(0.255, 0.50, 0.012, 0.0085);
    const SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::OverlappingRegions);
    EXPECT_EQ(error.questionNumber, 1);
    EXPECT_EQ(error.optionIndex, 0);
    EXPECT_EQ(error.otherQuestionNumber, 1);
    EXPECT_EQ(error.otherOptionIndex, 1);
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(overlapWithNonBubbleRegionsIsRejected)
{
    // Bubble overlaps a calibration mark.
    SheetLayout layout = makeMinimalLayout();
    layout.questions[0].options[0] = makeBubble(0.06, 0.05, 0.012, 0.0085);
    SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::OverlappingRegions);
    EXPECT_EQ(error.questionNumber, 1);
    EXPECT_EQ(error.optionIndex, 0);
    EXPECT_EQ(error.otherQuestionNumber, 0);
    EXPECT_EQ(error.otherOptionIndex, -1);

    // Student info box overlaps a bubble.
    layout = makeMinimalLayout();
    layout.studentInfoBoxes[0] = StudentInfoBox{"studentName", NormalizedRect{0.20, 0.40, 0.30, 0.20}};
    error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::OverlappingRegions);
    EXPECT_EQ(error.questionNumber, 1);
    EXPECT_EQ(error.optionIndex, 0);

    // Two student info boxes overlap.
    layout = makeMinimalLayout();
    layout.studentInfoBoxes.push_back(StudentInfoBox{"className", NormalizedRect{0.30, 0.10, 0.30, 0.04}});
    error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::OverlappingRegions);
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(insufficientBubbleSpacingIsRejected)
{
    // Boxes do not overlap, but the recognition ROI of option 0 (1.6 x radius
    // about its centre) reaches into option 1.
    SheetLayout layout = makeMinimalLayout();
    layout.questions[0].options[1] = makeBubble(0.25 + 0.028, 0.50, 0.012, 0.0085);
    const SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::InsufficientBubbleSpacing);
    EXPECT_EQ(error.questionNumber, 1);
    EXPECT_EQ(error.optionIndex, 0);
    EXPECT_EQ(error.otherQuestionNumber, 1);
    EXPECT_EQ(error.otherOptionIndex, 1);
    EXPECT_TRUE(!error.message.empty());

    // Moving option 1 just far enough clears the error. Required normalized
    // distance (isotropic units): 1.6*rxA + rxB = 2.6 * 0.012 * aspect.
    const double minimumGap = 2.6 * 0.012;
    layout.questions[0].options[1] = makeBubble(0.25 + minimumGap + 0.001, 0.50, 0.012, 0.0085);
    EXPECT_TRUE(validateSheetLayout(layout).ok());
}

EXAM_TEST_CASE(verticalBubbleSpacingIsCheckedToo)
{
    // Same column, vertically adjacent bubbles: boxes do not overlap (2*ry =
    // 0.017) but the ROI needs 1.6*ry + ry = 0.0221, so 0.020 is too close.
    SheetLayout layout = makeMinimalLayout();
    QuestionRegion second;
    second.questionNumber = 2;
    second.options.push_back(makeBubble(0.25, 0.50 + 0.020, 0.012, 0.0085));
    layout.questions.push_back(second);
    const SheetLayoutError error = validateSheetLayout(layout);
    EXPECT_TRUE(error.code == SheetLayoutErrorCode::InsufficientBubbleSpacing);
    EXPECT_EQ(error.questionNumber, 1);
    EXPECT_EQ(error.optionIndex, 0);
    EXPECT_EQ(error.otherQuestionNumber, 2);
    EXPECT_EQ(error.otherOptionIndex, 0);
}

// ---------------------------------------------------------------------------
// LayoutMapper
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(layoutMapperConvertsNormalizedPointsToPixels)
{
    const LayoutMapper mapper(1240, 1754);
    EXPECT_EQ(mapper.pageWidth(), 1240);
    EXPECT_EQ(mapper.pageHeight(), 1754);

    const PixelPoint origin = mapper.toPixel(NormalizedPoint{0.0, 0.0});
    EXPECT_TRUE(nearlyEqual(origin.x, 0.0));
    EXPECT_TRUE(nearlyEqual(origin.y, 0.0));

    const PixelPoint centre = mapper.toPixel(NormalizedPoint{0.5, 0.25});
    EXPECT_TRUE(nearlyEqual(centre.x, 620.0));
    EXPECT_TRUE(nearlyEqual(centre.y, 438.5));

    const PixelPoint corner = mapper.toPixel(NormalizedPoint{1.0, 1.0});
    EXPECT_TRUE(nearlyEqual(corner.x, 1240.0));
    EXPECT_TRUE(nearlyEqual(corner.y, 1754.0));
}

EXAM_TEST_CASE(layoutMapperInverseIsExact)
{
    const LayoutMapper mapper(744, 1052);
    const NormalizedPoint original{0.1234, 0.8766};
    const NormalizedPoint roundTrip =
        mapper.toNormalized(mapper.toPixel(original));
    EXPECT_TRUE(nearlyEqual(roundTrip.x, original.x));
    EXPECT_TRUE(nearlyEqual(roundTrip.y, original.y));

    const PixelPoint back = mapper.toPixel(mapper.toNormalized(PixelPoint{500.0, 12.25}));
    EXPECT_TRUE(nearlyEqual(back.x, 500.0));
    EXPECT_TRUE(nearlyEqual(back.y, 12.25));
}

EXAM_TEST_CASE(layoutMapperScalesBubblesAndRects)
{
    const LayoutMapper mapper(1240, 1754);
    const PixelBubble bubble = mapper.toPixel(makeBubble(0.25, 0.5, 0.012, 0.0085));
    EXPECT_TRUE(nearlyEqual(bubble.centerX, 310.0));
    EXPECT_TRUE(nearlyEqual(bubble.centerY, 877.0));
    EXPECT_TRUE(nearlyEqual(bubble.radiusX, 0.012 * 1240.0));
    EXPECT_TRUE(nearlyEqual(bubble.radiusY, 0.0085 * 1754.0));

    const PixelRect rect = mapper.toPixel(NormalizedRect{0.1, 0.2, 0.3, 0.4});
    EXPECT_TRUE(nearlyEqual(rect.x, 124.0));
    EXPECT_TRUE(nearlyEqual(rect.y, 350.8));
    EXPECT_TRUE(nearlyEqual(rect.width, 372.0));
    EXPECT_TRUE(nearlyEqual(rect.height, 701.6));
}

EXAM_TEST_CASE(layoutMapperRejectsNonPositivePageSize)
{
    bool threw = false;
    try {
        LayoutMapper invalid(0, 100);
        (void)invalid;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    EXPECT_TRUE(threw);

    threw = false;
    try {
        LayoutMapper invalid(100, -5);
        (void)invalid;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    EXPECT_TRUE(threw);
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
