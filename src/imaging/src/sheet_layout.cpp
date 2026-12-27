#include <exam_scanner/imaging/sheet_layout.hpp>

#include <cmath>
#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::imaging {
namespace {

constexpr double kEdgeTolerance = 1e-9;

SheetLayoutError makeError(SheetLayoutErrorCode code, std::string message,
                           int questionNumber = 0, int optionIndex = -1,
                           int otherQuestionNumber = 0, int otherOptionIndex = -1)
{
    SheetLayoutError error;
    error.code = code;
    error.questionNumber = questionNumber;
    error.optionIndex = optionIndex;
    error.otherQuestionNumber = otherQuestionNumber;
    error.otherOptionIndex = otherOptionIndex;
    error.message = std::move(message);
    return error;
}

bool hasNonWhitespace(const std::string& text)
{
    return text.find_first_not_of(" \t\n\r\f\v") != std::string::npos;
}

bool isFinitePositive(double value)
{
    return std::isfinite(value) && value > 0.0;
}

bool withinUnitRange(double value)
{
    return value >= -kEdgeTolerance && value <= 1.0 + kEdgeTolerance;
}

/// Axis-aligned bounding box in isotropic page units (page height == 1,
/// page width == pageAspectRatio).
struct IsoBox {
    double xmin = 0.0;
    double xmax = 0.0;
    double ymin = 0.0;
    double ymax = 0.0;
};

enum class RegionKind {
    Bubble,
    CalibrationMark,
    StudentInfoBox,
};

struct RegionRef {
    RegionKind kind = RegionKind::Bubble;
    int questionNumber = 0;
    int optionIndex = -1;
    /// Calibration mark or student-info box index; unused for bubbles.
    std::size_t index = 0;
};

std::string regionLabel(const RegionRef& ref)
{
    switch (ref.kind) {
    case RegionKind::Bubble:
        return "question " + std::to_string(ref.questionNumber) + " option "
               + std::to_string(ref.optionIndex);
    case RegionKind::CalibrationMark:
        return "calibration mark " + std::to_string(ref.index);
    case RegionKind::StudentInfoBox:
        return "student info box " + std::to_string(ref.index);
    }
    return "region";
}

struct Region {
    IsoBox box;
    RegionRef ref;
};

bool boxesOverlap(const IsoBox& a, const IsoBox& b)
{
    return a.xmin < b.xmax && b.xmin < a.xmax && a.ymin < b.ymax && b.ymin < a.ymax;
}

IsoBox bubbleBox(const BubbleRegion& bubble, double aspect)
{
    IsoBox box;
    box.xmin = (bubble.center.x - bubble.radiusX) * aspect;
    box.xmax = (bubble.center.x + bubble.radiusX) * aspect;
    box.ymin = bubble.center.y - bubble.radiusY;
    box.ymax = bubble.center.y + bubble.radiusY;
    return box;
}

IsoBox ellipseBox(const NormalizedPoint& center, double radiusX, double radiusY, double aspect)
{
    IsoBox box;
    box.xmin = (center.x - radiusX) * aspect;
    box.xmax = (center.x + radiusX) * aspect;
    box.ymin = center.y - radiusY;
    box.ymax = center.y + radiusY;
    return box;
}

IsoBox rectBox(const NormalizedRect& rect, double aspect)
{
    IsoBox box;
    box.xmin = rect.x * aspect;
    box.xmax = (rect.x + rect.width) * aspect;
    box.ymin = rect.y;
    box.ymax = rect.y + rect.height;
    return box;
}

} // namespace

