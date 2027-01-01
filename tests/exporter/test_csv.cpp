// Tests for the CSV export module (spec 7.4): exact file bytes - UTF-8
// BOM, Vietnamese headers, RFC 4180 quoting, CRLF line endings. Pure
// C++17, no Qt: the expected contents are compared byte for byte.
// Destinations are std::filesystem::path (non-ASCII paths included).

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
std::string readFile(const std::filesystem::path& path)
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

std::filesystem::path summaryPath()
{
    return std::filesystem::temp_directory_path()
           / "exam_scanner_test_summary.csv";
}

std::filesystem::path detailPath()
{
    return std::filesystem::temp_directory_path()
           / "exam_scanner_test_detail.csv";
}

/// The summary header line every summary export starts with: UTF-8 BOM,
/// Vietnamese column names, CRLF.
const std::string kSummaryHeader =
    "\xEF\xBB\xBF"
    "Học sinh,Lớp,Mã đề,Số câu đúng,Tổng số câu,Không xác định,Bỏ trống,"
    "Không hợp lệ\r\n";

/// The complete summary CSV for one student with the given identity and
/// no answers (so only the identity cells are under test), read back
/// byte for byte. The temporary file is removed before returning.
std::string summaryFileFor(const std::string& name, const std::string& className,
                           const std::string& examCode)
{
    StudentResult student;
    student.name = name;
    student.className = className;
    student.examCode = examCode;

    const std::filesystem::path path = summaryPath();
    std::filesystem::remove(path);

    const exam_scanner::exporter::ExportError error =
        writeStudentsCsv(path, {student});
    EXPECT_TRUE(error.ok());
    if (!error.ok()) {
        return std::string();
    }
    const std::string content = readFile(path);
    std::filesystem::remove(path);
    return content;
}

} // namespace

EXAM_TEST_CASE(summaryMatchesTheSpecFormatByteForByte)
{
    const std::vector<StudentResult> students{plainStudent(), quotedStudent()};
    const std::filesystem::path path = summaryPath();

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

    std::filesystem::remove(path);
}

EXAM_TEST_CASE(detailMatchesTheSpecWordingByteForByte)
{
    StudentResult student = plainStudent();
    student.answers.push_back(
        question(4, {}, {"A"}, QuestionStatus::Uncertain, false));
    student.answers.push_back(
        question(5, {"A", "B"}, {"A"}, QuestionStatus::Invalid, false));
    const std::filesystem::path path = detailPath();

    const exam_scanner::exporter::ExportError error =
        writeStudentDetailCsv(path, student);
    EXPECT_TRUE(error.ok());
    if (!error.ok()) {
        return;
    }

    const std::string expected =
        "\xEF\xBB\xBF"
        "Câu,Bài làm,Đáp án,Trạng thái,Kết quả\r\n"
        "1,A,A,Đã trả lời,Đúng\r\n"
        "2,B,A,Đã trả lời,Sai\r\n"
        "3,,A,Bỏ trống,\r\n"
        "4,,A,Không xác định,\r\n"
        "5,\"A, B\",A,Không hợp lệ,\r\n";
    EXPECT_EQ(readFile(path), expected);

    std::filesystem::remove(path);
}

EXAM_TEST_CASE(embeddedNewlineIsQuotedAndCrlfStaysIntact)
{
    StudentResult student;
    student.name = "Trần\nVăn A";
    student.className = "12A1";
    student.examCode = "101";
    student.answers = {
        question(1, {"A"}, {"A"}, QuestionStatus::Answered, true),
    };
    const std::filesystem::path path = summaryPath();

    const exam_scanner::exporter::ExportError error =
        writeStudentsCsv(path, {student});
    EXPECT_TRUE(error.ok());
    if (!error.ok()) {
        return;
    }

    // The cell with the embedded newline is quoted; the row still ends
    // with exactly one CRLF and the record structure is unchanged.
    const std::string expected =
        "\xEF\xBB\xBF"
        "Học sinh,Lớp,Mã đề,Số câu đúng,Tổng số câu,Không xác định,Bỏ trống,"
        "Không hợp lệ\r\n"
        "\"Trần\nVăn A\",12A1,101,1,1,0,0,0\r\n";
    EXPECT_EQ(readFile(path), expected);

    std::filesystem::remove(path);
}

EXAM_TEST_CASE(detailWithNoAnswersIsBomAndHeaderOnly)
{
    StudentResult student;
    student.name = "Nguyễn Văn An";
    student.className = "12A1";
    student.examCode = "101";
    const std::filesystem::path path = detailPath();

    const exam_scanner::exporter::ExportError error =
        writeStudentDetailCsv(path, student);
    EXPECT_TRUE(error.ok());
    if (!error.ok()) {
        return;
    }

    const std::string expected =
        "\xEF\xBB\xBF"
        "Câu,Bài làm,Đáp án,Trạng thái,Kết quả\r\n";
    EXPECT_EQ(readFile(path), expected);

    std::filesystem::remove(path);
}

