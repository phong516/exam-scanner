#pragma once

#include <exam_scanner/core/question.hpp>
#include <exam_scanner/imaging/sheet_layout.hpp>

#include <opencv2/core.hpp>

#include <string>
#include <vector>

namespace exam_scanner::recognition {

/// Recognized marks of one question, in layout order. Option index 0 is
/// option "A". This is recognition's own per-question output; converting it to
/// grading::QuestionMarks is a direct field copy and is done by the caller
/// (recognition never depends on grading).
struct RecognizedQuestion {
    int questionNumber = 0;
    /// One state per printed option, option order.
    std::vector<core::MarkState> optionStates;
};

/// Machine-readable reason why a sheet could not be recognized.
enum class RecognizeErrorCode {
    None,
    /// The layout failed imaging::validateSheetLayout; see
    /// RecognizeError::layoutError for the specific problem.
    InvalidLayout,
    /// The image is empty, not 8-bit, or has an unsupported channel count.
    InvalidImage,
    /// A bubble region maps to fewer than the minimum ROI size in pixels
    /// (the image is too small for this layout).
    RegionTooSmall,
};

/// Expected failure returned by IAnswerRecognizer::recognize(). Carried by
/// value; never thrown (see docs/ARCHITECTURE.md section 5).
struct RecognizeError {
    RecognizeErrorCode code = RecognizeErrorCode::None;
    /// Question the error refers to; 0 when not question-specific.
    int questionNumber = 0;
    /// 0-based option index inside `questionNumber`; -1 when not option-specific.
    int optionIndex = -1;
    /// Specific layout problem when code == InvalidLayout.
    imaging::SheetLayoutError layoutError;
    /// English diagnostic for logs and tests. User-facing Vietnamese messages
    /// are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == RecognizeErrorCode::None; }
};

/// Result of recognizing one sheet. On failure `error.ok()` is false and
/// `questions` is empty (no partial results).
struct RecognizeResult {
    /// One entry per layout question, in layout order.
    std::vector<RecognizedQuestion> questions;
    RecognizeError error;

    bool ok() const noexcept { return error.ok(); }
};

/// Recognizes the answer marks of one deskewed page (docs/ARCHITECTURE.md
/// section 4.6). Implementations must be deterministic and must never throw
/// for expected failures; problems are reported through RecognizeResult.
class IAnswerRecognizer {
public:
    virtual ~IAnswerRecognizer() = default;

    /// `deskewed` is an 8-bit grayscale (or BGR/BGRA) page image; `layout` is
    /// the template of the exam code that was scanned. Coordinates of the
    /// layout are normalized, so any image size works as long as each bubble
    /// ROI is large enough (see RecognizeErrorCode::RegionTooSmall).
    virtual RecognizeResult recognize(const cv::Mat& deskewed,
                                      const imaging::SheetLayout& layout) const = 0;
};

} // namespace exam_scanner::recognition
