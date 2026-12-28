#include "msgbus/protocol/codec.hpp"

#include "msgbus/common/errors.hpp"
#include "msgbus/protocol/buffer.hpp"

#include <limits>
#include <string>
#include <type_traits>
#include <variant>

namespace msgbus::protocol {

namespace {

// ---------------------------------------------------------------------------
// Encoding: one operator() per message type, writing its fields in wire order.
// ---------------------------------------------------------------------------

class PayloadEncoder
{
public:
    explicit PayloadEncoder(BufferWriter& writer) : writer_(writer) {}

    void operator()(const ConnectMsg& message)
    {
        writer_.str(message.clientName);
        writer_.u16(message.heartbeatS);
    }

    void operator()(const ConnAckMsg& message)
    {
        writer_.u64(message.sessionId.value());
        writer_.u16(message.heartbeatS);
        writer_.u32(message.maxFrameSize);
    }

    void operator()(const DisconnectMsg& message)
    {
        writer_.u16(static_cast<std::uint16_t>(message.reason));
    }

    void operator()(const SubscribeMsg& message) { writer_.str(message.pattern); }

    void operator()(const SubAckMsg& message) { writer_.u64(message.subscriptionId.value()); }

    void operator()(const UnsubscribeMsg& message) { writer_.u64(message.subscriptionId.value()); }

    void operator()(const PublishMsg& message)
    {
        writer_.str(message.topic);
        writer_.headers(message.headers);
        writer_.bytes(message.payload);
    }

    void operator()(const MessageMsg& message)
    {
        writer_.u64(message.subscriptionId.value());
        writer_.u64(message.messageId.value());
        writer_.str(message.topic);
        writer_.headers(message.headers);
        writer_.bytes(message.payload);
    }

    void operator()(const OkMsg&) {} // no fields

    void operator()(const ErrorMsg& message)
    {
        writer_.u16(static_cast<std::uint16_t>(message.code));
        writer_.str(message.text);
    }

private:
    BufferWriter& writer_;
};

MessageType typeOf(const ProtocolMessage& message)
{
    // Every struct has a static kType; this reads it from whichever one the variant holds.
    return std::visit(
        [](const auto& concrete) { return std::remove_cvref_t<decltype(concrete)>::kType; },
        message);
}

// ---------------------------------------------------------------------------
// Decoding: one function per message type, reading its fields in wire order.
// Each field gets its own statement, so the reading order is easy to see.
// ---------------------------------------------------------------------------

ConnectMsg readConnect(BufferReader& reader)
{
    ConnectMsg message;
    message.clientName = reader.str();
    message.heartbeatS = reader.u16();
    return message;
}

ConnAckMsg readConnAck(BufferReader& reader)
{
    ConnAckMsg message;
    message.sessionId = SessionId{reader.u64()};
    message.heartbeatS = reader.u16();
    message.maxFrameSize = reader.u32();
    return message;
}

DisconnectMsg readDisconnect(BufferReader& reader)
{
    DisconnectMsg message;
    message.reason = static_cast<ErrorCode>(reader.u16());
    return message;
}

SubscribeMsg readSubscribe(BufferReader& reader)
{
    SubscribeMsg message;
    message.pattern = reader.str();
    return message;
}

SubAckMsg readSubAck(BufferReader& reader)
{
    SubAckMsg message;
    message.subscriptionId = SubscriptionId{reader.u64()};
    return message;
}

UnsubscribeMsg readUnsubscribe(BufferReader& reader)
{
    UnsubscribeMsg message;
    message.subscriptionId = SubscriptionId{reader.u64()};
    return message;
}

PublishMsg readPublish(BufferReader& reader)
{
    PublishMsg message;
    message.topic = reader.str();
    message.headers = reader.headers();
    message.payload = reader.bytes();
    return message;
}

MessageMsg readMessage(BufferReader& reader)
{
    MessageMsg message;
    message.subscriptionId = SubscriptionId{reader.u64()};
    message.messageId = MessageId{reader.u64()};
    message.topic = reader.str();
    message.headers = reader.headers();
    message.payload = reader.bytes();
    return message;
}

ErrorMsg readError(BufferReader& reader)
{
    ErrorMsg message;
    message.code = static_cast<ErrorCode>(reader.u16());
    message.text = reader.str();
    return message;
}

ProtocolMessage readPayload(MessageType type, BufferReader& reader)
{
    switch (type) {
    case MessageType::Connect:
        return readConnect(reader);
    case MessageType::ConnAck:
        return readConnAck(reader);
    case MessageType::Disconnect:
        return readDisconnect(reader);
    case MessageType::Subscribe:
        return readSubscribe(reader);
    case MessageType::SubAck:
        return readSubAck(reader);
    case MessageType::Unsubscribe:
        return readUnsubscribe(reader);
    case MessageType::Publish:
        return readPublish(reader);
    case MessageType::Message:
        return readMessage(reader);
    case MessageType::Ok:
        return OkMsg{}; // no fields
    case MessageType::Error:
        return readError(reader);

    // Part of the protocol, but not implemented in the MVP.
    case MessageType::Ping:
    case MessageType::Pong:
    case MessageType::PubAck:
    case MessageType::QueueDeclare:
    case MessageType::Send:
    case MessageType::Consume:
    case MessageType::ConsumeOk:
    case MessageType::Cancel:
    case MessageType::Deliver:
    case MessageType::Ack:
    case MessageType::Nack: {
        const std::string text =
            "message type " + std::to_string(static_cast<int>(type)) + " is not supported yet";
        throw ProtocolError(ErrorCode::NotSupported, text);
    }

    default: {
        const std::string text = "unknown message type " + std::to_string(static_cast<int>(type));
        throw ProtocolError(ErrorCode::MalformedFrame, text);
    }
    }
}

} // namespace

Frame encode(const ProtocolMessage& message, std::uint32_t correlationId, std::uint8_t flags)
{
    BufferWriter writer;
    std::visit(PayloadEncoder(writer), message);

    Frame frame;
    frame.payload = writer.take();

    // The header stores the length in 32 bits. Only a payload with several
    // multi-GiB fields could go over, but then the cast below would cut it.
    if (frame.payload.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw ProtocolError(ErrorCode::FrameTooLarge, "payload does not fit in a frame");
    }

    frame.header.type = typeOf(message);
    frame.header.flags = flags;
    frame.header.correlationId = correlationId;
    frame.header.payloadLength = static_cast<std::uint32_t>(frame.payload.size());
    return frame;
}

ProtocolMessage decode(const Frame& frame)
{
    BufferReader reader(frame.payload);
    ProtocolMessage message = readPayload(frame.header.type, reader);

    // Every field was read. Anything left means the sender wrote something we don't expect.
    if (reader.remaining() != 0) {
        const std::string text = std::to_string(reader.remaining()) +
                                 " unexpected bytes after the last field of message type " +
                                 std::to_string(static_cast<int>(frame.header.type));
        throw ProtocolError(ErrorCode::MalformedFrame, text);
    }
    return message;
}

} // namespace msgbus::protocol
