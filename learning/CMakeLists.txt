# msgbus_learning: small C++ exercises kept for reference. Not part of the
# broker, and no layer may link to it. Only the demo app and the tests use it.
add_library(msgbus_learning
    Buffer.cpp
)
add_library(msgbus::learning ALIAS msgbus_learning)

target_include_directories(msgbus_learning PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

set_project_warnings(msgbus_learning)
enable_sanitizers(msgbus_learning)
