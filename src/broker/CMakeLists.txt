# msgbus_broker: the broker: Broker, Session, SessionRegistry, TopicRouter, BrokerServer.
add_library(msgbus_broker
    placeholder.cpp  # remove once the layer has its first real .cpp file
)
add_library(msgbus::broker ALIAS msgbus_broker)

# PUBLIC: our headers (include/msgbus/broker/) will include headers from the layer below.
# The include path comes from msgbus_common through this link.
target_link_libraries(msgbus_broker PUBLIC msgbus::net)

set_project_warnings(msgbus_broker)
enable_sanitizers(msgbus_broker)
