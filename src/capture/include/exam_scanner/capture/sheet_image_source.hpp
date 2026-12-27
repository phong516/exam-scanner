#pragma once

#include <opencv2/core.hpp>

#include <optional>
#include <string>

namespace exam_scanner::capture {

/// One acquired frame, together with where it came from.
///
/// The image is a cv::Mat by design: capture sits below the cv::Mat
/// boundary together with imaging and recognition (see
/// docs/ARCHITECTURE.md); the UI layer never sees this type.
struct RawImage {
    /// 8-bit BGR or grayscale image, as produced by the backend.
    cv::Mat image;
    /// Human-readable origin, e.g. the file path or camera description.
    std::string source;
    /// 0-based enumeration position of this file within the source,
    /// counting files that were skipped because they could not be read.
    int index = 0;
};

/// A source of sheet images (docs/ARCHITECTURE.md section 4.5).
///
/// Implementations are the only code that touches acquisition APIs
/// (camera backends, file import). The rest of the application consumes
/// frames through this interface and never knows which backend is
/// active. `next()` blocks until a frame is available; returning
/// std::nullopt means the source is exhausted (a file import has no more
/// files). Implementations must be deterministic and must not throw for
/// expected failures; backend-specific problems are reported through the
/// backend's own opening/result types.
class ISheetImageSource {
public:
    virtual ~ISheetImageSource() = default;

    /// Returns the next frame, or std::nullopt once the source is
    /// exhausted. Exhaustion is sticky: further calls keep returning
    /// std::nullopt.
    virtual std::optional<RawImage> next() = 0;

    /// Short description of this source, e.g. "import of C:/sheets" or
    /// "Logitech C920". Shown to the user by the UI layer.
    virtual std::string describe() const = 0;
};

} // namespace exam_scanner::capture
