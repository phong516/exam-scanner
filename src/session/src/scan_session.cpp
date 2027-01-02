#include <exam_scanner/session/scan_session.hpp>

#include <exam_scanner/grading/grade.hpp>
#include <exam_scanner/recognition/vietocr_text_recognizer.hpp>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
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
            // core::validateAnswerKey accepts lowercase letters and
            // normalizes them, so the range check here must be
            // case-insensitive as well (the stored key is not modified).
            const int letter = answer.empty()
                ? 0
                : std::toupper(static_cast<unsigned char>(answer[0])) - 'A';
            if (letter < 0 || letter >= options) {
                throw std::invalid_argument(
                    "answer key correct answer is outside the sheet layout's options");
            }
        }
    }
}

/// Case-insensitive comparison with "studentName"/"className", the two
/// info-box ids the OCR identity flow looks for.
bool isBoxId(const imaging::StudentInfoBox& box, const char* wanted)
{
    if (box.id.size() != std::strlen(wanted)) {
        return false;
    }
    for (std::size_t i = 0; i < box.id.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(box.id[i]))
            != std::tolower(static_cast<unsigned char>(wanted[i]))) {
            return false;
        }
    }
    return true;
}

std::string trim(const std::string& text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return text.substr(begin, end - begin);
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

void ScanSession::setIdentityRecognizer(
    std::shared_ptr<const recognition::VietOcrTextRecognizer> recognizer,
    double identityMinConfidence)
{
    identityOcr_ = std::move(recognizer);
    identityMinConfidence_ = identityMinConfidence;
    clearPending();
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

    // A different page replaces whatever was waiting for the operator.
    clearPending();

    // Manual identity is trimmed and validated before it can complete the
    // page: a blank or whitespace-only field would archive an
    // unidentified student. Such a page waits for the operator exactly
    // like an uncertain OCR read (spec 4.2).
    const StudentIdentity identity{trim(studentName), trim(className)};
    if (identity.name.empty() || identity.className.empty()) {
        pendingDeskewed_ = preprocessed.deskewed.clone();
        pendingPageId_ = consideration.pageId;
        hasPending_ = true;
        outcome.kind = ScanOutcome::Kind::IdentityNeeded;
        outcome.pageId = consideration.pageId;
        outcome.identityGuess = identity;
        outcome.identityConfidence = 0.0;
        outcome.message = "manual identity is blank; confirmation required";
        return outcome;
    }

    completePage(preprocessed.deskewed, consideration.pageId, identity, outcome);
    return outcome;
}

ScanOutcome ScanSession::processFrame(const cv::Mat& rawFrame)
{
    ScanOutcome outcome;

    if (!identityOcr_) {
        // Setup error, not an expected per-frame failure; reported as a
        // value so a misconfigured caller degrades visibly, not fatally.
        outcome.kind = ScanOutcome::Kind::RecognitionFailed;
        outcome.message = "identity recognizer is not configured";
        return outcome;
    }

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

    // A different page replaces whatever was waiting for the operator.
    clearPending();

    // OCR runs only when a new student must be identified (spec 4.2),
    // never for repeated frames of the same page.
    StudentIdentity identity;
    double confidence = 0.0;
    readIdentity(preprocessed.deskewed, identity, confidence);
    if (!identity.name.empty() && !identity.className.empty()
        && confidence >= identityMinConfidence_) {
        completePage(preprocessed.deskewed, consideration.pageId, identity, outcome);
        if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
            outcome.identityGuess = identity;
            outcome.identityConfidence = confidence;
        }
        return outcome;
    }

    // Spec 4.2: uncertain identity must not start scanning on its own.
    pendingDeskewed_ = preprocessed.deskewed.clone();
    pendingPageId_ = consideration.pageId;
    hasPending_ = true;
    outcome.kind = ScanOutcome::Kind::IdentityNeeded;
    outcome.identityGuess = std::move(identity);
    outcome.identityConfidence = confidence;
    outcome.message = "student identity needs confirmation";
    return outcome;
}

ScanOutcome ScanSession::confirmIdentity(const StudentIdentity& identity, int expectedPageId)
{
    ScanOutcome outcome;
    if (!hasPending_) {
        outcome.kind = ScanOutcome::Kind::NoPendingPage;
        outcome.message = "no page is waiting for identity confirmation";
        return outcome;
    }
    if (pendingPageId_ != expectedPageId) {
        // A stale confirmation must never grade the replacement page
        // under the old sheet's identity.
        outcome.kind = ScanOutcome::Kind::NoPendingPage;
        outcome.message = "the confirmation is stale: a different page is pending";
        return outcome;
    }
    // Surrounding whitespace is not identity: a blank or whitespace-only
    // field would archive an unidentified student, so the page stays
    // available for correction.
    const StudentIdentity trimmed{trim(identity.name), trim(identity.className)};
    if (trimmed.name.empty() || trimmed.className.empty()) {
        outcome.kind = ScanOutcome::Kind::IdentityNeeded;
        outcome.pageId = pendingPageId_;
        outcome.identityGuess = trimmed;
        outcome.message = "identity must not be blank";
        return outcome;
    }

    const cv::Mat deskewed = pendingDeskewed_;
    const int pageId = pendingPageId_;
    clearPending();
    outcome.pageId = pageId;
    completePage(deskewed, pageId, trimmed, outcome);
    return outcome;
}

