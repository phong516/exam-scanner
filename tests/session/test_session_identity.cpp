// Integration tests for ScanSession's OCR identity mode (spec 4.2, M6):
// confident reads complete students automatically, uncertain ones wait
// for the operator, and stale or empty confirmations are rejected
// without ever grading the wrong page. Requires the VietOCR models
// (CTest passes the directory); the manual identity mode is covered by
// session.scan, which stays model-free.

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/recognition/vietocr_text_recognizer.hpp>
#include <exam_scanner/session/scan_session.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

using exam_scanner::core::AnswerKeyEntry;
using exam_scanner::imaging::NormalizedRect;
using exam_scanner::recognition::OcrError;
using exam_scanner::recognition::VietOcrTextRecognizer;
using exam_scanner::session::ScanOutcome;
using exam_scanner::session::ScanSession;
using exam_scanner::session::StudentIdentity;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::MarkStyle;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::TestRng;
using exam_scanner::test::distortSheet;
using exam_scanner::test::makeCameraDistortion;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

constexpr int kQuestions = 12;
constexpr int kOptions = 4;

/// Model and fixture directories passed by CTest (argv[1]/argv[2]).
std::string gModelDirectory;
std::string gFixtureDirectory;
/// One recognizer shared by every case (model loading is the expensive
/// part).
std::shared_ptr<const VietOcrTextRecognizer> gRecognizer;

exam_scanner::core::AnswerKey makeKey()
{
    exam_scanner::core::AnswerKey key;
    key.examCode = "101";
    key.optionCount = kOptions;
    for (int question = 1; question <= kQuestions; ++question) {
        key.entries.push_back(AnswerKeyEntry{question, {"A"}});
    }
    return key;
}

/// Answer pattern of one student (disjoint from other shifts).
MarkGrid marksFor(int shift)
{
    MarkGrid marks(kQuestions, std::vector<MarkStyle>(kOptions, MarkStyle::Blank));
    for (int question = 0; question < kQuestions; ++question) {
        if ((question + shift) % 3 == 0) {
            marks[static_cast<std::size_t>(question)][0] = MarkStyle::FilledPencil;
        } else if ((question + shift) % 3 == 1) {
            marks[static_cast<std::size_t>(question)][1] = MarkStyle::FilledPencil;
        }
    }
    return marks;
}

/// Draws a deterministic dark zigzag across a student-info box: a
/// stand-in for handwriting the OCR cannot confidently read.
void drawUnreadableHandwriting(cv::Mat& page, const NormalizedRect& box, std::uint64_t seed)
{
    const SyntheticSheetGeometry geometry;
    const double x0 = box.x * geometry.pageWidth;
    const double y0 = box.y * geometry.pageHeight;
    const double width = box.width * geometry.pageWidth;
    const double height = box.height * geometry.pageHeight;
    TestRng rng(seed);
    cv::Point previous(static_cast<int>(x0 + 0.05 * width),
                        static_cast<int>(y0 + 0.5 * height));
    for (int stroke = 1; stroke <= 12; ++stroke) {
        const cv::Point next(
            static_cast<int>(x0 + (0.05 + 0.9 * stroke / 12.0) * width),
            static_cast<int>(y0 + (0.25 + 0.5 * rng.uniform()) * height));
        cv::line(page, previous, next, cv::Scalar(30), 2, cv::LINE_AA);
        previous = next;
    }
}

/// Pastes a printed-line fixture into one student-info box of the page,
/// scaled to the box's pixel size, standing in for legible handwriting.
void pasteFixtureIntoBox(cv::Mat& page, const NormalizedRect& box, const char* fileName)
{
    const SyntheticSheetGeometry geometry;
    const cv::Mat fixture =
        cv::imread(gFixtureDirectory + "/" + fileName, cv::IMREAD_GRAYSCALE);
    EXPECT_TRUE(!fixture.empty());

    const int boxWidth = static_cast<int>(std::lround(box.width * geometry.pageWidth));
    const int boxHeight = static_cast<int>(std::lround(box.height * geometry.pageHeight));
    cv::Mat scaled;
    cv::resize(fixture, scaled, cv::Size(boxWidth, boxHeight), 0.0, 0.0, cv::INTER_AREA);

    const cv::Rect target(static_cast<int>(std::lround(box.x * geometry.pageWidth)),
                          static_cast<int>(std::lround(box.y * geometry.pageHeight)),
                          boxWidth, boxHeight);
    scaled.copyTo(page(target));
}

/// The two identity boxes of the synthetic layout.
void identityBoxes(const exam_scanner::imaging::SheetLayout& layout,
                   NormalizedRect& nameBox, NormalizedRect& classBox)
{
    bool foundName = false;
    bool foundClass = false;
    for (const exam_scanner::imaging::StudentInfoBox& box : layout.studentInfoBoxes) {
        if (box.id == "studentName") {
            nameBox = box.bounds;
            foundName = true;
        } else if (box.id == "className") {
            classBox = box.bounds;
            foundClass = true;
        }
    }
    EXPECT_TRUE(foundName);
    EXPECT_TRUE(foundClass);
}

