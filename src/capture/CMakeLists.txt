# Image acquisition.
#
# The only module that touches acquisition APIs (camera backends, file
# import). Consumed through the ISheetImageSource interface; the UI never
# knows which backend is active (docs/ARCHITECTURE.md section 4.5). This
# milestone (M5a) provides the file-import backend; the camera backend
# follows in M5c. Depends on OpenCV (core, imgcodecs); cv::Mat appears in
# its public API by design, like in imaging and recognition.

find_package(OpenCV REQUIRED COMPONENTS core imgcodecs)

add_library(exam_scanner_capture STATIC
    include/exam_scanner/capture/file_import_source.hpp
    include/exam_scanner/capture/sheet_image_source.hpp
    src/file_import_source.cpp
)

add_library(exam_scanner::capture ALIAS exam_scanner_capture)

target_include_directories(exam_scanner_capture
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(exam_scanner_capture
    PUBLIC
        opencv_core
        opencv_imgcodecs
    PRIVATE
        exam_scanner::warnings
)
