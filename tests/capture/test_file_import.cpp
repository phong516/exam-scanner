// Unit and integration tests for FileImportSource (M5a): directory
// enumeration order, extension filtering, skip-and-record of unreadable
// files, open-time error codes, sticky exhaustion, and the full
// file-to-grade pipeline over synthetic sheets written as PNGs.

#include <exam_scanner/capture/file_import_source.hpp>
#include <exam_scanner/core/answer_key.hpp>
#include <exam_scanner/core/result.hpp>
#include <exam_scanner/grading/grade.hpp>
#include <exam_scanner/imaging/sheet_preprocessor.hpp>
#include <exam_scanner/recognition/geometry_bubble_recognizer.hpp>

#include "SyntheticSheet.hpp"
#include "TestMacros.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using exam_scanner::capture::FileImportError;
using exam_scanner::capture::FileImportErrorCode;
using exam_scanner::capture::FileImportSource;
using exam_scanner::capture::RawImage;
using exam_scanner::test::MarkGrid;
using exam_scanner::test::MarkStyle;
using exam_scanner::test::SyntheticSheetGeometry;
using exam_scanner::test::assignMarkStyles;
using exam_scanner::test::makeSyntheticLayout;
using exam_scanner::test::renderSheet;

namespace {

namespace fs = std::filesystem;

/// Per-suite scratch directory, wiped before and after every test case.
fs::path scratchDirectory(const std::string& name)
{
    const fs::path directory = fs::temp_directory_path()
        / ("exam_scanner_test_capture_" + name);
    std::error_code ignored;
    fs::remove_all(directory, ignored);
    fs::create_directories(directory);
    return directory;
}

void writeImage(const fs::path& path, int marker)
{
    cv::Mat image(8, 8, CV_8UC3, cv::Scalar(marker, marker, marker));
    if (!cv::imwrite(path.string(), image)) {
        throw std::runtime_error("test could not write " + path.string());
    }
}

} // namespace

EXAM_TEST_CASE(filesAreEnumeratedInSortedOrderAndFilteredByExtension)
{
    const fs::path directory = scratchDirectory("enumeration");

    writeImage(directory / "02.png", 2);
    writeImage(directory / "01.png", 1);
    writeImage(directory / "03.bmp", 3);
    writeImage(directory / "photo.JPG", 4); // uppercase extension counts
    writeImage(directory / "10.png", 10);
    { std::ofstream(directory / "notes.txt") << "not an image"; }
    { std::ofstream(directory / "picture.pngx") << "not an image extension"; }
    fs::create_directory(directory / "subdir.png"); // directories never count

    FileImportError error;
    std::unique_ptr<FileImportSource> source =
        FileImportSource::open(directory.string(), error);

    EXPECT_TRUE(error.ok());
    EXPECT_TRUE(source != nullptr);

    // Sorted lexicographically: 01.png, 02.png, 03.bmp, 10.png,
    // photo.JPG. The text file, the wrong extension and the directory
    // are ignored.
    const std::vector<std::string> expected = {
        "01.png", "02.png", "03.bmp", "10.png", "photo.JPG"};
    for (const std::string& name : expected) {
        const std::optional<RawImage> frame = source->next();
        EXPECT_TRUE(frame.has_value());
        if (frame) {
            EXPECT_EQ(frame->source, name);
            EXPECT_TRUE(!frame->image.empty());
        }
    }
    EXPECT_TRUE(!source->next().has_value());
    EXPECT_EQ(source->skippedFileCount(), 0);
}

EXAM_TEST_CASE(exhaustionIsSticky)
{
    const fs::path directory = scratchDirectory("exhaustion");
    writeImage(directory / "only.png", 1);

    FileImportError error;
    std::unique_ptr<FileImportSource> source =
        FileImportSource::open(directory.string(), error);
    EXPECT_TRUE(source != nullptr);

    EXPECT_TRUE(source->next().has_value());
    for (int i = 0; i < 3; ++i) {
        EXPECT_TRUE(!source->next().has_value());
    }
    EXPECT_EQ(source->skippedFileCount(), 0);
}

