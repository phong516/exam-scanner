#include <exam_scanner/imaging/layout_mapper.hpp>

#include <stdexcept>

namespace exam_scanner::imaging {

LayoutMapper::LayoutMapper(int pageWidth, int pageHeight)
    : width_(pageWidth)
    , height_(pageHeight)
{
    if (pageWidth <= 0 || pageHeight <= 0) {
        throw std::invalid_argument("LayoutMapper page size must be positive");
    }
}

PixelPoint LayoutMapper::toPixel(const NormalizedPoint& point) const noexcept
{
    return PixelPoint{point.x * static_cast<double>(width_), point.y * static_cast<double>(height_)};
}

PixelBubble LayoutMapper::toPixel(const BubbleRegion& bubble) const noexcept
{
    const double width = static_cast<double>(width_);
    const double height = static_cast<double>(height_);
    return PixelBubble{bubble.center.x * width, bubble.center.y * height,
                       bubble.radiusX * width, bubble.radiusY * height};
}

PixelRect LayoutMapper::toPixel(const NormalizedRect& rect) const noexcept
{
    const double width = static_cast<double>(width_);
    const double height = static_cast<double>(height_);
    return PixelRect{rect.x * width, rect.y * height, rect.width * width, rect.height * height};
}

NormalizedPoint LayoutMapper::toNormalized(const PixelPoint& point) const noexcept
{
    return NormalizedPoint{point.x / static_cast<double>(width_), point.y / static_cast<double>(height_)};
}

} // namespace exam_scanner::imaging
