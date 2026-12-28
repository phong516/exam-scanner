#include <exam_scanner/recognition/exam_circle_detector.hpp>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace exam_scanner::recognition {
namespace {

constexpr double kTwoPi = 6.28318530717958647692;

ExamCircleError makeError(ExamCircleErrorCode code, std::string message)
{
    ExamCircleError error;
    error.code = code;
    error.message = std::move(message);
    return error;
}

bool validateImage(const cv::Mat& page, std::string& message)
{
    if (page.empty()) {
        message = "page image is empty";
        return false;
    }
    if (page.depth() != CV_8U) {
        message = "page image is not 8-bit";
        return false;
    }
    if (page.channels() == 1) {
        message = "page image is grayscale; colored-ink separation needs BGR or BGRA";
        return false;
    }
    if (page.channels() != 3 && page.channels() != 4) {
        message = "page image must have 3 (BGR) or 4 (BGRA) channels";
        return false;
    }
    return true;
}

bool boxInsidePage(const cv::Rect& box, const cv::Size& pageSize)
{
    if (box.width <= 0 || box.height <= 0 || box.x < 0 || box.y < 0) {
        return false;
    }
    const long long right = static_cast<long long>(box.x) + static_cast<long long>(box.width);
    const long long bottom = static_cast<long long>(box.y) + static_cast<long long>(box.height);
    return right <= pageSize.width && bottom <= pageSize.height;
}

bool validateLayout(const ExamLayout& layout, const cv::Size& pageSize, std::string& message)
{
    const auto validateQuestion = [&](const ExamQuestionLayout& question) {
        for (const ExamOptionLayout& option : question.options) {
            if (!boxInsidePage(option.box, pageSize)) {
                message = "option " + std::string(1, option.letter) + " of Câu "
                    + std::to_string(question.number) + " box lies outside the page";
                return false;
            }
        }
        return true;
    };
    if (layout.questions.empty() && !layout.hasTrailingQuestion) {
        message = "layout has no questions";
        return false;
    }
    for (const ExamQuestionLayout& question : layout.questions) {
        if (!validateQuestion(question)) {
            return false;
        }
    }
    if (layout.hasTrailingQuestion && !validateQuestion(layout.trailing)) {
        return false;
    }
    return true;
}

cv::Mat toBgr(const cv::Mat& page)
{
    if (page.channels() == 4) {
        cv::Mat bgr;
        cv::cvtColor(page, bgr, cv::COLOR_BGRA2BGR);
        return bgr;
    }
    return page;
}

/// Raw colored-ink mask: a pixel is colored ink when its darkest channel is
/// at most kCircleInkDarkMax (it is dark ink, not paper) AND its channel
/// spread (max - min over B, G, R) is at least kCircleColorSpreadMin (it is
/// colored ink, not black print). This still contains COLORED PRINT (e.g.
/// navy option letters); the print components are removed afterwards.
cv::Mat rawColorInkMask(const cv::Mat& bgr)
{
    cv::Mat mask(bgr.rows, bgr.cols, CV_8UC1, cv::Scalar(0));
    for (int row = 0; row < bgr.rows; ++row) {
        const uchar* source = bgr.ptr<uchar>(row);
        uchar* destination = mask.ptr<uchar>(row);
        for (int column = 0; column < bgr.cols; ++column) {
            const int blue = source[column * 3 + 0];
            const int green = source[column * 3 + 1];
            const int red = source[column * 3 + 2];
            const int maxChannel = std::max(std::max(blue, green), red);
            const int minChannel = std::min(std::min(blue, green), red);
            if (minChannel <= kCircleInkDarkMax
                && maxChannel - minChannel >= kCircleColorSpreadMin) {
                destination[column] = 255;
            }
        }
    }
    return mask;
}

// ---------------------------------------------------------------------------
// Option geometry (shared by ink separation and ring evaluation).
// ---------------------------------------------------------------------------

/// Geometry of one option's detection zones (option box coordinates).
struct OptionZone {
    /// Construction region: where ring evidence is collected, clipped to the
    /// page.
    cv::Rect region;
    /// The printed-glyph zone (print separation): where the printed option
    /// letter sits. Letter-like boxes (width <= 2 heights) are approximately
    /// the letter itself, so their glyph zone is the whole box; line-like
    /// boxes carry the letter in a core-sized zone at the start.
    cv::Rect glyphZone;
    /// The evidence inner zone: ink here is "on the letter itself" and is
    /// not ring evidence (core-based for both box shapes).
    cv::Rect innerZone;
    /// Letter-core centre.
    double centerX = 0.0;
    double centerY = 0.0;
};

int coreWidthPixelsOf(const cv::Rect& box)
{
    const double boxWidth = static_cast<double>(box.width);
    const double boxHeight = static_cast<double>(box.height);
    const double coreWidth =
        std::min(kCircleCoreWidthFraction * boxWidth, kCircleCoreMaxHeightFactor * boxHeight);
    int coreWidthPixels = static_cast<int>(std::lround(coreWidth));
    return std::clamp(coreWidthPixels, 1, box.width);
}

cv::Rect inflatedRect(const cv::Rect& box, double factor)
{
    const double marginX = static_cast<double>(box.width) * (factor - 1.0) * 0.5;
    const double marginY = static_cast<double>(box.height) * (factor - 1.0) * 0.5;
    return cv::Rect(cvRound(static_cast<double>(box.x) - marginX),
                    cvRound(static_cast<double>(box.y) - marginY),
                    box.width + 2 * cvRound(marginX),
                    box.height + 2 * cvRound(marginY));
}

OptionZone computeOptionZone(const cv::Rect& box, const cv::Size& pageSize)
{
    OptionZone zone;
    const double boxWidth = static_cast<double>(box.width);
    const double boxHeight = static_cast<double>(box.height);
    const int coreWidthPixels = coreWidthPixelsOf(box);

    zone.centerX = static_cast<double>(box.x) + static_cast<double>(coreWidthPixels) * 0.5;
    zone.centerY = static_cast<double>(box.y) + boxHeight * 0.5;

    // Evidence inner zone: the core (letter position) inflated about its
    // centre, for both box shapes.
    const double innerHalfWidth =
        static_cast<double>(coreWidthPixels) * kCircleInnerZoneInflate * 0.5;
    const double innerHalfHeight = boxHeight * kCircleInnerZoneInflate * 0.5;
    zone.innerZone =
        cv::Rect(cvRound(zone.centerX - innerHalfWidth), cvRound(zone.centerY - innerHalfHeight),
                 cvRound(innerHalfWidth) * 2, cvRound(innerHalfHeight) * 2);

    // Print-separation glyph zone: the whole box for letter-like boxes, the
    // core square for line-like boxes.
    if (boxWidth <= 2.0 * boxHeight) {
        zone.glyphZone = inflatedRect(box, kCircleInnerZoneInflate);
    } else {
        const int side = box.height;
        zone.glyphZone = inflatedRect(cv::Rect(box.x, box.y, side, side), kCircleInnerZoneInflate);
    }

    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    if (boxWidth <= 2.0 * boxHeight) {
        // Letter-like box (width <= 2 heights, the box is approximately the
        // letter itself): expand the box about its centre.
        const double expandedLeft =
            static_cast<double>(box.x) + boxWidth * (1.0 - kCircleBoxExpand) * 0.5;
        const double expandedTop =
            static_cast<double>(box.y) + boxHeight * (1.0 - kCircleBoxExpand) * 0.5;
        left = std::max(0, static_cast<int>(std::floor(expandedLeft)));
        top = std::max(0, static_cast<int>(std::floor(expandedTop)));
        right =
            std::min(pageSize.width,
                     static_cast<int>(std::ceil(expandedLeft + boxWidth * kCircleBoxExpand)));
        bottom = std::min(pageSize.height,
                          static_cast<int>(std::ceil(expandedTop
                                                     + boxHeight * kCircleBoxExpand)));
    } else {
        // Line-like box (the recognized option line, whose width can span
        // most of the page): a square region about the letter core, sized in
        // line heights - never the line width, so a 1500 px option line does
        // not drag neighbouring options into the region.
        const double halfExtent = kCircleCoreRegionScale * boxHeight * 0.5;
        left = std::max(0, static_cast<int>(std::floor(zone.centerX - halfExtent)));
        top = std::max(0, static_cast<int>(std::floor(zone.centerY - halfExtent)));
        right = std::min(pageSize.width, static_cast<int>(std::ceil(zone.centerX + halfExtent)));
        bottom =
            std::min(pageSize.height, static_cast<int>(std::ceil(zone.centerY + halfExtent)));
    }
    if (right > left && bottom > top) {
        zone.region = cv::Rect(left, top, right - left, bottom - top);
    }
    return zone;
}

/// One printed element of the layout that colored-ink separation must not
/// mistake for student ink.
struct PrintZone {
    cv::Rect box;
    /// Construction region for the ring-like test (options only).
    cv::Rect region;
    double centerX = 0.0;
    double centerY = 0.0;
    /// Options can be circled; markers cannot.
    bool isOption = false;
};

std::vector<PrintZone> printZones(const ExamLayout& layout, const cv::Size& pageSize)
{
    std::vector<PrintZone> zones;
    const auto addQuestion = [&zones, &pageSize](const ExamQuestionLayout& question) {
        PrintZone marker;
        marker.box = question.box;
        marker.isOption = false;
        zones.push_back(marker);
        for (const ExamOptionLayout& option : question.options) {
            const OptionZone optionZone = computeOptionZone(option.box, pageSize);
            PrintZone zone;
            zone.box = optionZone.glyphZone;
            zone.region = optionZone.region;
            zone.centerX = optionZone.centerX;
            zone.centerY = optionZone.centerY;
            zone.isOption = true;
            zones.push_back(zone);
        }
    };
    for (const ExamQuestionLayout& question : layout.questions) {
        addQuestion(question);
    }
    if (layout.hasTrailingQuestion) {
        addQuestion(layout.trailing);
    }
    return zones;
}

/// Per connected component, per option print zone: the angular sectors of
/// the component's annulus ink (inside the option's construction region,
/// outside its glyph zone) and the annulus-ink bounding box. Used for the
/// ring-like exemption of the print classification.
struct ZoneRingStats {
    unsigned int sectorMask = 0;
    int minX = 0;
    int minY = 0;
    int maxX = -1;
    int maxY = -1;
};

using ZoneRingStatsMap = std::unordered_map<int, ZoneRingStats>;

int sectorCountOf(unsigned int sectorMask)
{
    int count = 0;
    for (int sector = 0; sector < kCircleSectorCount; ++sector) {
        if ((sectorMask & (1u << static_cast<unsigned int>(sector))) != 0u) {
            ++count;
        }
    }
    return count;
}

/// Strips printed ink from the raw colored-ink mask. A connected component
/// is student ink (kept) when it is ring-like: its annulus ink covers at
/// least kCircleRingCoverageMin of the sectors around an option's letter
/// core, enclosing it (a hand-drawn ring around that letter - rings cross
/// and merge with the printed letters they surround, and a compact ring can
/// sit entirely inside an option line box). Otherwise the component is
/// print when:
/// 1. its bounding box lies inside an option box or a question-marker box
///    (printed glyph periods, accents and fragments), or
/// 2. at least kPrintComponentInsideFraction of its pixels lie inside the
///    printed glyph zones (each pixel counted once, so overlapping zones do
///    not double-count).
cv::Mat stripPrintedInk(const cv::Mat& rawMask, const std::vector<PrintZone>& zones,
                        const std::vector<cv::Rect>& containerBoxes)
{
    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    const int labelCount =
        cv::connectedComponentsWithStats(rawMask, labels, stats, centroids, 8, CV_32S);
    if (labelCount <= 1) {
        return rawMask.clone();
    }

    const std::size_t zoneCount = zones.size();
    std::vector<std::vector<long long>> insideCount(
        static_cast<std::size_t>(labelCount), std::vector<long long>(zoneCount, 0));
    std::vector<ZoneRingStatsMap> ringStatsByZone(zoneCount);
    const double sectorStep = kTwoPi / static_cast<double>(kCircleSectorCount);

    for (int row = 0; row < rawMask.rows; ++row) {
        const uchar* maskRow = rawMask.ptr<uchar>(row);
        const int* labelRow = labels.ptr<int>(row);
        for (int column = 0; column < rawMask.cols; ++column) {
            if (maskRow[column] == 0) {
                continue;
            }
            const std::size_t label = static_cast<std::size_t>(labelRow[column]);
            bool insideAnyZone = false;
            for (std::size_t index = 0; index < zoneCount; ++index) {
                const PrintZone& zone = zones[index];
                if (column >= zone.box.x && column < zone.box.x + zone.box.width
                    && row >= zone.box.y && row < zone.box.y + zone.box.height) {
                    // Each pixel counts at most once against the print zones
                    // (overlapping zones must not double-count).
                    if (!insideAnyZone) {
                        ++insideCount[label][index];
                        insideAnyZone = true;
                    }
                    continue;
                }
                if (!zone.isOption || zone.region.width <= 0 || zone.region.height <= 0
                    || column < zone.region.x || column >= zone.region.x + zone.region.width
                    || row < zone.region.y || row >= zone.region.y + zone.region.height) {
                    continue;
                }                const double dx = static_cast<double>(column) + 0.5 - zone.centerX;
                const double dy = static_cast<double>(row) + 0.5 - zone.centerY;
                double angle = std::atan2(dy, dx);
                if (angle < 0.0) {
                    angle += kTwoPi;
                }
                int sector = static_cast<int>(angle / sectorStep);
                sector = std::clamp(sector, 0, kCircleSectorCount - 1);
                ZoneRingStats& ringStats = ringStatsByZone[index][labelRow[column]];
                ringStats.sectorMask |= (1u << static_cast<unsigned int>(sector));
                ringStats.minX = ringStats.maxX < 0 ? column : std::min(ringStats.minX, column);
                ringStats.maxX = std::max(ringStats.maxX, column);
                ringStats.minY = ringStats.maxY < 0 ? row : std::min(ringStats.minY, row);
                ringStats.maxY = std::max(ringStats.maxY, row);
            }
        }
    }

    std::vector<char> isPrint(static_cast<std::size_t>(labelCount), 0);
    for (int label = 1; label < labelCount; ++label) {
        const std::size_t labelIndex = static_cast<std::size_t>(label);
        const int area = stats.at<int>(label, cv::CC_STAT_AREA);
        if (area <= 0) {
            continue;
        }
        // Ring-like exemption, FIRST: a component whose annulus ink covers at
        // least kCircleRingCoverageMin of the sectors around an option's
        // letter core, enclosing it, is a hand-drawn ring around that letter
        // (rings cross and merge with the printed letters they surround, and
        // a compact ring can sit entirely inside an option line box). It is
        // never print, whichever print rule it would otherwise match.
        bool ringLike = false;
        for (std::size_t index = 0; index < zoneCount && !ringLike; ++index) {
            const PrintZone& zone = zones[index];
            if (!zone.isOption) {
                continue;
            }
            const auto entry = ringStatsByZone[index].find(label);
            if (entry == ringStatsByZone[index].end()) {
                continue;
            }
            const ZoneRingStats& ringStats = entry->second;
            const double coverage =
                static_cast<double>(sectorCountOf(ringStats.sectorMask))
                / static_cast<double>(kCircleSectorCount);
            const bool encloses = ringStats.maxX >= 0
                && static_cast<double>(ringStats.minX) <= zone.centerX
                && zone.centerX <= static_cast<double>(ringStats.maxX + 1)
                && static_cast<double>(ringStats.minY) <= zone.centerY
                && zone.centerY <= static_cast<double>(ringStats.maxY + 1);
            if (coverage >= kCircleRingCoverageMin && encloses) {
                ringLike = true;
            }
        }
        if (ringLike) {
            continue; // student ink: a hand-drawn ring
        }
        // Rule 1: entirely inside a layout box (option line box or marker
        // box) - a printed glyph, period or fragment.
        const cv::Rect componentBox(stats.at<int>(label, cv::CC_STAT_LEFT),
                                    stats.at<int>(label, cv::CC_STAT_TOP),
                                    stats.at<int>(label, cv::CC_STAT_WIDTH),
                                    stats.at<int>(label, cv::CC_STAT_HEIGHT));
        bool insideContainer = false;
        for (const cv::Rect& container : containerBoxes) {
            if (componentBox.x >= container.x
                && componentBox.y >= container.y
                && componentBox.x + componentBox.width <= container.x + container.width
                && componentBox.y + componentBox.height <= container.y + container.height) {
                insideContainer = true;
                break;
            }
        }
        if (insideContainer) {
            isPrint[labelIndex] = 1;
            continue;
        }
        // Rule 2: mostly inside the printed glyph zones - print.
        long long insideTotal = 0;
        for (std::size_t index = 0; index < zoneCount; ++index) {
            insideTotal += insideCount[labelIndex][index];
        }
        if (static_cast<double>(insideTotal)
            >= kPrintComponentInsideFraction * static_cast<double>(area)) {
            isPrint[labelIndex] = 1;
        }
    }

    cv::Mat studentMask(rawMask.rows, rawMask.cols, CV_8UC1, cv::Scalar(0));
    for (int row = 0; row < rawMask.rows; ++row) {
        const uchar* maskRow = rawMask.ptr<uchar>(row);
        const int* labelRow = labels.ptr<int>(row);
        uchar* destination = studentMask.ptr<uchar>(row);
        for (int column = 0; column < rawMask.cols; ++column) {
            if (maskRow[column] != 0
                && isPrint[static_cast<std::size_t>(labelRow[column])] == 0) {
                destination[column] = 255;
            }
        }
    }
    return studentMask;
}

// ---------------------------------------------------------------------------
// Per-option ring evidence.
// ---------------------------------------------------------------------------

/// Student-ink evidence of one connected component inside one option's
/// construction region. Only ink OUTSIDE the glyph zone counts: printed
/// letter ink, whatever its color, sits in the glyph zone and must not be
/// evidence.
struct ComponentStats {
    int borderPixels = 0;
    int minX = 0;
    int minY = 0;
    int maxX = -1;
    int maxY = -1;
    unsigned int sectorMask = 0;
};

using ComponentMap = std::unordered_map<int, ComponentStats>;

/// Walks the construction region and accumulates, per connected component of
/// the whole-page student-ink mask, the border-zone ink (region minus the
/// glyph zone), its bounding box and the angular-sector bitmask around the
/// letter-core centre.
ComponentMap collectComponents(const OptionZone& zone, const cv::Mat& mask,
                               const cv::Mat& labels)
{
    ComponentMap components;
    if (zone.region.width <= 0 || zone.region.height <= 0) {
        return components;
    }
    const double sectorStep = kTwoPi / static_cast<double>(kCircleSectorCount);
    const int endX = zone.region.x + zone.region.width;
    const int endY = zone.region.y + zone.region.height;
    for (int row = zone.region.y; row < endY; ++row) {
        const uchar* maskRow = mask.ptr<uchar>(row);
        const int* labelRow = labels.ptr<int>(row);
        const double dy = static_cast<double>(row) + 0.5 - zone.centerY;
        for (int column = zone.region.x; column < endX; ++column) {
            if (maskRow[column] == 0) {
                continue;
            }
            const double dx = static_cast<double>(column) + 0.5 - zone.centerX;
            if (column >= zone.innerZone.x && column < zone.innerZone.x + zone.innerZone.width
                && row >= zone.innerZone.y && row < zone.innerZone.y + zone.innerZone.height) {
                continue; // ink on the letter itself: not ring evidence
            }
            ComponentStats& stats = components[labelRow[column]];
            ++stats.borderPixels;
            if (stats.borderPixels == 1) {
                stats.minX = column;
                stats.maxX = column;
                stats.minY = row;
                stats.maxY = row;
            } else {
                stats.minX = std::min(stats.minX, column);
                stats.maxX = std::max(stats.maxX, column);
                stats.minY = std::min(stats.minY, row);
                stats.maxY = std::max(stats.maxY, row);
            }
            double angle = std::atan2(dy, dx);
            if (angle < 0.0) {
                angle += kTwoPi;
            }
            int sector = static_cast<int>(angle / sectorStep);
            sector = std::clamp(sector, 0, kCircleSectorCount - 1);
            stats.sectorMask |= (1u << static_cast<unsigned int>(sector));
        }
    }
    return components;
}

struct Aggregate {
    int borderPixels = 0;
    bool hasBorderInk = false;
    int minX = 0;
    int minY = 0;
    int maxX = -1;
    int maxY = -1;
    int sectorCount = 0;
    /// Sector count of the largest single connected component. Distributed
    /// unrelated marks must not union into a "ring" (kCircleMinConnectedSectors).
    int maxComponentSectorCount = 0;
};

template <typename IncludePredicate>
Aggregate aggregateComponents(const ComponentMap& components, IncludePredicate include)
{
    Aggregate aggregate;
    unsigned int sectorMask = 0;
    for (const auto& entry : components) {
        if (!include(entry.first)) {
            continue;
        }
        const ComponentStats& stats = entry.second;
        sectorMask |= stats.sectorMask;
        aggregate.maxComponentSectorCount =
            std::max(aggregate.maxComponentSectorCount, sectorCountOf(stats.sectorMask));
        if (stats.borderPixels > 0) {
            if (!aggregate.hasBorderInk) {
                aggregate.hasBorderInk = true;
                aggregate.minX = stats.minX;
                aggregate.minY = stats.minY;
                aggregate.maxX = stats.maxX;
                aggregate.maxY = stats.maxY;
            } else {
                aggregate.minX = std::min(aggregate.minX, stats.minX);
                aggregate.minY = std::min(aggregate.minY, stats.minY);
                aggregate.maxX = std::max(aggregate.maxX, stats.maxX);
                aggregate.maxY = std::max(aggregate.maxY, stats.maxY);
            }
            aggregate.borderPixels += stats.borderPixels;
        }
    }
    aggregate.sectorCount = sectorCountOf(sectorMask);
    return aggregate;
}

struct OptionEvaluation {
    CircledState state = CircledState::NotCircled;
    double ringCoverage = 0.0;
};

/// Decision from aggregated evidence: fewer than kCircleMinInkPixels
/// border-zone pixels means nothing marked; otherwise a confident ring
/// requires ringCoverage >= kCircleRingCoverageMin AND the border-ink
/// bounding box covering the letter-core centre; anything else with ink is
/// Uncertain.
OptionEvaluation evaluateAggregate(const Aggregate& aggregate, const OptionZone& zone)
{
    OptionEvaluation evaluation;
    evaluation.ringCoverage =
        static_cast<double>(aggregate.sectorCount) / static_cast<double>(kCircleSectorCount);
    if (aggregate.borderPixels < kCircleMinInkPixels) {
        evaluation.state = CircledState::NotCircled;
        return evaluation;
    }
    const bool encloses = aggregate.hasBorderInk
        && static_cast<double>(aggregate.minX) <= zone.centerX
        && zone.centerX <= static_cast<double>(aggregate.maxX + 1)
        && static_cast<double>(aggregate.minY) <= zone.centerY
        && zone.centerY <= static_cast<double>(aggregate.maxY + 1);
    if (encloses && evaluation.ringCoverage >= kCircleRingCoverageMin
        && aggregate.maxComponentSectorCount >= kCircleMinConnectedSectors) {
        evaluation.state = CircledState::Circled;
    } else {
        evaluation.state = CircledState::Uncertain;
    }
    return evaluation;
}

struct OptionResult {
    char letter = 0;
    OptionEvaluation evaluation;
    bool confident = false;
};

/// Evaluates every option of every question of the layout in two phases.
///
/// Phase 1 computes each option's ring evidence and marks the confident
/// rings. Phase 2 evaluates every option with neighbour attribution at
/// LAYOUT scope: a hand-drawn ring is large relative to the row pitch of
/// printed options, so an adjacent option's ring (even of ANOTHER question)
/// can reach into this option's construction region. Such a ring is one
/// connected component that confidently encircles the NEIGHBOUR's letter
/// core; ink of components belonging to any confident ring is ignored when
/// evaluating other options. Stray marks that belong to no confident ring
/// are never ignored and surface as Uncertain.
class LayoutEvaluation {
public:
    explicit LayoutEvaluation(const std::vector<const ExamQuestionLayout*>& questions,
                              const cv::Mat& studentMask, const cv::Mat& labels)
        : studentMask_(studentMask), labels_(labels)
    {
        const cv::Size pageSize(studentMask.cols, studentMask.rows);
        for (const ExamQuestionLayout* question : questions) {
            std::vector<OptionResult> optionResults;
            for (const ExamOptionLayout& option : question->options) {
                OptionResult optionResult;
                optionResult.letter = option.letter;
                zones_.push_back(computeOptionZone(option.box, pageSize));
                components_.push_back(collectComponents(zones_.back(), studentMask_, labels_));
                const Aggregate all = aggregateComponents(components_.back(), includeAllLabels);
                optionResult.confident =
                    evaluateAggregate(all, zones_.back()).state == CircledState::Circled;
                optionResults.push_back(optionResult);
            }
            results_.push_back(std::move(optionResults));
        }
        std::size_t flat = 0;
        for (const std::vector<OptionResult>& questionResults : results_) {
            for (const OptionResult& optionResult : questionResults) {
                if (optionResult.confident) {
                    confidentFlat_.push_back(flat);
                }
                ++flat;
            }
        }
    }

