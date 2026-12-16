include(FetchContent)

# spdlog: fast logging library. Downloaded once at configure time into the
# build folder and built as a compiled (static) library, which keeps our own
# compile times low compared to the header-only version.
FetchContent_Declare(
    spdlog
    URL https://github.com/gabime/spdlog/archive/refs/tags/v1.17.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM  # treat its headers as system headers: our strict warnings don't apply to them
)
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(spdlog)

# Standalone Asio (no Boost): async TCP, timers, strands and C++20 coroutines
# (ADR-0001). It is header-only and has no CMake build of its own, so
# FetchContent only downloads it and we describe it as an INTERFACE target.
FetchContent_Declare(
    asio
    URL https://github.com/chriskohlhoff/asio/archive/refs/tags/asio-1-38-2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(asio)

find_package(Threads REQUIRED)

add_library(msgbus_asio INTERFACE)
add_library(asio::asio ALIAS msgbus_asio)
# SYSTEM: our strict warnings don't apply to Asio's own headers.
# In this release the headers are in include/ at the root of the download.
target_include_directories(msgbus_asio SYSTEM INTERFACE ${asio_SOURCE_DIR}/include)
target_compile_definitions(msgbus_asio INTERFACE
    ASIO_STANDALONE      # use std:: types, not Boost
    ASIO_NO_DEPRECATED   # hide old APIs, so we can't start depending on them
)
target_link_libraries(msgbus_asio INTERFACE Threads::Threads)
if(WIN32)
    target_compile_definitions(msgbus_asio INTERFACE
        _WIN32_WINNT=0x0A00  # target Windows 10+; Asio needs to know which API it may use
    )
    # Winsock: ws2_32 is the socket API, mswsock has AcceptEx/ConnectEx (used by IOCP).
    target_link_libraries(msgbus_asio INTERFACE ws2_32 mswsock)
endif()

# One static library per layer (design.md §3.2). The dependency direction is
# strict: a layer only links to the layer below it.
#
#   msgbus_common  <-  msgbus_protocol  <-  msgbus_net  <-  msgbus_broker
#                                                      <-  msgbus_client
#
# Each layer's .cpp files live in src/<layer>/ and its headers in
# include/msgbus/<layer>/. Headers are always included with the layer name:
#   #include "msgbus/common/logging.hpp"
# A layer may only include headers from itself and the layers below it. The
# "layering" test (cmake/CheckLayering.cmake) fails if that rule is broken.
add_subdirectory(common)
add_subdirectory(protocol)
add_subdirectory(net)
add_subdirectory(broker)
add_subdirectory(client)
