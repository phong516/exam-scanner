# Image acquisition.
#
# The only module that touches acquisition APIs (camera backends, file
# import). Consumed through the ISheetImageSource interface; the UI never
# knows which backend is active (docs/ARCHITECTURE.md section 4.5). M5a
# provides the file-import backend (Qt-free); M5c adds the camera backend
# on Qt Multimedia. The capture target depends on OpenCV (core, imgcodecs);
# cv::Mat appears in its public API by design, like in imaging and
# recognition.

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

# Camera backend (M5c). Separate target so the Qt-free core of capture
# (RawImage, ISheetImageSource, FileImportSource) does not depend on Qt;
# camera_source.hpp keeps Qt behind a pimpl and links Qt Multimedia
# privately.

find_package(Qt6 REQUIRED COMPONENTS Multimedia)

add_library(exam_scanner_capture_camera STATIC
    include/exam_scanner/capture/camera_source.hpp
    src/camera_source.cpp
    src/camera_worker.hpp
)

add_library(exam_scanner::capture_camera ALIAS exam_scanner_capture_camera)

set_target_properties(exam_scanner_capture_camera PROPERTIES
    AUTOMOC ON
)

target_include_directories(exam_scanner_capture_camera
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(exam_scanner_capture_camera
    PUBLIC
        exam_scanner::capture
        opencv_core
    PRIVATE
        Qt6::Multimedia
        exam_scanner::warnings
)
