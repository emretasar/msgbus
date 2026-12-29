include(FetchContent)

# CLI11: command-line parsing, for the executables only (msgbusd in T22,
# msgbus-cli in T29). Header-only; its own CMake build gives CLI11::CLI11.
FetchContent_Declare(
    cli11
    URL https://github.com/CLIUtils/CLI11/archive/refs/tags/v2.7.2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM  # our strict warnings don't apply to its headers
)
set(CLI11_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_DOCS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(cli11)

add_executable(msgbus_app main.cpp)
target_link_libraries(msgbus_app PRIVATE msgbus::common msgbus::learning)

set_project_warnings(msgbus_app)
enable_sanitizers(msgbus_app)

# A walk through the code built so far; see the comment at the top of the file.
add_executable(msgbus_playground playground/main.cpp)
target_link_libraries(msgbus_playground PRIVATE msgbus::net)

set_project_warnings(msgbus_playground)
enable_sanitizers(msgbus_playground)
