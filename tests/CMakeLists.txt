# Test suite.
#
# Tests are plain C++ executables registered with CTest. The harness is a
# minimal, dependency-free header (support/TestMacros.hpp) so that the core
# logic can be tested without requiring Qt, OpenCV, or ONNX Runtime to be
# installed. See docs/TESTING.md for the rationale and the upgrade path.

# ---------------------------------------------------------------------------

# Version expectations are injected from the CMake project version so the
# tests fail loudly when the two drift apart.
math(EXPR EXAM_SCANNER_TEST_EXPECTED_VERSION_NUMBER
    "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")

add_executable(test_core_version
    core/test_version.cpp
)

target_link_libraries(test_core_version
    PRIVATE
        exam_scanner::core
        exam_scanner::warnings
)

target_include_directories(test_core_version
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

target_compile_definitions(test_core_version PRIVATE
    EXAM_SCANNER_TEST_EXPECTED_VERSION="${PROJECT_VERSION}"
    EXAM_SCANNER_TEST_EXPECTED_VERSION_NUMBER=${EXAM_SCANNER_TEST_EXPECTED_VERSION_NUMBER}
)

add_test(NAME core.version COMMAND test_core_version)

# ---------------------------------------------------------------------------

add_executable(test_support_framework
    support/test_framework.cpp
)

target_include_directories(test_support_framework
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

target_link_libraries(test_support_framework
    PRIVATE exam_scanner::warnings
)

add_test(NAME support.framework COMMAND test_support_framework)

# ---------------------------------------------------------------------------

add_executable(test_core_answer_key
    core/test_answer_key.cpp
)

target_link_libraries(test_core_answer_key
    PRIVATE
        exam_scanner::core
        exam_scanner::warnings
)

target_include_directories(test_core_answer_key
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME core.answer_key COMMAND test_core_answer_key)

# ---------------------------------------------------------------------------

add_executable(test_core_result
    core/test_result.cpp
)

target_link_libraries(test_core_result
    PRIVATE
        exam_scanner::core
        exam_scanner::warnings
)

target_include_directories(test_core_result
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME core.result COMMAND test_core_result)

# ---------------------------------------------------------------------------

add_executable(test_grading_classify
    grading/test_classify.cpp
)

target_link_libraries(test_grading_classify
    PRIVATE
        exam_scanner::grading
        exam_scanner::warnings
)

target_include_directories(test_grading_classify
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME grading.classify COMMAND test_grading_classify)

# ---------------------------------------------------------------------------

add_executable(test_grading_scoring
    grading/test_scoring.cpp
)

target_link_libraries(test_grading_scoring
    PRIVATE
        exam_scanner::grading
        exam_scanner::warnings
)

target_include_directories(test_grading_scoring
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME grading.scoring COMMAND test_grading_scoring)

# ---------------------------------------------------------------------------

# Shared synthetic-sheet renderer used by the imaging and recognition
# test suites (spec 5.5: camera-free recognition testing).
add_library(exam_scanner_test_sheet_support STATIC
    support/SyntheticSheet.cpp
)

target_include_directories(exam_scanner_test_sheet_support
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support
)

target_link_libraries(exam_scanner_test_sheet_support
    PUBLIC
        exam_scanner::imaging
    PRIVATE
        exam_scanner::warnings
)

# ---------------------------------------------------------------------------

add_executable(test_imaging_layout
    imaging/test_layout.cpp
)

target_link_libraries(test_imaging_layout
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::warnings
)

add_test(NAME imaging.layout COMMAND test_imaging_layout)

# ---------------------------------------------------------------------------

add_executable(test_imaging_preprocess
    imaging/test_preprocess.cpp
)

target_link_libraries(test_imaging_preprocess
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::warnings
)

add_test(NAME imaging.preprocess COMMAND test_imaging_preprocess)

# ---------------------------------------------------------------------------

add_executable(test_imaging_quality
    imaging/test_quality.cpp
)

target_link_libraries(test_imaging_quality
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::warnings
)

add_test(NAME imaging.quality COMMAND test_imaging_quality)

# ---------------------------------------------------------------------------

add_executable(test_imaging_page_tracker
    imaging/test_page_tracker.cpp
)

target_link_libraries(test_imaging_page_tracker
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::warnings
)

add_test(NAME imaging.page_tracker COMMAND test_imaging_page_tracker)

# ---------------------------------------------------------------------------
# The OCR-backed suite (recognition.ocr, and session.identity below)
# links ONNX Runtime. Windows resolves DLLs from the executable's own
# directory before System32; some installations ship an older inbox
# onnxruntime.dll in System32 (1.17.1 on the development machine) that
# would otherwise shadow the PATH entries set below. On Windows both
# suites copy the matching runtime DLL next to their executables.
if(WIN32)
    set(EXAM_SCANNER_ONNXRUNTIME_DLL "${ONNXRuntime_ROOT}/bin/onnxruntime.dll")
    if(NOT EXISTS "${EXAM_SCANNER_ONNXRUNTIME_DLL}")
        set(EXAM_SCANNER_ONNXRUNTIME_DLL "${ONNXRuntime_ROOT}/lib/onnxruntime.dll")
    endif()
endif()
# The runtime library's directory, prepended to the test PATH. Harmless
# where the directory does not exist.
set(EXAM_SCANNER_ONNXRUNTIME_PATH "${ONNXRuntime_ROOT}/bin")

# ---------------------------------------------------------------------------

add_executable(test_session_scan
    session/test_scan_session.cpp
)

target_link_libraries(test_session_scan
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::session
        exam_scanner::warnings
)

add_test(NAME session.scan COMMAND test_session_scan)

# The OCR identity flow needs the VietOCR models; registered only when
# their directory is configured, so model-free configurations (other
# presets, minimal CI images) keep a green suite list.
if(EXAM_SCANNER_VIETOCR_MODELS)
    add_executable(test_session_identity
        session/test_session_identity.cpp
    )

    target_link_libraries(test_session_identity
        PRIVATE
            exam_scanner_test_sheet_support
            exam_scanner::session
            exam_scanner::recognition_ocr
            opencv_imgcodecs
            exam_scanner::warnings
    )

    add_test(NAME session.identity COMMAND test_session_identity
        "${EXAM_SCANNER_VIETOCR_MODELS}" "${CMAKE_SOURCE_DIR}/tests/fixtures/ocr")

    set_tests_properties(session.identity PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${EXAM_SCANNER_ONNXRUNTIME_PATH}"
    )

    if(WIN32)
        add_custom_command(TARGET test_session_identity POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${EXAM_SCANNER_ONNXRUNTIME_DLL}"
                "$<TARGET_FILE_DIR:test_session_identity>"
            COMMENT "Copying onnxruntime.dll next to test_session_identity"
        )
    endif()
endif()

# ---------------------------------------------------------------------------

add_executable(test_recognition_classifier
    recognition/test_mark_classifier.cpp
)

target_link_libraries(test_recognition_classifier
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::recognition
        exam_scanner::warnings
)

add_test(NAME recognition.classifier COMMAND test_recognition_classifier)

# ---------------------------------------------------------------------------

# M8 E3: exam layout reconstruction. Model-free: parses recognized
# PageTextLine vectors into questions and options with strict sanity rules
# (docs/EXAM-PAPER-SCANNING.md section 3.2).
add_executable(test_recognition_exam_layout
    recognition/test_recognition_exam_layout.cpp
)

target_link_libraries(test_recognition_exam_layout
    PRIVATE
        exam_scanner::recognition
        exam_scanner::warnings
)

target_include_directories(test_recognition_exam_layout
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME recognition.exam_layout COMMAND test_recognition_exam_layout)

# ---------------------------------------------------------------------------

# M8 E4 (synthetic phase): colored-ink student-circle detection. Model-free:
# synthetic exam pages generated in code (deterministic seeded LCG, no image
# fixtures) exercise blue/purple rings, partial arcs, double marks, stray
# strokes, black/low-spread ink, the trailing question and a ring sweep
# (docs/EXAM-PAPER-SCANNING.md sections 3.3-3.4).
add_executable(test_recognition_exam_circles
    recognition/test_recognition_exam_circles.cpp
)

target_link_libraries(test_recognition_exam_circles
    PRIVATE
        exam_scanner::recognition
        exam_scanner::warnings
)

target_include_directories(test_recognition_exam_circles
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME recognition.exam_circles COMMAND test_recognition_exam_circles)

# ---------------------------------------------------------------------------

add_executable(test_recognition_pipeline
    recognition/test_pipeline.cpp
)

target_link_libraries(test_recognition_pipeline
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::recognition
        exam_scanner::grading
        exam_scanner::warnings
)

add_test(NAME recognition.pipeline COMMAND test_recognition_pipeline)

# ---------------------------------------------------------------------------

add_executable(test_capture_file_import
    capture/test_file_import.cpp
)

target_link_libraries(test_capture_file_import
    PRIVATE
        exam_scanner_test_sheet_support
        exam_scanner::capture
        exam_scanner::recognition
        exam_scanner::grading
        exam_scanner::warnings
)

add_test(NAME capture.file_import COMMAND test_capture_file_import)

# ---------------------------------------------------------------------------

# CameraSource links Qt Multimedia (behind a Qt-free header). The test
# creates a QCoreApplication, so it links Qt6::Core and needs the Qt DLLs
# on PATH at run time.
find_package(Qt6 REQUIRED COMPONENTS Core)

# Qt's DLL directory, derived from the linked Qt6::Core import location so
# the Qt-linked tests find Qt's runtime wherever Qt is installed on any
# machine (spec §2: avoid hardcoded Windows paths). The plain property
# resolves for single-config generators (the verified MinGW presets); the
# config-specific fallbacks keep multi-config generators usable.
get_target_property(EXAM_SCANNER_QT6_CORE_RUNTIME Qt6::Core IMPORTED_LOCATION)
if(NOT EXAM_SCANNER_QT6_CORE_RUNTIME)
    foreach(config IN ITEMS RELEASE RELWITHDEBINFO DEBUG MINSIZEREL)
        get_target_property(EXAM_SCANNER_QT6_CORE_RUNTIME
            Qt6::Core IMPORTED_LOCATION_${config})
        if(EXAM_SCANNER_QT6_CORE_RUNTIME)
            break()
        endif()
    endforeach()
endif()
if(NOT EXAM_SCANNER_QT6_CORE_RUNTIME)
    message(FATAL_ERROR "Qt6::Core import location not found; Qt6 was not resolved")
endif()
get_filename_component(EXAM_SCANNER_QT_BIN_DIR "${EXAM_SCANNER_QT6_CORE_RUNTIME}" DIRECTORY)

add_executable(test_capture_camera_source
    capture/test_camera_source.cpp
)

target_link_libraries(test_capture_camera_source
    PRIVATE
        exam_scanner::capture_camera
        Qt6::Core
        exam_scanner::warnings
)

target_include_directories(test_capture_camera_source
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME capture.camera_source COMMAND test_capture_camera_source)

set_tests_properties(capture.camera_source PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${EXAM_SCANNER_QT_BIN_DIR}"
)

# ---------------------------------------------------------------------------

# Interim JSON exam-config loader (app composition root helper). Links
# Qt6::Core, so Qt's DLLs must be on PATH at run time.
add_executable(test_app_config
    app/test_exam_config.cpp
)

target_link_libraries(test_app_config
    PRIVATE
        exam_scanner_config
        exam_scanner::core
        exam_scanner::imaging
        Qt6::Core
        exam_scanner::warnings
)

target_include_directories(test_app_config
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

set(EXAM_SCANNER_CONFIGS_DIR "${CMAKE_SOURCE_DIR}/configs")
add_test(NAME app.config COMMAND test_app_config "${EXAM_SCANNER_CONFIGS_DIR}/demo-12q-101.json")

set_tests_properties(app.config PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${EXAM_SCANNER_QT_BIN_DIR}"
)

# ---------------------------------------------------------------------------

# Application preferences (M7b, ARCHITECTURE 4.7): INI-backed QSettings
# file. Links Qt6::Core, so Qt's DLLs must be on PATH at run time.
add_executable(test_app_settings
    app/test_app_settings.cpp
)

target_link_libraries(test_app_settings
    PRIVATE
        exam_scanner_settings
        Qt6::Core
        exam_scanner::warnings
)

target_include_directories(test_app_settings
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME app.settings COMMAND test_app_settings)

set_tests_properties(app.settings PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${EXAM_SCANNER_QT_BIN_DIR}"
)

# ---------------------------------------------------------------------------

# CSV export (M7). Pure C++17 over core types: byte-exact expectations
# including the UTF-8 BOM, RFC 4180 quoting and CRLF line endings.

add_executable(test_exporter_csv
    exporter/test_csv.cpp
)

target_link_libraries(test_exporter_csv
    PRIVATE
        exam_scanner::exporter
        exam_scanner::warnings
)

target_include_directories(test_exporter_csv
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
)

add_test(NAME exporter.csv COMMAND test_exporter_csv)

# ---------------------------------------------------------------------------

# VietOCR text-line recognizer (M6). Model-dependent: registered only
# when the model directory is configured (windows-mingw sets it; other
# presets can add it). CTest passes the model directory (argv[1]) and
# the checked-in OCR fixture directory (argv[2]).
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)

if(EXAM_SCANNER_VIETOCR_MODELS)
    add_executable(test_recognition_ocr
        recognition/test_vietocr_ocr.cpp
    )

    target_link_libraries(test_recognition_ocr
        PRIVATE
            exam_scanner::recognition_ocr
            opencv_imgcodecs
            exam_scanner::warnings
    )

    target_include_directories(test_recognition_ocr
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
    )

    add_test(NAME recognition.ocr COMMAND test_recognition_ocr
        "${EXAM_SCANNER_VIETOCR_MODELS}" "${CMAKE_SOURCE_DIR}/tests/fixtures/ocr")

    set_tests_properties(recognition.ocr PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${EXAM_SCANNER_ONNXRUNTIME_PATH}"
    )

    if(WIN32)
        add_custom_command(TARGET test_recognition_ocr POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${EXAM_SCANNER_ONNXRUNTIME_DLL}"
                "$<TARGET_FILE_DIR:test_recognition_ocr>"
            COMMENT "Copying onnxruntime.dll next to test_recognition_ocr"
        )
    endif()

    # M8 E1: PP-OCR text-line detection on the rendered exam fixture.
    add_executable(test_recognition_detector
        recognition/test_text_line_detector.cpp
    )

    target_link_libraries(test_recognition_detector
        PRIVATE
            exam_scanner::recognition_ocr
            opencv_imgcodecs
            exam_scanner::warnings
    )

    target_include_directories(test_recognition_detector
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
    )

    add_test(NAME recognition.detector COMMAND test_recognition_detector
        "${EXAM_SCANNER_VIETOCR_MODELS}" "${CMAKE_SOURCE_DIR}/tests/fixtures/exam")

    set_tests_properties(recognition.detector PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${EXAM_SCANNER_ONNXRUNTIME_PATH}"
    )

    if(WIN32)
        add_custom_command(TARGET test_recognition_detector POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${EXAM_SCANNER_ONNXRUNTIME_DLL}"
                "$<TARGET_FILE_DIR:test_recognition_detector>"
            COMMENT "Copying onnxruntime.dll next to test_recognition_detector"
        )
    endif()

    # M8 E2: page text reader (det.onnx boxes + VietOCR per line).
    add_executable(test_page_text_reader
        recognition/test_page_text_reader.cpp
    )

    target_link_libraries(test_page_text_reader
        PRIVATE
            exam_scanner::recognition_ocr
            opencv_imgcodecs
            exam_scanner::warnings
    )

    target_include_directories(test_page_text_reader
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support
    )

    add_test(NAME recognition.page_ocr COMMAND test_page_text_reader
        "${EXAM_SCANNER_VIETOCR_MODELS}" "${CMAKE_SOURCE_DIR}/tests/fixtures/exam")

    set_tests_properties(recognition.page_ocr PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${EXAM_SCANNER_ONNXRUNTIME_PATH}"
    )

    if(WIN32)
        add_custom_command(TARGET test_page_text_reader POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${EXAM_SCANNER_ONNXRUNTIME_DLL}"
                "$<TARGET_FILE_DIR:test_page_text_reader>"
            COMMENT "Copying onnxruntime.dll next to test_page_text_reader"
        )
    endif()
endif()
