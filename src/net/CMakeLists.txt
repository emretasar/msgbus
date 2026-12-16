# msgbus_net: Connection and TcpServer on top of Asio.
add_library(msgbus_net
    placeholder.cpp  # remove once the layer has its first real .cpp file
)
add_library(msgbus::net ALIAS msgbus_net)

# PUBLIC: our headers (include/msgbus/net/) will include headers from the layer below.
# The include path comes from msgbus_common through this link.
# asio::asio is PUBLIC too, because net's headers (Connection, TcpServer) use Asio types.
target_link_libraries(msgbus_net PUBLIC msgbus::protocol asio::asio)

set_project_warnings(msgbus_net)
enable_sanitizers(msgbus_net)
