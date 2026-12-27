#pragma once

#include <exam_scanner/imaging/sheet_layout.hpp>
#include <exam_scanner/recognition/answer_recognizer.hpp>

#include <opencv2/core.hpp>

namespace exam_scanner::recognition {

/// Tunable constants of the deterministic geometry-based bubble classifier
/// (spec 5: no machine learning, geometry and thresholding only).
///
/// Geometry. Every bubble is resampled into a canonical square ROI of
/// canonicalSize x canonicalSize pixels. The bubble's printed ellipse (the
/// BubbleRegion of the layout) becomes the unit circle r = 1; the ROI covers
/// [-roiScale, +roiScale]^2 in bubble-radius units, so r = 1.6 is the ROI
/// border. All zone radii and thresholds are expressed in those units and are
/// therefore independent of the scan resolution.
///
/// Ink segmentation. The local paper level is the 80th percentile of the
/// blurred ROI histogram. A pixel is dark ink when its gray value is at most
/// max(paperLevel - darkDelta, inkFloor); inkFloor keeps a solid dark fill
/// detectable when the whole ROI is covered by ink and the paper level
/// collapses. A pixel is faint ink when its gray value is at most
/// max(paperLevel - faintDelta, inkFloor).
///
/// Features (measured on the dark-ink mask):
///  - interiorInk: fraction of dark pixels inside r < interiorRadius. The
///    printed outline (at r = 1) is outside this disk.
///  - outerAnnulusInk: fraction of dark pixels in the annulus
///    [outerAnnulusInner, outerAnnulusOuter]. The printed outline ends well
///    below outerAnnulusInner, so this measures ink AROUND the printed
///    bubble - a hand-drawn circle. Unlike radial thickness, it is immune
///    to anti-aliasing and blur inflating the printed outline: a blank
///    bubble scores ~0 regardless of how thick the printed ring looks
///    after resampling.
///  - gapBandInk: fraction of dark pixels in the narrow band
///    [gapBandInner, gapBandOuter] between the printed outline's expected
///    anti-aliased tail and the outer annulus. Catches thin rings drawn
///    tight around the bubble whose ink stays below the outer annulus.
///  - angularCoverage: fraction of angular directions that are mostly ink
///    from the centre to interiorRadius. Separates a fill (covers every
///    direction) from one thick stroke through the centre.
///  - faintInteriorInk: fraction of interior pixels that reach the faint-ink
///    level (calibrated to detect erased pencil ghosts).
///  - cross: two roughly perpendicular straight strokes through the centre
///    that BOTH protrude beyond the printed bubble. crossOrientationCount
///    line probes through the centre are tested: a probe counts as an
///    interior stroke when at least crossInteriorMin of its samples with
///    |t| <= crossInRadius are ink, and as an exterior stroke when at
///    least crossExteriorMin of its samples in [crossOuterInner,
///    crossOuterRadius] are ink on BOTH sides. Two perpendicular (>=
///    crossMinSeparationDegrees apart) interior strokes are a cross only
///    when both also protrude outside the bubble: short interior strokes
///    (erased residuals, a single stray stroke through the bubble) must
///    not read as a cross.
///
/// Decision order (first match wins):
///  1. cross detected (interior + exterior strokes)   -> Crossed
///  2. interiorInk >= filledMinInteriorInk and
///     angularCoverage >= filledMinAngularCoverage -> Filled
///  3. interiorInk <= circleMaxInteriorInk and
///     outerAnnulusInk >= circledMinOuterInk          -> Circled
///  4. interiorInk <= emptyInteriorMax and
///     outerAnnulusInk <= emptyMaxOuterInk and
///     gapBandInk <= emptyMaxGapInk and
///     faintInteriorInk < faintResidualMax    -> Empty
///  5. anything else                                  -> Uncertain
///
/// A crossed-out option overrides a circle or fill on the same option (step 1
/// runs before steps 2 and 3). Anything ambiguous lands on Uncertain; the
/// classifier never guesses (spec 4, spec 5.4).
///
/// Assumptions on the printed sheet: the printed bubble outline is centred
/// on the layout ellipse with a stroke clearly inside the annulus window
/// (validateSheetLayout enforces that no neighbouring bubble intrudes into
/// the ROI box). A hand-drawn ring that exactly retraces the printed
/// outline is measured like a blank bubble under camera warp (its extra
/// gap-band ink is within the warp smear of the outline tail) and is
/// reported as Empty; a ring drawn measurably tighter around the bubble
/// is caught by the gap-band gate and reported as Uncertain.
struct BubbleClassifierConfig {
    /// ROI half-extent in bubble radii (unit-circle space). Must be > 1 so
    /// the whole printed outline plus a surrounding drawn ring are visible;
    /// defaults to imaging::kBubbleRoiScale, the value layout validation
    /// assumes.
    double roiScale = imaging::kBubbleRoiScale;
    /// Square ROI size in pixels.
    int canonicalSize = 80;
    /// Minimum ROI width/height in source-image pixels before recognize()
    /// reports RegionTooSmall.
    double minRoiPixels = 8.0;

    /// Dark ink: at least this many gray levels below the local paper level.
    int darkDelta = 45;
    /// Faint ink: at least this many gray levels below the local paper level.
    int faintDelta = 18;
    /// Gray level that always counts as ink, regardless of the local paper
    /// level (protects solid fills from collapsing the paper estimate).
    int inkFloor = 90;

