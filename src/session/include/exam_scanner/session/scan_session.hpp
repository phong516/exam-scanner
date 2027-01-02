#pragma once

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/core/result.hpp>
#include <exam_scanner/imaging/page_tracker.hpp>
#include <exam_scanner/imaging/sheet_layout.hpp>
#include <exam_scanner/imaging/sheet_preprocessor.hpp>
#include <exam_scanner/recognition/geometry_bubble_recognizer.hpp>

#include <opencv2/core.hpp>

#include <array>
#include <memory>
#include <string>

namespace exam_scanner::recognition {
class VietOcrTextRecognizer;
}

namespace exam_scanner::session {

/// One detected page corner of the raw frame, in frame pixel coordinates.
/// Plain floats (no OpenCV types) so the UI layer can consume it.
struct PaperCorner {
    float x = 0.0f;
    float y = 0.0f;
};

/// Identity of one student as carried through the workflow (spec 4.2).
/// UTF-8; the class field is the short class name, e.g. "12A1".
struct StudentIdentity {
    std::string name;
    std::string className;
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
        /// A new page was preprocessed and graded; the student result is
        /// attached and the page is now processed.
        StudentCompleted,
        /// A new page arrived that cannot start scanning on its own
        /// (spec 4.2): in OCR mode its student info could not be read
        /// confidently enough; in manual mode the supplied identity is
        /// blank or whitespace-only. The best guesses are in
        /// identityGuess/identityConfidence; the page waits for the
        /// operator, who must confirm or correct it via confirmIdentity().
        /// Presenting a different page replaces the pending one.
        IdentityNeeded,
        /// confirmIdentity()/dropPendingPage() was called with no page
        /// waiting for the operator.
        NoPendingPage,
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
    /// Best-effort student identity: the OCR read of the page's
    /// student-info boxes, or the trimmed manual identity; populated for
    /// IdentityNeeded (and for StudentCompleted when OCR supplied the
    /// identity).
    StudentIdentity identityGuess;
    /// OCR mode only: the smaller of the name/class recognition
    /// confidences (0..1); 0 when no OCR ran (always 0 in manual mode).
    double identityConfidence = 0.0;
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
///
/// Identity (spec 4.2) comes in two modes:
/// - Manual (default): the caller supplies the student identity per
///   frame via the three-argument processFrame(). The supplied fields are
///   trimmed; a blank or whitespace-only name or class is never archived:
///   the page is returned as IdentityNeeded and goes through the same
///   operator confirmation flow as an uncertain OCR read.
/// - OCR: after setIdentityRecognizer(), the one-argument processFrame()
///   reads the student-info boxes of every NEW page (never repeated for
///   the same page). Identity that is confidently read completes the
///   student automatically; anything less is returned as IdentityNeeded
///   and the page waits for the operator to confirm or correct it via
///   confirmIdentity() (spec 4.2: uncertain identity must not start
///   scanning on its own).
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

    /// Manual identity mode: runs one raw frame through the whole
    /// pipeline with a caller-supplied identity. Both fields are trimmed
    /// before use; a blank or whitespace-only field never completes the
    /// page — the outcome is IdentityNeeded and the page waits for
    /// confirmIdentity(), like an uncertain OCR read. Deterministic;
    /// never throws for expected failures.
    ScanOutcome processFrame(const cv::Mat& rawFrame,
                             const std::string& studentName,
                             const std::string& className);

    /// OCR identity mode: the student identity is read from the page's
    /// student-info boxes. Requires setIdentityRecognizer(); without one
    /// every new page reports PreprocessFailed-style misconfiguration
    /// through `message` (a missing recognizer is a setup error caught
    /// per frame, not an exception). OCR runs only when a new page must
    /// be identified (spec 4.2), never per repeated frame.
    ScanOutcome processFrame(const cv::Mat& rawFrame);

    /// Enables OCR identity mode. `identityMinConfidence` is the smaller
    /// of the name/class confidences that still auto-completes a student
    /// (0..1). Measured through the full simulated-camera pipeline:
    /// cleanly legible printed identity reads at ~0.83, a one-character
    /// misread lands at 0.69 and unreadable scribbles at ~0.17, so the
    /// default 0.75 accepts clearly legible identity while routing
    /// borderline reads to the operator (spec 4.2). Provisional pending
    /// real-handwriting measurement.
    /// Pass nullptr to return to manual identity mode.
    void setIdentityRecognizer(
        std::shared_ptr<const recognition::VietOcrTextRecognizer> recognizer,
        double identityMinConfidence = 0.75);

    /// Grades the page waiting for the operator (an OCR read or manual
    /// identity that needs confirmation) with the confirmed (possibly
    /// corrected) identity and completes the student. Both fields are
    /// trimmed. `expectedPageId` must be the pageId from the
    /// IdentityNeeded outcome: a stale request (a different page became
    /// pending in the meantime, e.g. the operator swapped sheets behind
    /// the dialog) is rejected with NoPendingPage without touching the
    /// pending page. An identity whose trimmed name or class is blank is
    /// rejected with IdentityNeeded and the page stays available for
    /// correction.
    ScanOutcome confirmIdentity(const StudentIdentity& identity, int expectedPageId);

    /// Drops the page waiting for the operator (the operator cancels the
    /// dialog or removes the sheet). `expectedPageId` guards against
    /// stale cancellations the same way. Returns NoPendingPage when
    /// nothing (or nothing matching) is pending.
    ScanOutcome dropPendingPage(int expectedPageId);

    /// Number of students completed so far in this session.
    int completedCount() const noexcept { return completed_; }

    /// Whether a page is currently waiting for the operator (both
    /// identity modes).
    bool hasPendingPage() const noexcept { return hasPending_; }

private:
    /// Shared completion path: recognizes the marks of `deskewed` and
    /// grades them under `identity`, archiving `pageId` on success. Fills
    /// `outcome` in place so the caller's frame data (paper corners,
    /// identity guesses) survives.
    void completePage(const cv::Mat& deskewed, int pageId,
                      const StudentIdentity& identity, ScanOutcome& outcome);
    /// OCR mode: reads the student-info boxes of `deskewed`.
    void readIdentity(const cv::Mat& deskewed, StudentIdentity& identity,
                      double& confidence) const;
    void clearPending() noexcept;

    core::AnswerKey answerKey_;
    imaging::SheetLayout layout_;
    imaging::SheetPreprocessor preprocessor_;
    imaging::PageTracker tracker_;
    recognition::GeometryBubbleRecognizer recognizer_;
    std::shared_ptr<const recognition::VietOcrTextRecognizer> identityOcr_;
    double identityMinConfidence_ = 0.75;
    /// Deskewed page waiting for identity confirmation (both modes).
    cv::Mat pendingDeskewed_;
    int pendingPageId_ = 0;
    bool hasPending_ = false;
    int completed_ = 0;
};

} // namespace exam_scanner::session