EXAM_TEST_CASE(framesCarryIndexAndDescription)
{
    const fs::path directory = scratchDirectory("metadata");
    writeImage(directory / "a.png", 1);
    writeImage(directory / "b.png", 2);

    FileImportError error;
    std::unique_ptr<FileImportSource> source =
        FileImportSource::open(directory.string(), error);
    EXPECT_TRUE(source != nullptr);

    const std::optional<RawImage> first = source->next();
    const std::optional<RawImage> second = source->next();
    EXPECT_TRUE(first.has_value() && second.has_value());
    if (first && second) {
        EXPECT_EQ(first->index, 0);
        EXPECT_EQ(second->index, 1);
        // a.png is darker than b.png: the round-trip through the file
        // preserved the pixels.
        EXPECT_TRUE(first->image.at<cv::Vec3b>(0, 0)[0] < second->image.at<cv::Vec3b>(0, 0)[0]);
    }
    // describe() has the documented exact format.
    EXPECT_EQ(source->describe(), std::string("import of ") + directory.string());
}

EXAM_TEST_CASE(unreadableFilesAreSkippedAndRecorded)
{
    const fs::path directory = scratchDirectory("skipped");
    writeImage(directory / "01.png", 1);
    { std::ofstream(directory / "02.png", std::ios::binary) << "this is not a PNG"; }
    writeImage(directory / "03.png", 3);

    FileImportError error;
    std::unique_ptr<FileImportSource> source =
        FileImportSource::open(directory.string(), error);
    EXPECT_TRUE(source != nullptr);

    const std::optional<RawImage> first = source->next();
    EXPECT_TRUE(first.has_value());
    if (first) {
        EXPECT_EQ(first->source, std::string("01.png"));
        // Indexes are enumeration positions: the corrupt file keeps 02's
        // slot, so the second readable frame is index 2.
        EXPECT_EQ(first->index, 0);
    }
    // 02.png is corrupt: skipped, not yielded, and recorded.
    const std::optional<RawImage> second = source->next();
    EXPECT_TRUE(second.has_value());
    if (second) {
        EXPECT_EQ(second->source, std::string("03.png"));
        EXPECT_EQ(second->index, 2);
    }
    EXPECT_EQ(source->skippedFileCount(), 1);
    EXPECT_EQ(source->skippedFiles().size(), std::size_t(1));
    if (source->skippedFiles().size() == 1) {
        EXPECT_EQ(source->skippedFiles()[0], std::string("02.png"));
    }
    EXPECT_TRUE(!source->next().has_value());
}

