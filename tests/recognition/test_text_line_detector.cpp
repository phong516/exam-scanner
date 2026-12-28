// Tests for the PP-OCR DB text-line detector (M8 E1).
//
// Model-dependent: CTest passes the model directory (det.onnx lives next to
// the VietOCR trio) as argv[1] and the exam fixture directory as argv[2].
// The fixture is a 2x-scale render of the real Grade-10 Chemistry exam
// (samples/de-thi-hoa-10-hk1-2022-2023.md); the E1 gate checks that the
// detected boxes cover every printed line on the page.

#include <exam_scanner/recognition/text_line_detector.hpp>

#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using exam_scanner::recognition::DetectedTextLine;
using exam_scanner::recognition::TextLineDetectionResult;
using exam_scanner::recognition::TextLineDetector;
using exam_scanner::recognition::TextLineError;
using exam_scanner::recognition::TextLineErrorCode;

namespace {

std::string gModelDirectory;
std::string gFixtureDirectory;
std::unique_ptr<TextLineDetector> gDetector;
TextLineError gDetectorError;

const TextLineDetector* validDetector()
{
    if (gDetector == nullptr) {
        std::fprintf(stderr, "failed to open the text-line detector in '%s': %s (code %d)\n",
                     gModelDirectory.c_str(), gDetectorError.message.c_str(),
                     static_cast<int>(gDetectorError.code));
    }
    EXPECT_TRUE(gDetector != nullptr);
    return gDetector.get();
}

cv::Mat loadFixturePage()
{
    const std::string path = gFixtureDirectory + "/sample-exam-page.png";
    const cv::Mat page = cv::imread(path, cv::IMREAD_COLOR);
    if (page.empty()) {
        std::fprintf(stderr, "cannot read fixture '%s'\n", path.c_str());
    }
    EXPECT_TRUE(!page.empty());
    return page;
}

void printLines(const std::vector<DetectedTextLine>& lines)
{
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const DetectedTextLine& line = lines[i];
        std::printf("  [%3zu] x=%4d y=%4d w=%4d h=%3d confidence=%.4f\n", i, line.box.x,
                    line.box.y, line.box.width, line.box.height, line.confidence);
    }
}

} // namespace

EXAM_TEST_CASE(missingModelDirectoryIsAnOpenError)
{
    TextLineError error;
    const std::unique_ptr<TextLineDetector> detector =
        TextLineDetector::open("exam-scanner-nonexistent-model-directory", error);

    EXPECT_TRUE(detector == nullptr);
    EXPECT_TRUE(error.code == TextLineErrorCode::ModelDirectoryNotFound);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(dummyDetModelFileIsAModelLoadError)
{
    // The directory exists and contains det.onnx, but the file is not a
    // valid ONNX model: loading fails.
    const std::filesystem::path tempDir =
        std::filesystem::path(gFixtureDirectory) / "tmp-dummy-det-model";
    std::error_code filesystemError;
    std::filesystem::create_directories(tempDir, filesystemError);
    EXPECT_TRUE(!filesystemError);
    {
        std::ofstream dummy(tempDir / "det.onnx", std::ios::binary);
        dummy << "dummy";
    }

    TextLineError error;
    const std::unique_ptr<TextLineDetector> detector =
        TextLineDetector::open(tempDir.string(), error);
    EXPECT_TRUE(detector == nullptr);
    EXPECT_TRUE(error.code == TextLineErrorCode::ModelLoadFailed);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());

    std::filesystem::remove_all(tempDir, filesystemError);
}

EXAM_TEST_CASE(missingDetModelIsAModelLoadError)
{
    // An existing directory without det.onnx cannot load the detector.
    const std::filesystem::path tempDir =
        std::filesystem::path(gFixtureDirectory) / "tmp-empty-det-directory";
    std::error_code filesystemError;
    std::filesystem::create_directories(tempDir, filesystemError);
    EXPECT_TRUE(!filesystemError);

    TextLineError error;
    const std::unique_ptr<TextLineDetector> detector =
        TextLineDetector::open(tempDir.string(), error);
    EXPECT_TRUE(detector == nullptr);
    EXPECT_TRUE(error.code == TextLineErrorCode::ModelLoadFailed);
    EXPECT_TRUE(!error.message.empty());

    std::filesystem::remove_all(tempDir, filesystemError);
}

