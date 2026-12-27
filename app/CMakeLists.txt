# Application entry point (composition root).
#
# Currently a minimal console entry point that verifies the build and
# links against the core library. The Qt Widgets bootstrap
# (QApplication, main window, wiring of the other modules) is added in
# milestone M2; see docs/ARCHITECTURE.md.

add_executable(ExamScanner
    main.cpp
)

target_link_libraries(ExamScanner
    PRIVATE
        exam_scanner::core
        exam_scanner::warnings
)
