#include <exam_scanner/imaging/page_tracker.hpp>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace exam_scanner::imaging {
namespace {

/// Ink is darker than the page's own paper level by this many gray levels
/// (the recognizer's darkDelta calibration). The paper level is the 80th
/// percentile of the thumbnail histogram: the page is mostly paper. The
/// limit follows the page's own brightness all the way down (floored at 1
/// only so a pure-black-noise page cannot turn into ink): an unusually
/// dark exposure is still segmented correctly, and a page so dark that
/// nothing is darker than paper-45 simply has no ink left to compare.
constexpr int kPaperPercentile = 80;
constexpr int kInkDelta = 45;
constexpr int kMinInkLimit = 1;

/// Bounded so the percentile accumulation cannot overflow int and the
/// per-frame comparison cost stays proportional to a sane page count.
constexpr int kMaxThumbnailWidth = 4096;
constexpr int kMaxMemorySize = 64;

/// The tracked-region mask is drawn in fixed-point coordinates so the
/// narrow outline-exclusion band stays accurate at thumbnail resolution.
constexpr int kMaskShift = 4;                                // 1/16 pixel
constexpr double kMaskScale = static_cast<double>(1 << kMaskShift);

int toFixed(double value)
{
    return static_cast<int>(std::lround(value * kMaskScale));
}

bool isValidConfig(const PageTracker::Config& config)
{
    return config.thumbnailWidth >= 8
           && config.thumbnailWidth <= kMaxThumbnailWidth
           && std::isfinite(config.samePageMaxMismatch)
           && config.samePageMaxMismatch >= 0.0
           && config.samePageMaxMismatch <= 1.0
           && std::isfinite(config.changedPageMinMismatch)
           && config.changedPageMinMismatch > config.samePageMaxMismatch
           && config.changedPageMinMismatch <= 1.0
           && config.memorySize >= 1
           && config.memorySize <= kMaxMemorySize;
}

/// Draws a filled ellipse (or erases one) in fixed-point coordinates.
void fillEllipse(cv::Mat& mask, const BubbleRegion& bubble, cv::Size size,
                 double radiusScale, double value)
{
    const cv::Point center(toFixed(bubble.center.x * size.width),
                           toFixed(bubble.center.y * size.height));
    const cv::Size axes(toFixed(bubble.radiusX * size.width * radiusScale),
                        toFixed(bubble.radiusY * size.height * radiusScale));
    cv::ellipse(mask, center, axes, 0, 0, 360, cv::Scalar(value), cv::FILLED, cv::LINE_8,
                kMaskShift);
}

} // namespace

PageTracker::PageTracker(const SheetLayout& layout)
    : PageTracker(layout, Config())
{
}

PageTracker::PageTracker(const SheetLayout& layout, Config config)
    : config_(config)
{
    if (!validateSheetLayout(layout).ok()) {
        throw std::invalid_argument("sheet layout fails validation");
    }
    if (!isValidConfig(config_)) {
        throw std::invalid_argument("invalid page tracker configuration");
    }
    for (const QuestionRegion& question : layout.questions) {
        for (const BubbleRegion& option : question.options) {
            bubbles_.push_back(option);
        }
    }
    for (const StudentInfoBox& box : layout.studentInfoBoxes) {
        infoBoxes_.push_back(box.bounds);
    }
}

const cv::Mat& PageTracker::trackedRegionMask(cv::Size size) const
{
    if (regionMask_.size() == size) {
        return regionMask_;
    }
    cv::Mat mask(size, CV_8U, cv::Scalar(0));
    for (const BubbleRegion& bubble : bubbles_) {
        // Exterior annulus plus interior disk, with the printed outline
        // (and its anti-aliasing halo) carved out in between.
        fillEllipse(mask, bubble, size, kTrackedExteriorMaxRadius, 255.0);
        fillEllipse(mask, bubble, size, kTrackedExteriorMinRadius, 0.0);
        fillEllipse(mask, bubble, size, kTrackedInteriorRadius, 255.0);
    }
    for (const NormalizedRect& box : infoBoxes_) {
        const cv::Point topLeft(toFixed(box.x * size.width), toFixed(box.y * size.height));
        const cv::Point bottomRight(toFixed((box.x + box.width) * size.width),
                                    toFixed((box.y + box.height) * size.height));
        cv::rectangle(mask, topLeft, bottomRight, cv::Scalar(255), cv::FILLED, cv::LINE_8,
                      kMaskShift);
    }
    regionMask_ = mask;
    return regionMask_;
}