EXAM_TEST_CASE(missingDirectoryIsAnOpenError)
{
    FileImportError error;
    std::unique_ptr<FileImportSource> source =
        FileImportSource::open((scratchDirectory("missing") / "does_not_exist").string(),
                               error);

    EXPECT_TRUE(source == nullptr);
    EXPECT_TRUE(error.code == FileImportErrorCode::DirectoryNotFound);
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(fileInsteadOfDirectoryIsAnOpenError)
{
    const fs::path directory = scratchDirectory("notadir");
    const fs::path file = directory / "plain.txt";
    { std::ofstream(file) << "just a file"; }

    FileImportError error;
    std::unique_ptr<FileImportSource> source = FileImportSource::open(file.string(), error);

    EXPECT_TRUE(source == nullptr);
    EXPECT_TRUE(error.code == FileImportErrorCode::NotADirectory);
    EXPECT_TRUE(!error.message.empty());
}

EXAM_TEST_CASE(directoryWithoutImagesIsAnOpenError)
{
    const fs::path directory = scratchDirectory("empty");
    { std::ofstream(directory / "readme.txt") << "no images here"; }

    FileImportError error;
    std::unique_ptr<FileImportSource> source = FileImportSource::open(directory.string(), error);

    EXPECT_TRUE(source == nullptr);
    EXPECT_TRUE(error.code == FileImportErrorCode::NoImageFiles);
    EXPECT_TRUE(!error.message.empty());
}

// There is no test case for EnumerationFailed: on this platform (MinGW
// std::filesystem), paths that are too long or contain illegal characters
// report a clean "not found" rather than an error code, and a
// permission-denied directory cannot be set up portably without breaking
// the test's own cleanup. The code path stays covered by the
// filesystem_error catch and the error-code checks in open().

EXAM_TEST_CASE(importedSheetsGradeToTheExpectedResults)
{
    // The point of M5a: file on disk -> imread -> preprocessor ->
    // recognizer -> grading, without a camera.
    constexpr int kQuestions = 12;
    constexpr int kOptions = 4;

    exam_scanner::core::AnswerKey key;
    key.examCode = "101";
    key.optionCount = kOptions;
    for (int question = 1; question <= kQuestions; ++question) {
        key.entries.push_back(exam_scanner::core::AnswerKeyEntry{question, {"A"}});
    }

    const auto layout = makeSyntheticLayout(SyntheticSheetGeometry{}, kQuestions, kOptions);
    MarkGrid marks(kQuestions, std::vector<MarkStyle>(kOptions, MarkStyle::Blank));
    for (int question = 0; question < kQuestions; ++question) {
        if (question % 3 == 0) {
            marks[static_cast<std::size_t>(question)][0] = MarkStyle::FilledPencil;
        } else if (question % 3 == 1) {
            marks[static_cast<std::size_t>(question)][1] = MarkStyle::FilledPencil;
        }
    }
    const cv::Mat page = renderSheet(layout, marks);

    // Imported files are photos of sheets, not scans filling the frame:
    // place the pages in a larger canvas under perspective distortion
    // (the simulated camera), or the preprocessor correctly reports
    // NoPaperFound for a boundary-less full-frame image.
    const auto distortion = exam_scanner::test::makeCameraDistortion(3.5, 0.06);
    const cv::Mat firstFrame = exam_scanner::test::distortSheet(page, distortion, 17);
    MarkGrid blank(kQuestions, std::vector<MarkStyle>(kOptions, MarkStyle::Blank));
    const cv::Mat secondFrame = exam_scanner::test::distortSheet(
        renderSheet(layout, blank), distortion, 23);

    const fs::path directory = scratchDirectory("pipeline");
    EXPECT_TRUE(cv::imwrite((directory / "sheet_001.png").string(), firstFrame));
    EXPECT_TRUE(cv::imwrite((directory / "sheet_002.png").string(), secondFrame));
    { std::ofstream(directory / "notes.txt") << "decoy"; }

    FileImportError error;
    std::unique_ptr<FileImportSource> source =
        FileImportSource::open(directory.string(), error);
    EXPECT_TRUE(source != nullptr);

    const exam_scanner::imaging::SheetPreprocessor preprocessor;
    const exam_scanner::recognition::GeometryBubbleRecognizer recognizer;

    // First sheet: the deliberately marked one.
    std::optional<RawImage> frame = source->next();
    EXPECT_TRUE(frame.has_value());
    if (frame) {
        const auto preprocessed = preprocessor.process(frame->image);
        EXPECT_TRUE(preprocessed.ok());
        const auto recognized = recognizer.recognize(preprocessed.deskewed, layout);
        EXPECT_TRUE(recognized.ok());

        std::vector<exam_scanner::grading::QuestionMarks> questionMarks;
        for (const auto& question : recognized.questions) {
            questionMarks.push_back(
                exam_scanner::grading::QuestionMarks{question.questionNumber,
                                                    question.optionStates});
        }
        const auto graded = exam_scanner::grading::gradeStudent(
            key, "Nguyen Van A", "12A1", questionMarks);
        EXPECT_TRUE(graded.ok());
        EXPECT_EQ(graded.student.correctCount(), kQuestions / 3);
        EXPECT_EQ(graded.student.unansweredCount(), kQuestions / 3);
        EXPECT_EQ(graded.student.totalQuestions(), kQuestions);
    }

    // Second sheet: completely blank.
    frame = source->next();
    EXPECT_TRUE(frame.has_value());
    if (frame) {
        const auto preprocessed = preprocessor.process(frame->image);
        EXPECT_TRUE(preprocessed.ok());
        const auto recognized = recognizer.recognize(preprocessed.deskewed, layout);
        EXPECT_TRUE(recognized.ok());
        int empty = 0;
        for (const auto& question : recognized.questions) {
            for (const auto state : question.optionStates) {
                if (state == exam_scanner::core::MarkState::Empty) {
                    ++empty;
                }
            }
        }
        EXPECT_EQ(empty, kQuestions * kOptions);
    }

    EXPECT_TRUE(!source->next().has_value());
    EXPECT_EQ(source->skippedFileCount(), 0);
}

int main()
{
    const int result = ::exam_scanner::test::runAllTests();
    // Best-effort cleanup of the scratch directories.
    for (const std::string name :
         {"enumeration", "exhaustion", "metadata", "skipped", "missing",
          "notadir", "empty", "pipeline"}) {
        std::error_code ignored;
        fs::remove_all(fs::temp_directory_path() / ("exam_scanner_test_capture_" + name),
                       ignored);
    }
    return result;
}
