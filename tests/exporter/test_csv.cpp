// Tests for the CSV export module (spec 7.4): exact file bytes - UTF-8
// BOM, Vietnamese headers, RFC 4180 quoting, CRLF line endings. Pure
// C++17, no Qt: the expected contents are compared byte for byte.

#include <exam_scanner/exporter/csv_export.hpp>

#include "TestMacros.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using exam_scanner::core::QuestionResult;
using exam_scanner::core::QuestionStatus;
using exam_scanner::core::StudentResult;
using exam_scanner::exporter::ExportErrorCode;
using exam_scanner::exporter::writeStudentDetailCsv;
using exam_scanner::exporter::writeStudentsCsv;

namespace {

/// Reads the whole file as bytes.
std::string readFile(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.good());
    return std::string((std::istreambuf_iterator<char>(file)),
                       std::istreambuf_iterator<char>());
}

QuestionResult question(int number, std::vector<std::string> selected,
                        std::vector<std::string> correct, QuestionStatus status,
                        bool correctAnswer)
{
    QuestionResult result;
    result.questionNumber = number;
    result.selectedAnswers = std::move(selected);
    result.correctAnswers = std::move(correct);
    result.status = status;
    result.isCorrect = correctAnswer;
    return result;
}

/// Student 1: one correct, one wrong, one unanswered.
StudentResult plainStudent()
{
    StudentResult student;
    student.name = "Nguyễn Văn An";
    student.className = "12A1";
    student.examCode = "101";
    student.answers = {
        question(1, {"A"}, {"A"}, QuestionStatus::Answered, true),
        question(2, {"B"}, {"A"}, QuestionStatus::Answered, false),
        question(3, {}, {"A"}, QuestionStatus::Unanswered, false),
    };
    return student;
}

/// Student 2: name containing a comma and quotes (RFC 4180 quoting),
/// one uncertain and one invalid answer.
StudentResult quotedStudent()
{
    StudentResult student;
    student.name = "Trần, \"Bé\" Lan";
    student.className = "12A2";
    student.examCode = "101";
    student.answers = {
        question(1, {}, {"A"}, QuestionStatus::Uncertain, false),
        question(2, {"A", "B"}, {"A"}, QuestionStatus::Invalid, false),
    };
    return student;
}

std::string summaryPath()
{
    return (std::filesystem::temp_directory_path()
            / "exam_scanner_test_summary.csv")
        .string();
}

std::string detailPath()
{
    return (std::filesystem::temp_directory_path()
            / "exam_scanner_test_detail.csv")
        .string();
}

} // namespace

EXAM_TEST_CASE(summaryMatchesTheSpecFormatByteForByte)
{
    const std::vector<StudentResult> students{plainStudent(), quotedStudent()};
    const std::string path = summaryPath();

    const exam_scanner::exporter::ExportError error = writeStudentsCsv(path, students);
    EXPECT_TRUE(error.ok());
    if (!error.ok()) {
        return;
    }

    const std::string expected =
        "\xEF\xBB\xBF"
        "Học sinh,Lớp,Mã đề,Số câu đúng,Tổng số câu,Không xác định,Bỏ trống,"
        "Không hợp lệ\r\n"
        "Nguyễn Văn An,12A1,101,1,3,0,1,0\r\n"
        "\"Trần, \"\"Bé\"\" Lan\",12A2,101,0,2,1,0,1\r\n";
    EXPECT_EQ(readFile(path), expected);

    std::filesystem::remove(std::filesystem::path(path));
}

EXAM_TEST_CASE(detailMatchesTheSpecWordingByteForByte)
{
    StudentResult student = plainStudent();
    student.answers.push_back(
        question(4, {}, {"A"}, QuestionStatus::Uncertain, false));
    student.answers.push_back(
        question(5, {"A", "B"}, {"A"}, QuestionStatus::Invalid, false));
    const std::string path = detailPath();

    const exam_scanner::exporter::ExportError error =
        writeStudentDetailCsv(path, student);
    EXPECT_TRUE(error.ok());
    if (!error.ok()) {
        return;
    }

    const std::string expected =
        "\xEF\xBB\xBF"
        "Câu,Bài làm,Đáp án,Kết quả\r\n"
        "1,A,A,Đúng\r\n"
        "2,B,A,Sai\r\n"
        "3,,A,Bỏ trống\r\n"
        "4,,A,Không xác định\r\n"
        "5,\"A, B\",A,Không hợp lệ\r\n";
    EXPECT_EQ(readFile(path), expected);

    std::filesystem::remove(std::filesystem::path(path));
}

EXAM_TEST_CASE(nothingToExportIsReported)
{
    const std::string path = summaryPath();
    std::filesystem::remove(std::filesystem::path(path));

    const exam_scanner::exporter::ExportError error =
        writeStudentsCsv(path, {});
    EXPECT_TRUE(error.code == ExportErrorCode::NothingToExport);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
    EXPECT_TRUE(!std::filesystem::exists(std::filesystem::path(path)));
}

EXAM_TEST_CASE(unwritableDestinationIsReported)
{
    const std::string path =
        (std::filesystem::temp_directory_path() / "exam_scanner_missing_dir"
         / "out.csv")
            .string();

    const exam_scanner::exporter::ExportError error =
        writeStudentsCsv(path, {plainStudent()});
    EXPECT_TRUE(error.code == ExportErrorCode::CannotOpenFile);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
}

int main()
{
    return ::exam_scanner::test::runAllTests();
}