PageTracker::PageInk PageTracker::pageInk(const cv::Mat& deskewed) const
{
    cv::Mat gray;
    if (deskewed.channels() == 1) {
        gray = deskewed;
    } else {
        cv::cvtColor(deskewed, gray, cv::COLOR_BGR2GRAY);
    }
    const double scale =
        static_cast<double>(config_.thumbnailWidth) / static_cast<double>(gray.cols);
    cv::Mat thumbnail;
    cv::resize(gray, thumbnail,
               cv::Size(config_.thumbnailWidth,
                        std::max(1, static_cast<int>(std::lround(gray.rows * scale)))),
               0.0, 0.0, cv::INTER_AREA);

    // Paper level of this page: the 80th percentile of its histogram, so a
    // darker scan is segmented against its own brightness rather than a
    // fixed gray level (a fixed level marks a dark page entirely as ink).
    std::array<int, 256> histogram{};
    for (int row = 0; row < thumbnail.rows; ++row) {
        const uchar* line = thumbnail.ptr<uchar>(row);
        for (int column = 0; column < thumbnail.cols; ++column) {
            ++histogram[line[column]];
        }
    }
    const std::int64_t total = static_cast<std::int64_t>(thumbnail.rows) * thumbnail.cols;
    std::int64_t accumulated = 0;
    int paperLevel = 255;
    for (int value = 0; value < 256; ++value) {
        accumulated += histogram[value];
        if (accumulated * 100 >= total * kPaperPercentile) {
            paperLevel = value;
            break;
        }
    }
    const int inkLimit = std::max(paperLevel - kInkDelta, kMinInkLimit);

    PageInk ink;
    cv::Mat mask;
    cv::threshold(thumbnail, mask, static_cast<double>(inkLimit), 255.0, cv::THRESH_BINARY_INV);
    cv::bitwise_and(mask, trackedRegionMask(thumbnail.size()), ink.ink);
    // One-pixel dilation, shared by every comparison.
    static const cv::Mat nearKernel =
        cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3));
    cv::dilate(ink.ink, ink.near, nearKernel);
    return ink;
}

double PageTracker::mismatch(const PageInk& a, const PageInk& b) const
{
    if (a.ink.size() != b.ink.size()) {
        return 1.0; // different page geometry: maximally different
    }
    // Ink present in one page with nothing near it in the other. The
    // one-pixel tolerance absorbs the edge flicker of sub-pixel warp
    // jitter between two captures of the same page.
    cv::Mat awayFromB;
    cv::Mat awayFromA;
    cv::bitwise_not(b.near, awayFromB);
    cv::bitwise_not(a.near, awayFromA);
    cv::Mat onlyInA;
    cv::Mat onlyInB;
    cv::bitwise_and(a.ink, awayFromB, onlyInA);
    cv::bitwise_and(b.ink, awayFromA, onlyInB);
    cv::Mat exclusive;
    cv::Mat shared;
    cv::bitwise_or(onlyInA, onlyInB, exclusive);
    cv::bitwise_or(a.ink, b.ink, shared);
    const double total = static_cast<double>(cv::countNonZero(shared));
    if (total <= 0.0) {
        // Neither page has any ink in the tracked regions: no evidence
        // either way, so report the hysteresis-band midpoint (-> Uncertain).
        return 0.5 * (config_.samePageMaxMismatch + config_.changedPageMinMismatch);
    }
    return static_cast<double>(cv::countNonZero(exclusive)) / total;
}

PageConsideration PageTracker::consider(const cv::Mat& deskewed)
{
    PageConsideration result;
    if (deskewed.empty() || deskewed.depth() != CV_8U
        || (deskewed.channels() != 1 && deskewed.channels() != 3
            && deskewed.channels() != 4)) {
        // Nothing usable to compare (no image, or a format the pipeline
        // never produces); reported as no evidence rather than guessing.
        result.verdict = PageVerdict::Uncertain;
        return result;
    }

    const PageInk ink = pageInk(deskewed);

    if (hasCurrent_) {
        const double value = mismatch(ink, current_);
        if (value <= config_.samePageMaxMismatch) {
            result.verdict = PageVerdict::SameCurrent;
            result.pageId = currentId_;
            return result;
        }
        if (value < config_.changedPageMinMismatch) {
            // Same page moved or altered in place: not a new page.
            result.verdict = PageVerdict::Uncertain;
            result.pageId = currentId_;
            return result;
        }
    }

    for (std::size_t i = 0; i < processed_.size(); ++i) {
        const double value = mismatch(ink, processed_[i]);
        if (value <= config_.samePageMaxMismatch) {
            result.verdict = PageVerdict::Duplicate;
            result.pageId = processedIds_[i];
            return result;
        }
        if (value < config_.changedPageMinMismatch) {
            // Resembles a processed page but changed: not confidently a
            // new page either. Conservative: let the caller decide.
            result.verdict = PageVerdict::Uncertain;
            result.pageId = processedIds_[i];
            return result;
        }
    }

    current_ = ink;
    hasCurrent_ = true;
    currentId_ = nextId_;
    ++nextId_;
    result.verdict = PageVerdict::NewPage;
    result.pageId = currentId_;
    return result;
}

bool PageTracker::markCurrentProcessed(int pageId)
{
    if (!hasCurrent_ || currentId_ != pageId) {
        // Nothing current, or a newer page became current in the
        // meantime: a stale completion must not archive the wrong page.
        return false;
    }
    processed_.push_back(std::move(current_));
    processedIds_.push_back(currentId_);
    current_ = PageInk();
    hasCurrent_ = false;
    currentId_ = 0;
    while (static_cast<int>(processed_.size()) > config_.memorySize) {
        processed_.pop_front();
        processedIds_.pop_front();
    }
    return true;
}

} // namespace exam_scanner::imaging
