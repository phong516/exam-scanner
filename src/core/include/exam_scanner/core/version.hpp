#pragma once

#include <string>

namespace exam_scanner::core {

/// Returns the application version as "MAJOR.MINOR.PATCH".
///
/// The value originates from the CMake project() version and is stable for
/// the lifetime of the process.
std::string versionString();

/// Returns the application version as a single comparable integer,
/// MAJOR * 10000 + MINOR * 100 + PATCH (e.g. 0.1.0 -> 100).
int versionNumber();

} // namespace exam_scanner::core
