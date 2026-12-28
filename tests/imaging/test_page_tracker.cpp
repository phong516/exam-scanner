// Unit tests for PageTracker (spec 4.1: duplicate-page prevention via
// image similarity, not time delays). Uses synthetic sheets so no camera
// is involved.

#include <exam_scanner/imaging/page_tracker.hpp>
#include <exam_scanner/imaging/sheet_preprocessor.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <cstdint>
#include <stdexcept>
#include <vector>

using exam_scanner::imaging::NormalizedRect;
using exam_scanner::imaging::PageConsideration;
using exam_scanner::imaging::PageTracker;
using exam_scanner::imaging::PageVerdict;
using exam_scanner::imaging::PreprocessResult;
using exam_scanner::imaging::SheetLayout;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::MarkStyle;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::assignMarkStyles;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

constexpr int kQuestions = 10;
constexpr int kOptions = 4;

SheetLayout sheetLayout(SyntheticSheetGeometry geometry = {})
{
    return makeSyntheticLayout(geometry, kQuestions, kOptions);
}

/// A sheet carrying every mark style, rotated by `seed` (the fixture cycles
/// the styles, so the seed is a rotation offset modulo the style count).
cv::Mat sheetWithMarks(std::uint64_t seed)
{
    const MarkGrid marks = assignMarkStyles(kQuestions, kOptions, seed);
    return renderSheet(sheetLayout(), marks);
}

/// A realistic sheet: exactly one pencil fill per question;
/// `answers[question]` is the index of the marked option.
cv::Mat answerSheet(const std::vector<int>& answers, std::uint64_t jitterSeed = 7)
{
    MarkGrid marks(answers.size(), std::vector<MarkStyle>(kOptions, MarkStyle::Blank));
    for (std::size_t question = 0; question < answers.size(); ++question) {
        marks[question][static_cast<std::size_t>(answers[question])] = MarkStyle::FilledPencil;
    }
    return renderSheet(sheetLayout(), marks, { {}, true, jitterSeed });
}

/// `answers` with the first `changed` entries moved to the next option.
std::vector<int> withChangedAnswers(const std::vector<int>& answers, int changed)
{
    std::vector<int> result = answers;
    for (int question = 0; question < changed; ++question) {
        result[static_cast<std::size_t>(question)] = (result[static_cast<std::size_t>(question)] + 1) % kOptions;
    }
    return result;
}

/// A slightly re-noised / re-rendered version of the same page: the same
/// content with fresh sensor noise, like consecutive camera frames.
cv::Mat renoised(const cv::Mat& page, std::uint64_t seed)
{
    cv::Mat noisy = page.clone();
    exam_scanner::test::addSensorNoise(noisy, 4.0, seed);
    return noisy;
}

/// The sheet as the scanning pipeline sees it: a simulated camera frame,
/// deskewed by the preprocessor.
cv::Mat captured(const cv::Mat& page, std::uint64_t seed)
{
    const cv::Mat frame = exam_scanner::test::distortSheet(
        page, exam_scanner::test::makeCameraDistortion(3.5, 0.06), seed);
    const PreprocessResult result = exam_scanner::imaging::SheetPreprocessor().process(frame);
    return result.ok() ? result.deskewed : cv::Mat();
}

