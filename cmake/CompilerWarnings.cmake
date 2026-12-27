# ---------------------------------------------------------------------------
# Compiler warnings
#
# Defines the interface target `exam_scanner::warnings`. Every first-party
# target links it PRIVATE so that warning flags apply consistently across
# MSVC, GCC, and Clang without leaking into third-party code.
#
# Warnings-as-errors is opt-in through EXAM_SCANNER_WARNINGS_AS_ERRORS
# because third-party headers occasionally trip MSVC /W4.
# ---------------------------------------------------------------------------

add_library(exam_scanner_warnings INTERFACE)
add_library(exam_scanner::warnings ALIAS exam_scanner_warnings)

if(MSVC)
    target_compile_options(exam_scanner_warnings INTERFACE
        /W4          # high warning level
        /permissive- # strict standard conformance
        /utf-8       # source and execution character set is UTF-8
    )
    if(EXAM_SCANNER_WARNINGS_AS_ERRORS)
        target_compile_options(exam_scanner_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(exam_scanner_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wnon-virtual-dtor
        -Woverloaded-virtual
        -Wcast-qual
        -Wconversion
    )
    if(EXAM_SCANNER_WARNINGS_AS_ERRORS)
        target_compile_options(exam_scanner_warnings INTERFACE -Werror)
    endif()
endif()
