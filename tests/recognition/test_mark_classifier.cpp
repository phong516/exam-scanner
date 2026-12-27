// Unit tests for the geometry-based bubble classifier (spec 5, 5.5).
//
// Every marking style of the synthetic renderer is rendered onto a sheet
// and must be classified into exactly the MarkState the style documents.
// The classifier never sees a camera: the rendered page already is the
// deskewed canonical page. Ambiguous styles must land on Uncertain — a
// wrong confident classification is a test failure, an Uncertain is not
// (spec 4: never silently accept uncertain recognition).

#include <exam_scanner/recognition/geometry_bubble_recognizer.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using exam_scanner::core::MarkState;
using exam_scanner::recognition::GeometryBubbleRecognizer;
using exam_scanner::recognition::RecognizeErrorCode;
using exam_scanner::recognition::RecognizeResult;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::MarkStyle;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::addSensorNoise;
using exam_scanner::test::allMarkStyles;
using exam_scanner::test::expectedMarkState;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::markStyleName;
using exam_scanner::test::renderSheet;

namespace {

constexpr int kQuestions = 10;
constexpr int kOptions = 4;

MarkGrid uniformGrid(MarkStyle style)
{
    return MarkGrid(kQuestions, std::vector<MarkStyle>(kOptions, style));
}

RecognizeResult classifyRenderedSheet(MarkStyle style, double noiseSigma = 0.0)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    cv::Mat page = renderSheet(layout, uniformGrid(style));
    if (noiseSigma > 0.0) {
        addSensorNoise(page, noiseSigma, 9);
    }
    const GeometryBubbleRecognizer recognizer;
    return recognizer.recognize(page, layout);
}

/// Returns the number of misclassified options; prints each mismatch.
std::size_t countMismatches(const RecognizeResult& result, MarkStyle style,
                            const std::string& context)
{
    std::size_t mismatches = 0;
    for (const auto& question : result.questions) {
        for (std::size_t option = 0; option < question.optionStates.size(); ++option) {
            if (question.optionStates[option] != expectedMarkState(style)) {
                ++mismatches;
                std::cout << "  MISMATCH [" << context << "] " << markStyleName(style)
                          << " question " << question.questionNumber << " option " << option
                          << ": expected "
                          << static_cast<int>(expectedMarkState(style)) << ", got "
                          << static_cast<int>(question.optionStates[option]) << std::endl;
            }
        }
    }
    return mismatches;
}

} // namespace

// ---------------------------------------------------------------------------
// Style matrix
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(everyMarkStyleIsClassifiedAsDocumented)
{
    std::size_t totalMismatches = 0;
    for (const MarkStyle style : allMarkStyles()) {
        const RecognizeResult result = classifyRenderedSheet(style);
        EXPECT_TRUE(result.ok());
        totalMismatches += countMismatches(result, style, "clean");
    }
    EXPECT_EQ(totalMismatches, std::size_t(0));
}

EXAM_TEST_CASE(confidentStylesSurviveSensorNoise)
{
    // Styles with a confident expected state must still be classified
    // correctly at the camera's default noise level (sigma 4).
    const std::vector<MarkStyle> confidentStyles = {
        MarkStyle::Blank,
        MarkStyle::FilledPencil,
        MarkStyle::FilledMarker,
        MarkStyle::HatchFill,
        MarkStyle::OverFilled,
        MarkStyle::FilledPlusRing,
        MarkStyle::CircledNormal,
        MarkStyle::CircledLarge,
        MarkStyle::Crossed,
        MarkStyle::CrossedOverCircled,
        MarkStyle::CrossedOverFilled,
    };

    std::size_t totalMismatches = 0;
    for (const MarkStyle style : confidentStyles) {
        const RecognizeResult result = classifyRenderedSheet(style, 4.0);
        EXPECT_TRUE(result.ok());
        totalMismatches += countMismatches(result, style, "noise4");
    }
    EXPECT_EQ(totalMismatches, std::size_t(0));
}

EXAM_TEST_CASE(confidentStylesSurviveReducedResolution)
{
    SyntheticSheetGeometry small;
    small.pageWidth = 744;
    small.pageHeight = 1052;
    small.bubbleRadiusPixels = 9;

    const auto layout = makeSyntheticLayout(small, kQuestions, kOptions);
    const GeometryBubbleRecognizer recognizer;

    const std::vector<MarkStyle> confidentStyles = {
        MarkStyle::Blank,
        MarkStyle::FilledPencil,
        MarkStyle::FilledMarker,
        MarkStyle::CircledNormal,
        MarkStyle::Crossed,
        MarkStyle::CrossedOverFilled,
    };

    std::size_t totalMismatches = 0;
    for (const MarkStyle style : confidentStyles) {
        const cv::Mat page = renderSheet(layout, uniformGrid(style));
        const RecognizeResult result = recognizer.recognize(page, layout);
        EXPECT_TRUE(result.ok());
        totalMismatches += countMismatches(result, style, "small");
    }
    EXPECT_EQ(totalMismatches, std::size_t(0));
}