ScanOutcome ScanSession::dropPendingPage(int expectedPageId)
{
    ScanOutcome outcome;
    if (!hasPending_ || pendingPageId_ != expectedPageId) {
        outcome.kind = ScanOutcome::Kind::NoPendingPage;
        outcome.message = !hasPending_ ? "no page is waiting for identity confirmation"
                                       : "the cancellation is stale: a different page is pending";
        return outcome;
    }
    outcome.kind = ScanOutcome::Kind::PageInProgress;
    outcome.pageId = pendingPageId_;
    outcome.message = "pending page dropped";
    clearPending();
    return outcome;
}

void ScanSession::completePage(const cv::Mat& deskewed, int pageId,
                               const StudentIdentity& identity, ScanOutcome& outcome)
{
    outcome.pageId = pageId;

    const recognition::RecognizeResult recognized =
        recognizer_.recognize(deskewed, layout_);
    if (!recognized.ok()) {
        // The page stays the tracker's current page: presenting it again
        // in place reports PageInProgress, not a duplicate. Retrying the
        // recognition requires removing the sheet and presenting it again
        // (a new page then), which is also how the operator clears a
        // page that keeps failing.
        outcome.kind = ScanOutcome::Kind::RecognitionFailed;
        outcome.message = recognized.error.message;
        return;
    }

    std::vector<grading::QuestionMarks> marks;
    marks.reserve(recognized.questions.size());
    for (const recognition::RecognizedQuestion& question : recognized.questions) {
        marks.push_back(grading::QuestionMarks{question.questionNumber, question.optionStates});
    }

    const grading::GradeResult graded =
        grading::gradeStudent(answerKey_, identity.name, identity.className, marks);
    if (!graded.ok()) {
        // Defensive only: the constructor already guarantees the key
        // grades exactly the questions the layout carries, so grading
        // cannot fail on marks the recognizer produced from this layout.
        outcome.kind = ScanOutcome::Kind::RecognitionFailed;
        outcome.message = graded.error.message;
        return;
    }

    if (!tracker_.markCurrentProcessed(pageId)) {
        // Cannot happen: nothing intervenes between consider() and this
        // call. Guarded anyway so a future regression can never report a
        // student as completed without the page being archived.
        outcome.kind = ScanOutcome::Kind::PageInProgress;
        return;
    }
    ++completed_;
    outcome.kind = ScanOutcome::Kind::StudentCompleted;
    outcome.student = graded.student;
}

void ScanSession::readIdentity(const cv::Mat& deskewed, StudentIdentity& identity,
                               double& confidence) const
{
    const int width = deskewed.cols;
    const int height = deskewed.rows;
    recognition::OcrError ignored;

    double nameConfidence = 0.0;
    double classConfidence = 0.0;
    for (const imaging::StudentInfoBox& box : layout_.studentInfoBoxes) {
        const bool nameBox = isBoxId(box, "studentName");
        const bool classBox = isBoxId(box, "className");
        if (!nameBox && !classBox) {
            continue; // examCode and future ids are not identity inputs
        }
        const int x = std::clamp(static_cast<int>(std::lround(box.bounds.x * width)), 0,
                                 std::max(0, width - 1));
        const int y = std::clamp(static_cast<int>(std::lround(box.bounds.y * height)), 0,
                                 std::max(0, height - 1));
        const int w = std::clamp(static_cast<int>(std::lround(box.bounds.width * width)), 1,
                                 width - x);
        const int h = std::clamp(static_cast<int>(std::lround(box.bounds.height * height)), 1,
                                 height - y);
        const recognition::OcrTextResult text =
            identityOcr_->recognize(deskewed(cv::Rect(x, y, w, h)));
        if (!text.ok()) {
            // Unreadable identity is the operator's to fix, not a
            // pipeline failure; the diagnostic is only logged.
            continue;
        }
        const std::string trimmed = trim(text.text);
        if (nameBox) {
            identity.name = trimmed;
            nameConfidence = text.confidence;
        } else {
            identity.className = trimmed;
            classConfidence = text.confidence;
        }
    }

    confidence = std::min(nameConfidence, classConfidence);
}

void ScanSession::clearPending() noexcept
{
    pendingDeskewed_.release();
    pendingPageId_ = 0;
    hasPending_ = false;
}

} // namespace exam_scanner::session
