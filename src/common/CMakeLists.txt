# msgbus_common: types and helpers shared by every other layer
# (ids, Message, errors, name validation, logging). No networking here.
add_library(msgbus_common
    errors.cpp
    logging.cpp
    message.cpp
    names.cpp
)
add_library(msgbus::common ALIAS msgbus_common)

# include/ holds the headers of every layer: #include "msgbus/<layer>/<file>.hpp".
# PUBLIC, so every layer above (they all link to us) gets it too.
target_include_directories(msgbus_common PUBLIC ${PROJECT_SOURCE_DIR}/include)

# PUBLIC: msgbus/common/logging.hpp includes spdlog, so everything that links to us needs it too.
target_link_libraries(msgbus_common PUBLIC spdlog::spdlog)

set_project_warnings(msgbus_common)
enable_sanitizers(msgbus_common)
