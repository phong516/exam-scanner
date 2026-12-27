# ---------------------------------------------------------------------------
# FindONNXRuntime
#
# Locates the ONNX Runtime C++ library. Used by the recognition module once
# it is implemented (see docs/ARCHITECTURE.md, milestone M4).
#
# Search order:
#   1. An existing CMake config package (`onnxruntime`), e.g. the one
#      provided by vcpkg or an official release tarball.
#   2. A plain directory layout (ONNXRuntime_ROOT or system paths) with
#      include/onnxruntime_cxx_api.h and lib/onnxruntime.lib|so.
#
# Result:
#   ONNXRuntime_FOUND  - true when the library is available
#   ONNXRuntime::ONNXRuntime - imported target to link against
#
# The vcpkg port `onnxruntime` is the recommended acquisition path on
# Windows; see docs/DEPENDENCIES.md.
# ---------------------------------------------------------------------------

find_package(onnxruntime CONFIG QUIET)

if(TARGET onnxruntime::onnxruntime)
    if(NOT TARGET ONNXRuntime::ONNXRuntime)
        add_library(ONNXRuntime::ONNXRuntime ALIAS onnxruntime::onnxruntime)
    endif()
    set(ONNXRuntime_FOUND TRUE)
    return()
endif()

find_path(ONNXRuntime_INCLUDE_DIR
    NAMES onnxruntime_cxx_api.h
    PATHS
        "${ONNXRuntime_ROOT}"
        ENV ONNXRuntime_ROOT
    PATH_SUFFIXES include
)

find_library(ONNXRuntime_LIBRARY
    NAMES onnxruntime
    PATHS
        "${ONNXRuntime_ROOT}"
        ENV ONNXRuntime_ROOT
    PATH_SUFFIXES lib
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(ONNXRuntime
    REQUIRED_VARS ONNXRuntime_LIBRARY ONNXRuntime_INCLUDE_DIR
)

if(ONNXRuntime_FOUND)
    add_library(ONNXRuntime::ONNXRuntime UNKNOWN IMPORTED)
    set_target_properties(ONNXRuntime::ONNXRuntime PROPERTIES
        IMPORTED_LOCATION "${ONNXRuntime_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${ONNXRuntime_INCLUDE_DIR}"
    )
endif()

mark_as_advanced(ONNXRuntime_INCLUDE_DIR ONNXRuntime_LIBRARY)
