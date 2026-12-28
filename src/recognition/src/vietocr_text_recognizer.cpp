#include <exam_scanner/recognition/vietocr_text_recognizer.hpp>

#include "onnx_session.hpp"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace exam_scanner::recognition {
namespace {

/// Fields of vietocr.json this recognizer needs. The schema is fixed (see
/// docs/OCR-EVALUATION.md); numeric fields default to -1 so a missing field
/// is rejected by validation.
struct OcrModelConfig {
    int imageHeight = -1;
    int imageMinWidth = -1;
    int imageMaxWidth = -1;
    int maxSeqLength = -1;
    int sos = -1;
    int eos = -1;
    int offset = -1;
    /// Decoded UTF-8 string of all vocabulary characters.
    std::string vocabUtf8;
    /// Vocabulary split into one UTF-8 byte string per Unicode codepoint, so
    /// `vocabulary[t - offset]` yields the complete character (Vietnamese
    /// letters are multi-byte in UTF-8).
    std::vector<std::string> vocabulary;
};

/// Hand-written parser for the fixed vietocr.json schema. Recognition must
/// not depend on Qt or a JSON library, so this covers exactly what the file
/// contains: a flat JSON object with numeric fields and string fields.
class ConfigParser {
public:
    explicit ConfigParser(const std::string& text) : text_(text) {}

    bool parse(OcrModelConfig& config, std::string& error)
    {
        skipWhitespace();
        if (!consume('{')) {
            return setError(error, "expected a JSON object");
        }
        skipWhitespace();
        if (peek() == '}') {
            ++pos_;
            return setError(error, "the configuration object is empty");
        }

        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key)) {
                return setError(error, "invalid configuration object key");
            }
            skipWhitespace();
            if (!consume(':')) {
                return setError(error, "expected ':' after configuration key '" + key + "'");
            }
            skipWhitespace();

            if (key == "vocab") {
                if (!parseString(config.vocabUtf8)) {
                    return setError(error, "'vocab' must be a JSON string");
                }
            } else if (key == "image_height") {
                if (!parseInt(config.imageHeight)) {
                    return setError(error, "'image_height' must be an integer");
                }
            } else if (key == "image_min_width") {
                if (!parseInt(config.imageMinWidth)) {
                    return setError(error, "'image_min_width' must be an integer");
                }
            } else if (key == "image_max_width") {
                if (!parseInt(config.imageMaxWidth)) {
                    return setError(error, "'image_max_width' must be an integer");
                }
            } else if (key == "max_seq_length") {
                if (!parseInt(config.maxSeqLength)) {
                    return setError(error, "'max_seq_length' must be an integer");
                }
            } else if (key == "sos") {
                if (!parseInt(config.sos)) {
                    return setError(error, "'sos' must be an integer");
                }
            } else if (key == "eos") {
                if (!parseInt(config.eos)) {
                    return setError(error, "'eos' must be an integer");
                }
            } else if (key == "offset") {
                if (!parseInt(config.offset)) {
                    return setError(error, "'offset' must be an integer");
                }
            } else if (!skipValue()) {
                return setError(error, "malformed value for configuration key '" + key + "'");
            }

            skipWhitespace();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == '}') {
                ++pos_;
                break;
            }
            return setError(error, "expected ',' or '}' in the configuration object");
        }

        skipWhitespace();
        if (pos_ != text_.size()) {
            return setError(error, "unexpected trailing characters after the configuration object");
        }
        return true;
    }

