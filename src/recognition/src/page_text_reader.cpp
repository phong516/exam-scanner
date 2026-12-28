#include <exam_scanner/recognition/page_text_reader.hpp>

#include <exam_scanner/recognition/text_line_detector.hpp>

#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::recognition {
namespace {

OcrError makeError(OcrErrorCode code, std::string message)
{
    OcrError error;
    error.code = code;
    error.message = std::move(message);
    return error;
}

/// Maps a detector error onto the OCR error type, prefixing the message so
/// callers can tell which stage failed.
OcrError fromTextLineError(const TextLineError& error, const std::string& prefix)
{
    OcrErrorCode code = OcrErrorCode::None;
    switch (error.code) {
    case TextLineErrorCode::None:
        code = OcrErrorCode::None;
        break;
    case TextLineErrorCode::ModelDirectoryNotFound:
        code = OcrErrorCode::ModelDirectoryNotFound;
        break;
    case TextLineErrorCode::ModelLoadFailed:
        code = OcrErrorCode::ModelLoadFailed;
        break;
    case TextLineErrorCode::BadInputImage:
        code = OcrErrorCode::BadInputImage;
        break;
    case TextLineErrorCode::InferenceFailed:
        code = OcrErrorCode::InferenceFailed;
        break;
    }
    return makeError(code, prefix + error.message);
}

} // namespace

struct PageTextReader::Impl {
    std::unique_ptr<VietOcrTextRecognizer> recognizer;
    std::unique_ptr<TextLineDetector> detector;
};

PageTextReader::PageTextReader(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

PageTextReader::~PageTextReader() = default;

std::unique_ptr<PageTextReader> PageTextReader::open(const std::string& modelDirectory,
                                                     OcrError& error)
{
    error = OcrError{};

    OcrError recognizerError;
    std::unique_ptr<VietOcrTextRecognizer> recognizer =
        VietOcrTextRecognizer::open(modelDirectory, recognizerError);
    if (recognizer == nullptr) {
        error = std::move(recognizerError);
        return nullptr;
    }

    TextLineError detectorError;
    std::unique_ptr<TextLineDetector> detector = TextLineDetector::open(modelDirectory, detectorError);
    if (detector == nullptr) {
        error = fromTextLineError(detectorError, "text line detection: ");
        if (error.ok()) {
            // The detector only returns nullptr with an error code set; this
            // fallback keeps the failure explicit if that ever changes.
            error = makeError(OcrErrorCode::ModelLoadFailed,
                              "text line detection: the text line detector could not be opened");
        }
        return nullptr;
    }

    auto impl = std::make_unique<Impl>();
    impl->recognizer = std::move(recognizer);
    impl->detector = std::move(detector);
    return std::unique_ptr<PageTextReader>(new PageTextReader(std::move(impl)));
}

PageTextResult PageTextReader::read(const cv::Mat& page) const
{
    PageTextResult result;
    if (!impl_) {
        result.error =
            makeError(OcrErrorCode::InferenceFailed, "the page text reader is not initialized");
        return result;
    }

    const TextLineDetectionResult detection = impl_->detector->detect(page);
    if (!detection.ok()) {
        result.error = fromTextLineError(detection.error, "text line detection: ");
        return result;
    }

    result.lines.reserve(detection.lines.size());
    for (const DetectedTextLine& detected : detection.lines) {
        const cv::Mat crop = page(detected.box);
        const OcrTextResult recognized = impl_->recognizer->recognize(crop);
        if (!recognized.ok()) {
            // Propagate the per-line failure instead of skipping the line.
            result.lines.clear();
            result.error = recognized.error;
            return result;
        }
        PageTextLine line;
        line.box = detected.box;
        line.text = recognized.text;
        line.confidence = recognized.confidence;
        result.lines.push_back(std::move(line));
    }
    return result;
}

} // namespace exam_scanner::recognition
