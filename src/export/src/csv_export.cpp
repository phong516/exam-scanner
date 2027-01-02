#include <exam_scanner/exporter/csv_export.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace exam_scanner::exporter {
namespace {

/// UTF-8 byte-order mark: Vietnamese text opens correctly in
/// spreadsheet tools (spec 7.4: UTF-8 with BOM).
constexpr char kUtf8Bom[] = "\xEF\xBB\xBF";

/// Joins option letters ("A", "B") into one cell value.
std::string joinLetters(const std::vector<std::string>& letters)
{
    std::string joined;
    for (std::size_t i = 0; i < letters.size(); ++i) {
        if (i > 0) {
            joined += ", ";
        }
        joined += letters[i];
    }
    return joined;
}

/// One CSV cell, quoted when it contains a separator, a quote or a
/// line break; embedded quotes are doubled (RFC 4180).
///
/// Formula neutralization: a cell whose first character is one of '=',
/// '+', '-', '@', tab or CR is evaluated as a formula by spreadsheet
/// applications opening the file (CSV injection). Such a cell is
/// prefixed with a single quote, the documented convention that makes
/// Excel/LibreOffice show the value as literal text; headers and numeric
/// cells never start with those characters and are unaffected. The
/// prefixing is independent of the RFC 4180 quoting below, which stays
/// unchanged: a tab does not require quoting, so a tab-leading cell is
/// prefixed but not quoted.
std::string csvCell(const std::string& rawValue)
{
    std::string value = rawValue;
    if (!value.empty()
        && std::string("=+-@\t\r").find(value[0]) != std::string::npos) {
        value.insert(value.begin(), '\'');
    }

    const bool needsQuoting = value.find_first_of(",\"\r\n") != std::string::npos;
    if (!needsQuoting) {
        return value;
    }
    std::string quoted = "\"";
    for (const char c : value) {
        if (c == '"') {
            quoted += "\"\"";
        } else {
            quoted.push_back(c);
        }
    }
    quoted += "\"";
    return quoted;
}

std::string csvRow(const std::vector<std::string>& cells)
{
    std::string row;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (i > 0) {
            row += ",";
        }
        row += csvCell(cells[i]);
    }
    row += "\r\n";
    return row;
}

/// The two per-question outcome words of the detail CSV (spec 7.4).
struct DetailWords {
    std::string status;
    std::string result;
};

/// The status column always wins: a question is "Đã trả lời" only when
/// its status is Answered, and only then does isCorrect decide between
/// "Đúng" and "Sai" (the same rule as StudentResult::correctCount()).
/// Unanswered / Uncertain / Invalid questions leave the result cell
/// empty: the status column already carries that information.
DetailWords detailWords(const core::QuestionResult& answer)
{
    switch (answer.status) {
    case core::QuestionStatus::Answered:
        return {"Đã trả lời", answer.isCorrect ? "Đúng" : "Sai"};
    case core::QuestionStatus::Unanswered:
        return {"Bỏ trống", ""};
    case core::QuestionStatus::Uncertain:
        return {"Không xác định", ""};
    case core::QuestionStatus::Invalid:
        return {"Không hợp lệ", ""};
    }
    return {"", ""};
}

ExportError cannotOpen(const std::filesystem::path& filePath)
{
    ExportError error;
    error.code = ExportErrorCode::CannotOpenFile;
    error.message = "cannot open file for writing: " + filePath.u8string();
    return error;
}

ExportError writeFailed(const std::filesystem::path& filePath)
{
    ExportError error;
    error.code = ExportErrorCode::WriteFailed;
    error.message = "failed to write file: " + filePath.u8string();
    return error;
}

/// Flushes and closes `file`; any failure after a successful open is a
/// write failure, not an open failure.
template <typename Stream>
bool closeAndCheck(Stream& file)
{
    file.close();
    return !file.fail();
}

} // namespace

ExportError writeStudentsCsv(const std::filesystem::path& filePath,
                             const std::vector<core::StudentResult>& students)
{
    if (students.empty()) {
        ExportError error;
        error.code = ExportErrorCode::NothingToExport;
        error.message = "no completed students to export";
        return error;
    }

    std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
    if (!file) {
        return cannotOpen(filePath);
    }

    file << kUtf8Bom;
    file << csvRow({"Học sinh", "Lớp", "Mã đề", "Số câu đúng", "Tổng số câu",
                   "Không xác định", "Bỏ trống", "Không hợp lệ"});
    for (const core::StudentResult& student : students) {
        file << csvRow({student.name,
                        student.className,
                        student.examCode,
                        std::to_string(student.correctCount()),
                        std::to_string(student.totalQuestions()),
                        std::to_string(student.uncertainCount()),
                        std::to_string(student.unansweredCount()),
                        std::to_string(student.invalidCount())});
    }
    if (!closeAndCheck(file)) {
        return writeFailed(filePath);
    }
    return ExportError{};
}

ExportError writeStudentDetailCsv(const std::filesystem::path& filePath,
                                  const core::StudentResult& student)
{
    std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
    if (!file) {
        return cannotOpen(filePath);
    }

    file << kUtf8Bom;
    file << csvRow({"Câu", "Bài làm", "Đáp án", "Trạng thái", "Kết quả"});
    for (const core::QuestionResult& answer : student.answers) {
        const DetailWords words = detailWords(answer);
        file << csvRow({std::to_string(answer.questionNumber),
                        joinLetters(answer.selectedAnswers),
                        joinLetters(answer.correctAnswers),
                        words.status,
                        words.result});
    }
    if (!closeAndCheck(file)) {
        return writeFailed(filePath);
    }
    return ExportError{};
}

} // namespace exam_scanner::exporter