private:
    static bool setError(std::string& error, const std::string& message)
    {
        error = message;
        return false;
    }

    /// Next character, or '\0' at end of input.
    char peek() const noexcept
    {
        return pos_ < text_.size() ? text_[pos_] : '\0';
    }

    bool consume(char expected) noexcept
    {
        if (peek() != expected) {
            return false;
        }
        ++pos_;
        return true;
    }

    void skipWhitespace() noexcept
    {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
                break;
            }
            ++pos_;
        }
    }

    bool parseHex4(uint32_t& value)
    {
        if (text_.size() - pos_ < 4) {
            return false;
        }
        uint32_t result = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const char c = text_[pos_ + i];
            uint32_t digit = 0;
            if (c >= '0' && c <= '9') {
                digit = static_cast<uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = static_cast<uint32_t>(c - 'a') + 10u;
            } else if (c >= 'A' && c <= 'F') {
                digit = static_cast<uint32_t>(c - 'A') + 10u;
            } else {
                return false;
            }
            result = (result << 4) | digit;
        }
        pos_ += 4;
        value = result;
        return true;
    }

    static bool appendUtf8(uint32_t codepoint, std::string& out)
    {
        if (codepoint <= 0x7Fu) {
            out.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (codepoint >> 6)));
            out.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        } else if (codepoint <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (codepoint >> 12)));
            out.push_back(static_cast<char>(0x80u | ((codepoint >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        } else if (codepoint <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | (codepoint >> 18)));
            out.push_back(static_cast<char>(0x80u | ((codepoint >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((codepoint >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        } else {
            return false;
        }
        return true;
    }

    /// Parses a JSON string, decoding the escapes into UTF-8.
    bool parseString(std::string& out)
    {
        if (peek() != '"') {
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                if (c < 0x20u) {
                    return false; // raw control character is not valid JSON
                }
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos_ >= text_.size()) {
                return false;
            }
            const char escape = text_[pos_++];
            switch (escape) {
            case '"':
                out.push_back('"');
                break;
            case '\\':
                out.push_back('\\');
                break;
            case '/':
                out.push_back('/');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                uint32_t codepoint = 0;
                if (!parseHex4(codepoint)) {
                    return false;
                }
                if (codepoint >= 0xD800u && codepoint <= 0xDBFFu) {
                    // High surrogate: must be followed by a low surrogate.
                    if (text_.size() - pos_ < 2 || text_[pos_] != '\\' || text_[pos_ + 1] != 'u') {
                        return false;
                    }
                    pos_ += 2;
                    uint32_t low = 0;
                    if (!parseHex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                        return false;
                    }
                    codepoint = 0x10000u + ((codepoint - 0xD800u) << 10) + (low - 0xDC00u);
                } else if (codepoint >= 0xDC00u && codepoint <= 0xDFFFu) {
                    return false; // lone low surrogate
                }
                if (!appendUtf8(codepoint, out)) {
                    return false;
                }
                break;
            }
            default:
                return false;
            }
        }
        return false; // unterminated string
    }

    bool parseInt(int& out)
    {
        skipWhitespace();
        bool negative = false;
        if (peek() == '-') {
            negative = true;
            ++pos_;
        }
        if (peek() < '0' || peek() > '9') {
            return false;
        }
        long long value = 0;
        while (peek() >= '0' && peek() <= '9') {
            value = value * 10 + static_cast<long long>(text_[pos_] - '0');
            if (value > 1000000000LL) {
                return false;
            }
            ++pos_;
        }
        if (peek() == '.' || peek() == 'e' || peek() == 'E') {
            return false; // these fields are integers
        }
        if (negative) {
            value = -value;
        }
        if (value < -2147483647LL || value > 2147483647LL) {
            return false;
        }
        out = static_cast<int>(value);
        return true;
    }

    /// Skips any JSON value; the fixed schema only expects scalars under
    /// unknown keys, but nested values are skipped too for robustness.
    /// A malformed primitive (neither true/false/null nor a number) is
    /// rejected rather than silently accepted.
    bool skipValue()
    {
        skipWhitespace();
        const char c = peek();
        if (c == '"') {
            std::string ignored;
            return parseString(ignored);
        }
        if (c == '{' || c == '[') {
            const char open = c;
            const char close = (c == '{') ? '}' : ']';
            int depth = 0;
            while (pos_ < text_.size()) {
                if (peek() == '"') {
                    std::string ignored;
                    if (!parseString(ignored)) {
                        return false;
                    }
                    continue;
                }
                const char current = text_[pos_++];
                if (current == open) {
                    ++depth;
                } else if (current == close) {
                    --depth;
                    if (depth == 0) {
                        return true;
                    }
                }
            }
            return false;
        }
        const std::size_t start = pos_;
        if (matchLiteral("true") || matchLiteral("false") || matchLiteral("null")) {
            return true;
        }
        // A number: optional sign, digits, optional fraction/exponent.
        if (peek() == '-') {
            ++pos_;
        }
        const std::size_t digits = countDigits();
        if (digits == 0) {
            pos_ = start;
            return false;
        }
        if (peek() == '.') {
            ++pos_;
            if (countDigits() == 0) {
                pos_ = start;
                return false;
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            ++pos_;
            if (peek() == '+' || peek() == '-') {
                ++pos_;
            }
            if (countDigits() == 0) {
                pos_ = start;
                return false;
            }
        }
        return true;
    }

    /// True when the input at the cursor is exactly `literal` (advancing
    /// past it).
    bool matchLiteral(const char* literal)
    {
        const std::size_t length = std::strlen(literal);
        if (text_.size() - pos_ < length) {
            return false;
        }
        if (text_.compare(pos_, length, literal) != 0) {
            return false;
        }
        pos_ += length;
        return true;
    }

    std::size_t countDigits() noexcept
    {
        const std::size_t start = pos_;
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
            ++pos_;
        }
        return pos_ - start;
    }

    const std::string& text_;
    std::size_t pos_ = 0;
};

/// Splits a valid UTF-8 string into one byte string per Unicode codepoint.
bool decodeUtf8Codepoints(const std::string& utf8, std::vector<std::string>& codepoints,
                          std::string& error)
{
    codepoints.clear();
    std::size_t index = 0;
    while (index < utf8.size()) {
        const unsigned char lead = static_cast<unsigned char>(utf8[index]);
        std::size_t length = 0;
        uint32_t codepoint = 0;
        if (lead < 0x80u) {
            length = 1;
            codepoint = lead;
        } else if ((lead & 0xE0u) == 0xC0u) {
            if (lead < 0xC2u) {
                error = "invalid UTF-8 in vocab";
                return false;
            }
            length = 2;
            codepoint = lead & 0x1Fu;
        } else if ((lead & 0xF0u) == 0xE0u) {
            length = 3;
            codepoint = lead & 0x0Fu;
        } else if ((lead & 0xF8u) == 0xF0u) {
            if (lead > 0xF4u) {
                error = "invalid UTF-8 in vocab";
                return false;
            }
            length = 4;
            codepoint = lead & 0x07u;
        } else {
            error = "invalid UTF-8 in vocab";
            return false;
        }

        if (utf8.size() - index < length) {
            error = "truncated UTF-8 sequence in vocab";
            return false;
        }
        for (std::size_t offset = 1; offset < length; ++offset) {
            const unsigned char continuation = static_cast<unsigned char>(utf8[index + offset]);
            if ((continuation & 0xC0u) != 0x80u) {
                error = "invalid UTF-8 continuation byte in vocab";
                return false;
            }
            codepoint = (codepoint << 6) | (continuation & 0x3Fu);
        }
        const bool overlong = (length == 2 && codepoint < 0x80u)
                              || (length == 3 && codepoint < 0x800u)
                              || (length == 4 && codepoint < 0x10000u);
        if (overlong || codepoint > 0x10FFFFu || (codepoint >= 0xD800u && codepoint <= 0xDFFFu)) {
            error = "invalid UTF-8 codepoint in vocab";
            return false;
        }
        codepoints.emplace_back(utf8, index, length);
        index += length;
    }
    if (codepoints.empty()) {
        error = "vocab is empty";
        return false;
    }
    return true;
}

bool loadConfig(const std::string& path, OcrModelConfig& config, std::string& error)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open configuration file: " + path;
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
    if (file.bad()) {
        error = "failed to read configuration file: " + path;
        return false;
    }

    ConfigParser parser(text);
    if (!parser.parse(config, error)) {
        error = "invalid vietocr.json: " + error;
        return false;
    }
    if (config.imageHeight <= 0 || config.imageMinWidth <= 0
        || config.imageMaxWidth < config.imageMinWidth || config.maxSeqLength <= 0
        || config.sos < 0 || config.eos < 0 || config.offset < 0) {
        error = "invalid vietocr.json: missing or out-of-range numeric field";
        return false;
    }
    if (config.vocabUtf8.empty()) {
        error = "invalid vietocr.json: missing or empty vocab";
        return false;
    }
    if (!decodeUtf8Codepoints(config.vocabUtf8, config.vocabulary, error)) {
        error = "invalid vietocr.json: " + error;
        return false;
    }
    return true;
}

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

OcrError makeError(OcrErrorCode code, std::string message)
{
    OcrError error;
    error.code = code;
    error.message = std::move(message);
    return error;
}

/// Crops the line image to its ink bounding box before resizing. The upstream
/// pipeline feeds the recognizer tight crops produced by its text detector;
/// caller-provided lines are full-width regions where the text can occupy
/// only a small fraction of the width. Resizing the whole width shrinks the
/// glyphs to a few pixels and the model hallucinates trailing characters.
/// Otsu segmentation + a small margin reproduces the tight crop without
/// running a detector. Returns false when the image contains no ink at all,
/// including uniform images (an all-black region would otherwise be marked
/// entirely as ink by Otsu and decoded into garbage).
bool cropToInk(const cv::Mat& lineImage, cv::Mat& cropped)
{
    cv::Mat gray;
    switch (lineImage.channels()) {
    case 1:
        gray = lineImage;
        break;
    case 3:
        cv::cvtColor(lineImage, gray, cv::COLOR_BGR2GRAY);
        break;
    case 4:
        cv::cvtColor(lineImage, gray, cv::COLOR_BGRA2GRAY);
        break;
    default:
        return false;
    }

    double minimum = 0.0;
    double maximum = 0.0;
    cv::minMaxLoc(gray, &minimum, &maximum);
    if (minimum == maximum) {
        return false; // uniform image: no ink structure
    }

    cv::Mat inkMask;
    cv::threshold(gray, inkMask, 0.0, 255.0, cv::THRESH_BINARY_INV | cv::THRESH_OTSU);
    const cv::Rect bounds = cv::boundingRect(inkMask);
    if (bounds.width <= 0 || bounds.height <= 0) {
        return false;
    }

    const double imageArea = static_cast<double>(lineImage.cols) * lineImage.rows;
    const double boxArea = static_cast<double>(bounds.width) * bounds.height;
    if (imageArea > 0.0 && boxArea >= 0.98 * imageArea) {
        cropped = lineImage;
        return true;
    }

    const int margin = std::max(2, static_cast<int>(std::lround(0.05 * bounds.height)));
    const int x0 = std::max(0, bounds.x - margin);
    const int y0 = std::max(0, bounds.y - margin);
    const int x1 = std::min(lineImage.cols, bounds.x + bounds.width + margin);
    const int y1 = std::min(lineImage.rows, bounds.y + bounds.height + margin);
    cropped = lineImage(cv::Rect(x0, y0, x1 - x0, y1 - y0)).clone();
    return true;
}

/// PIL-compatible antialiased Lanczos-3 resampling (the upstream reference
/// uses `PIL.Image.resize(..., Image.LANCZOS)`). OpenCV's INTER_LANCZOS4 does
/// not widen the kernel when downscaling, which aliases the 900x80 fixture
/// lines; this scales the filter support by the downscale factor the same
/// way PIL does and keeps a float32 intermediate between the two passes.
struct AxisSamples {
    int ksize = 0;
    std::vector<int> start;
    std::vector<int> count;
    std::vector<double> weights;
};

double sincFilter(double x)
{
    if (x == 0.0) {
        return 1.0;
    }
    constexpr double kPi = 3.14159265358979323846;
    const double px = x * kPi;
    return std::sin(px) / px;
}

double lanczos3Filter(double x)
{
    if (x <= -3.0 || x >= 3.0) {
        return 0.0;
    }
    return sincFilter(x) * sincFilter(x / 3.0);
}

AxisSamples makeAxisSamples(int inputSize, int outputSize)
{
    AxisSamples samples;
    samples.start.assign(static_cast<std::size_t>(outputSize), 0);
    samples.count.assign(static_cast<std::size_t>(outputSize), 0);
    const double scale = static_cast<double>(inputSize) / static_cast<double>(outputSize);
    const double filterScale = scale < 1.0 ? 1.0 : scale;
    const double support = 3.0 * filterScale;
    samples.ksize = static_cast<int>(std::ceil(support)) * 2 + 1;
    samples.weights.assign(static_cast<std::size_t>(outputSize)
                               * static_cast<std::size_t>(samples.ksize),
                           0.0);

    for (int out = 0; out < outputSize; ++out) {
        const double center = (static_cast<double>(out) + 0.5) * scale;
        int first = static_cast<int>(center - support + 0.5);
        if (first < 0) {
            first = 0;
        }
        int last = static_cast<int>(center + support + 0.5);
        if (last > inputSize) {
            last = inputSize;
        }
        const int taps = last > first ? last - first : 0;
        double* weights = &samples.weights[static_cast<std::size_t>(out)
                                            * static_cast<std::size_t>(samples.ksize)];
        double sum = 0.0;
        for (int i = 0; i < taps; ++i) {
            const double weight =
                lanczos3Filter((static_cast<double>(i + first) - center + 0.5) / filterScale);
            weights[i] = weight;
            sum += weight;
        }
        if (sum != 0.0) {
            for (int i = 0; i < taps; ++i) {
                weights[i] /= sum;
            }
        }
        samples.start[out] = first;
        samples.count[out] = taps;
    }
    return samples;
}

unsigned char roundToByte(double value)
{
    double rounded = std::floor(value + 0.5);
    if (rounded < 0.0) {
        rounded = 0.0;
    }
    if (rounded > 255.0) {
        rounded = 255.0;
    }
    return static_cast<unsigned char>(rounded);
}

cv::Mat resizeLanczosRgb(const cv::Mat& rgb, int targetWidth, int targetHeight)
{
    const int inputWidth = rgb.cols;
    const int inputHeight = rgb.rows;
    const AxisSamples horizontal = makeAxisSamples(inputWidth, targetWidth);
    const AxisSamples vertical = makeAxisSamples(inputHeight, targetHeight);

    // Horizontal pass: 8-bit RGB -> float32 RGB.
    std::vector<float> horizontalBuffer(
        static_cast<std::size_t>(inputHeight) * static_cast<std::size_t>(targetWidth) * 3, 0.0f);
    for (int y = 0; y < inputHeight; ++y) {
        const unsigned char* row = rgb.ptr<unsigned char>(y);
        for (int outX = 0; outX < targetWidth; ++outX) {
            const int first = horizontal.start[outX];
            const int taps = horizontal.count[outX];
            const double* weights = &horizontal.weights[static_cast<std::size_t>(outX)
                                                          * static_cast<std::size_t>(horizontal.ksize)];
            double r = 0.0;
            double g = 0.0;
            double b = 0.0;
            for (int i = 0; i < taps; ++i) {
                const unsigned char* pixel = &row[(first + i) * 3];
                const double weight = weights[i];
                r += weight * static_cast<double>(pixel[0]);
                g += weight * static_cast<double>(pixel[1]);
                b += weight * static_cast<double>(pixel[2]);
            }
            const std::size_t index =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(targetWidth)
                 + static_cast<std::size_t>(outX))
                * 3;
            horizontalBuffer[index + 0] = static_cast<float>(r);
            horizontalBuffer[index + 1] = static_cast<float>(g);
            horizontalBuffer[index + 2] = static_cast<float>(b);
        }
    }

    // Vertical pass: float32 RGB -> 8-bit RGB.
    cv::Mat output(targetHeight, targetWidth, CV_8UC3);
    for (int outY = 0; outY < targetHeight; ++outY) {
        const int first = vertical.start[outY];
        const int taps = vertical.count[outY];
        const double* weights = &vertical.weights[static_cast<std::size_t>(outY)
                                                   * static_cast<std::size_t>(vertical.ksize)];
        unsigned char* outRow = output.ptr<unsigned char>(outY);
        for (int x = 0; x < targetWidth; ++x) {
            double r = 0.0;
            double g = 0.0;
            double b = 0.0;
            for (int i = 0; i < taps; ++i) {
                const std::size_t index =
                    (static_cast<std::size_t>(first + i) * static_cast<std::size_t>(targetWidth)
                     + static_cast<std::size_t>(x))
                    * 3;
                const double weight = weights[i];
                r += weight * static_cast<double>(horizontalBuffer[index + 0]);
                g += weight * static_cast<double>(horizontalBuffer[index + 1]);
                b += weight * static_cast<double>(horizontalBuffer[index + 2]);
            }
            outRow[x * 3 + 0] = roundToByte(r);
            outRow[x * 3 + 1] = roundToByte(g);
            outRow[x * 3 + 2] = roundToByte(b);
        }
    }
    return output;
}

/// Converts the line image to RGB, resizes it to the reference geometry and
/// lays it out as float32 NCHW scaled to [0, 1]. Returns false with `error`
/// filled when the geometry is unusable.
bool preprocessLine(const cv::Mat& lineImage, const OcrModelConfig& config,
                    std::vector<float>& blob, std::vector<int64_t>& shape, std::string& error)
{
    cv::Mat rgb;
    switch (lineImage.channels()) {
    case 1:
        cv::cvtColor(lineImage, rgb, cv::COLOR_GRAY2RGB);
        break;
    case 3:
        cv::cvtColor(lineImage, rgb, cv::COLOR_BGR2RGB);
        break;
    case 4:
        cv::cvtColor(lineImage, rgb, cv::COLOR_BGRA2RGB);
        break;
    default:
        error = "unsupported channel count";
        return false;
    }

    // Reference geometry: resize to image_height preserving aspect, round
    // the width up to a multiple of 10, clamp to [image_min_width,
    // image_max_width].
    const double scaledWidth = std::ceil(static_cast<double>(config.imageHeight)
                                         * static_cast<double>(lineImage.cols)
                                         / static_cast<double>(lineImage.rows));
    const double roundedWidth = std::ceil(scaledWidth / 10.0) * 10.0;
    const double clampedWidth = std::clamp(roundedWidth, static_cast<double>(config.imageMinWidth),
                                           static_cast<double>(config.imageMaxWidth));
    const int targetWidth = static_cast<int>(clampedWidth);
    if (targetWidth <= 0) {
        error = "computed an invalid target width";
        return false;
    }

    const cv::Mat resized = resizeLanczosRgb(rgb, targetWidth, config.imageHeight);
    if (resized.empty() || resized.type() != CV_8UC3) {
        error = "resize produced an unexpected image";
        return false;
    }

    const int height = resized.rows;
    const int width = resized.cols;
    const std::size_t planeSize = static_cast<std::size_t>(height) * static_cast<std::size_t>(width);
    blob.assign(planeSize * 3, 0.0f);
    for (int y = 0; y < height; ++y) {
        const unsigned char* row = resized.ptr<unsigned char>(y);
        const std::size_t rowOffset = static_cast<std::size_t>(y) * static_cast<std::size_t>(width);
        for (int x = 0; x < width; ++x) {
            const std::size_t pixel = rowOffset + static_cast<std::size_t>(x);
            const std::size_t source = static_cast<std::size_t>(x) * 3;
            // Channel 0 of the NCHW tensor is R, then G, then B.
            blob[pixel] = static_cast<float>(row[source + 0]) / 255.0f;
            blob[planeSize + pixel] = static_cast<float>(row[source + 1]) / 255.0f;
            blob[2 * planeSize + pixel] = static_cast<float>(row[source + 2]) / 255.0f;
        }
    }

    shape = {1, 3, static_cast<int64_t>(height), static_cast<int64_t>(width)};
    return true;
}

} // namespace

