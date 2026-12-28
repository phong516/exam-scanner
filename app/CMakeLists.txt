# Application entry point (composition root).
#
# Creates the Qt application object, wires the scanning pipeline into the
# main window and shows the window. See docs/ARCHITECTURE.md.

find_package(Qt6 REQUIRED COMPONENTS Core Widgets Multimedia)

# Exam configuration loader (interim JSON format until the DOCX parser
# exists). Kept as its own static library so it can be unit-tested
# without building or linking the application target.
add_library(exam_scanner_config STATIC
    exam_config.hpp
    exam_config.cpp
)

target_include_directories(exam_scanner_config
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
)

target_link_libraries(exam_scanner_config
    PUBLIC
        exam_scanner::core
        exam_scanner::imaging
        Qt6::Core
    PRIVATE
        exam_scanner::warnings
)

# Application preferences (M7b, docs/ARCHITECTURE.md 4.7): INI-backed
# QSettings next to the executable. Its own static library, like the
# config loader, so it can be unit-tested without the application target.
add_library(exam_scanner_settings STATIC
    app_settings.hpp
    app_settings.cpp
)

target_include_directories(exam_scanner_settings
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
)

target_link_libraries(exam_scanner_settings
    PUBLIC
        Qt6::Core
    PRIVATE
        exam_scanner::warnings
)

add_executable(ExamScanner
    main.cpp
    app_settings.hpp
    exam_config.hpp
    metatypes.hpp
    pipeline_worker.hpp
    pipeline_worker.cpp
    scan_controller.hpp
    scan_controller.cpp
    sound.hpp
    sound.cpp
)

set_target_properties(ExamScanner PROPERTIES
    AUTOMOC ON
)

target_link_libraries(ExamScanner
    PRIVATE
        exam_scanner::ui
        exam_scanner::session
        exam_scanner::exporter
        exam_scanner::capture_camera
        exam_scanner::recognition_ocr
        exam_scanner_config
        exam_scanner_settings
        Qt6::Widgets
        Qt6::Multimedia
        exam_scanner::warnings
)

# The app links the OCR recognizer (through session and explicitly):
# Windows resolves DLLs from the executable's own directory before
# System32, and the inbox System32 onnxruntime.dll would otherwise
# shadow the matching runtime (the test suites do the same copy).
# Windows-only: on other platforms the runtime is found via the normal
# library search path and no copy exists.
find_package(ONNXRuntime REQUIRED)
if(WIN32)
    add_custom_command(TARGET ExamScanner POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ONNXRuntime_ROOT}/bin/onnxruntime.dll"
            "$<TARGET_FILE_DIR:ExamScanner>"
        COMMENT "Copying onnxruntime.dll next to ExamScanner"
    )
endif()
