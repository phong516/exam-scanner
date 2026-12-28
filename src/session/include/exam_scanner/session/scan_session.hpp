#pragma once

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/core/result.hpp>
#include <exam_scanner/imaging/page_tracker.hpp>
#include <exam_scanner/imaging/sheet_layout.hpp>
#include <exam_scanner/imaging/sheet_preprocessor.hpp>
#include <exam_scanner/recognition/geometry_bubble_recognizer.hpp>

#include <opencv2/core.hpp>

#include <array>
#include <string>

namespace exam_scanner::session {

/// One detected page corner of the raw frame, in frame pixel coordinates.
/// Plain floats (no OpenCV types) so the UI layer can consume it.
struct PaperCorner {
    float x = 0.0f;
    float y = 0.0f;
};

/// Outcome of feeding one camera/import frame into the session.
struct ScanOutcome {
    enum class Kind {
        /// The frame was recognized as the page currently being shown,
        /// which was already collected (or failed to collect).
        PageInProgress,
        /// The frame showed a page that was already processed earlier.
        DuplicatePage,
        /// The page changed while in view (moved, altered): ignored.
        PageUncertain,
        /// The frame could not be preprocessed (no paper, truncated...).
        PreprocessFailed,
        /// The page was new but its marks could not be recognized.
        RecognitionFailed,
        /// A new page was preprocessed, recognized and graded; the
        /// student result is attached and the page is now processed.
        StudentCompleted,
    };

    Kind kind = Kind::PageInProgress;
    /// Complete grading result; populated only for StudentCompleted.
    core::StudentResult student;
    /// Page id assigned by the tracker; 0 when no page was involved.
    int pageId = 0;
    /// Detected page corners in the raw frame, clockwise TL, TR, BR, BL
    /// (the preprocessor's ordering); valid only when paper was detected
    /// (zeroed for PreprocessFailed). Intended for drawing the paper
    /// border in the UI (spec 4.3).
    std::array<PaperCorner, 4> paperCorners{};
    /// English diagnostic for the failure kinds.
    std::string message;
};

/// Headless scanning workflow over one exam code
/// (PROJECT_SPEC.md section 4): preprocesses each raw frame, tracks
/// pages to prevent duplicates (imaging::PageTracker), and for every
/// newly presented page recognizes the marks and grades the student
/// against the answer key.
///
/// The answer key must grade exactly the sheet the layout describes
/// (same exam code, question count and option counts); a mismatch is a
/// setup error rejected at construction. The preprocessor is configured
/// from the layout's page aspect ratio.
///
/// Scope: single-page sheets — every new page completes one student.
/// Multi-page students and student-identity OCR are later milestones;
/// until then the caller supplies the student identity per frame.
///
/// The raw frame is a cv::Mat by design: session sits below the cv::Mat
/// boundary with capture/imaging/recognition. The UI layer consumes
/// ScanOutcome values only. Not thread-safe; the pipeline serializes
/// frames before calling processFrame().
class ScanSession {
public:
    /// Throws std::invalid_argument when the layout fails validation or
    /// the answer key is unusable (programming/setup errors; per-frame
    /// problems are reported through ScanOutcome instead).
    ScanSession(core::AnswerKey answerKey, imaging::SheetLayout layout);

    /// Runs one raw frame through the whole pipeline and reports what
    /// happened. Deterministic; never throws for expected failures.
    ScanOutcome processFrame(const cv::Mat& rawFrame,
                             const std::string& studentName,
                             const std::string& className);

    /// Number of students completed so far in this session.
    int completedCount() const noexcept { return completed_; }

private:
    core::AnswerKey answerKey_;
    imaging::SheetLayout layout_;
    imaging::SheetPreprocessor preprocessor_;
    imaging::PageTracker tracker_;
    recognition::GeometryBubbleRecognizer recognizer_;
    int completed_ = 0;
};

} // namespace exam_scanner::session