struct VietOcrTextRecognizer::Impl {
    detail::OnnxModel encoder;
    detail::OnnxModel decoder;
    OcrModelConfig config;
};

VietOcrTextRecognizer::VietOcrTextRecognizer(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl))
{
}

VietOcrTextRecognizer::~VietOcrTextRecognizer() = default;

std::unique_ptr<VietOcrTextRecognizer> VietOcrTextRecognizer::open(const std::string& modelDirectory,
                                                                    OcrError& error)
{
    error = OcrError{};

    const std::string configPath = joinPath(modelDirectory, "vietocr.json");
    const std::string encoderPath = joinPath(modelDirectory, "vietocr_encoder.onnx");
    const std::string decoderPath = joinPath(modelDirectory, "vietocr_decoder.onnx");
    if (!fileExists(configPath) || !fileExists(encoderPath) || !fileExists(decoderPath)) {
        error = makeError(OcrErrorCode::ModelDirectoryNotFound,
                          "model directory '" + modelDirectory
                              + "' does not contain vietocr.json, vietocr_encoder.onnx and "
                                "vietocr_decoder.onnx");
        return nullptr;
    }

    OcrModelConfig config;
    std::string message;
    if (!loadConfig(configPath, config, message)) {
        error = makeError(OcrErrorCode::ModelLoadFailed, message);
        return nullptr;
    }

    auto impl = std::make_unique<Impl>();

    if (!impl->encoder.load(encoderPath, message)) {
        error = makeError(OcrErrorCode::ModelLoadFailed,
                          "failed to load encoder model: " + message);
        return nullptr;
    }
    if (impl->encoder.inputNames().size() != 1 || impl->encoder.outputNames().size() != 2) {
        error = makeError(OcrErrorCode::ModelLoadFailed,
                          "unexpected encoder model signature: expected 1 input and 2 outputs");
        return nullptr;
    }

    if (!impl->decoder.load(decoderPath, message)) {
        error = makeError(OcrErrorCode::ModelLoadFailed,
                          "failed to load decoder model: " + message);
        return nullptr;
    }
    if (impl->decoder.inputNames().size() != 3 || impl->decoder.outputNames().size() != 2) {
        error = makeError(OcrErrorCode::ModelLoadFailed,
                          "unexpected decoder model signature: expected 3 inputs and 2 outputs");
        return nullptr;
    }

    impl->config = std::move(config);
    return std::unique_ptr<VietOcrTextRecognizer>(new VietOcrTextRecognizer(std::move(impl)));
}