    /// Evaluates question `questionIndex`'s options (letter order preserved).
    std::vector<OptionResult> evaluateQuestion(std::size_t questionIndex) const
    {
        std::vector<OptionResult> evaluated = results_[questionIndex];
        std::size_t optionIndex = 0;
        std::size_t flatIndex = flatIndexOf(questionIndex);
        for (OptionResult& optionResult : evaluated) {
            const OptionZone& zone = zones_[flatIndex + optionIndex];
            const ComponentMap& components = components_[flatIndex + optionIndex];
            if (optionResult.confident) {
                optionResult.evaluation = evaluateAggregate(
                    aggregateComponents(components, includeAllLabels), zone);
            } else {
                const auto include = [this](int label) {
                    for (std::size_t confidentIndex : confidentFlat_) {
                        if (components_[confidentIndex].find(label)
                            != components_[confidentIndex].end()) {
                            return false;
                        }
                    }
                    return true;
                };
                optionResult.evaluation =
                    evaluateAggregate(aggregateComponents(components, include), zone);
                // A sibling component that belongs to a confident ring is
                // ignored for this option - but only while it grazes this
                // region. If the excluded ink SPANS this option's letter
                // core, this letter carries connected pen ink of its own
                // (e.g. a partial ring sharing a stroke with the
                // neighbour's full ring): the option stays Uncertain
                // instead of silently becoming NotCircled (never guess).
                // Ink that merely passes through the region without
                // surrounding the letter (a neighbouring ring grazing the
                // region edge) does not resurrect uncertainty.
                if (optionResult.evaluation.state == CircledState::NotCircled) {
                    int excludedBorderPixels = 0;
                    bool excludedSpansCore = false;
                    int minX = 0;
                    int minY = 0;
                    int maxX = -1;
                    int maxY = -1;
                    for (const auto& entry : components) {
                        if (include(entry.first)) {
                            continue;
                        }
                        const ComponentStats& stats = entry.second;
                        excludedBorderPixels += stats.borderPixels;
                        if (stats.borderPixels > 0) {
                            if (maxX < 0) {
                                minX = stats.minX;
                                minY = stats.minY;
                                maxX = stats.maxX;
                                maxY = stats.maxY;
                            } else {
                                minX = std::min(minX, stats.minX);
                                minY = std::min(minY, stats.minY);
                                maxX = std::max(maxX, stats.maxX);
                                maxY = std::max(maxY, stats.maxY);
                            }
                        }
                    }
                    if (maxX >= 0) {
                        excludedSpansCore = static_cast<double>(minX) <= zone.centerX
                            && zone.centerX <= static_cast<double>(maxX + 1)
                            && static_cast<double>(minY) <= zone.centerY
                            && zone.centerY <= static_cast<double>(maxY + 1);
                    }
                    if (excludedBorderPixels >= kCircleMinInkPixels && excludedSpansCore) {
                        optionResult.evaluation.state = CircledState::Uncertain;
                    }
                }
            }
            ++optionIndex;
        }
        return evaluated;
    }

private:
    static bool includeAllLabels(int) { return true; }

