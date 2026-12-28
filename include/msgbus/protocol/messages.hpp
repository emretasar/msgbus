#pragma once

#include "msgbus/common/errors.hpp"
#include "msgbus/common/ids.hpp"
#include "msgbus/common/message.hpp"
#include "msgbus/protocol/frame.hpp"

#include <cstdint>
#include <string>
#include <variant>

namespace msgbus::protocol {

// One struct per MVP message type, with the payload fields from design.md §4.3.
// They hold only data: turning them into bytes and back is the Codec's job (T12).
//
// Each struct knows its own type code (kType), so the Codec can fill in the
// frame header without a lookup table. Fields that the design sends as u64 ids
// use the id types from ids.hpp, so a SubscriptionId can't be mixed up with a
// MessageId by accident.

// C -> B, the first frame on every connection.
struct ConnectMsg
{
    static constexpr MessageType kType = MessageType::Connect;

    std::string clientName;
    std::uint16_t heartbeatS = 0; // heartbeat interval in seconds the client asks for

    bool operator==(const ConnectMsg&) const = default;
};

// B -> C, the reply to CONNECT.
struct ConnAckMsg
{
    static constexpr MessageType kType = MessageType::ConnAck;

    SessionId sessionId;
    std::uint16_t heartbeatS = 0;   // heartbeat interval in seconds the broker agreed to
    std::uint32_t maxFrameSize = 0; // the largest payload the broker accepts

    bool operator==(const ConnAckMsg&) const = default;
};

// Either direction: "I'm closing the connection, and this is why".
struct DisconnectMsg
{
    static constexpr MessageType kType = MessageType::Disconnect;

    ErrorCode reason = ErrorCode::Ok; // Ok means a normal goodbye

    bool operator==(const DisconnectMsg&) const = default;
};

// C -> B: start receiving messages for a topic (or, after the MVP, a pattern).
struct SubscribeMsg
{
    static constexpr MessageType kType = MessageType::Subscribe;

    std::string pattern;

    bool operator==(const SubscribeMsg&) const = default;
};

// B -> C, the reply to SUBSCRIBE.
struct SubAckMsg
{
    static constexpr MessageType kType = MessageType::SubAck;

    SubscriptionId subscriptionId;

    bool operator==(const SubAckMsg&) const = default;
};

// C -> B: stop a subscription. The broker answers with OK.
struct UnsubscribeMsg
{
    static constexpr MessageType kType = MessageType::Unsubscribe;

    SubscriptionId subscriptionId;

    bool operator==(const UnsubscribeMsg&) const = default;
};

// C -> B: publish a message to a topic.
struct PublishMsg
{
    static constexpr MessageType kType = MessageType::Publish;

    std::string topic;
    Headers headers;
    Bytes payload;

    bool operator==(const PublishMsg&) const = default;
};

// B -> C: a published message, delivered to one subscription.
struct MessageMsg
{
    static constexpr MessageType kType = MessageType::Message;

    SubscriptionId subscriptionId; // tells the client which subscription it is for
    MessageId messageId;
    std::string topic;
    Headers headers;
    Bytes payload;

    bool operator==(const MessageMsg&) const = default;
};

// B -> C: generic success reply for requests that return no data.
struct OkMsg
{
    static constexpr MessageType kType = MessageType::Ok;

    bool operator==(const OkMsg&) const = default;
};

// B -> C: a request failed. The frame's correlationId says which request.
struct ErrorMsg
{
    static constexpr MessageType kType = MessageType::Error;

    ErrorCode code = ErrorCode::Ok;
    std::string text; // human-readable details, for logs

    bool operator==(const ErrorMsg&) const = default;
};

// Any one of the messages above. Code that handles "some message" takes a
// ProtocolMessage and uses std::visit (or std::get_if) to find out which one it is.
using ProtocolMessage = std::variant<ConnectMsg,     // 0x01
                                     ConnAckMsg,     // 0x02
                                     DisconnectMsg,  // 0x03
                                     SubscribeMsg,   // 0x10
                                     SubAckMsg,      // 0x11
                                     UnsubscribeMsg, // 0x12
                                     PublishMsg,     // 0x14
                                     MessageMsg,     // 0x16
                                     OkMsg,          // 0x7E
                                     ErrorMsg        // 0x7F
                                     >;

} // namespace msgbus::protocol
