#include <exam_scanner/session/scan_session.hpp>

#include <exam_scanner/grading/grade.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::session {
namespace {

/// The preprocessor is configured from the layout it must find: the deskew
/// output keeps the layout's page aspect (A4 layouts reproduce the default
/// 1240 x 1754), and the aspect gate expects exactly that aspect instead
/// of the hard-coded A4 default.
imaging::SheetPreprocessor::Config preprocessorConfigFor(const imaging::SheetLayout& layout)
{
    imaging::SheetPreprocessor::Config config;
    config.expectedPageAspectRatio = layout.pageAspectRatio;
    config.pageHeight = std::max(2, static_cast<int>(
        std::lround(config.pageWidth / layout.pageAspectRatio)));
    return config;
}

/// The answer key must grade the questions the sheet actually carries:
/// same exam code, same number of questions, same option count per
/// question. A mismatch would otherwise surface as a per-frame grading
/// failure with a misleading diagnostic.
void validateCompatibility(const core::AnswerKey& key, const imaging::SheetLayout& layout)
{
    if (key.examCode != layout.examCode) {
        throw std::invalid_argument("answer key exam code does not match the sheet layout");
    }
    if (key.entries.size() != layout.questions.size()) {
        throw std::invalid_argument("answer key question count does not match the sheet layout");
    }
    for (std::size_t i = 0; i < key.entries.size(); ++i) {
        const int options = static_cast<int>(layout.questions[i].options.size());
        if (options < 1) {
            throw std::invalid_argument("sheet layout question has no options");
        }
        if (key.optionCount > 0 && key.optionCount != options) {
            throw std::invalid_argument("answer key option count does not match the sheet layout");
        }
        for (const std::string& answer : key.entries[i].correctAnswers) {
            const int letter = answer.empty() ? 0 : static_cast<unsigned char>(answer[0]) - 'A';
            if (letter < 0 || letter >= options) {
                throw std::invalid_argument(
                    "answer key correct answer is outside the sheet layout's options");
            }
        }
    }
}

} // namespace

ScanSession::ScanSession(core::AnswerKey answerKey, imaging::SheetLayout layout)
    : answerKey_(std::move(answerKey))
    , layout_(std::move(layout))
    , preprocessor_(preprocessorConfigFor(layout_))
    , tracker_(layout_)
{
    if (!imaging::validateSheetLayout(layout_).ok()) {
        throw std::invalid_argument("sheet layout fails validation");
    }
    if (!core::validateAnswerKey(answerKey_).ok()) {
        throw std::invalid_argument("answer key fails validation");
    }
    validateCompatibility(answerKey_, layout_);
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
    for (std::size_t i = 0; i < preprocessed.corners.size(); ++i) {
        outcome.paperCorners[i] = PaperCorner{
            preprocessed.corners[i].x, preprocessed.corners[i].y};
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
        // The page stays the tracker's current page: presenting it again
        // in place reports PageInProgress, not a duplicate. Retrying the
        // recognition requires removing the sheet and presenting it again
        // (a new page then), which is also how the operator clears a
        // page that keeps failing.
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
        // Defensive only: the constructor already guarantees the key
        // grades exactly the questions the layout carries, so grading
        // cannot fail on marks the recognizer produced from this layout.
        outcome.kind = ScanOutcome::Kind::RecognitionFailed;
        outcome.message = graded.error.message;
        return outcome;
    }

    if (!tracker_.markCurrentProcessed(consideration.pageId)) {
        // Cannot happen: nothing intervenes between consider() and this
        // call. Guarded anyway so a future regression can never report a
        // student as completed without the page being archived.
        outcome.kind = ScanOutcome::Kind::PageInProgress;
        return outcome;
    }
    ++completed_;
    outcome.kind = ScanOutcome::Kind::StudentCompleted;
    outcome.student = graded.student;
    return outcome;
}

} // namespace exam_scanner::session
