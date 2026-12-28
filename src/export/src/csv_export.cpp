#include <exam_scanner/exporter/csv_export.hpp>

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
std::string csvCell(const std::string& value)
{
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

/// The Kết quả wording of one question (spec 7.2/7.4).
std::string resultWord(const core::QuestionResult& answer)
{
    if (answer.isCorrect) {
        return "Đúng";
    }
    switch (answer.status) {
    case core::QuestionStatus::Answered:
        return "Sai";
    case core::QuestionStatus::Unanswered:
        return "Bỏ trống";
    case core::QuestionStatus::Uncertain:
        return "Không xác định";
    case core::QuestionStatus::Invalid:
        return "Không hợp lệ";
    }
    return "";
}

ExportError cannotOpen(const std::string& filePath)
{
    ExportError error;
    error.code = ExportErrorCode::CannotOpenFile;
    error.message = "cannot open file for writing: " + filePath;
    return error;
}

} // namespace

ExportError writeStudentsCsv(const std::string& filePath,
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
    file.flush();
    if (!file) {
        return cannotOpen(filePath);
    }
    return ExportError{};
}

ExportError writeStudentDetailCsv(const std::string& filePath,
                                  const core::StudentResult& student)
{
    std::ofstream file(filePath, std::ios::binary | std::ios::trunc);
    if (!file) {
        return cannotOpen(filePath);
    }

    file << kUtf8Bom;
    file << csvRow({"Câu", "Bài làm", "Đáp án", "Kết quả"});
    for (const core::QuestionResult& answer : student.answers) {
        file << csvRow({std::to_string(answer.questionNumber),
                        joinLetters(answer.selectedAnswers),
                        joinLetters(answer.correctAnswers),
                        resultWord(answer)});
    }
    file.flush();
    if (!file) {
        return cannotOpen(filePath);
    }
    return ExportError{};
}

} // namespace exam_scanner::exporter
