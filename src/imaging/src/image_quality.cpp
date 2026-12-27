#include <exam_scanner/imaging/image_quality.hpp>

#include <opencv2/imgproc.hpp>

#include <array>
#include <cstddef>

namespace exam_scanner::imaging {
namespace {

cv::Mat toGray8(const cv::Mat& image)
{
    if (image.empty() || image.depth() != CV_8U) {
        return cv::Mat();
    }
    if (image.channels() == 1) {
        return image;
    }
    cv::Mat gray;
    if (image.channels() == 3) {
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);
    } else if (image.channels() == 4) {
        cv::cvtColor(image, gray, cv::COLOR_BGRA2GRAY);
    }
    return gray;
}

int histogramPercentile(const std::array<int, 256>& histogram, double total, double fraction)
{
    if (total <= 0.0) {
        return 0;
    }
    double accumulated = 0.0;
    for (int value = 0; value < 256; ++value) {
        accumulated += static_cast<double>(histogram[static_cast<std::size_t>(value)]);
        if (accumulated >= fraction * total) {
            return value;
        }
    }
    return 255;
}

} // namespace

ImageQuality measureImageQuality(const cv::Mat& image)
{
    ImageQuality quality;
    const cv::Mat gray = toGray8(image);
    if (gray.empty()) {
        return quality;
    }

    cv::Mat laplacian;
    cv::Laplacian(gray, laplacian, CV_64F);
    cv::Scalar laplacianMean;
    cv::Scalar laplacianStdDev;
    cv::meanStdDev(laplacian, laplacianMean, laplacianStdDev);
    quality.sharpness = laplacianStdDev[0] * laplacianStdDev[0];

    quality.meanBrightness = cv::mean(gray)[0];

    std::array<int, 256> histogram{};
    for (int row = 0; row < gray.rows; ++row) {
        const uchar* line = gray.ptr<uchar>(row);
        for (int col = 0; col < gray.cols; ++col) {
            ++histogram[static_cast<std::size_t>(line[col])];
        }
    }
    const double total = static_cast<double>(gray.cols) * static_cast<double>(gray.rows);
    // p1/p99 rather than p5/p95: on an answer sheet the dark content
    // (border, printed bubbles, marks) is only a few percent of all
    // pixels, and a p5/p95 window would report zero contrast for a
    // perfectly usable, mostly-blank page.
    const int low = histogramPercentile(histogram, total, 0.01);
    const int high = histogramPercentile(histogram, total, 0.99);
    quality.contrast = static_cast<double>(high - low);
    return quality;
}

QualityReport assessImageQuality(const cv::Mat& image, const QualityThresholds& thresholds)
{
    QualityReport report;
    report.measured = measureImageQuality(image);
    const ImageQuality& measured = report.measured;
    report.sharpnessOk = measured.sharpness >= thresholds.minSharpness;
    report.brightnessOk = measured.meanBrightness >= thresholds.minMeanBrightness
                          && measured.meanBrightness <= thresholds.maxMeanBrightness;
    report.contrastOk = measured.contrast >= thresholds.minContrast;
    return report;
}

} // namespace exam_scanner::imaging
