// Unit tests for PageTracker (spec 4.1: duplicate-page prevention via
// image similarity, not time delays). Uses synthetic sheets so no camera
// is involved.

#include <exam_scanner/imaging/page_tracker.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <stdexcept>

using exam_scanner::imaging::PageConsideration;
using exam_scanner::imaging::PageTracker;
using exam_scanner::imaging::PageVerdict;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::MarkStyle;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::assignMarkStyles;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

cv::Mat sheetWithMarks(std::uint64_t seed)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 10, 4);
    const MarkGrid marks = assignMarkStyles(10, 4, seed);
    return renderSheet(layout, marks);
}

/// A slightly re-noised / re-rendered version of the same page: the same
/// content with fresh sensor noise, like consecutive camera frames.
cv::Mat renoised(const cv::Mat& page, std::uint64_t seed)
{
    cv::Mat noisy = page.clone();
    exam_scanner::test::addSensorNoise(noisy, 4.0, seed);
    return noisy;
}

bool throwsInvalidArgument(const PageTracker::Config& config)
{
    try {
        const PageTracker tracker(config);
        (void)tracker;
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

EXAM_TEST_CASE(newPageThenSamePageThenNewPage)
{
    PageTracker tracker;
    const cv::Mat first = sheetWithMarks(11);
    const cv::Mat second = sheetWithMarks(37);

    PageConsideration consideration = tracker.consider(first);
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

EXAM_TEST_CASE(processedPagePresentedAgainIsADuplicate)
{
    PageTracker tracker;
    const cv::Mat first = sheetWithMarks(11);
    const cv::Mat second = sheetWithMarks(37);

    EXPECT_TRUE(tracker.consider(first).verdict == PageVerdict::NewPage);
    tracker.markCurrentProcessed();

    // A different sheet becomes current.
    EXPECT_TRUE(tracker.consider(second).verdict == PageVerdict::NewPage);

    // The already processed sheet is presented again: a duplicate of
    // page 1, not a new page (spec 4.1: do not process twice).
    const PageConsideration consideration = tracker.consider(renoised(first, 3));
    EXPECT_TRUE(consideration.verdict == PageVerdict::Duplicate);
    EXPECT_EQ(consideration.pageId, 1);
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
    PageTracker tracker(config);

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
    PageTracker tracker(config);

    // Push three pages through processing; only the last two are kept.
    for (const std::uint64_t seed : {11u, 37u, 59u}) {
        EXPECT_TRUE(tracker.consider(sheetWithMarks(seed)).verdict == PageVerdict::NewPage);
        tracker.markCurrentProcessed();
    }

    // The oldest processed page is no longer remembered as a duplicate...
    EXPECT_TRUE(tracker.consider(sheetWithMarks(11)).verdict == PageVerdict::NewPage);
    // ...while the recent ones are.
    const PageConsideration recent = tracker.consider(sheetWithMarks(59u));
    EXPECT_TRUE(recent.verdict == PageVerdict::Duplicate);
}

EXAM_TEST_CASE(invalidConfigurationIsRejected)
{
    PageTracker::Config zeroWidth;
    zeroWidth.thumbnailWidth = 0;
    EXPECT_TRUE(throwsInvalidArgument(zeroWidth));

    PageTracker::Config invertedThresholds;
    invertedThresholds.changedPageMinMismatch = 0.05;
    invertedThresholds.samePageMaxMismatch = 0.5;
    EXPECT_TRUE(throwsInvalidArgument(invertedThresholds));
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
