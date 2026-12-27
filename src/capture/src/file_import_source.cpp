#include <exam_scanner/capture/file_import_source.hpp>

#include <opencv2/imgcodecs.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <utility>

namespace exam_scanner::capture {
namespace {

namespace fs = std::filesystem;

bool hasImageExtension(const fs::path& path)
{
    static const char* kExtensions[] = {".png", ".jpg", ".jpeg", ".bmp", ".tif", ".tiff"};
    const std::string extension = path.extension().string();
    std::string lower;
    lower.reserve(extension.size());
    for (char c : extension) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    for (const char* candidate : kExtensions) {
        if (lower == candidate) {
            return true;
        }
    }
    return false;
}

} // namespace

FileImportSource::FileImportSource(std::string directory, std::vector<std::string> files,
                                   std::vector<std::string> unverifiableImages)
    : directory_(std::move(directory))
    , files_(std::move(files))
    , skipped_(std::move(unverifiableImages))
{
}

std::unique_ptr<FileImportSource> FileImportSource::open(const std::string& directory,
                                                         FileImportError& error)
{
    error = FileImportError{};

    std::error_code filesystemError;
    const fs::path path(directory);

    // An error from exists()/is_directory() (e.g. a parent directory
    // without search permission) is distinct from a negative result: the
    // path may well exist. Report it as a read failure, not as
    // "not found" / "not a directory", so the UI does not give wrong
    // recovery guidance.
    const bool exists = fs::exists(path, filesystemError);
    if (filesystemError) {
        error.code = FileImportErrorCode::EnumerationFailed;
        error.message = "path could not be examined: " + filesystemError.message();
        return nullptr;
    }
    if (!exists) {
        error.code = FileImportErrorCode::DirectoryNotFound;
        error.message = "directory does not exist: " + directory;
        return nullptr;
    }
    const bool isDirectory = fs::is_directory(path, filesystemError);
    if (filesystemError) {
        error.code = FileImportErrorCode::EnumerationFailed;
        error.message = "path could not be examined: " + filesystemError.message();
        return nullptr;
    }
    if (!isDirectory) {
        error.code = FileImportErrorCode::NotADirectory;
        error.message = "not a directory: " + directory;
        return nullptr;
    }

    std::vector<std::string> files;
    std::vector<std::string> unverifiable;
    try {
        for (const fs::directory_entry& entry : fs::directory_iterator(path)) {
            if (!entry.is_regular_file(filesystemError)) {
                if (filesystemError) {
                    // The entry's status could not be determined (e.g. no
                    // search permission on the directory): record entries
                    // that look like images so they are visible in the
                    // skipped list instead of silently disappearing.
                    filesystemError.clear();
                    if (hasImageExtension(entry.path())) {
                        unverifiable.push_back(entry.path().filename().string());
                    }
                    continue;
                }
                continue; // a directory or other non-regular entry
            }
            if (hasImageExtension(entry.path())) {
                files.push_back(entry.path().filename().string());
            }
        }
    } catch (const fs::filesystem_error& filesystemFailure) {
        // Permission problems, or the directory vanished between the
        // existence check and the enumeration: expected failures, reported
        // by value like every other open problem.
        error.code = FileImportErrorCode::EnumerationFailed;
        error.message = "directory could not be read: " + std::string(filesystemFailure.what());
        return nullptr;
    }

    if (files.empty()) {
        if (!unverifiable.empty()) {
            // The directory lists image files but none of them could be
            // examined: that is a read failure, not "no images".
            error.code = FileImportErrorCode::EnumerationFailed;
            error.message = "directory entries could not be examined: " + directory;
            return nullptr;
        }
        error.code = FileImportErrorCode::NoImageFiles;
        error.message = "directory contains no image files: " + directory;
        return nullptr;
    }

    std::sort(files.begin(), files.end());
    return std::unique_ptr<FileImportSource>(
        new FileImportSource(directory, std::move(files), std::move(unverifiable)));
}

std::optional<RawImage> FileImportSource::next()
{
    while (nextIndex_ < files_.size()) {
        const std::string name = files_[nextIndex_];
        ++nextIndex_;

        cv::Mat image = cv::imread((fs::path(directory_) / fs::path(name)).string(),
                                   cv::IMREAD_COLOR);
        if (image.empty()) {
            // One corrupt picture must not kill the whole batch import:
            // skip and record.
            skipped_.push_back(name);
            continue;
        }

        RawImage frame;
        frame.image = image;
        frame.source = name;
        frame.index = static_cast<int>(nextIndex_) - 1;
        return frame;
    }
    return std::nullopt;
}

std::string FileImportSource::describe() const
{
    return "import of " + directory_;
}

int FileImportSource::skippedFileCount() const
{
    return static_cast<int>(skipped_.size());
}

const std::vector<std::string>& FileImportSource::skippedFiles() const
{
    return skipped_;
}

} // namespace exam_scanner::capture
