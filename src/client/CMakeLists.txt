# msgbus_client: the client library: Client, CallbackDispatcher, HandlerTable, PendingRequests.
add_library(msgbus_client
    placeholder.cpp  # remove once the layer has its first real .cpp file
)
add_library(msgbus::client ALIAS msgbus_client)

# PUBLIC: our headers (include/msgbus/client/) will include headers from the layer below.
# The include path comes from msgbus_common through this link.
target_link_libraries(msgbus_client PUBLIC msgbus::net)

set_project_warnings(msgbus_client)
enable_sanitizers(msgbus_client)
