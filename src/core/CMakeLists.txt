# Core domain library.
#
# Pure C++17, no third-party dependencies. Every other module of the
# application is allowed to depend on this one; core itself depends on
# nothing. See docs/ARCHITECTURE.md for the module map.

add_library(exam_scanner_core STATIC
    src/version.cpp
)

add_library(exam_scanner::core ALIAS exam_scanner_core)

target_include_directories(exam_scanner_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_compile_definitions(exam_scanner_core PRIVATE
    EXAM_SCANNER_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    EXAM_SCANNER_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    EXAM_SCANNER_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)

target_link_libraries(exam_scanner_core
    PRIVATE exam_scanner::warnings
)
