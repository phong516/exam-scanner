#pragma once

#include <exam_scanner/capture/sheet_image_source.hpp>

#include <memory>
#include <string>
#include <vector>

namespace exam_scanner::capture {

/// Machine-readable reason why a file import could not be opened.
enum class FileImportErrorCode {
    None,
    /// The configured path does not exist.
    DirectoryNotFound,
    /// The configured path exists but is not a directory.
    NotADirectory,
    /// The directory exists but contains no image files.
    NoImageFiles,
    /// The directory could not be read (permissions, or it disappeared
    /// between the existence check and the enumeration).
    EnumerationFailed,
};

/// Expected failure returned by FileImportSource::open(). Carried by
/// value; never thrown (see docs/ARCHITECTURE.md section 5).
struct FileImportError {
    FileImportErrorCode code = FileImportErrorCode::None;
    /// English diagnostic for logs and tests. User-facing Vietnamese
    /// messages are produced by the UI layer from `code`.
    std::string message;

    bool ok() const noexcept { return code == FileImportErrorCode::None; }
};

/// Result of FileImportSource::open(): either a ready source or the
/// first problem found.
///
/// Batch import of sheet images from one directory
/// (docs/ARCHITECTURE.md section 4.5, FileImportSource).
///
/// Enumerates image files (.png .jpg .jpeg .bmp .tif .tiff, extension
/// matched case-insensitively, non-recursive) in sorted filename order,
/// so repeated imports of the same directory yield the same sequence.
/// Files that exist but cannot be decoded are skipped and recorded (see
/// skippedFiles()); a batch import must not die on one corrupt picture.
///
/// Opening (validation and enumeration) happens in open(); expected
/// failures — including a directory that cannot be read (permissions) —
/// are reported by value through the out-parameter. next()
/// then yields one RawImage per readable file in sorted order and
/// std::nullopt forever afterwards.
///
/// Limitation: file names are handled through narrow strings; names that
/// are not representable in the system codepage may fail to load and are
/// skipped like any other unreadable file.
class FileImportSource final : public ISheetImageSource {
public:
    /// Validates `directory`, enumerates its image files and returns the
    /// ready source. On failure `result.error` describes the problem and
    /// the returned pointer is null. The caller owns the source.
    static std::unique_ptr<FileImportSource> open(const std::string& directory,
                                                  FileImportError& error);

    /// Reads and returns the next image file in enumeration order.
    /// Unreadable or undecodable files are skipped (and recorded);
    /// std::nullopt means the import is exhausted, and stays exhausted.
    std::optional<RawImage> next() override;

    /// "import of <directory>".
    std::string describe() const override;

    /// Number of files skipped so far because they could not be read or
    /// decoded.
    int skippedFileCount() const;

    /// Paths of the skipped files, in the order they were encountered:
    /// entries whose status could not be examined at open time (e.g.
    /// permission problems) first, then files that could not be decoded
    /// during next().
    const std::vector<std::string>& skippedFiles() const;

private:
    FileImportSource(std::string directory, std::vector<std::string> files,
                     std::vector<std::string> unverifiableImages);

    std::string directory_;
    std::vector<std::string> files_;
    std::size_t nextIndex_ = 0;
    /// Files recorded as skipped: unverifiable-at-open entries first,
    /// then files that failed to decode in next().
    std::vector<std::string> skipped_;
};

} // namespace exam_scanner::capture