EXAM_TEST_CASE(badInputImageIsRejected)
{
    const TextLineDetector* detector = validDetector();
    if (detector == nullptr) {
        return;
    }

    const TextLineDetectionResult empty = detector->detect(cv::Mat());
    EXPECT_TRUE(!empty.ok());
    EXPECT_TRUE(empty.error.code == TextLineErrorCode::BadInputImage);
    EXPECT_TRUE(!empty.error.message.empty());

    const cv::Mat wrongDepth(64, 64, CV_32FC1);
    const TextLineDetectionResult wrongDepthResult = detector->detect(wrongDepth);
    EXPECT_TRUE(!wrongDepthResult.ok());
    EXPECT_TRUE(wrongDepthResult.error.code == TextLineErrorCode::BadInputImage);

    const cv::Mat wrongChannels(64, 64, CV_8UC2, cv::Scalar::all(0));
    const TextLineDetectionResult wrongChannelsResult = detector->detect(wrongChannels);
    EXPECT_TRUE(!wrongChannelsResult.ok());
    EXPECT_TRUE(wrongChannelsResult.error.code == TextLineErrorCode::BadInputImage);
}

EXAM_TEST_CASE(blankPageHasNoLines)
{
    const TextLineDetector* detector = validDetector();
    if (detector == nullptr) {
        return;
    }

    // A uniform white page has no ink: ok() with zero lines.
    const cv::Mat blank(600, 400, CV_8UC3, cv::Scalar(255, 255, 255));
    const TextLineDetectionResult result = detector->detect(blank);

    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.lines.empty());
}

