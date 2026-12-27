# Qt Widgets user-interface library.
#
# Presentation code only: no business logic, no OpenCV types. Depends on
# core for shared domain types and version reporting. See
# docs/ARCHITECTURE.md for the module map.

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_library(exam_scanner_ui STATIC
    include/exam_scanner/ui/MainWindow.hpp
    src/MainWindow.cpp
)

add_library(exam_scanner::ui ALIAS exam_scanner_ui)

set_target_properties(exam_scanner_ui PROPERTIES
    AUTOMOC ON
)

target_include_directories(exam_scanner_ui
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(exam_scanner_ui
    PUBLIC
        Qt6::Widgets
        exam_scanner::core
    PRIVATE
        exam_scanner::warnings
)
