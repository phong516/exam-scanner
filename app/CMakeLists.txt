# Application entry point (composition root).
#
# Creates the Qt application object and shows the main window provided
# by the ui module. See docs/ARCHITECTURE.md.

add_executable(ExamScanner
    main.cpp
)

target_link_libraries(ExamScanner
    PRIVATE
        exam_scanner::ui
        exam_scanner::warnings
)
