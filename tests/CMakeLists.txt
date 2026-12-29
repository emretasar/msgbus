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

# One test executable for the whole project. Add new test files here:
#   unit/<layer>/test_<thing>.cpp       tests of one class, no sockets
#   integration/test_<scenario>.cpp     in-process broker + real clients
#   support/                            helpers shared by tests
add_executable(msgbus_tests
    integration/test_echo.cpp
    support/raw_client.cpp
    unit/common/test_errors.cpp
    unit/common/test_ids.cpp
    unit/common/test_logging.cpp
    unit/common/test_message.cpp
    unit/common/test_names.cpp
    unit/net/test_asio_smoke.cpp
    unit/net/test_connection.cpp
    unit/net/test_tcp_server.cpp
    unit/protocol/test_buffer.cpp
    unit/protocol/test_codec.cpp
    unit/protocol/test_frame.cpp
    unit/protocol/test_frame_reader.cpp
    unit/protocol/test_messages.cpp
    ${PROJECT_SOURCE_DIR}/learning/test_buffer.cpp
)

# Tests may include headers from every layer, so they link to all of them.
# Shared helpers in support/ are included by file name: #include "wait_for.hpp".
target_include_directories(msgbus_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(msgbus_tests
    PRIVATE
        msgbus::common
        msgbus::protocol
        msgbus::net
        msgbus::broker
        msgbus::client
        msgbus::learning
        GTest::gtest_main
)

set_project_warnings(msgbus_tests)
enable_sanitizers(msgbus_tests)

# Registers every TEST() with CTest so `ctest` runs them individually.
# PRE_TEST lists the tests when ctest runs instead of right after linking,
# so a test binary that can't start never breaks the build itself.
include(GoogleTest)
gtest_discover_tests(msgbus_tests DISCOVERY_MODE PRE_TEST)

# Fails if a layer includes a header from a layer that is not below it
# (e.g. "msgbus/net/..." inside src/protocol/). See cmake/CheckLayering.cmake.
add_test(NAME layering
    COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}
            -P ${PROJECT_SOURCE_DIR}/cmake/CheckLayering.cmake)