EXAM_TEST_CASE(mixedSheetRecognizesEachOptionIndependently)
{
    // Different styles on neighbouring options must not influence each
    // other: every option is classified by its own region only.
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    MarkGrid marks = uniformGrid(MarkStyle::Blank);
    for (int question = 0; question < kQuestions; ++question) {
        marks[question][0] = MarkStyle::FilledMarker;
        marks[question][1] = MarkStyle::CircledNormal;
        marks[question][2] = MarkStyle::Crossed;
    }

    const cv::Mat page = renderSheet(layout, marks);
    const GeometryBubbleRecognizer recognizer;
    const RecognizeResult result = recognizer.recognize(page, layout);

    EXPECT_TRUE(result.ok());
    EXPECT_EQ(result.questions.size(), std::size_t(kQuestions));
    for (const auto& question : result.questions) {
        EXPECT_EQ(question.optionStates.size(), std::size_t(kOptions));
        for (std::size_t option = 0; option < question.optionStates.size(); ++option) {
            const MarkState expected = option == 0 ? MarkState::Filled
                : option == 1                          ? MarkState::Circled
                : option == 2                          ? MarkState::Crossed
                                                      : MarkState::Empty;
            EXPECT_TRUE(question.optionStates[option] == expected);
        }
    }
}

// ---------------------------------------------------------------------------
// Error cases
// ---------------------------------------------------------------------------

EXAM_TEST_CASE(emptyImageIsRejected)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 2, kOptions);
    const GeometryBubbleRecognizer recognizer;
    const RecognizeResult result = recognizer.recognize(cv::Mat(), layout);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == RecognizeErrorCode::InvalidImage);
    EXPECT_TRUE(result.questions.empty());
}

EXAM_TEST_CASE(invalidLayoutIsRejected)
{
    auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 2, kOptions);
    layout.questions[0].options[1].center =
        layout.questions[0].options[0].center; // overlapping bubbles

    const GeometryBubbleRecognizer recognizer;
    const RecognizeResult result = recognizer.recognize(cv::Mat(100, 100, CV_8UC1), layout);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == RecognizeErrorCode::InvalidLayout);
    EXPECT_TRUE(!result.error.layoutError.ok());
}

EXAM_TEST_CASE(tooSmallImageIsRejected)
{
    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, 2, kOptions);
    // A thumbnail: every bubble ROI falls below the minimum size.
    const cv::Mat tiny(64, 45, CV_8UC1, cv::Scalar(245));

    const GeometryBubbleRecognizer recognizer;
    const RecognizeResult result = recognizer.recognize(tiny, layout);

    EXPECT_TRUE(!result.ok());
    EXPECT_TRUE(result.error.code == RecognizeErrorCode::RegionTooSmall);
}

EXAM_TEST_CASE(invalidClassifierConfigurationsAreRejected)
{
    // Configurations that would overflow, loop forever, or sample nothing
    // must be rejected by the constructor (review finding: unbounded
    // canonicalSize and crossSampleStep used to be accepted).
    const std::vector<exam_scanner::recognition::BubbleClassifierConfig> invalid = [] {
        using Config = exam_scanner::recognition::BubbleClassifierConfig;
        std::vector<Config> configs;
        Config hugeRoi;
        hugeRoi.canonicalSize = 5000; // histogram accumulation overflow territory
        configs.push_back(hugeRoi);
        Config tinyStep;
        tinyStep.crossSampleStep = 1e-12; // step count far beyond int range
        configs.push_back(tinyStep);
        Config infiniteStep;
        infiniteStep.crossSampleStep = std::numeric_limits<double>::infinity();
        configs.push_back(infiniteStep);
        Config emptyGap;
        emptyGap.gapBandOuter = emptyGap.gapBandInner; // empty sampling band
        configs.push_back(emptyGap);
        Config unsampleableGap;
        unsampleableGap.canonicalSize = 8;
        unsampleableGap.gapBandInner = 1.17; // narrower than one pixel spacing
        unsampleableGap.gapBandOuter = 1.18;
        configs.push_back(unsampleableGap);
        Config negativeGapDelta;
        negativeGapDelta.gapInkDelta = -1; // gap limit above paper level
        configs.push_back(negativeGapDelta);
        Config hugeGapDelta;
        hugeGapDelta.gapInkDelta = 1000000; // overflow territory
        configs.push_back(hugeGapDelta);
        Config nanGapThreshold;
        nanGapThreshold.emptyMaxGapInk = std::numeric_limits<double>::quiet_NaN();
        configs.push_back(nanGapThreshold);
        Config annulusOutsideRoi;
        annulusOutsideRoi.outerAnnulusOuter = 5.0; // beyond the ROI scale
        configs.push_back(annulusOutsideRoi);
        return configs;
    }();

    for (const auto& config : invalid) {
        bool threw = false;
        try {
            const GeometryBubbleRecognizer recognizer(config);
            (void)recognizer;
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        EXPECT_TRUE(threw);
    }
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
