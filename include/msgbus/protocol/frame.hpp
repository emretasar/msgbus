#pragma once

#include "msgbus/common/message.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace msgbus::protocol {

// Every frame starts with this 16-byte header (design.md §4.1), all big-endian:
//
//   offset  size  field
//    0      2     magic           always kMagic ("MB")
//    2      1     version         always kVersion
//    3      1     type            a MessageType
//    4      1     flags           kFlagConfirm, kFlagRedelivered
//    5      3     reserved        written as 0, ignored on read
//    8      4     correlationId   matches a reply to its request; 0 = no reply expected
//   12      4     payloadLength   number of payload bytes after the header
inline constexpr std::uint16_t kMagic = 0x4D42; // the ASCII letters 'M' 'B'
inline constexpr std::uint8_t kVersion = 1;
inline constexpr std::size_t kHeaderSize = 16;
inline constexpr std::uint32_t kDefaultMaxFrameSize = 1024 * 1024; // 1 MiB

// Bits in FrameHeader::flags. They can be combined: kFlagConfirm | kFlagRedelivered.
inline constexpr std::uint8_t kFlagConfirm = 0x01;     // the producer wants a PUBACK
inline constexpr std::uint8_t kFlagRedelivered = 0x02; // on DELIVER: sent before, not acked

// The message type codes from design.md §4.3. These numbers are part of the wire
// format and must never change. Some types are not used by the MVP yet.
enum class MessageType : std::uint8_t
{
    Connect = 0x01,
    ConnAck = 0x02,
    Disconnect = 0x03,
    Ping = 0x04,
    Pong = 0x05,

    Subscribe = 0x10,
    SubAck = 0x11,
    Unsubscribe = 0x12,
    Publish = 0x14,
    PubAck = 0x15,
    Message = 0x16,

    QueueDeclare = 0x20,
    Send = 0x22,
    Consume = 0x23,
    ConsumeOk = 0x24,
    Cancel = 0x25,
    Deliver = 0x26,
    Ack = 0x27,
    Nack = 0x28,

    Ok = 0x7E,
    Error = 0x7F,
};

struct FrameHeader
{
    std::uint16_t magic = kMagic;
    std::uint8_t version = kVersion;
    MessageType type{};
    std::uint8_t flags = 0;
    std::uint32_t correlationId = 0;
    std::uint32_t payloadLength = 0;

    // Writes the header into exactly 16 bytes, in the layout shown above.
    void encode(std::span<std::byte, kHeaderSize> out) const;

    // Reads a header from exactly 16 bytes. It does not check magic, version or
    // type; FrameReader and Codec do that, because they know how to report it.
    [[nodiscard]] static FrameHeader decode(std::span<const std::byte, kHeaderSize> in);

    bool operator==(const FrameHeader&) const = default;
};

struct Frame
{
    FrameHeader header;
    Bytes payload;

    bool operator==(const Frame&) const = default;
};

} // namespace msgbus::protocol