bool throwsInvalidArgument(const PageTracker::Config& config)
{
    try {
        const PageTracker tracker(sheetLayout(), config);
        (void)tracker;
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

/// Draws a deterministic dark zigzag stroke across a student-info box:
/// a stand-in for handwriting, which differs between students even when
/// their marks do not.
void drawHandwriting(cv::Mat& page, const NormalizedRect& box,
                     std::uint64_t seed)
{
    const SyntheticSheetGeometry geometry;
    const double x0 = box.x * geometry.pageWidth;
    const double y0 = box.y * geometry.pageHeight;
    const double width = box.width * geometry.pageWidth;
    const double height = box.height * geometry.pageHeight;
    exam_scanner::test::TestRng rng(seed);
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

} // namespace

EXAM_TEST_CASE(newPageThenSamePageThenNewPage)
{
    PageTracker tracker(sheetLayout());
    const cv::Mat first = sheetWithMarks(11);
    const cv::Mat second = sheetWithMarks(37);

    PageConsideration consideration = tracker.consider(sheetWithMarks(11));
    EXPECT_TRUE(consideration.verdict == PageVerdict::NewPage);
    EXPECT_EQ(consideration.pageId, 1);

    // Consecutive frames of the same physical page: same page, same id.
    consideration = tracker.consider(renoised(first, 1));
    EXPECT_TRUE(consideration.verdict == PageVerdict::SameCurrent);
    EXPECT_EQ(consideration.pageId, 1);
    consideration = tracker.consider(renoised(first, 2));
    EXPECT_TRUE(consideration.verdict == PageVerdict::SameCurrent);

    // A different sheet: a new page with a new id.
    consideration = tracker.consider(second);
    EXPECT_TRUE(consideration.verdict == PageVerdict::NewPage);
    EXPECT_EQ(consideration.pageId, 2);
}

EXAM_TEST_CASE(darkerPaperIsStillTracked)
{
    // The ink threshold is relative to each page's own brightness, so a
    // darker scan (paper 180 on a 150 background, both accepted by the
    // preprocessor) must still track correctly.
    SyntheticSheetGeometry dark;
    dark.paperGray = 180;
    dark.printedGray = 20;
    const SheetLayout layout = sheetLayout(dark);
    const cv::Mat first = renderSheet(layout, assignMarkStyles(kQuestions, kOptions, 11));
    const cv::Mat second = renderSheet(layout, assignMarkStyles(kQuestions, kOptions, 37));

    PageTracker tracker(layout);
    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage);
    cv::Mat noisy = first.clone();
    exam_scanner::test::addSensorNoise(noisy, 4.0, 5);
    EXPECT_TRUE(tracker.consider(noisy).verdict == PageVerdict::SameCurrent);
    EXPECT_TRUE(tracker.consider(second).verdict == PageVerdict::NewPage);
}

EXAM_TEST_CASE(processedPagePresentedAgainIsADuplicate)
{
    PageTracker tracker(sheetLayout());
    const cv::Mat first = sheetWithMarks(11);
    const cv::Mat second = sheetWithMarks(37);

    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(tracker.markCurrentProcessed(1));

    // Repeated completion of the same page is a no-op.
    EXPECT_TRUE(!tracker.markCurrentProcessed(1));

    // A different sheet becomes current.
    EXPECT_TRUE(tracker.consider(second).verdict == PageVerdict::NewPage);

    // The already processed sheet is presented again: a duplicate of
    // page 1, not a new page (spec 4.1: do not process twice).
    const PageConsideration consideration = tracker.consider(renoised(first, 3));
    EXPECT_TRUE(consideration.verdict == PageVerdict::Duplicate);
    EXPECT_EQ(consideration.pageId, 1);

    // A duplicate does not become current, so completing it archives
    // nothing.
    EXPECT_TRUE(!tracker.markCurrentProcessed(1));
}

EXAM_TEST_CASE(staleCompletionDoesNotArchiveTheWrongPage)
{
    // markCurrentProcessed must only archive the page it names. Page A is
    // current, page B arrives before A completes; completing A must not
    // archive B.
    PageTracker tracker(sheetLayout());
    const cv::Mat first = sheetWithMarks(11);
    const cv::Mat second = sheetWithMarks(37);

    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage); // id 1
    EXPECT_TRUE(tracker.consider(second).verdict == PageVerdict::NewPage); // id 2

    // A stale completion for page 1: page 2 is current, so nothing is
    // archived and page 2 is NOT recorded as processed.
    EXPECT_TRUE(!tracker.markCurrentProcessed(1));

    // Completing page 2 works.
    EXPECT_TRUE(tracker.markCurrentProcessed(2));
    const PageConsideration consideration = tracker.consider(second);
    EXPECT_TRUE(consideration.verdict == PageVerdict::Duplicate);
    EXPECT_EQ(consideration.pageId, 2);
}

