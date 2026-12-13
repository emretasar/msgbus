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

# The project's library. All real code lives here so that both the app and
# the tests can use it. Add every new .cpp file to this list.
add_library(${PROJECT_NAME}
    Buffer.cpp
    tools/log.cpp
)
add_library(${PROJECT_NAME}::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

# PUBLIC: msgbus/tools/log.h includes spdlog, so everything that links to us needs it too.
target_link_libraries(${PROJECT_NAME} PUBLIC spdlog::spdlog)

# C++20 for this target and everything that links to it.
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_20)
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_EXTENSIONS OFF)

set_project_warnings(${PROJECT_NAME})
enable_sanitizers(${PROJECT_NAME})