EXAM_TEST_CASE(detectsEveryPrintedLineOnExamFixture)
{
    const TextLineDetector* detector = validDetector();
    if (detector == nullptr) {
        return;
    }
    const cv::Mat page = loadFixturePage();
    if (page.empty()) {
        return;
    }

    const TextLineDetectionResult result = detector->detect(page);
    std::printf("detected %zu text lines on %dx%d page\n", result.lines.size(), page.cols,
                page.rows);
    printLines(result.lines);
    EXPECT_TRUE(result.ok());
    if (!result.ok()) {
        std::fprintf(stderr, "detection failed (code %d): %s\n",
                     static_cast<int>(result.error.code), result.error.message.c_str());
        return;
    }

    // (a) Enough lines for the header block and the 8 printed questions.
    EXPECT_TRUE(result.lines.size() >= 40);

    // (b) Every box is inside the page and non-degenerate.
    bool allBoxesValid = true;
    for (const DetectedTextLine& line : result.lines) {
        const cv::Rect& box = line.box;
        const bool inside = box.x >= 0 && box.y >= 0 && box.x + box.width <= page.cols
                            && box.y + box.height <= page.rows;
        const bool nonDegenerate = box.width >= 20 && box.height >= 8;
        if (!inside || !nonDegenerate) {
            allBoxesValid = false;
            std::fprintf(stderr,
                         "invalid box x=%d y=%d w=%d h=%d (inside=%d nonDegenerate=%d)\n",
                         box.x, box.y, box.width, box.height, inside ? 1 : 0,
                         nonDegenerate ? 1 : 0);
        }
    }
    EXPECT_TRUE(allBoxesValid);

    // (c) Row coverage: at least 95% of the rows containing printed ink
    // (grayscale < 160) must fall inside some detected box's row range.
    //
    // The fixture's header table, code box and bottom page rule are printed
    // straight ruled lines, not text; a text-line detector is not expected
    // to box them (and boxing them would only hurt OCR). They are removed
    // from the ink mask as long horizontal/vertical runs so the coverage
    // measurement is over printed text ink.
    cv::Mat gray;
    cv::cvtColor(page, gray, cv::COLOR_BGR2GRAY);
    cv::Mat ink;
    cv::threshold(gray, ink, 159, 255, cv::THRESH_BINARY_INV); // gray < 160
    std::vector<char> allDarkRows(static_cast<std::size_t>(page.rows), 0);
    for (int y = 0; y < ink.rows; ++y) {
        const unsigned char* row = ink.ptr<unsigned char>(y);
        for (int x = 0; x < ink.cols; ++x) {
            if (row[x] != 0) {
                allDarkRows[static_cast<std::size_t>(y)] = 1;
                break;
            }
        }
    }
    cv::Mat horizontalRules;
    const int horizontalRuleLength = std::max(1, gray.cols / 8);
    cv::morphologyEx(
        ink, horizontalRules, cv::MORPH_OPEN,
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(horizontalRuleLength, 1)));
    cv::Mat verticalRules;
    const int verticalRuleLength = std::max(1, gray.rows / 50);
    cv::morphologyEx(ink, verticalRules, cv::MORPH_OPEN,
                     cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, verticalRuleLength)));
    cv::Mat rules;
    cv::bitwise_or(horizontalRules, verticalRules, rules);
    cv::Mat textInk;
    cv::subtract(ink, rules, textInk);

    std::vector<char> darkRows(static_cast<std::size_t>(page.rows), 0);
    for (int y = 0; y < textInk.rows; ++y) {
        const unsigned char* row = textInk.ptr<unsigned char>(y);
        for (int x = 0; x < textInk.cols; ++x) {
            if (row[x] != 0) {
                darkRows[static_cast<std::size_t>(y)] = 1;
                break;
            }
        }
    }
    std::vector<char> coveredRows(static_cast<std::size_t>(page.rows), 0);
    std::vector<int> uncoveredRows;

    for (const DetectedTextLine& line : result.lines) {
        const int yStart = std::max(0, line.box.y);
        const int yEnd = std::min(page.rows, line.box.y + line.box.height);
        for (int y = yStart; y < yEnd; ++y) {
            coveredRows[static_cast<std::size_t>(y)] = 1;
        }
    }

    // Pixel-level coverage: a box that covers a row but only part of its
    // width (a horizontally truncated or half-line box) still fails here.
    cv::Mat boxMask = cv::Mat::zeros(page.size(), CV_8UC1);
    for (const DetectedTextLine& line : result.lines) {
        cv::rectangle(boxMask, line.box, cv::Scalar(255), cv::FILLED);
    }
    cv::Mat coveredInk;
    cv::bitwise_and(textInk, boxMask, coveredInk);
    const std::size_t inkPixels = static_cast<std::size_t>(cv::countNonZero(textInk));
    const std::size_t coveredInkPixels =
        static_cast<std::size_t>(cv::countNonZero(coveredInk));
    const double pixelCoverage =
        inkPixels > 0
            ? static_cast<double>(coveredInkPixels) / static_cast<double>(inkPixels)
            : 0.0;
    std::printf("text-ink pixel coverage: %.2f%% (%zu of %zu ink pixels)\n",
                pixelCoverage * 100.0, coveredInkPixels, inkPixels);

    std::size_t darkRowCount = 0;
    std::size_t coveredDarkRowCount = 0;
    std::size_t allDarkRowCount = 0;
    for (int y = 0; y < page.rows; ++y) {
        if (allDarkRows[static_cast<std::size_t>(y)] != 0) {
            ++allDarkRowCount;
        }
        if (darkRows[static_cast<std::size_t>(y)] == 0) {
            continue;
        }
        ++darkRowCount;
        if (coveredRows[static_cast<std::size_t>(y)] != 0) {
            ++coveredDarkRowCount;
        } else {
            uncoveredRows.push_back(y);
        }
    }
    const double coverage =
        darkRowCount > 0
            ? static_cast<double>(coveredDarkRowCount) / static_cast<double>(darkRowCount)
            : 0.0;
    std::printf("text-ink row coverage: %.2f%% (%zu of %zu ink rows; %zu dark rows before "
                "removing ruled borders)\n",
                coverage * 100.0, coveredDarkRowCount, darkRowCount, allDarkRowCount);
    EXPECT_TRUE(darkRowCount > 0);
    EXPECT_TRUE(coverage >= 0.95);
    if (coverage < 0.95) {
        std::fprintf(stderr, "uncovered ink rows:");
        const std::size_t limit = std::min<std::size_t>(uncoveredRows.size(), 200);
        for (std::size_t i = 0; i < limit; ++i) {
            std::fprintf(stderr, " %d", uncoveredRows[i]);
        }
        std::fprintf(stderr, "\n");
    }
    EXPECT_TRUE(pixelCoverage >= 0.90);
}