EXAM_TEST_CASE(alteredProcessedPageIsUncertainNotNew)
{
    // The hysteresis band must also apply when comparing against
    // processed pages. With changedPageMinMismatch raised to 1.0, every
    // differently-marked sheet lands in the band: presenting it after
    // processing must be Uncertain, never a new page that would be
    // processed twice.
    PageTracker::Config config;
    config.changedPageMinMismatch = 1.0;
    PageTracker tracker(sheetLayout(), config);

    EXPECT_TRUE(tracker.consider(sheetWithMarks(11)).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(tracker.markCurrentProcessed(1));

    const PageConsideration consideration = tracker.consider(sheetWithMarks(37));
    EXPECT_TRUE(consideration.verdict == PageVerdict::Uncertain);
    EXPECT_EQ(consideration.pageId, 1);
}

EXAM_TEST_CASE(featurelessPagesAreUncertain)
{
    // Two pages without any ink in the tracked regions give no evidence
    // either way; they must not be reported as the same page.
    PageTracker tracker(sheetLayout());
    const cv::Mat blank(900, 640, CV_8UC1, cv::Scalar(240));

    EXPECT_TRUE(tracker.consider(blank).verdict == PageVerdict::NewPage);
    const PageConsideration consideration = tracker.consider(blank);
    EXPECT_TRUE(consideration.verdict == PageVerdict::Uncertain);
}

EXAM_TEST_CASE(uncertainVerdictKeepsTheCurrentPage)
{
    // The Uncertain path must not overwrite the current page: a frame
    // that matches the original current page afterwards still reports
    // SameCurrent with the original id.
    PageTracker::Config config;
    config.changedPageMinMismatch = 1.0;
    PageTracker tracker(sheetLayout(), config);

    const cv::Mat first = sheetWithMarks(11);
    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(tracker.consider(sheetWithMarks(37)).verdict == PageVerdict::Uncertain);

    const PageConsideration back = tracker.consider(renoised(first, 7));
    EXPECT_TRUE(back.verdict == PageVerdict::SameCurrent);
    EXPECT_EQ(back.pageId, 1);
}

EXAM_TEST_CASE(changedPageIsUncertainNotNew)
{
    // The hysteresis band between "same page" and "different page"
    // catches a page that was altered while in view. With the default
    // thresholds, a sheet whose marks were substantially redrawn lands
    // there; to test the band deterministically, this tracker treats
    // every difference as in-band (changedPageMinMismatch = 1.0), so the
    // differently-marked sheet must be Uncertain, never a new page, and
    // must keep the current page id.
    PageTracker::Config config;
    config.changedPageMinMismatch = 1.0;
    PageTracker tracker(sheetLayout(), config);

    const cv::Mat first = sheetWithMarks(11);
    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage);

    const PageConsideration consideration = tracker.consider(sheetWithMarks(37));
    EXPECT_TRUE(consideration.verdict == PageVerdict::Uncertain);
    EXPECT_EQ(consideration.pageId, 1);
}

EXAM_TEST_CASE(duplicateMemoryIsBounded)
{
    PageTracker::Config config;
    config.memorySize = 2;
    PageTracker tracker(sheetLayout(), config);

    // Push three pages through processing; only the last two are kept.
    for (const std::uint64_t seed : {11u, 37u, 59u}) {
        const PageConsideration page = tracker.consider(sheetWithMarks(seed));
        EXPECT_TRUE(page.verdict == PageVerdict::NewPage);
        EXPECT_TRUE(tracker.markCurrentProcessed(page.pageId));
    }

    // The oldest processed page is no longer remembered as a duplicate...
    EXPECT_TRUE(tracker.consider(sheetWithMarks(11)).verdict == PageVerdict::NewPage);
    // ...while the recent ones are.
    const PageConsideration recent = tracker.consider(sheetWithMarks(59u));
    EXPECT_TRUE(recent.verdict == PageVerdict::Duplicate);
}