    /// Interior disk radius (printed outline is at r = 1).
    double interiorRadius = 0.72;
    /// Annulus outside the printed outline in which a hand-drawn circle
    /// shows up. Must start far enough beyond r = 1 that anti-aliased,
    /// blurred printed-outline pixels never reach it, and end inside
    /// roiScale.
    double outerAnnulusInner = 1.18;
    double outerAnnulusOuter = 1.45;
    /// Minimum dark-ink fraction of the annulus for a hand-drawn circle.
    /// A full ring around the bubble covers most of the annulus; a ring
    /// that never closes stays below it.
    double circledMinOuterInk = 0.55;
    /// A circle leaves the interior mostly clean.
    double circleMaxInteriorInk = 0.25;
    /// An empty bubble has an essentially clean interior.
    double emptyInteriorMax = 0.06;
    /// An empty bubble has essentially no ink around the printed outline.
    /// Measured under the simulated camera: warped blanks reach up to
    /// ~0.14 here (warp smear of the outline tail); a tight ring reads
    /// >= 0.26. 0.18 separates both with margin.
    double emptyMaxOuterInk = 0.18;
    /// Gap band between the printed outline's expected anti-aliased tail
    /// and the outer annulus. A blank bubble has only the fading outline
    /// tail there; a thin hand-drawn ring drawn tight around the bubble
    /// (below the outer annulus) shows up as solid ink in this band and
    /// must prevent a confident Empty.
    double gapBandInner = 1.13;
    double gapBandOuter = 1.18;
    /// Ink limit used ONLY for the gap band: this many gray levels below
    /// the local paper level. Deliberately darker than darkDelta so the
    /// printed outline's anti-aliased tail (mid-gray) does not count as
    /// ring ink: measured on the fixtures, a blank bubble scores ~0.35
    /// here while a thin ring scores ~0.6-1.0.
    int gapInkDelta = 80;
    /// Maximum gap-band ink fraction for an empty bubble. Measured on the
    /// fixtures under the simulated camera (warp + noise): blank and a
    /// thin ring retracing the outline score <= 0.61; a thin ring drawn
    /// tight around the bubble scores >= 0.86.
    double emptyMaxGapInk = 0.75;
    /// Faint (erased) interior ink at or above this fraction makes an
    /// otherwise empty bubble Uncertain.
    double faintResidualMax = 0.30;
    /// Interior dark-ink fraction at or above which the bubble counts as Filled.
    double filledMinInteriorInk = 0.60;
    /// Minimum angular coverage for a Filled bubble: a fill covers every
    /// direction from the centre, a single thick stroke through the centre
    /// covers only directions near its own. Keeps a half-fill stroke out
    /// of the Filled class even when resampling inflates its interior ink.
    double filledMinAngularCoverage = 0.80;

    /// Number of line-probe orientations over [0, pi).
    int crossOrientationCount = 12;
    /// Half-length of the interior part of a line probe.
    double crossInRadius = 0.85;
    /// Exterior probe window (must lie inside roiScale).
    double crossOuterInner = 1.05;
    double crossOuterRadius = 1.50;
    /// Step along a line probe (bounded below so the sample count stays
    /// small and the loop indices stay within int range).
    double crossSampleStep = 0.05;
    /// Minimum ink fraction of a probe inside crossInRadius to count as a
    /// stroke through the centre.
    double crossInteriorMin = 0.65;
    /// Minimum ink fraction of a probe's FULL exterior window on BOTH
    /// sides, AND ink at the outermost sample of the window on both
    /// sides, to count as a protruding stroke end. Deliberately high: a
    /// real cross stroke passes through the whole window (fraction near
    /// 1.0, ink right up to the outer end), while a solid fill that
    /// merely extends past the printed outline, or a fill merged with a
    /// surrounding ring, stops part-way (fraction around 0.5-0.8, no ink
    /// at the outer end). Measured on the synthetic fixtures: a real
    /// cross stroke scores 1.0 along its direction; an overfilled fill
    /// scores ~0.78; a fill merged with a ring reaches at most ~0.9 with
    /// no ink at the outermost sample.
    double crossExteriorMin = 0.90;
    /// Minimum angle between two stroke orientations (90 = exactly perpendicular).
    double crossMinSeparationDegrees = 60.0;
    /// Directionality cap: at most this fraction of all probe orientations
    /// may qualify as protruding strokes. A real X concentrates its
    /// protruding ink along two orientations; a solid fill that merges with
    /// a surrounding ring produces qualifying probes in nearly every
    /// direction and must not read as a cross.
    double crossMaxExteriorProbeFraction = 0.5;
};

/// Deterministic bubble recognizer: geometry + thresholding only (spec 5).
///
/// For every question of the layout, in layout order, every option bubble is
/// classified into core::MarkState (Empty, Circled, Filled, Crossed,
/// Uncertain). Expected failures are reported in RecognizeResult::error:
///  - layout fails imaging::validateSheetLayout       -> InvalidLayout
///  - image empty / not 8-bit / unsupported channels  -> InvalidImage
///  - a bubble ROI is smaller than minRoiPixels       -> RegionTooSmall
class GeometryBubbleRecognizer final : public IAnswerRecognizer {
public:
    /// Throws std::invalid_argument when the configuration is unusable
    /// (a programming error, not an expected failure).
    explicit GeometryBubbleRecognizer(BubbleClassifierConfig config = {});

    RecognizeResult recognize(const cv::Mat& deskewed,
                              const imaging::SheetLayout& layout) const override;

    const BubbleClassifierConfig& config() const noexcept { return config_; }

private:
    BubbleClassifierConfig config_;
};

} // namespace exam_scanner::recognition