/// A camera frame of the sheet with `marks` and scribbled (unreadable)
/// identity boxes.
cv::Mat scribbledSheet(int shift, std::uint64_t distortionSeed, std::uint64_t nameSeed)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    NormalizedRect nameBox;
    NormalizedRect classBox;
    identityBoxes(layout, nameBox, classBox);
    cv::Mat page = renderSheet(layout, marksFor(shift));
    drawUnreadableHandwriting(page, nameBox, nameSeed);
    drawUnreadableHandwriting(page, classBox, nameSeed + 1);
    return distortSheet(page, makeCameraDistortion(3.5, 0.06), distortionSeed);
}

} // namespace

EXAM_TEST_CASE(confidentOcrIdentityCompletesTheStudent)
{
    // The info boxes carry legible printed text (the fixtures the
    // recognition.ocr suite verified read exactly: "Nguyen Van An" and
    // "12A1"), so the session auto-identifies without a dialog.
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    NormalizedRect nameBox;
    NormalizedRect classBox;
    identityBoxes(layout, nameBox, classBox);

    cv::Mat page = renderSheet(layout, marksFor(1));
    pasteFixtureIntoBox(page, nameBox, "name-line-box.png");
    pasteFixtureIntoBox(page, classBox, "class-line-box.png");
    const cv::Mat frame = distortSheet(page, makeCameraDistortion(3.5, 0.06), 22);

    ScanSession session(makeKey(), layout);
    session.setIdentityRecognizer(gRecognizer, 0.75);

    const ScanOutcome outcome = session.processFrame(frame);
    std::printf("confident OCR case: kind=%d name=\"%s\" class=\"%s\" confidence=%.4f\n",
                static_cast<int>(outcome.kind), outcome.identityGuess.name.c_str(),
                outcome.identityGuess.className.c_str(), outcome.identityConfidence);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    EXPECT_TRUE(outcome.identityConfidence >= 0.75);
    EXPECT_TRUE(!session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 1);
    if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
        EXPECT_EQ(outcome.student.name, std::string("Nguyen Van An"));
        EXPECT_EQ(outcome.student.className, std::string("12A1"));
        EXPECT_EQ(outcome.student.correctCount(), kQuestions / 3);
    }

    // The completed sheet presented again: a duplicate.
    const ScanOutcome again = session.processFrame(frame);
    EXPECT_TRUE(again.kind == ScanOutcome::Kind::DuplicatePage);
    EXPECT_EQ(session.completedCount(), 1);
}

EXAM_TEST_CASE(uncertainOcrIdentityWaitsForConfirmation)
{
    // Unreadable "handwriting" (scribbles) is never trusted: the page
    // waits for the operator, who confirms the identity read from the
    // physical sheet; only then is the student graded (spec 4.2).
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);
    session.setIdentityRecognizer(gRecognizer, 0.75);

    const cv::Mat frame = scribbledSheet(0, 23, 31);
    ScanOutcome outcome = session.processFrame(frame);
    std::printf("uncertain OCR case: kind=%d name=\"%s\" class=\"%s\" confidence=%.4f\n",
                static_cast<int>(outcome.kind), outcome.identityGuess.name.c_str(),
                outcome.identityGuess.className.c_str(), outcome.identityConfidence);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    EXPECT_TRUE(session.hasPendingPage());
    EXPECT_TRUE(outcome.identityConfidence < 0.75);
    const int pageId = outcome.pageId;

    // The same sheet still in view changes nothing while the operator
    // decides.
    outcome = session.processFrame(frame);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::PageInProgress);
    EXPECT_TRUE(session.hasPendingPage());

    // The operator confirms (or corrects) the identity for THAT page.
    outcome = session.confirmIdentity(StudentIdentity{"Nguyen Van A", "12A1"}, pageId);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    EXPECT_TRUE(!session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 1);
    if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
        EXPECT_EQ(outcome.student.name, std::string("Nguyen Van A"));
        EXPECT_EQ(outcome.student.className, std::string("12A1"));
        EXPECT_EQ(outcome.student.correctCount(), kQuestions / 3);
    }

    // The confirmed sheet presented again: a duplicate.
    outcome = session.processFrame(frame);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::DuplicatePage);
    EXPECT_EQ(session.completedCount(), 1);
}

EXAM_TEST_CASE(staleConfirmationIsRejected)
{
    // Regression (review finding): the operator swaps sheets behind the
    // confirmation dialog. A confirmation for the page the dialog was
    // opened for must never grade the replacement page.
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);
    session.setIdentityRecognizer(gRecognizer, 0.75);

    // Page A becomes pending...
    ScanOutcome outcome = session.processFrame(scribbledSheet(0, 23, 31));
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    const int pageA = outcome.pageId;

    // ...and is replaced by page B before the operator confirms.
    outcome = session.processFrame(scribbledSheet(1, 26, 41));
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    const int pageB = outcome.pageId;
    EXPECT_TRUE(pageB != pageA);

    // The stale confirmation for A is rejected without touching B.
    outcome = session.confirmIdentity(StudentIdentity{"Nguyen Van A", "12A1"}, pageA);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::NoPendingPage);
    EXPECT_TRUE(!outcome.message.empty());
    EXPECT_TRUE(session.hasPendingPage());

    // Confirming B, the page actually pending, completes B.
    outcome = session.confirmIdentity(StudentIdentity{"Tran Thi B", "12A2"}, pageB);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    EXPECT_TRUE(!session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 1);
    if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
        EXPECT_EQ(outcome.student.name, std::string("Tran Thi B"));
        EXPECT_EQ(outcome.student.correctCount(), kQuestions / 3);
    }
}

