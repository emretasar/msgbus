add_executable(msgbus_app main.cpp)
target_link_libraries(msgbus_app PRIVATE msgbus::common msgbus::learning)

set_project_warnings(msgbus_app)
enable_sanitizers(msgbus_app)