OcrTextResult VietOcrTextRecognizer::recognize(const cv::Mat& lineImage) const
{
    OcrTextResult result;
    if (!impl_) {
        result.error = makeError(OcrErrorCode::InferenceFailed, "the recognizer is not initialized");
        return result;
    }
    if (lineImage.empty() || lineImage.depth() != CV_8U
        || (lineImage.channels() != 1 && lineImage.channels() != 3
            && lineImage.channels() != 4)) {
        result.error = makeError(OcrErrorCode::BadInputImage,
                                 lineImage.empty()
                                     ? "line image is empty"
                                     : "line image must be an 8-bit grayscale, BGR or BGRA "
                                       "image");
        return result;
    }

    const OcrModelConfig& config = impl_->config;
    std::string message;

    cv::Mat workingImage;
    if (!cropToInk(lineImage, workingImage)) {
        // A blank line image has no ink to recognize. Returning ok() with an
        // empty text and zero confidence reports a legitimate observation;
        // the caller decides whether a blank writable region is acceptable.
        return result;
    }

    std::vector<float> imageBlob;
    std::vector<int64_t> imageShape;
    if (!preprocessLine(workingImage, config, imageBlob, imageShape, message)) {
        result.error = makeError(OcrErrorCode::BadInputImage,
                                 "cannot preprocess line image: " + message);
        return result;
    }

    detail::InputTensor imageTensor;
    imageTensor.name = impl_->encoder.inputNames()[0];
    imageTensor.type = detail::TensorType::Float32;
    imageTensor.shape = std::move(imageShape);
    imageTensor.floatData = std::move(imageBlob);

    std::vector<detail::OutputTensor> encoderOutputs;
    if (!impl_->encoder.run({imageTensor}, impl_->encoder.outputNames(), encoderOutputs,
                            message)) {
        result.error = makeError(OcrErrorCode::InferenceFailed,
                                 "encoder inference failed: " + message);
        return result;
    }
    if (encoderOutputs.size() != 2
        || encoderOutputs[0].type != detail::TensorType::Float32
        || encoderOutputs[1].type != detail::TensorType::Float32) {
        result.error = makeError(OcrErrorCode::InferenceFailed,
                                 "encoder returned unexpected outputs");
        return result;
    }

    // The encoder's outputs are wired in the model's declared order, and the
    // wiring was verified against vietocr_encoder.onnx / vietocr_decoder.onnx
    // by BOTH name and shape: position 0 is "hidden" with shape [-1, 256],
    // matching the decoder's "hidden" input, and position 1 is
    // "encoder_outputs" with shape [-1, -1, 512], matching its
    // "encoder_outputs" input. The decoder's "new_hidden" output has the same
    // [-1, 256] shape as the "hidden" input fed back on the next step.
    std::vector<int64_t> hiddenShape = encoderOutputs[0].shape;
    std::vector<float> hiddenData = std::move(encoderOutputs[0].floatData);
    const std::vector<int64_t> encoderMemoryShape = encoderOutputs[1].shape;
    std::vector<float> encoderMemory = std::move(encoderOutputs[1].floatData);

    const std::vector<std::string>& decoderInputNames = impl_->decoder.inputNames();
    const std::vector<std::string>& decoderOutputNames = impl_->decoder.outputNames();

    std::string text;
    double confidenceTotal = 0.0;
    int emittedTokens = 0;
    int64_t token = static_cast<int64_t>(config.sos);

    for (int step = 0; step < config.maxSeqLength; ++step) {
        // Decoder inputs in the model's declared order:
        // (tgt, hidden, encoder_outputs).
        std::vector<detail::InputTensor> decoderInputs(3);
        decoderInputs[0].name = decoderInputNames[0];
        decoderInputs[0].type = detail::TensorType::Int64;
        decoderInputs[0].shape = {1};
        decoderInputs[0].intData = {token};

        decoderInputs[1].name = decoderInputNames[1];
        decoderInputs[1].type = detail::TensorType::Float32;
        decoderInputs[1].shape = hiddenShape;
        decoderInputs[1].floatData = hiddenData;

        decoderInputs[2].name = decoderInputNames[2];
        decoderInputs[2].type = detail::TensorType::Float32;
        decoderInputs[2].shape = encoderMemoryShape;
        decoderInputs[2].floatData = encoderMemory;

        std::vector<detail::OutputTensor> decoderOutputs;
        if (!impl_->decoder.run(decoderInputs, decoderOutputNames, decoderOutputs, message)) {
            result.error = makeError(OcrErrorCode::InferenceFailed,
                                     "decoder inference failed: " + message);
            return result;
        }
        // Decoder outputs in the model's declared order: ("log_probs",
        // "new_hidden").
        if (decoderOutputs.size() != 2
            || decoderOutputs[0].type != detail::TensorType::Float32
            || decoderOutputs[1].type != detail::TensorType::Float32) {
            result.error = makeError(OcrErrorCode::InferenceFailed,
                                     "decoder returned unexpected outputs");
            return result;
        }

        const detail::OutputTensor& logits = decoderOutputs[0];
        if (logits.floatData.empty()) {
            result.error = makeError(OcrErrorCode::InferenceFailed,
                                     "decoder returned empty logits");
            return result;
        }
        std::size_t rowWidth = logits.floatData.size();
        if (!logits.shape.empty()) {
            const int64_t lastDimension = logits.shape.back();
            if (lastDimension <= 0
                || static_cast<std::size_t>(lastDimension) > logits.floatData.size()) {
                result.error = makeError(OcrErrorCode::InferenceFailed,
                                         "decoder returned logits with an invalid shape");
                return result;
            }
            rowWidth = static_cast<std::size_t>(lastDimension);
        }
        const std::size_t rowStart = logits.floatData.size() - rowWidth;

        std::size_t bestIndex = 0;
        float bestValue = logits.floatData[rowStart];
        for (std::size_t i = 1; i < rowWidth; ++i) {
            const float value = logits.floatData[rowStart + i];
            if (value > bestValue) {
                bestValue = value;
                bestIndex = i;
            }
        }

        // Softmax probability of the winning token (numerically stable: the
        // argmax is the row maximum, so subtracting it is safe).
        double exponentialSum = 0.0;
        const double maximum = static_cast<double>(bestValue);
        for (std::size_t i = 0; i < rowWidth; ++i) {
            exponentialSum += std::exp(static_cast<double>(logits.floatData[rowStart + i]) - maximum);
        }
        const double probability = exponentialSum > 0.0 ? 1.0 / exponentialSum : 0.0;

        const int64_t nextToken = static_cast<int64_t>(bestIndex);
        if (nextToken == static_cast<int64_t>(config.eos)) {
            break;
        }
        if (nextToken < static_cast<int64_t>(config.offset)) {
            result.error = makeError(OcrErrorCode::InferenceFailed,
                                     "decoder produced token id " + std::to_string(nextToken)
                                         + " outside the vocabulary");
            return result;
        }
        const std::size_t vocabularyIndex =
            static_cast<std::size_t>(nextToken - static_cast<int64_t>(config.offset));
        if (vocabularyIndex >= config.vocabulary.size()) {
            result.error = makeError(OcrErrorCode::InferenceFailed,
                                     "decoder produced token id " + std::to_string(nextToken)
                                         + " outside the vocabulary");
            return result;
        }

        text += config.vocabulary[vocabularyIndex];
        confidenceTotal += probability;
        ++emittedTokens;

        hiddenShape = decoderOutputs[1].shape;
        hiddenData = std::move(decoderOutputs[1].floatData);
        token = nextToken;
    }

    result.text = std::move(text);
    result.confidence =
        emittedTokens > 0 ? confidenceTotal / static_cast<double>(emittedTokens) : 0.0;
    return result;
}

int VietOcrTextRecognizer::vocabularySize() const noexcept
{
    if (!impl_) {
        return 0;
    }
    return static_cast<int>(impl_->config.vocabulary.size());
}

} // namespace exam_scanner::recognition