    std::size_t flatIndexOf(std::size_t questionIndex) const
    {
        std::size_t flat = 0;
        for (std::size_t index = 0; index < questionIndex; ++index) {
            flat += results_[index].size();
        }
        return flat;
    }

    const cv::Mat& studentMask_;
    const cv::Mat& labels_;
    std::vector<OptionZone> zones_;
    std::vector<ComponentMap> components_;
    std::vector<std::vector<OptionResult>> results_;
    std::vector<std::size_t> confidentFlat_;
};

struct SeparatedInk {
    /// Student ink only (printed colored components removed).
    cv::Mat studentMask;
    /// Connected-component labels of the RAW colored-ink mask (labels stay
    /// valid for the student mask: its pixels are a subset).
    cv::Mat labels;
};

SeparatedInk separateInk(const cv::Mat& page, const ExamLayout& layout, ExamCircleError& error)
{
    SeparatedInk result;
    std::string message;
    if (!validateImage(page, message)) {
        error = makeError(ExamCircleErrorCode::BadInputImage, std::move(message));
        return result;
    }
    if (!validateLayout(layout, page.size(), message)) {
        error = makeError(ExamCircleErrorCode::BadLayout, std::move(message));
        return result;
    }
    const cv::Mat bgr = toBgr(page);
    const cv::Mat rawMask = rawColorInkMask(bgr);
    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    cv::connectedComponentsWithStats(rawMask, labels, stats, centroids, 8, CV_32S);

    // Container boxes for the print rule: every option line box (slightly
    // inflated) and every marker box.
    std::vector<cv::Rect> containers;
    const auto addContainers = [&containers](const ExamQuestionLayout& question) {
        containers.push_back(question.box);
        for (const ExamOptionLayout& option : question.options) {
            const int marginX = std::max(1, static_cast<int>(
                0.05 * static_cast<double>(option.box.width)));
            const int marginY = std::max(1, static_cast<int>(
                0.05 * static_cast<double>(option.box.height)));
            containers.push_back(cv::Rect(option.box.x - marginX, option.box.y - marginY,
                                          option.box.width + 2 * marginX,
                                          option.box.height + 2 * marginY));
        }
    };
    for (const ExamQuestionLayout& question : layout.questions) {
        addContainers(question);
    }
    if (layout.hasTrailingQuestion) {
        addContainers(layout.trailing);
    }

    result.studentMask = stripPrintedInk(rawMask, printZones(layout, page.size()), containers);
    result.labels = std::move(labels);
    return result;
}

} // namespace

