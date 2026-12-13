include(FetchContent)

# GoogleTest is downloaded once at configure time into the build folder.
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
# On Windows, use the same C runtime as our code (avoids link errors).
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# One test executable for the whole project. Add new test files here.
add_executable(${PROJECT_NAME}_tests
    buffer/test_buffer.cpp
)
target_link_libraries(${PROJECT_NAME}_tests
    PRIVATE
        ${PROJECT_NAME}::${PROJECT_NAME}
        GTest::gtest_main
)

set_project_warnings(${PROJECT_NAME}_tests)
enable_sanitizers(${PROJECT_NAME}_tests)

# Registers every TEST() with CTest so `ctest` runs them individually.
# PRE_TEST lists the tests when ctest runs instead of right after linking,
# so a test binary that can't start never breaks the build itself.
include(GoogleTest)
gtest_discover_tests(${PROJECT_NAME}_tests DISCOVERY_MODE PRE_TEST)
