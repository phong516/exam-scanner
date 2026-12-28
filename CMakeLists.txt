cmake_minimum_required(VERSION 3.22)

project(ExamScanner
    VERSION 0.1.0
    DESCRIPTION "Desktop application for scanning and grading exam answer sheets"
    LANGUAGES CXX
)

# ---------------------------------------------------------------------------
# Global build settings
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(CompilerWarnings)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------

option(EXAM_SCANNER_BUILD_TESTS "Build the test suite" ON)
option(EXAM_SCANNER_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# ---------------------------------------------------------------------------
# Subdirectories
# ---------------------------------------------------------------------------

add_subdirectory(src/core)
add_subdirectory(src/grading)
add_subdirectory(src/imaging)
add_subdirectory(src/recognition)
add_subdirectory(src/capture)
add_subdirectory(src/session)
add_subdirectory(src/export)
add_subdirectory(src/ui)
add_subdirectory(app)

if(EXAM_SCANNER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