SheetLayoutError validateSheetLayout(const SheetLayout& layout)
{
    if (!hasNonWhitespace(layout.examCode)) {
        return makeError(SheetLayoutErrorCode::EmptyExamCode,
                         "exam code must not be empty");
    }

    if (!std::isfinite(layout.pageAspectRatio)
        || layout.pageAspectRatio < kMinPageAspectRatio
        || layout.pageAspectRatio > kMaxPageAspectRatio) {
        return makeError(SheetLayoutErrorCode::InvalidPageAspectRatio,
                         "page aspect ratio must be within 0.2 .. 5.0");
    }

    if (layout.questions.empty()) {
        return makeError(SheetLayoutErrorCode::NoQuestions, "layout has no questions");
    }

    // Numbering: positive, unique, then exactly 1..N in order (same rule set
    // as core::validateAnswerKey, so a layout and its answer key line up).
    std::set<int> seenNumbers;
    for (const QuestionRegion& question : layout.questions) {
        if (question.questionNumber < 1) {
            return makeError(SheetLayoutErrorCode::InvalidQuestionNumber,
                             "question number must be 1 or greater",
                             question.questionNumber);
        }
        if (!seenNumbers.insert(question.questionNumber).second) {
            return makeError(SheetLayoutErrorCode::DuplicateQuestionNumber,
                             "duplicate question number "
                                 + std::to_string(question.questionNumber),
                             question.questionNumber);
        }
    }
    for (std::size_t i = 0; i < layout.questions.size(); ++i) {
        const int expected = static_cast<int>(i) + 1;
        if (layout.questions[i].questionNumber != expected) {
            return makeError(SheetLayoutErrorCode::NonContiguousQuestionNumbers,
                             "expected question " + std::to_string(expected)
                                 + " but found question "
                                 + std::to_string(layout.questions[i].questionNumber),
                             layout.questions[i].questionNumber);
        }
    }

    const double aspect = layout.pageAspectRatio;
    const std::size_t maxOptions = static_cast<std::size_t>(core::kMaxOptionsPerQuestion);

    // Bubbles: geometry first, then collect the regions for later checks.
    std::vector<Region> regions;
    std::vector<Region> bubbles;
    for (const QuestionRegion& question : layout.questions) {
        const int number = question.questionNumber;
        if (question.options.empty()) {
            return makeError(SheetLayoutErrorCode::NoOptions,
                             "question " + std::to_string(number) + " has no options",
                             number);
        }
        if (question.options.size() > maxOptions) {
            return makeError(SheetLayoutErrorCode::TooManyOptions,
                             "question " + std::to_string(number) + " has "
                                 + std::to_string(question.options.size())
                                 + " options; at most " + std::to_string(maxOptions)
                                 + " are supported",
                             number);
        }
        for (std::size_t optionIndex = 0; optionIndex < question.options.size(); ++optionIndex) {
            const BubbleRegion& bubble = question.options[optionIndex];
            const int index = static_cast<int>(optionIndex);
            const bool inside = isFinitePositive(bubble.radiusX)
                                && isFinitePositive(bubble.radiusY)
                                && withinUnitRange(bubble.center.x)
                                && withinUnitRange(bubble.center.y)
                                && bubble.center.x - bubble.radiusX >= -kEdgeTolerance
                                && bubble.center.x + bubble.radiusX <= 1.0 + kEdgeTolerance
                                && bubble.center.y - bubble.radiusY >= -kEdgeTolerance
                                && bubble.center.y + bubble.radiusY <= 1.0 + kEdgeTolerance;
            if (!inside) {
                return makeError(SheetLayoutErrorCode::InvalidBubbleRegion,
                                 "question " + std::to_string(number) + " option "
                                     + std::to_string(index)
                                     + " bubble is not a positive ellipse inside the page",
                                 number, index);
            }
            Region region;
            region.box = bubbleBox(bubble, aspect);
            region.ref = RegionRef{RegionKind::Bubble, number, index, 0};
            regions.push_back(region);
            bubbles.push_back(region);
        }
    }

    for (std::size_t i = 0; i < layout.calibrationMarks.size(); ++i) {
        const CalibrationMark& mark = layout.calibrationMarks[i];
        const bool inside = isFinitePositive(mark.radiusX)
                            && isFinitePositive(mark.radiusY)
                            && withinUnitRange(mark.center.x)
                            && withinUnitRange(mark.center.y)
                            && mark.center.x - mark.radiusX >= -kEdgeTolerance
                            && mark.center.x + mark.radiusX <= 1.0 + kEdgeTolerance
                            && mark.center.y - mark.radiusY >= -kEdgeTolerance
                            && mark.center.y + mark.radiusY <= 1.0 + kEdgeTolerance;
        if (!inside) {
            return makeError(SheetLayoutErrorCode::InvalidCalibrationMark,
                             "calibration mark " + std::to_string(i)
                                 + " is not a positive ellipse inside the page");
        }
        Region region;
        region.box = ellipseBox(mark.center, mark.radiusX, mark.radiusY, aspect);
        region.ref = RegionRef{RegionKind::CalibrationMark, 0, -1, i};
        regions.push_back(region);
    }

    std::set<std::string> infoIds;
    for (std::size_t i = 0; i < layout.studentInfoBoxes.size(); ++i) {
        const StudentInfoBox& box = layout.studentInfoBoxes[i];
        if (!hasNonWhitespace(box.id)) {
            return makeError(SheetLayoutErrorCode::InvalidStudentInfoBox,
                             "student info box " + std::to_string(i) + " has an empty id");
        }
        const bool inside = std::isfinite(box.bounds.x) && std::isfinite(box.bounds.y)
                            && std::isfinite(box.bounds.width)
                            && std::isfinite(box.bounds.height)
                            && box.bounds.width > 0.0 && box.bounds.height > 0.0
                            && box.bounds.x >= -kEdgeTolerance
                            && box.bounds.y >= -kEdgeTolerance
                            && box.bounds.x + box.bounds.width <= 1.0 + kEdgeTolerance
                            && box.bounds.y + box.bounds.height <= 1.0 + kEdgeTolerance;
        if (!inside) {
            return makeError(SheetLayoutErrorCode::InvalidStudentInfoBox,
                             "student info box " + std::to_string(i)
                                 + " is not a positive rectangle inside the page");
        }
        if (!infoIds.insert(box.id).second) {
            return makeError(SheetLayoutErrorCode::DuplicateStudentInfoId,
                             "duplicate student info box id \"" + box.id + "\"");
        }
        Region region;
        region.box = rectBox(box.bounds, aspect);
        region.ref = RegionRef{RegionKind::StudentInfoBox, 0, -1, i};
        regions.push_back(region);
    }

    // Rule 11: printed regions (including their bounding boxes) must not overlap.
    for (std::size_t i = 0; i < regions.size(); ++i) {
        for (std::size_t j = i + 1; j < regions.size(); ++j) {
            if (boxesOverlap(regions[i].box, regions[j].box)) {
                const RegionRef& a = regions[i].ref;
                const RegionRef& b = regions[j].ref;
                return makeError(SheetLayoutErrorCode::OverlappingRegions,
                                 regionLabel(a) + " overlaps " + regionLabel(b),
                                 a.questionNumber, a.optionIndex,
                                 b.questionNumber, b.optionIndex);
            }
        }
    }

    // Rule 12: every bubble's recognition ROI box must be free of other bubbles.
    for (std::size_t i = 0; i < bubbles.size(); ++i) {
        for (std::size_t j = 0; j < bubbles.size(); ++j) {
            if (i == j) {
                continue;
            }
            const IsoBox& a = bubbles[i].box;
            const IsoBox& b = bubbles[j].box;
            const double dx = std::fabs(0.5 * (a.xmin + a.xmax) - 0.5 * (b.xmin + b.xmax));
            const double dy = std::fabs(0.5 * (a.ymin + a.ymax) - 0.5 * (b.ymin + b.ymax));
            const double limitX = kBubbleRoiScale * 0.5 * (a.xmax - a.xmin) + 0.5 * (b.xmax - b.xmin);
            const double limitY = kBubbleRoiScale * 0.5 * (a.ymax - a.ymin) + 0.5 * (b.ymax - b.ymin);
            if (dx < limitX && dy < limitY) {
                const RegionRef& first = bubbles[i].ref;
                const RegionRef& second = bubbles[j].ref;
                return makeError(SheetLayoutErrorCode::InsufficientBubbleSpacing,
                                 regionLabel(first) + " is too close to " + regionLabel(second)
                                     + " for a clean recognition region",
                                 first.questionNumber, first.optionIndex,
                                 second.questionNumber, second.optionIndex);
            }
        }
    }

    return SheetLayoutError{};
}

} // namespace exam_scanner::imaging
