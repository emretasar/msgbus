# msgbus_protocol: Frame, BufferWriter/BufferReader, FrameReader, message structs and Codec. Pure code, no I/O.
add_library(msgbus_protocol
    buffer.cpp
    codec.cpp
    frame.cpp
    frame_reader.cpp
)
add_library(msgbus::protocol ALIAS msgbus_protocol)

# PUBLIC: our headers (include/msgbus/protocol/) will include headers from the layer below.
# The include path comes from msgbus_common through this link.
target_link_libraries(msgbus_protocol PUBLIC msgbus::common)

set_project_warnings(msgbus_protocol)
enable_sanitizers(msgbus_protocol)
