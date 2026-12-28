#include <exam_scanner/recognition/text_line_detector.hpp>

#include "onnx_session.hpp"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace exam_scanner::recognition {
namespace {

// ---------------------------------------------------------------------------
// Preprocessing constants (PaddleOCR/RapidOCR DB detection defaults).
// ---------------------------------------------------------------------------

/// Longest side of the page after downscaling. Pages larger than this are
/// scaled down so their longest side is exactly this length. Matches the
/// upstream limit_side_len = 960.
constexpr int kMaxInputSide = 960;
/// Both input dimensions are rounded up to a multiple of the network stride.
constexpr int kInputStride = 32;
/// Per-channel mean of the normalization, applied after scaling pixels to
/// [0, 1]. The image is fed as RGB.
constexpr float kChannelMean[3] = {0.485f, 0.456f, 0.406f};
/// Per-channel standard deviation of the normalization (RGB).
constexpr float kChannelStd[3] = {0.229f, 0.224f, 0.225f};

// ---------------------------------------------------------------------------
// DB post-processing constants (upstream README, tuned for Vietnamese).
// ---------------------------------------------------------------------------

/// Probability threshold that turns the detector's probability map into a
/// binary foreground map (thresh in the DB post-processor).
constexpr double kBinaryThreshold = 0.3;
/// Minimum mean probability over a connected component for it to be kept
/// (box_thresh in the DB post-processor).
constexpr double kBoxScoreThreshold = 0.5;
/// Expansion of each detected box as a multiple of area / perimeter
/// (unclip_ratio in the DB post-processor).
constexpr double kUnclipRatio = 2.0;
/// Connected components with fewer pixels than this are treated as noise.
constexpr int kMinComponentArea = 16;
/// An output outside [0, 1] marks raw logits (i.e. the graph does not include
/// the sigmoid): valid probability maps can never be negative or exceed one.
/// A sigmoid is applied to logits before thresholding.
constexpr float kProbabilityUpperBound = 1.0f + 1e-3f;
constexpr float kProbabilityLowerBound = -1e-3f;

std::string joinPath(const std::string& directory, const char* name)
{
    if (directory.empty()) {
        return std::string(name);
    }
    const char last = directory.back();
    if (last == '/' || last == '\\') {
        return directory + name;
    }
    return directory + "/" + name;
}

bool fileExists(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    return file.good();
}

bool directoryExists(const std::string& path)
{
    std::error_code error;
    const bool exists = std::filesystem::is_directory(path, error);
    return exists && !error;
}

TextLineError makeError(TextLineErrorCode code, std::string message)
{
    TextLineError error;
    error.code = code;
    error.message = std::move(message);
    return error;
}

/// Converts an 8-bit grayscale/BGR/BGRA image to RGB. Returns false for any
/// other channel count.
bool convertToRgb(const cv::Mat& page, cv::Mat& rgb)
{
    switch (page.channels()) {
    case 1:
        cv::cvtColor(page, rgb, cv::COLOR_GRAY2RGB);
        return true;
    case 3:
        cv::cvtColor(page, rgb, cv::COLOR_BGR2RGB);
        return true;
    case 4:
        cv::cvtColor(page, rgb, cv::COLOR_BGRA2RGB);
        return true;
    default:
        return false;
    }
}

struct PreprocessedPage {
    /// Normalized float32 NCHW blob, shape {1, 3, height, width}.
    std::vector<float> blob;
    int width = 0;
    int height = 0;
    /// Original-to-input scale per axis, used to map boxes back to the page.
    double scaleX = 1.0;
    double scaleY = 1.0;
};

/// Scales the RGB page to the detector geometry (longest side <= 960, both
/// dimensions rounded up to a multiple of 32), normalizes it and lays it out
/// as float32 NCHW. Returns false with `error` filled when the geometry is
/// unusable.
bool preprocessRgb(const cv::Mat& rgb, PreprocessedPage& preprocessed, std::string& error)
{
    const int originalWidth = rgb.cols;
    const int originalHeight = rgb.rows;

    double ratio = 1.0;
    const int longestSide = std::max(originalWidth, originalHeight);
    if (longestSide > kMaxInputSide) {
        ratio = static_cast<double>(kMaxInputSide) / static_cast<double>(longestSide);
    }
    const int scaledWidth =
        std::max(1, static_cast<int>(std::lround(static_cast<double>(originalWidth) * ratio)));
    const int scaledHeight =
        std::max(1, static_cast<int>(std::lround(static_cast<double>(originalHeight) * ratio)));
    const int inputWidth = ((scaledWidth + kInputStride - 1) / kInputStride) * kInputStride;
    const int inputHeight = ((scaledHeight + kInputStride - 1) / kInputStride) * kInputStride;
    if (inputWidth <= 0 || inputHeight <= 0) {
        error = "computed an invalid input geometry";
        return false;
    }

    cv::Mat resized;
    if (inputWidth == originalWidth && inputHeight == originalHeight) {
        resized = rgb;
    } else {
        cv::resize(rgb, resized, cv::Size(inputWidth, inputHeight), 0.0, 0.0, cv::INTER_LINEAR);
    }
    if (resized.empty() || resized.type() != CV_8UC3) {
        error = "resize produced an unexpected image";
        return false;
    }

    const int width = resized.cols;
    const int height = resized.rows;
    const std::size_t planeSize =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    preprocessed.blob.assign(planeSize * 3, 0.0f);
    for (int y = 0; y < height; ++y) {
        const unsigned char* row = resized.ptr<unsigned char>(y);
        const std::size_t rowOffset = static_cast<std::size_t>(y) * static_cast<std::size_t>(width);
        for (int x = 0; x < width; ++x) {
            const std::size_t pixel = rowOffset + static_cast<std::size_t>(x);
            const std::size_t source = static_cast<std::size_t>(x) * 3;
            for (int channel = 0; channel < 3; ++channel) {
                const std::size_t channelIndex = static_cast<std::size_t>(channel);
                const float value = static_cast<float>(row[source + channelIndex]) / 255.0f;
                preprocessed.blob[channelIndex * planeSize + pixel] =
                    (value - kChannelMean[channelIndex]) / kChannelStd[channelIndex];
            }
        }
    }
    preprocessed.width = width;
    preprocessed.height = height;
    preprocessed.scaleX =
        static_cast<double>(originalWidth) / static_cast<double>(width);
    preprocessed.scaleY =
        static_cast<double>(originalHeight) / static_cast<double>(height);
    return true;
}

/// Turns the detector's {1,1,H,W} probability map into sorted axis-aligned
/// boxes in the original page coordinates (DB post-processing).
bool extractLines(std::vector<float>& probability, int width, int height,
                  const PreprocessedPage& preprocessed, const cv::Size& originalSize,
                  std::vector<DetectedTextLine>& lines, std::string& error)
{
    const std::size_t planeSize =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (probability.size() != planeSize) {
        error = "detector returned a probability map with an unexpected size";
        return false;
    }

    // The exported graph normally includes the sigmoid, so the map is
    // already in [0, 1]. Any value outside that range (including negative
    // values, which probabilities can never take) marks a raw-logits output
    // and a sigmoid is applied as a fallback.
    float minimum = probability.empty() ? 0.0f : probability[0];
    float maximum = probability.empty() ? 0.0f : probability[0];
    for (const float value : probability) {
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
    }
    if (maximum > kProbabilityUpperBound || minimum < kProbabilityLowerBound) {
        for (float& value : probability) {
            const double exponent = -static_cast<double>(value);
            value = static_cast<float>(1.0 / (1.0 + std::exp(exponent)));
        }
    }

    const cv::Mat probabilityMap(height, width, CV_32FC1, probability.data());
    cv::Mat binary;
    cv::compare(probabilityMap, kBinaryThreshold, binary, cv::CMP_GT);

    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    const int labelCount =
        cv::connectedComponentsWithStats(binary, labels, stats, centroids, 8, CV_32S);

    lines.clear();
    for (int label = 1; label < labelCount; ++label) {
        const int componentArea = stats.at<int>(label, cv::CC_STAT_AREA);
        if (componentArea < kMinComponentArea) {
            continue;
        }

        // Candidate box: the minimum-area rectangle over the component's
        // pixels (upstream boxes_from_bitmap).
        const cv::Mat componentMask = (labels == label);
        std::vector<cv::Point> points;
        cv::findNonZero(componentMask, points);
        if (points.empty()) {
            continue;
        }
        const cv::RotatedRect rectangle = cv::minAreaRect(points);
        const double rectangleWidth = static_cast<double>(rectangle.size.width);
        const double rectangleHeight = static_cast<double>(rectangle.size.height);
        const double perimeter = 2.0 * (rectangleWidth + rectangleHeight);
        if (perimeter <= 0.0) {
            continue;
        }

        // Box score: mean probability over the filled candidate rectangle.
        // Upstream scores the candidate box, not only the thresholded
        // foreground pixels; scoring only foreground pixels would inflate
        // the score of sparse noise and pass it.
        cv::Point2f candidateCorners[4];
        rectangle.points(candidateCorners);
        std::vector<std::vector<cv::Point>> candidatePolygon(1);
        candidatePolygon[0].reserve(4);
        for (int corner = 0; corner < 4; ++corner) {
            candidatePolygon[0].push_back(
                cv::Point(cvRound(candidateCorners[corner].x), cvRound(candidateCorners[corner].y)));
        }
        cv::Mat boxMask = cv::Mat::zeros(height, width, CV_8UC1);
        cv::fillPoly(boxMask, candidatePolygon, 255);
        const double score = cv::mean(probabilityMap, boxMask)[0];
        if (score < kBoxScoreThreshold) {
            continue;
        }

        // Unclip: expand the rotated rectangle on all sides by
        // rectangleArea * unclip_ratio / perimeter (upstream geometry —
        // the rectangle's area, not the sparser component area).
        const double rectangleArea = rectangleWidth * rectangleHeight;
        const double offset = rectangleArea * kUnclipRatio / perimeter;
        const cv::RotatedRect expanded(
            rectangle.center,
            cv::Size2f(static_cast<float>(rectangleWidth + 2.0 * offset),
                       static_cast<float>(rectangleHeight + 2.0 * offset)),
            rectangle.angle);
        cv::Point2f corners[4];
        expanded.points(corners);

        float minimumX = corners[0].x;
        float maximumX = corners[0].x;
        float minimumY = corners[0].y;
        float maximumY = corners[0].y;
        for (int corner = 1; corner < 4; ++corner) {
            minimumX = std::min(minimumX, corners[corner].x);
            maximumX = std::max(maximumX, corners[corner].x);
            minimumY = std::min(minimumY, corners[corner].y);
            maximumY = std::max(maximumY, corners[corner].y);
        }

        // Map back to the original page coordinates and clamp to its bounds.
        const double pageWidth = static_cast<double>(originalSize.width);
        const double pageHeight = static_cast<double>(originalSize.height);
        const double left = std::clamp(static_cast<double>(minimumX) * preprocessed.scaleX,
                                       0.0, pageWidth);
        const double right = std::clamp(static_cast<double>(maximumX) * preprocessed.scaleX,
                                        0.0, pageWidth);
        const double top = std::clamp(static_cast<double>(minimumY) * preprocessed.scaleY,
                                      0.0, pageHeight);
        const double bottom = std::clamp(static_cast<double>(maximumY) * preprocessed.scaleY,
                                         0.0, pageHeight);
        const int x0 = std::clamp(static_cast<int>(std::floor(left)), 0, originalSize.width);
        const int y0 = std::clamp(static_cast<int>(std::floor(top)), 0, originalSize.height);
        const int x1 = std::clamp(static_cast<int>(std::ceil(right)), 0, originalSize.width);
        const int y1 = std::clamp(static_cast<int>(std::ceil(bottom)), 0, originalSize.height);
        if (x1 <= x0 || y1 <= y0) {
            continue;
        }

        DetectedTextLine line;
        line.box = cv::Rect(x0, y0, x1 - x0, y1 - y0);
        line.confidence = score;
        lines.push_back(line);
    }

    std::sort(lines.begin(), lines.end(),
              [](const DetectedTextLine& a, const DetectedTextLine& b) {
                  if (a.box.y != b.box.y) {
                      return a.box.y < b.box.y;
                  }
                  return a.box.x < b.box.x;
              });
    return true;
}

} // namespace

