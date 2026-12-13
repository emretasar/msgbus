cmake_minimum_required(VERSION 3.25)

# ---------------------------------------------------------------------------
# The project name is the only thing to change when starting a new project.
# scripts/rename.ps1 does it for you (name, namespace, include folder).
# ---------------------------------------------------------------------------
project(msgbus
    VERSION 0.1.0
    DESCRIPTION "A small C++20 publish/subscribe message broker over TCP"
    LANGUAGES CXX
)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(Sanitizers)

# Options are prefixed with the project name so they don't clash when this
# project is used inside another one. Tests and the app are only built by
# default when this is the top-level project.
option(${PROJECT_NAME}_BUILD_TESTS    "Build the unit tests"            ${PROJECT_IS_TOP_LEVEL})
option(${PROJECT_NAME}_BUILD_APPS     "Build the executables in apps/"  ${PROJECT_IS_TOP_LEVEL})
option(${PROJECT_NAME}_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(${PROJECT_NAME}_ENABLE_ASAN    "Build with AddressSanitizer"     OFF)

# Put every executable in <build>/bin so they are easy to find.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # for clangd / clang-tidy

# MinGW: link the GCC runtime statically, so the .exe files run from any
# terminal or from Explorer without libstdc++-6.dll etc. on PATH.
if(MINGW)
    add_link_options(-static)
endif()

add_subdirectory(src)

if(${PROJECT_NAME}_BUILD_APPS)
    add_subdirectory(apps)
endif()

if(${PROJECT_NAME}_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
