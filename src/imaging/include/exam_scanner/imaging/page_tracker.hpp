#pragma once

#include <exam_scanner/imaging/sheet_layout.hpp>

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

/// Radii, in bubble-radius units, of the parts of a bubble whose ink the
/// tracker compares. A bubble's printed outline is identical on every sheet
/// of an exam, so counting it would only dilute the mismatch between two
/// sheets (measured: with the outline counted, two students' 10-question
/// sheets differed by 0.03-0.09, overlapping the 0.00-0.06 of the same page
/// captured twice), and its thin anti-aliased edge flickers under the
/// sub-pixel warp jitter between two frames. The tracker therefore compares
/// only where a student can put ink: the bubble interior (fills, cross
/// strokes) and the exterior annulus (hand-drawn rings, cross protrusions),
/// plus the student-info boxes (handwritten name and class).
inline constexpr double kTrackedInteriorRadius = 0.78;
inline constexpr double kTrackedExteriorMinRadius = 1.20;
/// The exterior annulus reaches the recognizer's probe box, which the layout
/// validation guarantees to be free of neighbouring bubbles.
inline constexpr double kTrackedExteriorMaxRadius = kBubbleRoiScale;

/// Distinguishes newly presented pages from pages already seen or
/// processed, by comparing the ink inside the sheet's student-writable
/// regions (spec 4.1: duplicate-page prevention must not rely on a time
/// delay alone).
///
/// Each deskewed page is reduced to a grayscale thumbnail and binarized
/// into an ink mask (ink = darker than the page's own paper level by 45
/// gray levels, so pages are comparable across exposures). Only ink inside
/// the tracked regions (see the kTracked*Radius constants) is kept. Two
/// pages are compared by their ink-mismatch fraction: ink present in one
/// page with no ink within one pixel in the other (a tolerance to sub-pixel
/// misalignment between two captures of the same page), divided by the
/// ink present in either. Two thresholds provide hysteresis: mismatches up
/// to samePageMaxMismatch count as "the same page", mismatches beyond
/// changedPageMinMismatch count as "a different page", and the band in
/// between is Uncertain. A small ring of processed pages is kept so a page
/// presented again after processing is reported as Duplicate.
///
/// Known limit: two sheets whose marks differ in only one or two answers
/// are physically almost the same image. They are reported Uncertain or
/// Duplicate unless their student-info boxes carry different handwriting;
/// identity-based duplicate detection (student name and class, M6) is the
/// authoritative check once OCR lands.
///
/// Pure image comparison; no camera and no timing. Not thread-safe
/// (the scanning pipeline serializes frames before calling it).
class PageTracker {
public:
    struct Config {
        /// Thumbnail width in pixels (height follows the page aspect). At
        /// 512 a printed bubble is about 12 px across, so the interior and
        /// exterior bands rasterize with under 10% error; at 256 the
        /// excluded outline band is only about one pixel wide.
        int thumbnailWidth = 512;
        /// Ink-mismatch fraction at or below this value means "the same
        /// page". Measured on synthetic sheets through the simulated camera
        /// and the preprocessor: two frames of the same page mismatch at
        /// most 0.005 (pencil fills only) and 0.048 (every mark style,
        /// whose thin rings and strokes flicker most under warp jitter).
        double samePageMaxMismatch = 0.06;
        /// Ink-mismatch fraction at or above this value means "a different
        /// page". Measured: two students' sheets with unrelated answers
        /// mismatch at least 0.26 (10 questions), 0.39 (20) and 0.37 (40);
        /// 10-question sheets differing in one, two or three answers
        /// mismatch 0.10, 0.20 and 0.28, so only the one-answer case is
        /// ambiguous. Longer sheets shrink these figures in proportion
        /// (a 40-question sheet differing in three answers: 0.08).
        double changedPageMinMismatch = 0.12;
        /// How many processed pages are remembered for duplicate checks.
        int memorySize = 8;
    };

    /// Both constructors throw std::invalid_argument when the layout fails
    /// validation or the configuration is unusable (programming errors, not
    /// expected failures).
    /// Uses the default configuration.
    explicit PageTracker(const SheetLayout& layout);
    PageTracker(const SheetLayout& layout, Config config);

    /// Classifies a deskewed page against the current page and the
    /// processed-page memory. A page confirmed as new becomes the
    /// current page and receives a fresh id.
    PageConsideration consider(const cv::Mat& deskewed);

    /// Marks the page with the given id as processed. Called by the
    /// workflow when a page is complete; from then on, presenting it
    /// again yields Duplicate. Only the current page can be archived:
    /// if the id does not identify the current page (because a newer
    /// page became current in the meantime), nothing is archived and
    /// the call returns false, so a stale completion can never archive
    /// the wrong page.
    bool markCurrentProcessed(int pageId);

private:
    /// Ink of one page inside the tracked regions, at thumbnail resolution.
    struct PageInk {
        cv::Mat ink;
        /// `ink` dilated by one pixel: where the other page's ink may lie
        /// under sub-pixel misalignment.
        cv::Mat near;
    };

    /// Thumbnail-sized mask of the tracked regions; (re)built when the
    /// thumbnail size changes.
    const cv::Mat& trackedRegionMask(cv::Size size) const;
    /// Reduces a deskewed page to its tracked ink.
    PageInk pageInk(const cv::Mat& deskewed) const;
    /// Ink-mismatch fraction of two pages; 1.0 when their geometry differs
    /// and the hysteresis-band midpoint when neither page has any ink
    /// (no evidence either way -> Uncertain).
    double mismatch(const PageInk& a, const PageInk& b) const;

    Config config_;
    std::vector<BubbleRegion> bubbles_;
    std::vector<NormalizedRect> infoBoxes_;
    mutable cv::Mat regionMask_;

    PageInk current_;
    bool hasCurrent_ = false;
    int currentId_ = 0;
    int nextId_ = 1;
    std::deque<PageInk> processed_;
    std::deque<int> processedIds_;
};

} // namespace exam_scanner::imaging
