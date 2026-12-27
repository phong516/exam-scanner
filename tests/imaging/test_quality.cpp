// Unit tests for the image-quality measurements used by calibration
// (spec 11): sharpness, brightness and contrast.

#include <exam_scanner/imaging/image_quality.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <cmath>

using exam_scanner::imaging::ImageQuality;
using exam_scanner::imaging::QualityReport;
using exam_scanner::imaging::QualityThresholds;
using exam_scanner::imaging::assessImageQuality;
using exam_scanner::imaging::measureImageQuality;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::assignMarkStyles;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

cv::Mat renderCleanSheet()
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 10, 4);
    const MarkGrid marks = assignMarkStyles(10, 4, 11);
    return renderSheet(layout, marks);
}

} // namespace

EXAM_TEST_CASE(sharpImageScoresHigherThanBlurredImage)
{
    const cv::Mat sharp = renderCleanSheet();

    cv::Mat blurred;
    cv::GaussianBlur(sharp, blurred, cv::Size(15, 15), 0.0);

    const ImageQuality sharpQuality = measureImageQuality(sharp);
    const ImageQuality blurredQuality = measureImageQuality(blurred);

    EXPECT_TRUE(sharpQuality.sharpness > 4.0 * blurredQuality.sharpness);

    // A threshold between the two measurements separates them, whatever
    // the absolute values are.
    QualityThresholds thresholds;
    thresholds.minSharpness =
        0.5 * (sharpQuality.sharpness + blurredQuality.sharpness);
    const QualityReport sharpReport = assessImageQuality(sharp, thresholds);
    const QualityReport blurredReport = assessImageQuality(blurred, thresholds);
    EXPECT_TRUE(sharpReport.sharpnessOk);
    EXPECT_TRUE(!blurredReport.sharpnessOk);
    EXPECT_TRUE(sharpReport.ok());
    EXPECT_TRUE(!blurredReport.ok());
}

EXAM_TEST_CASE(darkImageFailsTheBrightnessCheck)
{
    const cv::Mat sheet = renderCleanSheet();

    cv::Mat dark;
    sheet.convertTo(dark, -1, 0.2, 0.0); // scale towards black

    const ImageQuality quality = measureImageQuality(dark);
    EXPECT_TRUE(quality.meanBrightness < 60.0);

    const QualityReport report = assessImageQuality(dark);
    EXPECT_TRUE(!report.brightnessOk);
    EXPECT_TRUE(!report.ok());
}

EXAM_TEST_CASE(compressedImageFailsTheContrastCheck)
{
    const cv::Mat sheet = renderCleanSheet();

    // Squeeze the gray range around the middle: detail survives, contrast
    // collapses.
    cv::Mat flat;
    sheet.convertTo(flat, -1, 0.1, 127.5);

    const ImageQuality quality = measureImageQuality(flat);
    EXPECT_TRUE(quality.contrast < 40.0);

    const QualityReport report = assessImageQuality(flat);
    EXPECT_TRUE(!report.contrastOk);
    EXPECT_TRUE(!report.ok());
}

EXAM_TEST_CASE(cleanRenderPassesDefaultCalibration)
{
    const QualityReport report = assessImageQuality(renderCleanSheet());
    EXPECT_TRUE(report.ok());
}

EXAM_TEST_CASE(colorImagesAreMeasuredLikeGrayscale)
{
    const cv::Mat sheet = renderCleanSheet();

    cv::Mat color;
    cv::cvtColor(sheet, color, cv::COLOR_GRAY2BGR);

    const ImageQuality grayQuality = measureImageQuality(sheet);
    const ImageQuality colorQuality = measureImageQuality(color);
    EXPECT_TRUE(std::fabs(grayQuality.meanBrightness - colorQuality.meanBrightness) < 2.0);
    EXPECT_TRUE(std::fabs(grayQuality.contrast - colorQuality.contrast) < 2.0);
}

EXAM_TEST_CASE(emptyImageFailsEveryThreshold)
{
    const ImageQuality quality = measureImageQuality(cv::Mat());
    EXPECT_EQ(quality.sharpness, 0.0);
    EXPECT_EQ(quality.meanBrightness, 0.0);
    EXPECT_EQ(quality.contrast, 0.0);

    const QualityReport report = assessImageQuality(cv::Mat());
    EXPECT_TRUE(!report.ok());
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