EXAM_TEST_CASE(staleCancellationIsRejected)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);
    session.setIdentityRecognizer(gRecognizer, 0.75);

    ScanOutcome outcome = session.processFrame(scribbledSheet(0, 23, 31));
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    const int pageA = outcome.pageId;

    outcome = session.processFrame(scribbledSheet(1, 26, 41));
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    const int pageB = outcome.pageId;

    // Cancelling A must not drop B.
    outcome = session.dropPendingPage(pageA);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::NoPendingPage);
    EXPECT_TRUE(session.hasPendingPage());

    outcome = session.dropPendingPage(pageB);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::PageInProgress);
    EXPECT_TRUE(!session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 0);
}

EXAM_TEST_CASE(emptyIdentityIsRejectedWithoutLosingThePage)
{
    // Regression (review finding): confirming with blank fields must not
    // archive an unidentified student; the page stays correctable.
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);
    session.setIdentityRecognizer(gRecognizer, 0.75);

    ScanOutcome outcome = session.processFrame(scribbledSheet(0, 23, 31));
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    const int pageId = outcome.pageId;

    outcome = session.confirmIdentity(StudentIdentity{"", "12A1"}, pageId);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    EXPECT_TRUE(!outcome.message.empty());
    EXPECT_TRUE(session.hasPendingPage());

    outcome = session.confirmIdentity(StudentIdentity{"   ", ""}, pageId);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    EXPECT_TRUE(session.hasPendingPage());

    // A valid confirmation still completes the same page.
    outcome = session.confirmIdentity(StudentIdentity{"Nguyen Van A", "12A1"}, pageId);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    EXPECT_EQ(session.completedCount(), 1);
}

EXAM_TEST_CASE(droppedPendingPageNeverCompletes)
{
    // Cancelling the confirmation drops the page: no student is created,
    // and a confirmation afterwards has nothing to grade. The dropped
    // sheet still counts as "in view" (the operator must remove it; a
    // different sheet resets the tracking).
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);
    session.setIdentityRecognizer(gRecognizer, 0.75);

    const cv::Mat frame = scribbledSheet(0, 24, 41);
    ScanOutcome outcome = session.processFrame(frame);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);

    outcome = session.dropPendingPage(outcome.pageId);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::PageInProgress);
    EXPECT_TRUE(!session.hasPendingPage());

    outcome = session.confirmIdentity(StudentIdentity{"x", "y"}, 1);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::NoPendingPage);
    EXPECT_EQ(session.completedCount(), 0);

    // Nothing pending, and the dropped sheet is still the current page.
    outcome = session.processFrame(frame);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::PageInProgress);
    EXPECT_EQ(session.completedCount(), 0);
}

EXAM_TEST_CASE(identityCallsWithoutAPendingPageAreRejected)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);
    session.setIdentityRecognizer(gRecognizer, 0.75);

    const ScanOutcome confirm = session.confirmIdentity(StudentIdentity{"a", "b"}, 1);
    EXPECT_TRUE(confirm.kind == ScanOutcome::Kind::NoPendingPage);
    EXPECT_TRUE(!confirm.message.empty());

    const ScanOutcome drop = session.dropPendingPage(1);
    EXPECT_TRUE(drop.kind == ScanOutcome::Kind::NoPendingPage);
}

EXAM_TEST_CASE(ocrModeWithoutRecognizerIsReportedPerFrame)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);

    const cv::Mat frame = scribbledSheet(0, 25, 51);
    const ScanOutcome outcome = session.processFrame(frame);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::RecognitionFailed);
    EXPECT_TRUE(!outcome.message.empty());
    EXPECT_EQ(session.completedCount(), 0);
}

int main(int argc, char** argv)
{
    if (argc < 3 || argv[1][0] == '\0' || argv[2][0] == '\0') {
        std::fprintf(stderr,
                     "usage: test_session_identity <vietocr-model-directory> "
                     "<ocr-fixture-directory>\n");
        return EXIT_FAILURE;
    }
    gModelDirectory = argv[1];
    gFixtureDirectory = argv[2];

    OcrError ocrError;
    gRecognizer = VietOcrTextRecognizer::open(gModelDirectory, ocrError);
    if (!gRecognizer) {
        std::fprintf(stderr, "cannot open the VietOCR models: %s\n",
                     ocrError.message.c_str());
        return EXIT_FAILURE;
    }
    return ::exam_scanner::test::runAllTests();
}
