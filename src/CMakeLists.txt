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
