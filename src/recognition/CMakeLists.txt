# Answer-mark recognition.
#
# Deterministic, geometry-based recognition of bubble marks over a deskewed
# page image and a SheetLayout (spec 5: no machine learning). Recognition owns
# its result types and depends only on core, imaging and OpenCV; it never
# depends on grading or Qt. See docs/ARCHITECTURE.md section 4.6.

find_package(OpenCV REQUIRED COMPONENTS core imgproc)

add_library(exam_scanner_recognition STATIC
    include/exam_scanner/recognition/answer_recognizer.hpp
    include/exam_scanner/recognition/exam_circle_detector.hpp
    include/exam_scanner/recognition/exam_layout.hpp
    include/exam_scanner/recognition/geometry_bubble_recognizer.hpp
    include/exam_scanner/recognition/page_text_line.hpp
    src/exam_circle_detector.cpp
    src/exam_layout.cpp
    src/geometry_bubble_recognizer.cpp
)

add_library(exam_scanner::recognition ALIAS exam_scanner_recognition)

target_include_directories(exam_scanner_recognition
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(exam_scanner_recognition
    PUBLIC
        exam_scanner::core
        exam_scanner::imaging
        opencv_core
        opencv_imgproc
    PRIVATE
        exam_scanner::warnings
)

# Offline Vietnamese text-line recognition (M6, docs/OCR-EVALUATION.md).
# Separate target so the deterministic core of recognition does not depend
# on ONNX Runtime; the public header keeps ONNX Runtime behind a pimpl and
# links it privately.

find_package(ONNXRuntime REQUIRED)

add_library(exam_scanner_recognition_ocr STATIC
    include/exam_scanner/recognition/page_text_reader.hpp
    include/exam_scanner/recognition/text_line_detector.hpp
    include/exam_scanner/recognition/vietocr_text_recognizer.hpp
    src/page_text_reader.cpp
    src/text_line_detector.cpp
    src/vietocr_text_recognizer.cpp
    src/onnx_session.hpp
    src/onnx_session.cpp
)

add_library(exam_scanner::recognition_ocr ALIAS exam_scanner_recognition_ocr)

target_include_directories(exam_scanner_recognition_ocr
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(exam_scanner_recognition_ocr
    PUBLIC
        exam_scanner::recognition
        opencv_core
        opencv_imgproc
        ONNXRuntime::ONNXRuntime
    PRIVATE
        exam_scanner::warnings
)
