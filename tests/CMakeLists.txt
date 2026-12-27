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
