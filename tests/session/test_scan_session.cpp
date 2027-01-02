// Integration tests for ScanSession's manual identity mode (headless,
// camera-free, model-free): raw frames from the simulated camera go
// through preprocessing, page tracking, recognition and grading. The
// OCR identity mode has its own suite, session.identity.

#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/session/scan_session.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using exam_scanner::core::AnswerKeyEntry;
using exam_scanner::session::PaperCorner;
using exam_scanner::session::ScanOutcome;
using exam_scanner::session::ScanSession;
using exam_scanner::session::StudentIdentity;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::MarkStyle;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::distortSheet;
using exam_scanner::test::makeCameraDistortion;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

constexpr int kQuestions = 12;
constexpr int kOptions = 4;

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

/// Answer pattern of one student: a FilledPencil mark on option A for
/// every third question starting at `shift`, on option B for the next
/// third, nothing on the rest. Different shifts give disjoint patterns,
/// so two students' sheets never look like the same page.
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

cv::Mat frameFor(const MarkGrid& marks, std::uint64_t seed)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    const cv::Mat page = renderSheet(layout, marks);
    return distortSheet(page, makeCameraDistortion(3.5, 0.06), seed);
}

} // namespace

EXAM_TEST_CASE(invalidSetupIsRejectedAtConstruction)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);

    exam_scanner::core::AnswerKey emptyKey;
    bool threw = false;
    try {
        const ScanSession session(emptyKey, layout);
        (void)session;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    EXPECT_TRUE(threw);
}

/// The key must grade exactly the sheet the layout describes; otherwise
/// every frame would fail grading with a misleading diagnostic.
EXAM_TEST_CASE(incompatibleAnswerKeyIsRejectedAtConstruction)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    const auto rejects = [&layout](exam_scanner::core::AnswerKey key) {
        bool threw = false;
        try {
            const ScanSession session(std::move(key), layout);
            (void)session;
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        return threw;
    };

    exam_scanner::core::AnswerKey wrongCode = makeKey();
    wrongCode.examCode = "202";
    EXPECT_TRUE(rejects(std::move(wrongCode)));

    exam_scanner::core::AnswerKey wrongCount = makeKey();
    wrongCount.entries.pop_back();
    EXPECT_TRUE(rejects(std::move(wrongCount)));

    exam_scanner::core::AnswerKey wrongOptions = makeKey();
    wrongOptions.optionCount = kOptions + 1;
    EXPECT_TRUE(rejects(std::move(wrongOptions)));

    exam_scanner::core::AnswerKey wrongLetter = makeKey();
    wrongLetter.entries[0].correctAnswers = {"Z"}; // only options A-D exist
    EXPECT_TRUE(rejects(std::move(wrongLetter)));

    EXPECT_TRUE(!rejects(makeKey())); // the matching key is accepted
}

/// Regression: core::validateAnswerKey normalizes lowercase answer
/// letters, so the session's compatibility check must accept them too
/// (it used to subtract 'A' from the raw character and reject 'a').
EXAM_TEST_CASE(lowercaseCorrectAnswersAreAcceptedAtConstruction)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);

    exam_scanner::core::AnswerKey lowercaseKey = makeKey();
    for (AnswerKeyEntry& entry : lowercaseKey.entries) {
        entry.correctAnswers = {"a"}; // only options A-D exist
    }

    bool threw = false;
    try {
        const ScanSession session(lowercaseKey, layout);
        (void)session;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    EXPECT_TRUE(!threw);
}

EXAM_TEST_CASE(fullWorkflowCompletesStudentsAndSkipsDuplicates)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);

    // Student 1: her sheet, two consecutive frames of it.
    const cv::Mat frame = frameFor(marksFor(0), 17);
    const cv::Mat sameAgain = frameFor(marksFor(0), 18); // same content, re-rendered

    ScanOutcome outcome = session.processFrame(frame, "Nguyen Van A", "12A1");
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
        EXPECT_EQ(outcome.student.name, std::string("Nguyen Van A"));
        EXPECT_EQ(outcome.student.className, std::string("12A1"));
        EXPECT_EQ(outcome.student.totalQuestions(), kQuestions);
        EXPECT_EQ(outcome.student.correctCount(), kQuestions / 3);
        EXPECT_EQ(outcome.student.unansweredCount(), kQuestions / 3);
        EXPECT_EQ(outcome.student.uncertainCount(), 0);
    }
    // The paper corners are reported for the UI's border overlay, inside
    // the frame's bounds.
    EXPECT_TRUE(outcome.paperCorners[0].x > 0.0f);
    for (const PaperCorner& corner : outcome.paperCorners) {
        EXPECT_TRUE(corner.x >= 0.0f && corner.x <= 1500.0f);
        EXPECT_TRUE(corner.y >= 0.0f && corner.y <= 2000.0f);
    }
    EXPECT_EQ(session.completedCount(), 1);

    // The same sheet presented again: a duplicate, not a second student.
    outcome = session.processFrame(sameAgain, "Nguyen Van A", "12A1");
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::DuplicatePage);
    EXPECT_EQ(session.completedCount(), 1);

    // Student 2: a differently-marked sheet completes.
    outcome = session.processFrame(frameFor(marksFor(1), 19), "Tran Thi B", "12A2");
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    EXPECT_EQ(session.completedCount(), 2);
    if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
        EXPECT_EQ(outcome.student.name, std::string("Tran Thi B"));
        EXPECT_EQ(outcome.student.examCode, std::string("101"));
    }
}

