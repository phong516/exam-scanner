#pragma once

#include <exam_scanner/core/result.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace exam_scanner::exporter {

/// Machine-readable reason why a CSV export failed.
enum class ExportErrorCode {
    None,
    /// The destination file could not be opened for writing.
    CannotOpenFile,
    /// Writing or flushing the destination failed after it was opened
    /// (for example the disk is full or the device disappeared).
    WriteFailed,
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
/// part of the format, not UI chrome. The destination is taken as a
/// std::filesystem::path so non-ASCII (for example Vietnamese) paths work
/// on Windows as well as on platforms with UTF-8 native paths.
ExportError writeStudentsCsv(const std::filesystem::path& filePath,
                             const std::vector<core::StudentResult>& students);

/// Writes the per-question detail CSV of one student (spec 7.4): five
/// columns (Câu / Bài làm / Đáp án / Trạng thái / Kết quả) with the same
/// encoding rules. Trạng thái is Đã trả lời / Bỏ trống / Không xác định
/// / Không hợp lệ; Kết quả is Đúng or Sai only for answered questions
/// and empty otherwise.
ExportError writeStudentDetailCsv(const std::filesystem::path& filePath,
                                  const core::StudentResult& student);

} // namespace exam_scanner::exporter
