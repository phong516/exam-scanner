#include <exam_scanner/core/version.hpp>

namespace exam_scanner::core {

std::string versionString()
{
    return std::to_string(EXAM_SCANNER_VERSION_MAJOR)
        + "." + std::to_string(EXAM_SCANNER_VERSION_MINOR)
        + "." + std::to_string(EXAM_SCANNER_VERSION_PATCH);
}

int versionNumber()
{
    return EXAM_SCANNER_VERSION_MAJOR * 10000
        + EXAM_SCANNER_VERSION_MINOR * 100
        + EXAM_SCANNER_VERSION_PATCH;
}

} // namespace exam_scanner::core
