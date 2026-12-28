# Session workflow.
#
# Headless orchestration of the scanning pipeline for one exam code:
# frames from any ISheetImageSource are preprocessed, tracked for
# duplicates (imaging::PageTracker), recognized (recognition) and
# graded (grading). Sits below the cv::Mat boundary; the UI layer only
# sees ScanOutcome values. Depends on core, grading, imaging,
# recognition and OpenCV.

find_package(OpenCV REQUIRED COMPONENTS core imgproc)

add_library(exam_scanner_session STATIC
    include/exam_scanner/session/scan_session.hpp
    src/scan_session.cpp
)

add_library(exam_scanner::session ALIAS exam_scanner_session)

target_include_directories(exam_scanner_session
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(exam_scanner_session
    PUBLIC
        exam_scanner::core
        exam_scanner::grading
        exam_scanner::imaging
        exam_scanner::recognition
        opencv_core
        opencv_imgproc
    PRIVATE
        # The identity flow (M6) calls the VietOCR recognizer from the
        # implementation only; the public header forward-declares it, so
        # this stays PRIVATE, but it still propagates to consumers for
        # linking (static library LINK_ONLY).
        exam_scanner::recognition_ocr
        exam_scanner::warnings
)