cv::Mat buildStudentInkMask(const cv::Mat& page, const ExamLayout& layout,
                            ExamCircleError& error)
{
    error = ExamCircleError{};
    const SeparatedInk ink = separateInk(page, layout, error);
    if (!error.ok()) {
        return cv::Mat();
    }
    return ink.studentMask;
}

ExamCircleResult detectCircledAnswers(const cv::Mat& page, const ExamLayout& layout,
                                      ExamCircleError& error)
{
    error = ExamCircleError{};
    ExamCircleResult result;

    const SeparatedInk ink = separateInk(page, layout, error);
    if (!error.ok()) {
        result.error = error;
        return result;
    }

    std::vector<const ExamQuestionLayout*> questions;
    for (const ExamQuestionLayout& question : layout.questions) {
        questions.push_back(&question);
    }
    if (layout.hasTrailingQuestion) {
        questions.push_back(&layout.trailing);
    }
    const LayoutEvaluation evaluation(questions, ink.studentMask, ink.labels);

    const auto evaluateInto = [&](const ExamQuestionLayout& question,
                                  std::size_t questionIndex, ExamQuestionCircles& circles,
                                  bool& uncertain) {
        circles.number = question.number;
        int circledCount = 0;
        int uncertainCount = 0;
        const std::vector<OptionResult> options = evaluation.evaluateQuestion(questionIndex);
        for (const OptionResult& option : options) {
            ExamOptionCircle circle;
            circle.letter = option.letter;
            circle.state = option.evaluation.state;
            circle.ringCoverage = option.evaluation.ringCoverage;
            if (circle.state == CircledState::Circled) {
                ++circledCount;
            } else if (circle.state == CircledState::Uncertain) {
                ++uncertainCount;
            }
            circles.options.push_back(circle);
        }
        // Conservative aggregation: zero Circled and zero Uncertain is a
        // valid unanswered question; exactly one Circled and no Uncertain is
        // a clean answer; any Uncertain option or more than one Circled
        // option is ambiguous (operator review). Never guess.
        uncertain = uncertainCount > 0 || circledCount > 1;
    };

    for (std::size_t index = 0; index < layout.questions.size(); ++index) {
        ExamQuestionCircles circles;
        bool uncertain = false;
        evaluateInto(layout.questions[index], index, circles, uncertain);
        if (uncertain) {
            result.uncertainQuestions.push_back(layout.questions[index].number);
        }
        result.questions.push_back(std::move(circles));
    }
    if (layout.hasTrailingQuestion) {
        ExamQuestionCircles circles;
        bool uncertain = false;
        evaluateInto(layout.trailing, layout.questions.size(), circles, uncertain);
        result.hasTrailingQuestion = true;
        if (uncertain) {
            result.uncertainQuestions.push_back(layout.trailing.number);
        }
        result.trailing = std::move(circles);
    }
    return result;
}

} // namespace exam_scanner::recognition
