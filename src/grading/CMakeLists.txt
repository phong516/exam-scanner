# Grading engine.
#
# Pure C++17 over core domain types: answer classification, scoring and
# student-result aggregation. No Qt, no OpenCV, no ONNX, no I/O. Depends
# only on core. See docs/ARCHITECTURE.md §4.3.

add_library(exam_scanner_grading STATIC
    include/exam_scanner/grading/classify.hpp
    include/exam_scanner/grading/grade.hpp
    src/classify.cpp
    src/grade.cpp
)

add_library(exam_scanner::grading ALIAS exam_scanner_grading)

target_include_directories(exam_scanner_grading
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(exam_scanner_grading
    PUBLIC
        exam_scanner::core
    PRIVATE
        exam_scanner::warnings
)
