#pragma once

#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/messages.hpp"

#include <cstdint>

namespace msgbus::protocol {

// Converts between message structs and frames. This is the one place where the
// field order of every message type (design.md §4.3) is written down.

// Builds a complete frame: the header (type, flags, correlationId, payloadLength)
// and the payload with the message's fields.
[[nodiscard]] Frame encode(const ProtocolMessage& message, std::uint32_t correlationId = 0,
                           std::uint8_t flags = 0);

// Reads the message out of a frame's payload, using header.type to know which
// fields to expect. Throws ProtocolError:
//   MalformedFrame  the payload is too short, has bytes left over, or the type is unknown
//   NotSupported    the type exists in the protocol but not in the MVP (e.g. QUEUE_DECLARE)
// It doesn't check magic or version; FrameReader already did that.
[[nodiscard]] ProtocolMessage decode(const Frame& frame);

} // namespace msgbus::protocol
