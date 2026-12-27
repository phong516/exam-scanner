// Unit and integration tests for SheetPreprocessor (spec 4.1: paper
// boundary detection and perspective correction) and orderQuadCorners.
//
// Every positive case follows the same scheme: render a synthetic page,
// place it in a larger canvas under perspective distortion (a simulated
// camera frame), preprocess it, and check the recovered page.

#include <exam_scanner/imaging/sheet_preprocessor.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using exam_scanner::imaging::PreprocessErrorCode;
using exam_scanner::imaging::PreprocessResult;
using exam_scanner::imaging::SheetPreprocessor;
using exam_scanner::imaging::orderQuadCorners;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::PerspectiveDistortion;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::assignMarkStyles;
using exam_scanner::test::distortSheet;
using exam_scanner::test::makeCameraDistortion;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

struct Frame {
    cv::Mat page;
    cv::Mat cameraFrame;
};

Frame makeFrame(int questionCount, double rotationDegrees, double perspectiveStrength,
                std::uint64_t seed)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, questionCount, 4);
    const MarkGrid marks = assignMarkStyles(questionCount, 4, 11);
    const cv::Mat page = renderSheet(layout, marks);
    const PerspectiveDistortion distortion =
        makeCameraDistortion(rotationDegrees, perspectiveStrength);
    return Frame{page, distortSheet(page, distortion, seed)};
}

double meanAbsoluteDifference(const cv::Mat& a, const cv::Mat& b)
{
    cv::Mat diff;
    cv::absdiff(a, b, diff);
    return cv::mean(diff)[0];
}

} // namespace

// ---------------------------------------------------------------------------
// Successful recovery
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(distortedPageIsRecovered)
{
    const Frame frame = makeFrame(10, 4.0, 0.08, 5);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame.cameraFrame);

    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.error.message.empty());
    EXPECT_EQ(result.deskewed.cols, 1240);
    EXPECT_EQ(result.deskewed.rows, 1754);
    EXPECT_EQ(result.deskewed.type(), CV_8UC1);

    // The recovered page matches the original render closely: warping and
    // sensor noise introduce interpolation error, but nothing structural.
    EXPECT_TRUE(meanAbsoluteDifference(result.deskewed, frame.page) < 15.0);
}

EXAM_TEST_CASE(strongRotationAndPerspectiveAreRecovered)
{
    const Frame frame = makeFrame(10, 10.0, 0.02, 6);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame.cameraFrame);

    if (!result.ok()) {
        std::cout << "  strongRotation error: code=" << static_cast<int>(result.error.code)
                  << " (" << result.error.message << ")" << std::endl;
    }
    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(meanAbsoluteDifference(result.deskewed, frame.page) < 20.0);
}

EXAM_TEST_CASE(colorFramesAreAccepted)
{
    const Frame frame = makeFrame(5, 5.0, 0.05, 7);

    cv::Mat color;
    cv::cvtColor(frame.cameraFrame, color, cv::COLOR_GRAY2BGR);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(color);

    EXPECT_TRUE(result.ok());
    EXPECT_EQ(result.deskewed.type(), CV_8UC1);
}

EXAM_TEST_CASE(customOutputSizeIsHonoured)
{
    const Frame frame = makeFrame(5, 3.0, 0.05, 8);

    SheetPreprocessor::Config config;
    config.pageWidth = 744;
    config.pageHeight = 1052;
    const SheetPreprocessor preprocessor(config);

    const PreprocessResult result = preprocessor.process(frame.cameraFrame);

    EXPECT_TRUE(result.ok());
    EXPECT_EQ(result.deskewed.cols, 744);
    EXPECT_EQ(result.deskewed.rows, 1052);
}

// ---------------------------------------------------------------------------
// Failure cases
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(uniformFrameHasNoPaper)
{
    const cv::Mat frame(500, 400, CV_8UC1, cv::Scalar(128));

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::NoPaperFound);
    EXPECT_TRUE(!result.error.message.empty());
    EXPECT_TRUE(result.deskewed.empty());
}

EXAM_TEST_CASE(brightFrameWithoutBoundaryHasNoPaper)
{
    // The whole frame is paper-bright: there is no boundary to detect.
    const cv::Mat frame(500, 400, CV_8UC1, cv::Scalar(245));

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::NoPaperFound);
}

EXAM_TEST_CASE(lowContrastFrameIsRejected)
{
    // A bright rectangle that is barely brighter than its background.
    cv::Mat frame(400, 500, CV_8UC1, cv::Scalar(70));
    cv::rectangle(frame, cv::Rect(60, 60, 380, 280), cv::Scalar(90), -1);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::LowContrast);
}

EXAM_TEST_CASE(paperTouchingTheFrameBorderIsRejected)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 5, 4);
    const MarkGrid marks = assignMarkStyles(5, 4, 11);
    const cv::Mat page = renderSheet(layout, marks);

    // The page spans the full canvas height: top and bottom edges touch.
    PerspectiveDistortion distortion;
    distortion.canvasWidth = 1000;
    distortion.canvasHeight = 1000;
    distortion.backgroundGray = 70;
    distortion.noiseSigma = 0.0;
    distortion.cornersPixels = {{
        cv::Point2f(10.0f, 0.0f),
        cv::Point2f(600.0f, 0.0f),
        cv::Point2f(600.0f, 999.0f),
        cv::Point2f(10.0f, 999.0f),
    }};
    const cv::Mat frame = distortSheet(page, distortion, 3);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::PaperTruncated);
}

