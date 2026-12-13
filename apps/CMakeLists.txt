add_executable(${PROJECT_NAME}_app main.cpp)
target_link_libraries(${PROJECT_NAME}_app PRIVATE ${PROJECT_NAME}::${PROJECT_NAME})

set_project_warnings(${PROJECT_NAME}_app)
enable_sanitizers(${PROJECT_NAME}_app)