/// Regression: a blank manual identity must never archive an
/// unidentified student. The page waits for the operator exactly like an
/// uncertain OCR read, and the confirmation flow is the same.
EXAM_TEST_CASE(blankManualIdentityIsParkedForConfirmation)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);

    ScanOutcome outcome = session.processFrame(frameFor(marksFor(0), 31), "", "");
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    EXPECT_TRUE(!outcome.message.empty());
    EXPECT_TRUE(outcome.identityGuess.name.empty());
    EXPECT_TRUE(outcome.identityGuess.className.empty());
    EXPECT_TRUE(outcome.identityConfidence == 0.0);
    const int pageId = outcome.pageId;
    EXPECT_TRUE(pageId != 0);
    EXPECT_TRUE(session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 0);

    // A whitespace-only confirmation trims to nothing and is rejected;
    // the page stays pending and correctable.
    outcome = session.confirmIdentity(StudentIdentity{"   ", "   "}, pageId);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    EXPECT_TRUE(!outcome.message.empty());
    EXPECT_EQ(outcome.pageId, pageId);
    EXPECT_TRUE(session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 0);

    // A valid confirmation still completes the same pending page.
    outcome = session.confirmIdentity(StudentIdentity{"Nguyen Van A", "12A1"}, pageId);
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    EXPECT_TRUE(!session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 1);
    if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
        EXPECT_EQ(outcome.student.name, std::string("Nguyen Van A"));
        EXPECT_EQ(outcome.student.className, std::string("12A1"));
        EXPECT_EQ(outcome.student.correctCount(), kQuestions / 3);
    }
}

/// Regression: a whitespace-only manual name is as blank as an empty one
/// and must not complete the page either.
EXAM_TEST_CASE(whitespaceManualNameIsNotArchived)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);

    const ScanOutcome outcome = session.processFrame(frameFor(marksFor(1), 32), "   ", "12A1");
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::IdentityNeeded);
    EXPECT_TRUE(!outcome.message.empty());
    EXPECT_TRUE(outcome.identityGuess.name.empty());
    EXPECT_EQ(outcome.identityGuess.className, std::string("12A1"));
    EXPECT_TRUE(outcome.identityConfidence == 0.0);
    EXPECT_TRUE(session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 0);
}

/// The counterpart guard: the trimming fix must not disturb a valid
/// manual identity — it still completes and archives the trimmed values.
EXAM_TEST_CASE(manualIdentityIsTrimmedBeforeGrading)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);

    const ScanOutcome outcome =
        session.processFrame(frameFor(marksFor(0), 33), "  Nguyen Van A  ", " 12A1 ");
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::StudentCompleted);
    EXPECT_TRUE(!session.hasPendingPage());
    EXPECT_EQ(session.completedCount(), 1);
    if (outcome.kind == ScanOutcome::Kind::StudentCompleted) {
        EXPECT_EQ(outcome.student.name, std::string("Nguyen Van A"));
        EXPECT_EQ(outcome.student.className, std::string("12A1"));
        EXPECT_EQ(outcome.student.correctCount(), kQuestions / 3);
    }
}

EXAM_TEST_CASE(framesWithoutPaperArePreprocessFailures)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    ScanSession session(makeKey(), layout);

    const cv::Mat desk(600, 800, CV_8UC1, cv::Scalar(60));
    const ScanOutcome outcome = session.processFrame(desk, "x", "y");
    EXPECT_TRUE(outcome.kind == ScanOutcome::Kind::PreprocessFailed);
    EXPECT_TRUE(!outcome.message.empty());
    // No paper detected: no corners are reported.
    for (const PaperCorner& corner : outcome.paperCorners) {
        EXPECT_TRUE(corner.x == 0.0f);
        EXPECT_TRUE(corner.y == 0.0f);
    }
    EXPECT_EQ(session.completedCount(), 0);
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