EXAM_TEST_CASE(tooSmallPaperIsRejected)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 5, 4);
    const MarkGrid marks = assignMarkStyles(5, 4, 11);
    const cv::Mat page = renderSheet(layout, marks);

    // The page covers well under 10% of the canvas.
    PerspectiveDistortion distortion;
    distortion.canvasWidth = 1500;
    distortion.canvasHeight = 2000;
    distortion.backgroundGray = 70;
    distortion.noiseSigma = 0.0;
    distortion.cornersPixels = {{
        cv::Point2f(100.0f, 100.0f),
        cv::Point2f(350.0f, 100.0f),
        cv::Point2f(350.0f, 450.0f),
        cv::Point2f(100.0f, 450.0f),
    }};
    const cv::Mat frame = distortSheet(page, distortion, 3);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::PaperTooSmall);
}

EXAM_TEST_CASE(sidewaysPageIsRejected)
{
    // A page presented roughly 90 degrees rotated has its edge-length
    // aspect swapped; deskewing it would produce a sideways page and
    // garbage recognition. The preprocessor must reject it (review
    // finding: this used to be reported as success).
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 5, 4);
    const MarkGrid marks = assignMarkStyles(5, 4, 11);
    const cv::Mat page = renderSheet(layout, marks);

    // Canvas wide enough for the page turned sideways (page height 82% of
    // 2000 = 1640 px becomes the horizontal extent).
    const auto distortion = makeCameraDistortion(90.0, 0.0, 1700, 2000);
    const cv::Mat frame = distortSheet(page, distortion, 9);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::PageOrientation);
    EXPECT_TRUE(result.deskewed.empty());
}

EXAM_TEST_CASE(degenerateOutputSizeIsRejected)
{
    const Frame frame = makeFrame(5, 3.0, 0.05, 8);

    SheetPreprocessor::Config config;
    config.pageWidth = 1; // a 1-pixel destination cannot define a warp
    const SheetPreprocessor preprocessor(config);

    const PreprocessResult result = preprocessor.process(frame.cameraFrame);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::InvalidConfig);
}

EXAM_TEST_CASE(emptyAndUnsupportedImagesAreRejected)
{
    const SheetPreprocessor preprocessor;

    PreprocessResult result = preprocessor.process(cv::Mat());
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::EmptyImage);

    cv::Mat floating(100, 100, CV_32FC1, cv::Scalar(0.5f));
    result = preprocessor.process(floating);
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::UnsupportedImage);

    // A 16-bit image is equally unsupported; BGRA, however, is accepted
    // (documented contract: 8-bit grayscale/BGR/BGRA).
    cv::Mat sixteenBit(100, 100, CV_16UC1, cv::Scalar(300));
    result = preprocessor.process(sixteenBit);
    EXPECT_TRUE(result.error.code == PreprocessErrorCode::UnsupportedImage);
}

// ---------------------------------------------------------------------------
// Corner ordering
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(orderQuadCornersOrdersClockwiseFromTopLeft)
{
    // Input in scrambled order: BR, TL, BL, TR.
    const std::array<cv::Point2f, 4> scrambled = {{
        cv::Point2f(90.0f, 90.0f),
        cv::Point2f(10.0f, 10.0f),
        cv::Point2f(10.0f, 90.0f),
        cv::Point2f(90.0f, 10.0f),
    }};

    const std::array<cv::Point2f, 4> ordered = orderQuadCorners(scrambled);

    EXPECT_TRUE(std::fabs(ordered[0].x - 10.0f) < 1e-6 && std::fabs(ordered[0].y - 10.0f) < 1e-6);
    EXPECT_TRUE(std::fabs(ordered[1].x - 90.0f) < 1e-6 && std::fabs(ordered[1].y - 10.0f) < 1e-6);
    EXPECT_TRUE(std::fabs(ordered[2].x - 90.0f) < 1e-6 && std::fabs(ordered[2].y - 90.0f) < 1e-6);
    EXPECT_TRUE(std::fabs(ordered[3].x - 10.0f) < 1e-6 && std::fabs(ordered[3].y - 90.0f) < 1e-6);
}

EXAM_TEST_CASE(detectedCornersRoughlyMatchThePlacedPage)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 5, 4);
    const MarkGrid marks = assignMarkStyles(5, 4, 11);
    const cv::Mat page = renderSheet(layout, marks);

    const PerspectiveDistortion distortion = makeCameraDistortion(4.0, 0.08);
    const cv::Mat frame = distortSheet(page, distortion, 5);

    const SheetPreprocessor preprocessor;
    const PreprocessResult result = preprocessor.process(frame);
    EXPECT_TRUE(result.ok());

    for (std::size_t i = 0; i < distortion.cornersPixels.size(); ++i) {
        const double dx = result.corners[i].x - distortion.cornersPixels[i].x;
        const double dy = result.corners[i].y - distortion.cornersPixels[i].y;
        // Corner extraction works on the thresholded mask, which is a few
        // pixels inside the printed border; allow a generous tolerance.
        EXPECT_TRUE(dx * dx + dy * dy < 30.0 * 30.0);
    }
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