struct TextLineDetector::Impl {
    detail::OnnxModel detector;
};

TextLineDetector::TextLineDetector(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

TextLineDetector::~TextLineDetector() = default;

std::unique_ptr<TextLineDetector> TextLineDetector::open(const std::string& modelDirectory,
                                                         TextLineError& error)
{
    error = TextLineError{};

    if (!directoryExists(modelDirectory)) {
        error = makeError(TextLineErrorCode::ModelDirectoryNotFound,
                          "model directory '" + modelDirectory + "' does not exist");
        return nullptr;
    }

    const std::string modelPath = joinPath(modelDirectory, "det.onnx");
    if (!fileExists(modelPath)) {
        error = makeError(TextLineErrorCode::ModelLoadFailed,
                          "model directory '" + modelDirectory + "' does not contain det.onnx");
        return nullptr;
    }

    auto impl = std::make_unique<Impl>();
    std::string message;
    if (!impl->detector.load(modelPath, message)) {
        error = makeError(TextLineErrorCode::ModelLoadFailed,
                          "failed to load text-line detector model: " + message);
        return nullptr;
    }
    if (impl->detector.inputNames().size() != 1 || impl->detector.outputNames().size() != 1) {
        error = makeError(TextLineErrorCode::ModelLoadFailed,
                          "unexpected detector model signature: expected 1 input and 1 output");
        return nullptr;
    }
    return std::unique_ptr<TextLineDetector>(new TextLineDetector(std::move(impl)));
}

TextLineDetectionResult TextLineDetector::detect(const cv::Mat& page) const
{
    TextLineDetectionResult result;
    if (!impl_) {
        result.error = makeError(TextLineErrorCode::InferenceFailed,
                                 "the text line detector is not initialized");
        return result;
    }
    if (page.empty() || page.depth() != CV_8U
        || (page.channels() != 1 && page.channels() != 3 && page.channels() != 4)) {
        result.error =
            makeError(TextLineErrorCode::BadInputImage,
                      page.empty()
                          ? "page image is empty"
                          : "page image must be an 8-bit grayscale, BGR or BGRA image");
        return result;
    }

    cv::Mat rgb;
    if (!convertToRgb(page, rgb)) {
        result.error = makeError(TextLineErrorCode::BadInputImage,
                                 "page image has an unsupported channel count");
        return result;
    }

    // A uniform page has no ink structure: this is ok() with zero lines,
    // mirroring the recognizer's blank-input convention.
    double minimum = 0.0;
    double maximum = 0.0;
    cv::minMaxLoc(rgb.reshape(1), &minimum, &maximum);
    if (minimum == maximum) {
        return result;
    }

    PreprocessedPage preprocessed;
    std::string message;
    if (!preprocessRgb(rgb, preprocessed, message)) {
        result.error = makeError(TextLineErrorCode::BadInputImage,
                                 "cannot preprocess page image: " + message);
        return result;
    }

    detail::InputTensor input;
    input.name = impl_->detector.inputNames()[0];
    input.type = detail::TensorType::Float32;
    input.shape = {1, 3, preprocessed.height, preprocessed.width};
    input.floatData = std::move(preprocessed.blob);

    std::vector<detail::OutputTensor> outputs;
    if (!impl_->detector.run({input}, impl_->detector.outputNames(), outputs, message)) {
        result.error = makeError(TextLineErrorCode::InferenceFailed,
                                 "detector inference failed: " + message);
        return result;
    }
    if (outputs.size() != 1 || outputs[0].type != detail::TensorType::Float32) {
        result.error =
            makeError(TextLineErrorCode::InferenceFailed, "detector returned unexpected outputs");
        return result;
    }
    if (!outputs[0].shape.empty()
        && (outputs[0].shape.size() != 4
            || outputs[0].shape[2] != static_cast<int64_t>(preprocessed.height)
            || outputs[0].shape[3] != static_cast<int64_t>(preprocessed.width))) {
        result.error = makeError(TextLineErrorCode::InferenceFailed,
                                 "detector returned an unexpected output shape");
        return result;
    }
    if (!extractLines(outputs[0].floatData, preprocessed.width, preprocessed.height, preprocessed,
                      page.size(), result.lines, message)) {
        result.error = makeError(TextLineErrorCode::InferenceFailed, message);
        return result;
    }
    return result;
}

} // namespace exam_scanner::recognition