EXAM_TEST_CASE(invalidSetupIsRejected)
{
    PageTracker::Config zeroWidth;
    zeroWidth.thumbnailWidth = 0;
    EXPECT_TRUE(throwsInvalidArgument(zeroWidth));

    PageTracker::Config invertedThresholds;
    invertedThresholds.changedPageMinMismatch = 0.05;
    invertedThresholds.samePageMaxMismatch = 0.5;
    EXPECT_TRUE(throwsInvalidArgument(invertedThresholds));

    SheetLayout noQuestions;
    noQuestions.examCode = "101";
    bool threw = false;
    try {
        const PageTracker tracker(noQuestions);
        (void)tracker;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    EXPECT_TRUE(threw);

    PageTracker::Config hugeThumbnail;
    hugeThumbnail.thumbnailWidth = 4097;
    EXPECT_TRUE(throwsInvalidArgument(hugeThumbnail));

    PageTracker::Config hugeMemory;
    hugeMemory.memorySize = 65;
    EXPECT_TRUE(throwsInvalidArgument(hugeMemory));

    PageTracker::Config zeroMemory;
    zeroMemory.memorySize = 0;
    EXPECT_TRUE(throwsInvalidArgument(zeroMemory));
}

EXAM_TEST_CASE(studentsWithUnrelatedAnswersAreDistinctPages)
{
    // Regression test for the tracked regions: with the printed outline
    // counted, two realistic sheets (one fill per question) differ by only
    // 0.03-0.09 and were reported Uncertain or Duplicate, so the second
    // student was never processed. Unrelated answers must be new pages,
    // on rendered sheets and on camera frames alike.
    std::vector<int> first(kQuestions);
    for (int question = 0; question < kQuestions; ++question) {
        first[static_cast<std::size_t>(question)] = question % kOptions;
    }
    std::vector<int> second(kQuestions);
    for (int question = 0; question < kQuestions; ++question) {
        second[static_cast<std::size_t>(question)] = (question + 2) % kOptions;
    }

    PageTracker tracker(sheetLayout());
    EXPECT_TRUE(tracker.consider(answerSheet(first)).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(tracker.markCurrentProcessed(1));
    EXPECT_TRUE(tracker.consider(answerSheet(second)).verdict == PageVerdict::NewPage);

    // The same through the simulated camera and the preprocessor.
    PageTracker fromCamera(sheetLayout());
    EXPECT_TRUE(fromCamera.consider(captured(answerSheet(first), 11)).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(fromCamera.markCurrentProcessed(1));
    EXPECT_TRUE(fromCamera.consider(captured(answerSheet(second), 12)).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(fromCamera.markCurrentProcessed(2));
    const PageConsideration again = fromCamera.consider(captured(answerSheet(first), 13));
    EXPECT_TRUE(again.verdict == PageVerdict::Duplicate);
    EXPECT_EQ(again.pageId, 1);
}

EXAM_TEST_CASE(theSameSheetCapturedTwiceIsOnePage)
{
    // Two camera frames of the same sheet differ by sensor noise and
    // sub-pixel warp jitter; they must still read as the same page
    // (measured mismatch at most 0.005, under samePageMaxMismatch 0.06).
    std::vector<int> answers(kQuestions);
    for (int question = 0; question < kQuestions; ++question) {
        answers[static_cast<std::size_t>(question)] = (question * 3) % kOptions;
    }
    const cv::Mat sheet = answerSheet(answers);

    PageTracker tracker(sheetLayout());
    PageConsideration consideration = tracker.consider(captured(sheet, 1));
    EXPECT_TRUE(consideration.verdict == PageVerdict::NewPage);
    EXPECT_EQ(consideration.pageId, 1);

    consideration = tracker.consider(captured(sheet, 2));
    EXPECT_TRUE(consideration.verdict == PageVerdict::SameCurrent);
    EXPECT_EQ(consideration.pageId, 1);

    EXPECT_TRUE(tracker.markCurrentProcessed(1));
    consideration = tracker.consider(captured(sheet, 3));
    EXPECT_TRUE(consideration.verdict == PageVerdict::Duplicate);
    EXPECT_EQ(consideration.pageId, 1);
}

EXAM_TEST_CASE(sheetsDifferingInAFewAnswersAreNotConfidentlyNew)
{
    // Two sheets whose answers differ in one question are physically
    // almost the same image (measured mismatch 0.10, inside the 0.06-0.12
    // band): reported Uncertain, never a confident new page. With three
    // answers different (0.28) the sheet is clearly another page.
    std::vector<int> answers(kQuestions);
    for (int question = 0; question < kQuestions; ++question) {
        answers[static_cast<std::size_t>(question)] = question % kOptions;
    }

    PageTracker tracker(sheetLayout());
    EXPECT_TRUE(tracker.consider(answerSheet(answers)).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(tracker.markCurrentProcessed(1));

    const PageConsideration oneAnswer = tracker.consider(answerSheet(withChangedAnswers(answers, 1)));
    EXPECT_TRUE(oneAnswer.verdict == PageVerdict::Uncertain);
    EXPECT_EQ(oneAnswer.pageId, 1);

    const PageConsideration threeAnswers = tracker.consider(answerSheet(withChangedAnswers(answers, 3)));
    EXPECT_TRUE(threeAnswers.verdict == PageVerdict::NewPage);
    EXPECT_EQ(threeAnswers.pageId, 2);
}

EXAM_TEST_CASE(darkExposureIsStillTracked)
{
    // Review finding: the ink limit used to be floored at 90, so paper
    // at gray 80 or below turned entirely into ink and every dark page
    // matched every other. The limit now follows the page's own
    // brightness: paper 80 (a dark exposure), printed outline 10 and the
    // darker mark styles (marker 15, rings 25) still segment, and two
    // different sheets are still distinct pages.
    SyntheticSheetGeometry dark;
    dark.paperGray = 80;
    dark.printedGray = 10;
    const SheetLayout layout = sheetLayout(dark);
    const cv::Mat first =
        renderSheet(layout, assignMarkStyles(kQuestions, kOptions, 11));
    const cv::Mat second =
        renderSheet(layout, assignMarkStyles(kQuestions, kOptions, 37));

    PageTracker tracker(layout);
    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage);
    cv::Mat noisy = first.clone();
    exam_scanner::test::addSensorNoise(noisy, 4.0, 5);
    EXPECT_TRUE(tracker.consider(noisy).verdict == PageVerdict::SameCurrent);
    EXPECT_TRUE(tracker.consider(second).verdict == PageVerdict::NewPage);
}

EXAM_TEST_CASE(unsupportedImageFormatsAreUncertain)
{
    // Formats the pipeline never produces must be reported as "no
    // evidence", not crash OpenCV's converters. Color pages (BGR/BGRA)
    // are legitimate input and must be accepted.
    PageTracker tracker(sheetLayout());

    const cv::Mat sixteenBit(900, 640, CV_16UC1, cv::Scalar(120));
    EXPECT_TRUE(tracker.consider(sixteenBit).verdict == PageVerdict::Uncertain);

    const cv::Mat twoChannel(900, 640, CV_8UC2, cv::Scalar(30, 30));
    EXPECT_TRUE(tracker.consider(twoChannel).verdict == PageVerdict::Uncertain);

    const cv::Mat color(900, 640, CV_8UC3, cv::Scalar(30, 30, 30));
    EXPECT_TRUE(tracker.consider(color).verdict == PageVerdict::NewPage);
}

EXAM_TEST_CASE(differentHandwritingSeparatesIdenticalAnswers)
{
    // Two students answered identically; only their handwritten names
    // differ. The student-info boxes are part of the comparison, so the
    // second sheet is still a new page - the handwriting is what makes
    // near-identical answer sheets distinguishable before OCR (M6).
    const SheetLayout layout = sheetLayout();
    std::vector<int> answers(kQuestions);
    for (int question = 0; question < kQuestions; ++question) {
        answers[static_cast<std::size_t>(question)] = (question * 2) % kOptions;
    }
    cv::Mat first = answerSheet(answers);
    cv::Mat second = answerSheet(answers);
    const NormalizedRect nameBox = layout.studentInfoBoxes[0].bounds;
    drawHandwriting(first, nameBox, 1);
    drawHandwriting(second, nameBox, 2);

    PageTracker tracker(layout);
    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage);
    EXPECT_TRUE(tracker.markCurrentProcessed(1));
    EXPECT_TRUE(tracker.consider(second).verdict == PageVerdict::NewPage);
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
