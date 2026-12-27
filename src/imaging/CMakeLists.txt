# Imaging pipeline.
#
# OpenCV-based page preprocessing over cv::Mat: perspective correction
# (SheetPreprocessor), normalized sheet-layout descriptions with validation
# (SheetLayout), normalized-to-pixel coordinate mapping (LayoutMapper) and
# image quality metrics for calibration. OpenCV types stay inside this module
# and its public headers; nothing above imaging handles cv::Mat. Depends on
# core and OpenCV (core, imgproc). See docs/ARCHITECTURE.md section 4.4.

find_package(OpenCV REQUIRED COMPONENTS core imgproc)

add_library(exam_scanner_imaging STATIC
    include/exam_scanner/imaging/image_quality.hpp
    include/exam_scanner/imaging/layout_mapper.hpp
    include/exam_scanner/imaging/page_tracker.hpp
    include/exam_scanner/imaging/sheet_layout.hpp
    include/exam_scanner/imaging/sheet_preprocessor.hpp
    src/image_quality.cpp
    src/layout_mapper.cpp
    src/page_tracker.cpp
    src/sheet_layout.cpp
    src/sheet_preprocessor.cpp
)

add_library(exam_scanner::imaging ALIAS exam_scanner_imaging)

target_include_directories(exam_scanner_imaging
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(exam_scanner_imaging
    PUBLIC
        exam_scanner::core
        opencv_core
        opencv_imgproc
    PRIVATE
        exam_scanner::warnings
)
