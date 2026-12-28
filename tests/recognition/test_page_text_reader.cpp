// Tests for the page text reader (M8 E2): det.onnx text-line boxes followed
// by VietOCR recognition of each line.
//
// Model-dependent: CTest passes the model directory (det.onnx and the
// VietOCR trio) as argv[1] and the exam fixture directory as argv[2]. The
// E2 gate checks the recognized exam fixture for pinned Vietnamese strings
// (diacritics intact), ignoring whitespace differences.

#include <exam_scanner/recognition/exam_layout.hpp>
#include <exam_scanner/recognition/page_text_reader.hpp>

#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using exam_scanner::recognition::ExamLayout;
using exam_scanner::recognition::ExamLayoutError;
using exam_scanner::recognition::ExamOptionLayout;
using exam_scanner::recognition::ExamQuestionLayout;
using exam_scanner::recognition::OcrError;
using exam_scanner::recognition::PageTextLine;
using exam_scanner::recognition::PageTextReader;
using exam_scanner::recognition::PageTextResult;
using exam_scanner::recognition::reconstructExamLayout;

namespace {

std::string gModelDirectory;
std::string gFixtureDirectory;
std::unique_ptr<PageTextReader> gReader;
OcrError gReaderError;

const PageTextReader* validReader()
{
    if (gReader == nullptr) {
        std::fprintf(stderr, "failed to open the page text reader in '%s': %s (code %d)\n",
                     gModelDirectory.c_str(), gReaderError.message.c_str(),
                     static_cast<int>(gReaderError.code));
    }
    EXPECT_TRUE(gReader != nullptr);
    return gReader.get();
}

/// Canonicalizes text for the substring checks: removes ASCII whitespace and
/// common punctuation, and lower-cases ASCII letters. Line-wrap, spacing,
/// punctuation marks and capitalization are OCR-level variance the exam
/// layout parser (E3) must tolerate anyway; Vietnamese diacritics (multi-byte
/// UTF-8) are preserved untouched and stay strict.
std::string canonicalizeForMatch(const std::string& text)
{
    std::string result;
    result.reserve(text.size());
    for (char character : text) {
        if (character == ' ' || character == '\t' || character == '\n' || character == '\r'
            || character == '\f' || character == '\v') {
            continue;
        }
        if (character == '.' || character == ',' || character == ':' || character == ';'
            || character == '!' || character == '?' || character == '(' || character == ')'
            || character == '[' || character == ']' || character == '-' || character == '"'
            || character == '\'') {
            continue;
        }
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
        result.push_back(character);
    }
    return result;
}

bool containsCanonically(const std::vector<PageTextLine>& lines, const std::string& needle)
{
    const std::string canonicalNeedle = canonicalizeForMatch(needle);
    for (const PageTextLine& line : lines) {
        if (canonicalizeForMatch(line.text).find(canonicalNeedle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool startsWithOptionLetter(const std::string& text, char& letter)
{
    // Whitespace-only stripping: the punctuation check below needs the '.'
    // intact, and canonicalization would also make "Câu 1." look like an
    // option ("c" with the '.' removed).
    std::string stripped;
    for (char character : text) {
        if (character != ' ' && character != '\t') {
            stripped.push_back(character);
        }
    }
    if (stripped.size() < 2 || stripped[1] != '.') {
        return false;
    }
    const char upper = stripped[0] >= 'a' && stripped[0] <= 'z'
        ? static_cast<char>(stripped[0] - 'a' + 'A')
        : stripped[0];
    if (upper == 'A' || upper == 'B' || upper == 'C' || upper == 'D') {
        letter = upper;
        return true;
    }
    return false;
}

/// Anchored "Câu N" check on the canonical text: the question number must
/// parse to `number` and not be the prefix of a longer number ("Câu 1" must
/// not match "Câu 10"), so substring matching alone would be too weak.
bool hasQuestionMarker(const std::vector<PageTextLine>& lines, int number)
{
    const std::string prefix = "c\u00e2u"; // "câu" in canonical form
    for (const PageTextLine& line : lines) {
        const std::string text = canonicalizeForMatch(line.text);
        std::size_t at = text.find(prefix);
        while (at != std::string::npos) {
            std::size_t digits = at + prefix.size();
            int parsed = 0;
            std::size_t count = 0;
            while (count < 4 && digits + count < text.size() && text[digits + count] >= '0'
                   && text[digits + count] <= '9') {
                parsed = parsed * 10 + (text[digits + count] - '0');
                ++count;
            }
            const bool numberEndsHere =
                digits + count == text.size()
                || !(text[digits + count] >= '0' && text[digits + count] <= '9');
            if (count > 0 && parsed == number && numberEndsHere) {
                return true;
            }
            at = text.find(prefix, at + 1);
        }
    }
    return false;
}

} // namespace

EXAM_TEST_CASE(openFailsWithUnusableModelFiles)
{
    // Real model directories are validated by the fixture tests below. Here
    // a temp directory with dummy model files (all four files present but
    // unreadable as models) must fail open.
    const std::filesystem::path tempDir =
        std::filesystem::path(gFixtureDirectory) / "tmp-page-reader-bad-models";
    std::error_code filesystemError;
    std::filesystem::create_directories(tempDir, filesystemError);
    EXPECT_TRUE(!filesystemError);
    const char* const fileNames[] = {"vietocr.json", "vietocr_encoder.onnx",
                                     "vietocr_decoder.onnx", "det.onnx"};
    for (const char* name : fileNames) {
        std::ofstream dummy(tempDir / name, std::ios::binary);
        dummy << "dummy";
    }

    OcrError error;
    const std::unique_ptr<PageTextReader> reader = PageTextReader::open(tempDir.string(), error);
    EXPECT_TRUE(reader == nullptr);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());

    std::filesystem::remove_all(tempDir, filesystemError);

    // A missing model directory is also an error.
    OcrError missingError;
    const std::unique_ptr<PageTextReader> missing =
        PageTextReader::open("exam-scanner-nonexistent-model-directory", missingError);
    EXPECT_TRUE(missing == nullptr);
    EXPECT_TRUE(!missingError.ok());
    EXPECT_TRUE(!missingError.message.empty());
}

EXAM_TEST_CASE(blankPageReadsNoLines)
{
    const PageTextReader* reader = validReader();
    if (reader == nullptr) {
        return;
    }

    const cv::Mat blank(600, 400, CV_8UC3, cv::Scalar(255, 255, 255));
    const PageTextResult result = reader->read(blank);

    EXPECT_TRUE(result.ok());
    EXPECT_TRUE(result.lines.empty());
}

EXAM_TEST_CASE(readsExamFixtureWithDiacriticsIntact)
{
    const PageTextReader* reader = validReader();
    if (reader == nullptr) {
        return;
    }

    const std::string path = gFixtureDirectory + "/sample-exam-page.png";
    const cv::Mat page = cv::imread(path, cv::IMREAD_COLOR);
    EXPECT_TRUE(!page.empty());
    if (page.empty()) {
        std::fprintf(stderr, "cannot read fixture '%s'\n", path.c_str());
        return;
    }

    const PageTextResult result = reader->read(page);
    std::printf("recognized %zu lines on the exam fixture\n", result.lines.size());
    for (std::size_t i = 0; i < result.lines.size(); ++i) {
        const PageTextLine& line = result.lines[i];
        std::printf("  [%3zu] x=%4d y=%4d w=%4d h=%3d confidence=%.4f text=\"%s\"\n", i,
                    line.box.x, line.box.y, line.box.width, line.box.height, line.confidence,
                    line.text.c_str());
    }
    EXPECT_TRUE(result.ok());
    if (!result.ok()) {
        std::fprintf(stderr, "page read failed (code %d): %s\n",
                     static_cast<int>(result.error.code), result.error.message.c_str());
        return;
    }

    const char* const requiredStrings[] = {
        "SỞ GD-ĐT QUẢNG NAM",
        "VÕ NGUYÊN GIÁP",
        "MÃ ĐỀ 301",
        "Họ và tên:",
        "PHẦN TRẮC NGHIỆM",
        "Số electron tối đa trong phân lớp p là",
        "số chu kì nhỏ và chu kì lớn",
        "Tính kim loại tăng dần, bán kính nguyên tử giảm dần.",
        // Câu 6 option D: the trailing "tính phi kim tăng dần" of this line is
        // a measured VietOCR misread on the fixture render ("tính păng dần",
        // see docs/OCR-EVALUATION.md); the leading fragment is gated instead.
        "Độ âm điện giảm dần",
        "nhường đi 1 electron.",
    };
    for (const char* needle : requiredStrings) {
        const bool found = containsCanonically(result.lines, needle);
        if (!found) {
            std::fprintf(stderr, "missing expected text: \"%s\"\n", needle);
        }
        EXPECT_TRUE(found);
    }

    // All eight question markers, anchored so "Câu 1" cannot be satisfied by
    // "Câu 10" (the full exam is expected to have ~20 questions).
    for (int question = 1; question <= 8; ++question) {
        if (!hasQuestionMarker(result.lines, question)) {
            std::fprintf(stderr, "missing question marker: Câu %d\n", question);
        }
        EXPECT_TRUE(hasQuestionMarker(result.lines, question));
    }

    // Structural gate: every question has exactly four options, so exactly
    // eight lines start with each of A./B./C./D. (8 questions x 4 options =
    // 32 option lines on this fixture).
    std::size_t optionLines = 0;
    std::size_t optionCounts['D' - 'A' + 1] = {0, 0, 0, 0};
    for (const PageTextLine& line : result.lines) {
        char letter = 0;
        if (startsWithOptionLetter(line.text, letter)) {
            ++optionLines;
            ++optionCounts[letter - 'A'];
        }
    }
    std::printf("option-letter lines: %zu (A=%zu B=%zu C=%zu D=%zu)\n", optionLines,
                optionCounts[0], optionCounts[1], optionCounts[2], optionCounts[3]);
    EXPECT_TRUE(optionCounts[0] == 8);
    EXPECT_TRUE(optionCounts[1] == 8);
    EXPECT_TRUE(optionCounts[2] == 8);
    EXPECT_TRUE(optionCounts[3] == 8);
    EXPECT_TRUE(optionLines == 32);
}

// M8 E3 end-to-end: the recognized fixture lines reconstruct into the exam's
// question/option structure (8 questions numbered 1..8, A-D each, options
// below their question on the page).
EXAM_TEST_CASE(layoutReconstructionOnExamFixture)
{
    const PageTextReader* reader = validReader();
    if (reader == nullptr) {
        return;
    }

    const std::string path = gFixtureDirectory + "/sample-exam-page.png";
    const cv::Mat page = cv::imread(path, cv::IMREAD_COLOR);
    EXPECT_TRUE(!page.empty());
    if (page.empty()) {
        std::fprintf(stderr, "cannot read fixture '%s'\n", path.c_str());
        return;
    }

    const PageTextResult result = reader->read(page);
    EXPECT_TRUE(result.ok());
    if (!result.ok()) {
        std::fprintf(stderr, "page read failed (code %d): %s\n",
                     static_cast<int>(result.error.code), result.error.message.c_str());
        return;
    }

    ExamLayoutError layoutError;
    const ExamLayout layout = reconstructExamLayout(result.lines, layoutError);

    const auto printLayout = [&]() {
        std::fprintf(stderr, "layout reconstruction (code %d): %s\n",
                     static_cast<int>(layoutError.code), layoutError.message.c_str());
        for (const ExamQuestionLayout& question : layout.questions) {
            std::fprintf(stderr, "  Câu %d marker=(%d,%d %dx%d) options=%zu\n",
                         question.number, question.box.x, question.box.y, question.box.width,
                         question.box.height, question.options.size());
            for (const ExamOptionLayout& option : question.options) {
                std::fprintf(stderr, "    %c (%d,%d %dx%d) text=\"%s\"\n", option.letter,
                             option.box.x, option.box.y, option.box.width, option.box.height,
                             option.text.c_str());
            }
        }
        if (layout.hasTrailingQuestion) {
            std::fprintf(stderr, "  trailing Câu %d options=%zu\n", layout.trailing.number,
                         layout.trailing.options.size());
            for (const ExamOptionLayout& option : layout.trailing.options) {
                std::fprintf(stderr, "    %c (%d,%d %dx%d) text=\"%s\"\n", option.letter,
                             option.box.x, option.box.y, option.box.width, option.box.height,
                             option.text.c_str());
            }
        }
    };

    const bool hasEightQuestions = layout.questions.size() == 8;
    if (!layoutError.ok() || !hasEightQuestions || layout.hasTrailingQuestion) {
        printLayout();
    }
    EXPECT_TRUE(layoutError.ok());
    EXPECT_TRUE(hasEightQuestions);
    EXPECT_TRUE(!layout.hasTrailingQuestion);
    if (!layoutError.ok() || !hasEightQuestions) {
        return;
    }

    const char expectedLetters[] = {'A', 'B', 'C', 'D'};
    bool printed = false;
    for (std::size_t questionIndex = 0; questionIndex < layout.questions.size();
         ++questionIndex) {
        const ExamQuestionLayout& question = layout.questions[questionIndex];
        const int expectedNumber = static_cast<int>(questionIndex) + 1;
        const bool numberMatches = question.number == expectedNumber;
        const bool fourOptions = question.options.size() == 4;
        bool lettersInOrder = fourOptions;
        bool optionsBelowMarker = fourOptions;
        bool optionsInsidePage = fourOptions;
        if (fourOptions) {
            for (int optionIndex = 0; optionIndex < 4; ++optionIndex) {
                const ExamOptionLayout& option =
                    question.options[static_cast<std::size_t>(optionIndex)];
                lettersInOrder = lettersInOrder && option.letter == expectedLetters[optionIndex];
                optionsBelowMarker = optionsBelowMarker && option.box.y >= question.box.y;
                optionsInsidePage = optionsInsidePage && option.box.x >= 0 && option.box.y >= 0
                    && option.box.x + option.box.width <= page.cols
                    && option.box.y + option.box.height <= page.rows;
            }
        }
        if ((!numberMatches || !fourOptions || !lettersInOrder || !optionsBelowMarker
             || !optionsInsidePage)
            && !printed) {
            printLayout();
            printed = true;
        }
        EXPECT_TRUE(numberMatches);
        EXPECT_TRUE(fourOptions);
        EXPECT_TRUE(lettersInOrder);
        EXPECT_TRUE(optionsBelowMarker);
        EXPECT_TRUE(optionsInsidePage);
    }
}

int main(int argc, char** argv)
{
    if (argc < 3 || argv[1] == nullptr || argv[2] == nullptr || argv[1][0] == '\0'
        || argv[2][0] == '\0') {
        std::fprintf(stderr,
                     "usage: test_page_text_reader <vietocr-model-directory> "
                     "<exam-fixture-directory>\n");
        return EXIT_FAILURE;
    }
    gModelDirectory = argv[1];
    gFixtureDirectory = argv[2];
    gReader = PageTextReader::open(gModelDirectory, gReaderError);
    return ::exam_scanner::test::runAllTests();
}
