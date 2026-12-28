#pragma once

#include <exam_scanner/core/result.hpp>

#include <string>
#include <vector>

namespace exam_scanner::exporter {

/// Machine-readable reason why a CSV export failed.
enum class ExportErrorCode {
    None,
    /// The destination file could not be opened for writing.
    CannotOpenFile,
    /// Nothing to export (no completed students).
    NothingToExport,
};

/// Expected failure returned by the CSV writers. Carried by value; never
/// thrown (see docs/ARCHITECTURE.md section 5).
struct ExportError {
    ExportErrorCode code = ExportErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese
    /// messages are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == ExportErrorCode::None; }
};

/// Writes the summary CSV of all completed students (spec 7.4): one row
/// per student, UTF-8 with BOM, RFC 4180 quoting and CRLF line endings.
/// Headers and cell values are Vietnamese by contract: the file format
/// itself is defined in Vietnamese by the spec, so these literals are
/// part of the format, not UI chrome.
ExportError writeStudentsCsv(const std::string& filePath,
                             const std::vector<core::StudentResult>& students);

/// Writes the per-question detail CSV of one student (spec 7.4): Câu /
/// Bài làm / Đáp án / Kết quả rows with the same encoding rules; the
/// Kết quả values are Đúng / Sai / Bỏ trống / Không xác định / Không
/// hợp lệ (spec 7.2 wording).
ExportError writeStudentDetailCsv(const std::string& filePath,
                                  const core::StudentResult& student);

} // namespace exam_scanner::exporter
