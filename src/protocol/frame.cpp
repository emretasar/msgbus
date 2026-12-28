#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/buffer.hpp"
#include <algorithm>

namespace msgbus::protocol {

void FrameHeader::encode(std::span<std::byte, kHeaderSize> out) const
{
    BufferWriter writer;
    writer.u16(magic);
    writer.u8(version);
    writer.u8(static_cast<std::uint8_t>(type));
    writer.u8(flags);
    writer.u8(0); // reserved
    writer.u8(0); // reserved
    writer.u8(0); // reserved
    writer.u32(correlationId);
    writer.u32(payloadLength);

    const Bytes bytes = writer.take(); // always exactly kHeaderSize bytes
    std::copy(bytes.begin(), bytes.end(), out.begin());
}

FrameHeader FrameHeader::decode(std::span<const std::byte, kHeaderSize> in)
{
    // The span has exactly 16 bytes, so none of these reads can run past the end.
    BufferReader reader(in);

    FrameHeader header;
    header.magic = reader.u16();
    header.version = reader.u8();
    header.type = static_cast<MessageType>(reader.u8());
    header.flags = reader.u8();
    (void)reader.u8(); // reserved
    (void)reader.u8(); // reserved
    (void)reader.u8(); // reserved
    header.correlationId = reader.u32();
    header.payloadLength = reader.u32();
    return header;
}

} // namespace msgbus::protocol
