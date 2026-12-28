// Tests for the VietOCR text-line recognizer (M6).
//
// Model-dependent: CTest passes the VietOCR model directory as argv[1] and
// the checked-in OCR fixture directory as argv[2]. The fixtures are 900x80
// black-on-white line images printed as a name and a class for each script.
// Each test prints the measured text and confidence so the run log records
// what the model actually read, then pins the exact expected string.

#include <exam_scanner/recognition/vietocr_text_recognizer.hpp>

#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

using exam_scanner::recognition::OcrError;
using exam_scanner::recognition::OcrErrorCode;
using exam_scanner::recognition::OcrTextResult;
using exam_scanner::recognition::VietOcrTextRecognizer;

namespace {

std::string gModelDirectory;
std::string gFixtureDirectory;
std::unique_ptr<VietOcrTextRecognizer> gRecognizer;
OcrError gRecognizerError;

const VietOcrTextRecognizer* validRecognizer()
{
    if (gRecognizer == nullptr) {
        std::fprintf(stderr, "failed to open the OCR models in '%s': %s (code %d)\n",
                     gModelDirectory.c_str(), gRecognizerError.message.c_str(),
                     static_cast<int>(gRecognizerError.code));
    }
    EXPECT_TRUE(gRecognizer != nullptr);
    return gRecognizer.get();
}

void recognizeFixture(const char* fileName, const char* expectedText)
{
    const std::string path = gFixtureDirectory + "/" + fileName;
    const cv::Mat image = cv::imread(path, cv::IMREAD_GRAYSCALE);
    EXPECT_TRUE(!image.empty());
    if (image.empty()) {
        std::fprintf(stderr, "cannot read fixture '%s'\n", path.c_str());
        return;
    }

    const VietOcrTextRecognizer* recognizer = validRecognizer();
    if (recognizer == nullptr) {
        return;
    }

    const OcrTextResult result = recognizer->recognize(image);
    std::printf("%s: text=\"%s\" confidence=%.4f ok=%d\n", fileName, result.text.c_str(),
                result.confidence, result.ok() ? 1 : 0);
    if (!result.ok()) {
        std::fprintf(stderr, "%s: recognition failed (code %d): %s\n", fileName,
                     static_cast<int>(result.error.code), result.error.message.c_str());
    }

    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(!result.text.empty());
    EXPECT_EQ(result.text, expectedText);
    EXPECT_TRUE(result.confidence > 0.0);
}

} // namespace

EXAM_TEST_CASE(missingModelDirectoryIsAnOpenError)
{
    OcrError error;
    const std::unique_ptr<VietOcrTextRecognizer> recognizer =
        VietOcrTextRecognizer::open("exam-scanner-nonexistent-model-directory", error);

    EXPECT_TRUE(recognizer == nullptr);
    EXPECT_TRUE(error.code == OcrErrorCode::ModelDirectoryNotFound);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(badInputImageIsRejected)
{
    const VietOcrTextRecognizer* recognizer = validRecognizer();
    if (recognizer == nullptr) {
        return;
    }
    EXPECT_TRUE(recognizer->vocabularySize() > 0);

    const OcrTextResult empty = recognizer->recognize(cv::Mat());
    EXPECT_TRUE(!empty.ok());
    EXPECT_TRUE(empty.error.code == OcrErrorCode::BadInputImage);
    EXPECT_TRUE(!empty.error.message.empty());

    const cv::Mat wrongDepth(32, 64, CV_32FC1);
    const OcrTextResult wrongDepthResult = recognizer->recognize(wrongDepth);
    EXPECT_TRUE(!wrongDepthResult.ok());
    EXPECT_TRUE(wrongDepthResult.error.code == OcrErrorCode::BadInputImage);

    const cv::Mat wrongChannels(32, 64, CV_8UC2, cv::Scalar::all(0));
    const OcrTextResult wrongChannelsResult = recognizer->recognize(wrongChannels);
    EXPECT_TRUE(!wrongChannelsResult.ok());
    EXPECT_TRUE(wrongChannelsResult.error.code == OcrErrorCode::BadInputImage);
}

EXAM_TEST_CASE(blankImageReturnsEmptyResult)
{
    const VietOcrTextRecognizer* recognizer = validRecognizer();
    if (recognizer == nullptr) {
        return;
    }

    // An all-white image has no ink: this is ok() with empty text and zero
    // confidence, not an error (the caller decides whether a blank region is
    // acceptable).
    const cv::Mat blank(80, 900, CV_8UC1, cv::Scalar(255));
    const OcrTextResult result = recognizer->recognize(blank);

    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.text.empty());
    EXPECT_TRUE(result.confidence == 0.0);
}

