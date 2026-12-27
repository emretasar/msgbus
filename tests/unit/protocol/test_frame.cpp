#include "msgbus/protocol/frame.hpp"
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using msgbus::protocol::FrameHeader;
using msgbus::protocol::kHeaderSize;
using msgbus::protocol::MessageType;

using HeaderBytes = std::array<std::byte, kHeaderSize>;

// Lets the tests write the 16 header bytes as hex numbers.
HeaderBytes headerBytesOf(std::initializer_list<unsigned char> values)
{
    HeaderBytes result{};
    std::size_t index = 0;
    for (unsigned char value : values) {
        result.at(index) = std::byte{value};
        ++index;
    }
    return result;
}

HeaderBytes encode(const FrameHeader& header)
{
    HeaderBytes bytes{};
    header.encode(bytes);
    return bytes;
}

TEST(FrameHeader, GoldenVector)
{
    FrameHeader header;
    header.type = MessageType::Publish;
    header.flags = msgbus::protocol::kFlagConfirm;
    header.correlationId = 7;
    header.payloadLength = 5;

    const HeaderBytes expected = headerBytesOf({
        0x4D, 0x42,             // magic "MB"
        0x01,                   // version
        0x14,                   // type PUBLISH
        0x01,                   // flags CONFIRM
        0x00, 0x00, 0x00,       // reserved
        0x00, 0x00, 0x00, 0x07, // correlation id
        0x00, 0x00, 0x00, 0x05, // payload length
    });
    EXPECT_EQ(encode(header), expected);
}

TEST(FrameHeader, DefaultsAreMagicAndVersion)
{
    const FrameHeader header;
    EXPECT_EQ(header.magic, 0x4D42);
    EXPECT_EQ(header.version, 1);
    EXPECT_EQ(header.flags, 0);
    EXPECT_EQ(header.correlationId, 0U);
    EXPECT_EQ(header.payloadLength, 0U);
}

TEST(FrameHeader, EncodeDecodeRoundTrip)
{
    FrameHeader header;
    header.type = MessageType::Deliver;
    header.flags = msgbus::protocol::kFlagConfirm | msgbus::protocol::kFlagRedelivered;
    header.correlationId = UINT32_MAX;
    header.payloadLength = 0x01020304;

    EXPECT_EQ(FrameHeader::decode(encode(header)), header);
}

TEST(FrameHeader, DecodeReadsEveryField)
{
    const HeaderBytes bytes = headerBytesOf({
        0x4D, 0x42,             // magic
        0x01,                   // version
        0x7F,                   // type ERROR
        0x02,                   // flags REDELIVERED
        0x00, 0x00, 0x00,       // reserved
        0x12, 0x34, 0x56, 0x78, // correlation id
        0x00, 0x10, 0x00, 0x00, // payload length = 1 MiB
    });

    const FrameHeader header = FrameHeader::decode(bytes);
    EXPECT_EQ(header.magic, 0x4D42);
    EXPECT_EQ(header.version, 1);
    EXPECT_EQ(header.type, MessageType::Error);
    EXPECT_EQ(header.flags, msgbus::protocol::kFlagRedelivered);
    EXPECT_EQ(header.correlationId, 0x12345678U);
    EXPECT_EQ(header.payloadLength, msgbus::protocol::kDefaultMaxFrameSize);
}

TEST(FrameHeader, DecodeIgnoresReservedBytes)
{
    const HeaderBytes withZeros = headerBytesOf({
        0x4D, 0x42,             // magic
        0x01,                   // version
        0x04,                   // type PING
        0x00,                   // flags
        0x00, 0x00, 0x00,       // reserved
        0x00, 0x00, 0x00, 0x09, // correlation id
        0x00, 0x00, 0x00, 0x00, // payload length
    });
    HeaderBytes withGarbage = withZeros;
    withGarbage[5] = std::byte{0xAA};
    withGarbage[6] = std::byte{0xBB};
    withGarbage[7] = std::byte{0xCC};

    EXPECT_EQ(FrameHeader::decode(withGarbage), FrameHeader::decode(withZeros));
}

TEST(FrameHeader, DecodeDoesNotValidate)
{
    // Wrong magic, version 2, unknown type 0xEE: decode returns them as they are.
    // Rejecting them is the job of FrameReader (magic, version) and Codec (type).
    const HeaderBytes bytes = headerBytesOf({
        0x12, 0x34,             // magic: wrong
        0x02,                   // version: 2
        0xEE,                   // type: unknown
        0x00,                   // flags
        0x00, 0x00, 0x00,       // reserved
        0x00, 0x00, 0x00, 0x00, // correlation id
        0x00, 0x00, 0x00, 0x00, // payload length
    });

    const FrameHeader header = FrameHeader::decode(bytes);
    EXPECT_EQ(header.magic, 0x1234);
    EXPECT_EQ(header.version, 2);
    EXPECT_EQ(static_cast<int>(header.type), 0xEE);
}

TEST(FrameHeader, Constants)
{
    EXPECT_EQ(msgbus::protocol::kHeaderSize, 16U);
    EXPECT_EQ(msgbus::protocol::kDefaultMaxFrameSize, 1'048'576U);
    EXPECT_EQ(msgbus::protocol::kFlagConfirm, 0x01);
    EXPECT_EQ(msgbus::protocol::kFlagRedelivered, 0x02);
}

struct TypeCode
{
    MessageType type;
    int code;
};

TEST(MessageType, CodesMatchTheDesign)
{
    // The full table from design.md §4.3. A wrong number here breaks the wire format.
    const std::vector<TypeCode> table = {
        {MessageType::Connect, 0x01},    {MessageType::ConnAck, 0x02},
        {MessageType::Disconnect, 0x03}, {MessageType::Ping, 0x04},
        {MessageType::Pong, 0x05},       {MessageType::Subscribe, 0x10},
        {MessageType::SubAck, 0x11},     {MessageType::Unsubscribe, 0x12},
        {MessageType::Publish, 0x14},    {MessageType::PubAck, 0x15},
        {MessageType::Message, 0x16},    {MessageType::QueueDeclare, 0x20},
        {MessageType::Send, 0x22},       {MessageType::Consume, 0x23},
        {MessageType::ConsumeOk, 0x24},  {MessageType::Cancel, 0x25},
        {MessageType::Deliver, 0x26},    {MessageType::Ack, 0x27},
        {MessageType::Nack, 0x28},       {MessageType::Ok, 0x7E},
        {MessageType::Error, 0x7F},
    };

    for (const TypeCode& row : table) {
        SCOPED_TRACE("code " + std::to_string(row.code));
        EXPECT_EQ(static_cast<int>(row.type), row.code);
    }
}

} // namespace
