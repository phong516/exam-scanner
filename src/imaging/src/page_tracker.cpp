#include <exam_scanner/imaging/page_tracker.hpp>

#include <opencv2/imgproc.hpp>

#include <cmath>
#include <stdexcept>
#include <utility>

namespace exam_scanner::imaging {
namespace {

bool isValidConfig(const PageTracker::Config& config)
{
    return config.thumbnailWidth >= 8
           && std::isfinite(config.samePageMaxMismatch)
           && config.samePageMaxMismatch >= 0.0
           && config.samePageMaxMismatch <= 1.0
           && std::isfinite(config.changedPageMinMismatch)
           && config.changedPageMinMismatch > config.samePageMaxMismatch
           && config.changedPageMinMismatch <= 1.0
           && config.memorySize >= 1;
}

} // namespace

PageTracker::PageTracker()
    : config_(Config())
{
}

PageTracker::PageTracker(Config config)
    : config_(config)
{
    if (!isValidConfig(config_)) {
        throw std::invalid_argument("invalid page tracker configuration");
    }
}

cv::Mat PageTracker::makeThumbnail(const cv::Mat& deskewed) const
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
    return thumbnail;
}

double PageTracker::meanDifference(const cv::Mat& a, const cv::Mat& b)
{
    if (a.size() != b.size()) {
        return 1.0; // different page geometry: maximally different
    }
    // Ink masks (dark pixels), then the fraction of ink present in only
    // one page. Mark layout is what distinguishes sheets; the paper
    // around it is identical everywhere.
    cv::Mat inkA;
    cv::Mat inkB;
    cv::threshold(a, inkA, 200.0, 255.0, cv::THRESH_BINARY_INV);
    cv::threshold(b, inkB, 200.0, 255.0, cv::THRESH_BINARY_INV);
    cv::Mat exclusive;
    cv::Mat shared;
    cv::bitwise_xor(inkA, inkB, exclusive);
    cv::bitwise_or(inkA, inkB, shared);
    const double mismatch = static_cast<double>(cv::countNonZero(exclusive));
    const double total = static_cast<double>(cv::countNonZero(shared));
    return total > 0.0 ? mismatch / total : 0.0;
}

PageConsideration PageTracker::consider(const cv::Mat& deskewed)
{
    PageConsideration result;
    if (deskewed.empty()) {
        result.verdict = PageVerdict::Uncertain;
        return result;
    }

    const cv::Mat thumbnail = makeThumbnail(deskewed);

    if (!current_.empty()) {
        const double mismatch = meanDifference(thumbnail, current_);
        if (mismatch <= config_.samePageMaxMismatch) {
            result.verdict = PageVerdict::SameCurrent;
            result.pageId = currentId_;
            return result;
        }
        if (mismatch < config_.changedPageMinMismatch) {
            // Same page moved or altered in place: not a new page.
            result.verdict = PageVerdict::Uncertain;
            result.pageId = currentId_;
            return result;
        }
    }

    for (std::size_t i = 0; i < processed_.size(); ++i) {
        if (meanDifference(thumbnail, processed_[i]) <= config_.samePageMaxMismatch) {
            result.verdict = PageVerdict::Duplicate;
            result.pageId = processedIds_[i];
            return result;
        }
    }

    current_ = thumbnail;
    currentId_ = nextId_;
    ++nextId_;
    result.verdict = PageVerdict::NewPage;
    result.pageId = currentId_;
    return result;
}

void PageTracker::markCurrentProcessed()
{
    if (current_.empty()) {
        return;
    }
    processed_.push_back(std::move(current_));
    processedIds_.push_back(currentId_);
    current_.release();
    currentId_ = 0;
    while (static_cast<int>(processed_.size()) > config_.memorySize) {
        processed_.pop_front();
        processedIds_.pop_front();
    }
}

} // namespace exam_scanner::imaging
