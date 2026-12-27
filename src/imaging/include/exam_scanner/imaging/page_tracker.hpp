#pragma once

#include <opencv2/core.hpp>

#include <deque>
#include <vector>

namespace exam_scanner::imaging {

/// Decision for a presented (deskewed) page (spec 4.1: page tracking).
enum class PageVerdict {
    /// A page that has not been seen before in this session.
    NewPage,
    /// The same page is still in view (or was put back); nothing new.
    SameCurrent,
    /// The page was already processed earlier in the session.
    Duplicate,
    /// Neither clearly the same nor clearly different: the page moved or
    /// changed while in view. The caller must not treat it as new.
    Uncertain,
};

/// Result of PageTracker::consider().
struct PageConsideration {
    PageVerdict verdict = PageVerdict::Uncertain;
    /// Id assigned when the page was first seen; 0 before the first page.
    int pageId = 0;
};

/// Distinguishes newly presented pages from pages already seen or
/// processed, by image similarity of the deskewed pages (spec 4.1:
/// duplicate-page prevention must not rely on a time delay alone).
///
/// Each deskewed page is reduced to a grayscale thumbnail and binarized
/// into an ink mask; pages are compared by the ink-mismatch fraction
/// (the fraction of ink pixels present in only one of the two masks).
/// Two thresholds provide hysteresis: mismatches up to
/// samePageMaxMismatch count as "the same page", mismatches beyond
/// changedPageMinMismatch count as "a different page", and the band in
/// between is Uncertain (a page that moved or was altered while in
/// view). A small ring of processed-page thumbnails is kept so a page
/// presented again after processing is reported as Duplicate.
///
/// Pure image comparison; no camera and no timing. Not thread-safe
/// (the scanning pipeline serializes frames before calling it).
class PageTracker {
public:
    struct Config {
        /// Thumbnail width in pixels (height follows the page aspect).
        /// Large enough that individual marks survive the downscale.
        int thumbnailWidth = 256;
        /// Ink-mismatch fraction at or below this value means "the same
        /// page": the fraction of ink pixels present in only one of the
        /// two pages' ink masks. Measured on synthetic sheets: the same
        /// page with fresh sensor noise mismatches ~0.003; a couple of
        /// altered marks ~0.005 (marks are a small fraction of the total
        /// printed ink, so small edits are conservatively "same page").
        double samePageMaxMismatch = 0.05;
        /// Ink-mismatch fraction at or above this value means "a
        /// different page" (two different sheets mismatch ~0.2).
        double changedPageMinMismatch = 0.12;
        /// How many processed pages are remembered for duplicate checks.
        int memorySize = 8;
    };

    /// Throws std::invalid_argument for an unusable configuration
    /// (a programming error, not an expected failure).
    /// Uses the default configuration.
    PageTracker();
    explicit PageTracker(Config config);

    /// Classifies a deskewed page against the current page and the
    /// processed-page memory. A page confirmed as new becomes the
    /// current page and receives a fresh id.
    PageConsideration consider(const cv::Mat& deskewed);

    /// Marks the current page as processed. Called by the workflow when
    /// a page is complete; from then on, presenting it again yields
    /// Duplicate.
    void markCurrentProcessed();

private:
    cv::Mat makeThumbnail(const cv::Mat& deskewed) const;
    static double meanDifference(const cv::Mat& a, const cv::Mat& b);

    Config config_;
    cv::Mat current_;
    int currentId_ = 0;
    int nextId_ = 1;
    std::deque<cv::Mat> processed_;
    std::deque<int> processedIds_;
};

} // namespace exam_scanner::imaging
