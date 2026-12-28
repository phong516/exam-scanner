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

add_executable(ExamScanner
    main.cpp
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
        exam_scanner::capture_camera
        exam_scanner_config
        Qt6::Widgets
        Qt6::Multimedia
        exam_scanner::warnings
)
