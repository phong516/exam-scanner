# CSV export of results (M7, spec 7.4; ARCHITECTURE.md section 4.8).
#
# Stdlib-only: the module is pure C++17 over core::StudentResult with no
# Qt or OpenCV, so the suite runs with a compiler alone. The directory
# keeps the documented module name `export`; the C++ namespace and CMake
# alias are `exporter` because `export` is a reserved C++ keyword.

add_library(exam_scanner_export STATIC
    include/exam_scanner/exporter/csv_export.hpp
    src/csv_export.cpp
)

add_library(exam_scanner::exporter ALIAS exam_scanner_export)

target_include_directories(exam_scanner_export
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(exam_scanner_export
    PUBLIC
        exam_scanner::core
    PRIVATE
        exam_scanner::warnings
)
