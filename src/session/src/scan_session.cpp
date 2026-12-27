#include <exam_scanner/session/scan_session.hpp>

#include <exam_scanner/grading/grade.hpp>

#include <stdexcept>
#include <utility>
#include <vector>

namespace exam_scanner::session {

ScanSession::ScanSession(core::AnswerKey answerKey, imaging::SheetLayout layout)
    : answerKey_(std::move(answerKey))
    , layout_(std::move(layout))
    , tracker_(layout_)
{
    if (!imaging::validateSheetLayout(layout_).ok()) {
        throw std::invalid_argument("sheet layout fails validation");
    }
    if (!core::validateAnswerKey(answerKey_).ok()) {
        throw std::invalid_argument("answer key fails validation");
    }
}

ScanOutcome ScanSession::processFrame(const cv::Mat& rawFrame,
                                      const std::string& studentName,
                                      const std::string& className)
{
    ScanOutcome outcome;

    const imaging::PreprocessResult preprocessed = preprocessor_.process(rawFrame);
    if (!preprocessed.ok()) {
        outcome.kind = ScanOutcome::Kind::PreprocessFailed;
        outcome.message = preprocessed.error.message;
        return outcome;
    }

    const imaging::PageConsideration consideration = tracker_.consider(preprocessed.deskewed);
    outcome.pageId = consideration.pageId;
    switch (consideration.verdict) {
    case imaging::PageVerdict::SameCurrent:
        outcome.kind = ScanOutcome::Kind::PageInProgress;
        return outcome;
    case imaging::PageVerdict::Uncertain:
        outcome.kind = ScanOutcome::Kind::PageUncertain;
        outcome.message = "page changed while in view";
        return outcome;
    case imaging::PageVerdict::Duplicate:
        outcome.kind = ScanOutcome::Kind::DuplicatePage;
        outcome.message = "page was already processed";
        return outcome;
    case imaging::PageVerdict::NewPage:
        break;
    }

    const recognition::RecognizeResult recognized =
        recognizer_.recognize(preprocessed.deskewed, layout_);
    if (!recognized.ok()) {
        // The page stays the tracker's current page: presenting it
        // again reports PageInProgress, not a duplicate.
        outcome.kind = ScanOutcome::Kind::RecognitionFailed;
        outcome.message = recognized.error.message;
        return outcome;
    }

    std::vector<grading::QuestionMarks> marks;
    marks.reserve(recognized.questions.size());
    for (const recognition::RecognizedQuestion& question : recognized.questions) {
        marks.push_back(grading::QuestionMarks{question.questionNumber, question.optionStates});
    }

    const grading::GradeResult graded =
        grading::gradeStudent(answerKey_, studentName, className, marks);
    if (!graded.ok()) {
        outcome.kind = ScanOutcome::Kind::RecognitionFailed;
        outcome.message = graded.error.message;
        return outcome;
    }

    tracker_.markCurrentProcessed(consideration.pageId);
    ++completed_;
    outcome.kind = ScanOutcome::Kind::StudentCompleted;
    outcome.student = graded.student;
    return outcome;
}

} // namespace exam_scanner::session