/// Intersection-over-union of two axis-aligned rectangles.
double rectIou(const cv::Rect& a, const cv::Rect& b)
{
    const cv::Rect intersection = a & b;
    const double intersectionArea = static_cast<double>(intersection.area());
    const double unionArea =
        static_cast<double>(a.area()) + static_cast<double>(b.area()) - intersectionArea;
    return unionArea > 0.0 ? intersectionArea / unionArea : 0.0;
}

EXAM_TEST_CASE(grayscaleDetectionMatchesColor)
{
    // The session pipeline may deliver grayscale pages to recognition; the
    // detector must behave the same way on them. Parity is a tolerance, not
    // equality: gray pixels are replicated to RGB, which changes the model
    // input slightly.
    const TextLineDetector* detector = validDetector();
    if (detector == nullptr) {
        return;
    }
    const cv::Mat page = loadFixturePage();
    if (page.empty()) {
        return;
    }

    const TextLineDetectionResult colorResult = detector->detect(page);
    cv::Mat gray;
    cv::cvtColor(page, gray, cv::COLOR_BGR2GRAY);
    const TextLineDetectionResult grayResult = detector->detect(gray);
    std::printf("color detection: %zu lines; grayscale detection: %zu lines\n",
                colorResult.lines.size(), grayResult.lines.size());

    EXPECT_TRUE(colorResult.ok());
    EXPECT_TRUE(grayResult.ok());
    EXPECT_TRUE(colorResult.lines.size() >= 40);
    EXPECT_TRUE(grayResult.lines.size() >= 40);
    // Line counts agree within a small tolerance.
    const std::size_t colorCount = colorResult.lines.size();
    const std::size_t grayCount = grayResult.lines.size();
    EXPECT_TRUE(colorCount + 2 >= grayCount && grayCount + 2 >= colorCount);
    // Every grayscale box matches some color box's position closely.
    std::size_t matched = 0;
    for (const DetectedTextLine& grayLine : grayResult.lines) {
        for (const DetectedTextLine& colorLine : colorResult.lines) {
            if (rectIou(grayLine.box, colorLine.box) > 0.5) {
                ++matched;
                break;
            }
        }
    }
    const double matchRatio = grayCount > 0
        ? static_cast<double>(matched) / static_cast<double>(grayCount)
        : 0.0;
    std::printf("grayscale boxes matching a color box (IoU > 0.5): %zu of %zu (%.2f%%)\n",
                matched, grayCount, matchRatio * 100.0);
    EXPECT_TRUE(matchRatio >= 0.95);
}

int main(int argc, char** argv)
{
    if (argc < 3 || argv[1] == nullptr || argv[2] == nullptr || argv[1][0] == '\0'
        || argv[2][0] == '\0') {
        std::fprintf(stderr,
                     "usage: test_recognition_detector <vietocr-model-directory> "
                     "<exam-fixture-directory>\n");
        return EXIT_FAILURE;
    }
    gModelDirectory = argv[1];
    gFixtureDirectory = argv[2];
    gDetector = TextLineDetector::open(gModelDirectory, gDetectorError);
    return ::exam_scanner::test::runAllTests();
}