EXAM_TEST_CASE(uniformBlackImageReturnsEmptyResult)
{
    // Regression (review finding): an all-black image would be marked
    // entirely as ink by Otsu and decoded into garbage; a uniform image
    // has no ink structure at all and reports the blank result.
    const VietOcrTextRecognizer* recognizer = validRecognizer();
    if (recognizer == nullptr) {
        return;
    }

    const cv::Mat black(80, 900, CV_8UC1, cv::Scalar(0));
    const OcrTextResult result = recognizer->recognize(black);

    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.text.empty());
    EXPECT_TRUE(result.confidence == 0.0);
}

EXAM_TEST_CASE(malformedUnknownFieldValueIsRejected)
{
    // Regression (review finding): a malformed primitive under an
    // unknown key must fail the configuration load instead of being
    // silently accepted. The parser runs before the ONNX models load,
    // so dummy model files are enough to reach it.
    const std::string jsonPath = gModelDirectory + "/vietocr.json";
    std::ifstream jsonFile(jsonPath, std::ios::binary);
    EXPECT_TRUE(jsonFile.good());
    if (!jsonFile.good()) {
        return;
    }
    const std::string json((std::istreambuf_iterator<char>(jsonFile)),
                           std::istreambuf_iterator<char>());
    jsonFile.close();

    const std::string marker = "}";
    const auto position = json.rfind(marker);
    EXPECT_TRUE(position != std::string::npos);
    if (position == std::string::npos) {
        return;
    }
    const std::string corrupted =
        json.substr(0, position) + ", \"futureField\": garbage }";

    const std::filesystem::path tempDir =
        std::filesystem::path(gFixtureDirectory) / "tmp-broken-config";
    std::error_code filesystemError;
    std::filesystem::create_directories(tempDir, filesystemError);
    EXPECT_TRUE(!filesystemError);
    {
        std::ofstream out(tempDir / "vietocr.json", std::ios::binary);
        out << corrupted;
    }
    {
        std::ofstream dummyEncoder(tempDir / "vietocr_encoder.onnx", std::ios::binary);
        dummyEncoder << "dummy";
    }
    {
        std::ofstream dummyDecoder(tempDir / "vietocr_decoder.onnx", std::ios::binary);
        dummyDecoder << "dummy";
    }

    OcrError error;
    const std::unique_ptr<VietOcrTextRecognizer> recognizer =
        VietOcrTextRecognizer::open(tempDir.string(), error);
    EXPECT_TRUE(recognizer == nullptr);
    EXPECT_TRUE(error.code == OcrErrorCode::ModelLoadFailed);
    EXPECT_TRUE(!error.message.empty());

    std::filesystem::remove_all(tempDir, filesystemError);
}

EXAM_TEST_CASE(recognizesPrintedNameLine)
{
    recognizeFixture("name-line.png", "Nguyen Van An");
}

EXAM_TEST_CASE(recognizesPrintedClassLine)
{
    recognizeFixture("class-line.png", "Lop 12A1");
}

EXAM_TEST_CASE(recognizesVietnameseNameLine)
{
    recognizeFixture("name-line-vn.png", "Nguyễn Văn An");
}

EXAM_TEST_CASE(recognizesVietnameseClassLine)
{
    recognizeFixture("class-line-vn.png", "Lớp 12A1");
}

EXAM_TEST_CASE(recognizesNameLineAtInfoBoxScale)
{
    // Rendered at the pixel size of a real student-info box on the
    // deskewed page (see session.scan's OCR identity tests, which paste
    // these into the sheet's info boxes).
    recognizeFixture("name-line-box.png", "Nguyen Van An");
}

EXAM_TEST_CASE(recognizesClassLineAtInfoBoxScale)
{
    recognizeFixture("class-line-box.png", "12A1");
}

int main(int argc, char** argv)
{
    if (argc < 3 || argv[1] == nullptr || argv[2] == nullptr || argv[1][0] == '\0'
        || argv[2][0] == '\0') {
        std::fprintf(stderr,
                     "usage: test_recognition_ocr <vietocr-model-directory> "
                     "<ocr-fixture-directory>\n");
        return EXIT_FAILURE;
    }
    gModelDirectory = argv[1];
    gFixtureDirectory = argv[2];
    gRecognizer = VietOcrTextRecognizer::open(gModelDirectory, gRecognizerError);
    return ::exam_scanner::test::runAllTests();
}
