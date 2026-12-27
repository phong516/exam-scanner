#pragma once

#include <exam_scanner/imaging/sheet_layout.hpp>

namespace exam_scanner::imaging {

/// Point in continuous pixel coordinates of a page image.
struct PixelPoint {
    double x = 0.0;
    double y = 0.0;
};

/// Rectangle in continuous pixel coordinates of a page image.
struct PixelRect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

/// Ellipse in continuous pixel coordinates of a page image.
struct PixelBubble {
    double centerX = 0.0;
    double centerY = 0.0;
    double radiusX = 0.0;
    double radiusY = 0.0;
};

/// Maps normalized layout coordinates onto the pixels of a concrete page image
/// and back.
///
/// Continuous pixel coordinates are used: (0, 0) is the top-left corner of the
/// image and (pageWidth, pageHeight) the bottom-right corner, so pixel
/// (column i, row j) covers [i, i+1) x [j, j+1). toNormalized() is the exact
/// inverse of toPixel(); converting to pixels and back therefore returns the
/// original coordinates up to floating-point round-off.
class LayoutMapper {
public:
    /// Throws std::invalid_argument when either dimension is not positive
    /// (a programming error, not an expected failure).
    LayoutMapper(int pageWidth, int pageHeight);

    int pageWidth() const noexcept { return width_; }
    int pageHeight() const noexcept { return height_; }

    PixelPoint toPixel(const NormalizedPoint& point) const noexcept;
    PixelBubble toPixel(const BubbleRegion& bubble) const noexcept;
    PixelRect toPixel(const NormalizedRect& rect) const noexcept;

    NormalizedPoint toNormalized(const PixelPoint& point) const noexcept;

private:
    int width_ = 0;
    int height_ = 0;
};

} // namespace exam_scanner::imaging