EXAM_TEST_CASE(unansweredWithCorrectFlagIsStillUnanswered)
{
    // Defensive: status wins over the isCorrect flag (same rule as
    // StudentResult::correctCount()). Such an answer must not export as
    // Đúng and leaves the correctness cell empty.
    StudentResult student;
    student.name = "Nguyễn Văn An";
    student.className = "12A1";
    student.examCode = "101";
    student.answers = {
        question(1, {}, {"A"}, QuestionStatus::Unanswered, true),
    };
    const std::filesystem::path path = detailPath();

    const exam_scanner::exporter::ExportError error =
        writeStudentDetailCsv(path, student);
    EXPECT_TRUE(error.ok());
    if (!error.ok()) {
        return;
    }

    const std::string expected =
        "\xEF\xBB\xBF"
        "Câu,Bài làm,Đáp án,Trạng thái,Kết quả\r\n"
        "1,,A,Bỏ trống,\r\n";
    EXPECT_EQ(readFile(path), expected);

    std::filesystem::remove(path);
}

EXAM_TEST_CASE(unicodeDestinationPathRoundTrips)
{
    // Regression: non-ASCII (Vietnamese) destination paths must work on
    // Windows too (filesystem::path reaches the wide native API).
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path()
        / std::filesystem::u8path("Nguyễn Văn (đügy tập)");
    const std::filesystem::path path =
        directory / std::filesystem::u8path("kết quả.csv");
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);

    const exam_scanner::exporter::ExportError error =
        writeStudentsCsv(path, {plainStudent()});
    EXPECT_TRUE(error.ok());
    if (error.ok()) {
        const std::string expected =
            "\xEF\xBB\xBF"
            "Học sinh,Lớp,Mã đề,Số câu đúng,Tổng số câu,Không xác định,Bỏ trống,"
            "Không hợp lệ\r\n"
            "Nguyễn Văn An,12A1,101,1,3,0,1,0\r\n";
        EXPECT_EQ(readFile(path), expected);
    }

    std::filesystem::remove_all(directory);
}

/// Regression (audit M-3): spreadsheet formula injection. A cell whose
/// first character is '=', '+', '-', '@', tab or CR is evaluated as a
/// formula by Excel/LibreOffice; such a cell is prefixed with a single
/// quote so the application shows the value as literal text. Every
/// other cell keeps its exact previous bytes, and the RFC 4180 quoting
/// stays unchanged (it applies to the neutralized value). The UTF-8 BOM
/// and the Vietnamese header are unchanged as well.
EXAM_TEST_CASE(formulaStartingCellsAreNeutralized)
{
    // '=' name that also holds a quote and a comma: neutralized AND
    // RFC 4180 quoted (embedded quotes doubled).
    EXPECT_EQ(summaryFileFor("=HYPERLINK(\"http://x\",\"x\")", "12A1", "101"),
              kSummaryHeader
                  + "\"'=HYPERLINK(\"\"http://x\"\",\"\"x\"\")\",12A1,101,0,0,0,0,0\r\n");

    // '+' name: the prefix alone neutralizes it, no quoting needed.
    EXPECT_EQ(summaryFileFor("+1+1", "12A1", "101"),
              kSummaryHeader + "'+1+1,12A1,101,0,0,0,0,0\r\n");

    // '-' class name.
    EXPECT_EQ(summaryFileFor("Nguyễn Văn An", "-2+3", "101"),
              kSummaryHeader + "Nguyễn Văn An,'-2+3,101,0,0,0,0,0\r\n");

    // '@' exam code.
    EXPECT_EQ(summaryFileFor("Nguyễn Văn An", "12A1", "@SUM(A1)"),
              kSummaryHeader + "Nguyễn Văn An,12A1,'@SUM(A1),0,0,0,0,0\r\n");

    // Tab-leading name: neutralized by the prefix only. RFC 4180 does
    // not require quoting for a tab, so the cell stays unquoted.
    EXPECT_EQ(summaryFileFor("\tTab", "12A1", "101"),
              kSummaryHeader + "'\tTab,12A1,101,0,0,0,0,0\r\n");

    // CR-leading name: neutralized by the prefix, and RFC 4180 quoting
    // applies on top because the value contains a carriage return.
    EXPECT_EQ(summaryFileFor("\r=1+1", "12A1", "101"),
              kSummaryHeader + "\"'\r=1+1\",12A1,101,0,0,0,0,0\r\n");

    // A safe Vietnamese name is byte-identical to before: no prefix, no
    // quoting.
    EXPECT_EQ(summaryFileFor("Nguyễn Văn An", "12A1", "101"),
              kSummaryHeader + "Nguyễn Văn An,12A1,101,0,0,0,0,0\r\n");
}

EXAM_TEST_CASE(nothingToExportIsReported)
{
    const std::filesystem::path path = summaryPath();
    std::filesystem::remove(path);

    const exam_scanner::exporter::ExportError error =
        writeStudentsCsv(path, {});
    EXPECT_TRUE(error.code == ExportErrorCode::NothingToExport);
    EXPECT_TRUE(!error.ok());
    EXPECT_TRUE(!error.message.empty());
    EXPECT_TRUE(!std::filesystem::exists(path));
}

EXAM_TEST_CASE(unwritableDestinationIsReported)
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "exam_scanner_missing_dir"
        / "out.csv";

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
