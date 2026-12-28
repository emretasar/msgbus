#include "msgbus/common/errors.hpp"
#include "msgbus/common/message.hpp"
#include "msgbus/protocol/codec.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace {

using namespace msgbus::protocol;
using msgbus::Bytes;
using msgbus::ErrorCode;
using msgbus::MessageId;
using msgbus::ProtocolError;
using msgbus::SessionId;
using msgbus::SubscriptionId;

Bytes bytesOf(std::initializer_list<unsigned char> values)
{
    Bytes result;
    for (unsigned char value : values) {
        result.push_back(std::byte{value});
    }
    return result;
}

void expectProtocolError(ErrorCode expected, const std::function<void()>& action)
{
    try {
        action();
    } catch (const ProtocolError& error) {
        EXPECT_EQ(error.code(), expected) << error.what();
        return;
    }
    FAIL() << "expected a ProtocolError, but nothing was thrown";
}

MessageType kTypeOf(const ProtocolMessage& message)
{
    return std::visit(
        [](const auto& concrete) { return std::remove_cvref_t<decltype(concrete)>::kType; },
        message);
}

MessageMsg sampleMessageMsg()
{
    MessageMsg message;
    message.subscriptionId = SubscriptionId{3};
    message.messageId = MessageId{99};
    message.topic = "orders.created";
    message.headers = {{"content-type", "json"}};
    message.payload = msgbus::toBytes("{\"id\":1}");
    return message;
}

// One message of every MVP type, with non-default values in every field.
std::vector<ProtocolMessage> oneOfEachType()
{
    return {
        ConnectMsg{"cli", 30},
        ConnAckMsg{SessionId{7}, 30, kDefaultMaxFrameSize},
        DisconnectMsg{ErrorCode::SlowConsumer},
        SubscribeMsg{"orders.created"},
        SubAckMsg{SubscriptionId{3}},
        UnsubscribeMsg{SubscriptionId{3}},
        PublishMsg{"orders.created", {{"k", "v"}}, msgbus::toBytes("hello")},
        sampleMessageMsg(),
        OkMsg{},
        ErrorMsg{ErrorCode::InvalidName, "topic \"a..b\" is not valid"},
    };
}

// ---------------------------------------------------------------------------
// Round trips
// ---------------------------------------------------------------------------

TEST(Codec, EveryTypeRoundTrips)
{
    for (const ProtocolMessage& original : oneOfEachType()) {
        SCOPED_TRACE("message type " + std::to_string(static_cast<int>(kTypeOf(original))));

        const Frame frame = encode(original);
        EXPECT_EQ(frame.header.type, kTypeOf(original));
        EXPECT_EQ(frame.header.payloadLength, frame.payload.size());
        EXPECT_EQ(decode(frame), original);
    }
}

TEST(Codec, PublishVariantsRoundTrip)
{
    PublishMsg empty{"t", {}, {}};
    PublishMsg large{"t", {}, Bytes(64 * 1024, std::byte{0xAB})};
    PublishMsg withZeros{"t", {}, bytesOf({0x00, 0x01, 0x00, 0x00})};
    PublishMsg threeHeaders{"t", {{"a", "1"}, {"b", "2"}, {"c", "3"}}, msgbus::toBytes("x")};

    for (const PublishMsg& original : {empty, large, withZeros, threeHeaders}) {
        SCOPED_TRACE("payload size " + std::to_string(original.payload.size()) + ", " +
                     std::to_string(original.headers.size()) + " headers");
        EXPECT_EQ(decode(encode(original)), ProtocolMessage{original});
    }
}

TEST(Codec, CorrelationIdAndFlagsGoIntoTheHeader)
{
    const Frame frame = encode(PublishMsg{"t", {}, {}}, 42, kFlagConfirm);

    EXPECT_EQ(frame.header.correlationId, 42U);
    EXPECT_EQ(frame.header.flags, kFlagConfirm);
}

TEST(Codec, DefaultsAreNoCorrelationIdAndNoFlags)
{
    const Frame frame = encode(OkMsg{});

    EXPECT_EQ(frame.header.correlationId, 0U);
    EXPECT_EQ(frame.header.flags, 0);
    EXPECT_TRUE(frame.payload.empty()); // OK has no fields
    EXPECT_EQ(frame.header.payloadLength, 0U);
}

// ---------------------------------------------------------------------------
// Golden payloads: they pin the field order. A round trip alone can't catch
// a field order that is wrong in the same way in encode and decode.
// ---------------------------------------------------------------------------

TEST(Codec, ConnectGoldenPayload)
{
    const Frame frame = encode(ConnectMsg{"ab", 30});
    EXPECT_EQ(frame.payload, bytesOf({
                                 0x00, 0x02, 0x61, 0x62, // client name "ab"
                                 0x00, 0x1E,             // heartbeat 30 s
                             }));
}

TEST(Codec, ConnAckGoldenPayload)
{
    const Frame frame = encode(ConnAckMsg{SessionId{5}, 30, 0x00100000});
    EXPECT_EQ(frame.payload, bytesOf({
                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, // session id 5
                                 0x00, 0x1E,                                     // heartbeat 30 s
                                 0x00, 0x10, 0x00, 0x00,                         // max frame size
                             }));
}

TEST(Codec, MessageGoldenPayload)
{
    const Frame frame =
        encode(MessageMsg{SubscriptionId{1}, MessageId{2}, "t", {}, bytesOf({0xFF})});
    EXPECT_EQ(frame.payload, bytesOf({
                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, // subscription id
                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, // message id
                                 0x00, 0x01, 0x74,                               // topic "t"
                                 0x00, 0x00,                                     // 0 headers
                                 0x00, 0x00, 0x00, 0x01, 0xFF,                   // payload
                             }));
}

TEST(Codec, ErrorGoldenPayload)
{
    const Frame frame = encode(ErrorMsg{ErrorCode::InvalidName, "x"});
    EXPECT_EQ(frame.payload, bytesOf({
                                 0x00, 0x06,       // code 6 = InvalidName
                                 0x00, 0x01, 0x78, // text "x"
                             }));
}

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------

TEST(Codec, TruncatedPayloadThrows)
{
    Frame frame = encode(sampleMessageMsg());
    frame.payload.pop_back();
    frame.header.payloadLength = static_cast<std::uint32_t>(frame.payload.size());

    expectProtocolError(ErrorCode::MalformedFrame, [&] { (void)decode(frame); });
}

TEST(Codec, TrailingBytesThrow)
{
    Frame frame = encode(sampleMessageMsg());
    frame.payload.push_back(std::byte{0x00});
    frame.header.payloadLength = static_cast<std::uint32_t>(frame.payload.size());

    expectProtocolError(ErrorCode::MalformedFrame, [&] { (void)decode(frame); });
}

TEST(Codec, UnknownTypeIsMalformed)
{
    Frame frame;
    frame.header.type = static_cast<MessageType>(0x50); // not in the protocol at all

    expectProtocolError(ErrorCode::MalformedFrame, [&] { (void)decode(frame); });
}

TEST(Codec, NonMvpTypesAreNotSupported)
{
    for (MessageType type : {MessageType::QueueDeclare, MessageType::Ping, MessageType::PubAck,
                             MessageType::Deliver}) {
        SCOPED_TRACE("message type " + std::to_string(static_cast<int>(type)));

        Frame frame;
        frame.header.type = type;
        expectProtocolError(ErrorCode::NotSupported, [&] { (void)decode(frame); });
    }
}

} // namespace
