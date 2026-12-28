#include "msgbus/protocol/messages.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace {

using namespace msgbus::protocol;

// ---------------------------------------------------------------------------
// Compile-time checks
// ---------------------------------------------------------------------------

// True if no two message structs in the variant share a kType.
// `Messages...` stands for the variant's alternatives: ConnectMsg, ConnAckMsg, ...
template <typename... Messages>
constexpr bool typesAreUnique(std::type_identity<std::variant<Messages...>>)
{
    const std::array<MessageType, sizeof...(Messages)> types = {Messages::kType...};
    for (std::size_t first = 0; first < types.size(); ++first) {
        for (std::size_t second = first + 1; second < types.size(); ++second) {
            if (types[first] == types[second]) {
                return false;
            }
        }
    }
    return true;
}

static_assert(typesAreUnique(std::type_identity<ProtocolMessage>{}),
              "two message structs have the same kType");

static_assert(std::variant_size_v<ProtocolMessage> == 10, "the MVP has 10 message types");

// ---------------------------------------------------------------------------
// std::visit with one overload per message type
// ---------------------------------------------------------------------------

// A visitor is a class with one operator() per alternative. If a message type
// is added to ProtocolMessage but not here, std::visit doesn't compile.
struct TypeName
{
    std::string operator()(const ConnectMsg&) const { return "CONNECT"; }
    std::string operator()(const ConnAckMsg&) const { return "CONNACK"; }
    std::string operator()(const DisconnectMsg&) const { return "DISCONNECT"; }
    std::string operator()(const SubscribeMsg&) const { return "SUBSCRIBE"; }
    std::string operator()(const SubAckMsg&) const { return "SUBACK"; }
    std::string operator()(const UnsubscribeMsg&) const { return "UNSUBSCRIBE"; }
    std::string operator()(const PublishMsg&) const { return "PUBLISH"; }
    std::string operator()(const MessageMsg&) const { return "MESSAGE"; }
    std::string operator()(const OkMsg&) const { return "OK"; }
    std::string operator()(const ErrorMsg&) const { return "ERROR"; }
};

TEST(ProtocolMessage, VisitPicksTheRightOverload)
{
    EXPECT_EQ(std::visit(TypeName{}, ProtocolMessage{ConnectMsg{}}), "CONNECT");
    EXPECT_EQ(std::visit(TypeName{}, ProtocolMessage{PublishMsg{}}), "PUBLISH");
    EXPECT_EQ(std::visit(TypeName{}, ProtocolMessage{ErrorMsg{}}), "ERROR");
}

TEST(ProtocolMessage, KTypeCanBeReadThroughTheVariant)
{
    // The way the Codec will find the frame type of "some message".
    const ProtocolMessage message = SubscribeMsg{"orders.created"};

    const MessageType type = std::visit(
        [](const auto& concrete) { return std::remove_cvref_t<decltype(concrete)>::kType; },
        message);

    EXPECT_EQ(type, MessageType::Subscribe);
}

// ---------------------------------------------------------------------------
// Equality
// ---------------------------------------------------------------------------

TEST(ProtocolMessage, DefaultConstructedMessagesCompareEqual)
{
    EXPECT_EQ(ConnectMsg{}, ConnectMsg{});
    EXPECT_EQ(ConnAckMsg{}, ConnAckMsg{});
    EXPECT_EQ(DisconnectMsg{}, DisconnectMsg{});
    EXPECT_EQ(SubscribeMsg{}, SubscribeMsg{});
    EXPECT_EQ(SubAckMsg{}, SubAckMsg{});
    EXPECT_EQ(UnsubscribeMsg{}, UnsubscribeMsg{});
    EXPECT_EQ(PublishMsg{}, PublishMsg{});
    EXPECT_EQ(MessageMsg{}, MessageMsg{});
    EXPECT_EQ(OkMsg{}, OkMsg{});
    EXPECT_EQ(ErrorMsg{}, ErrorMsg{});
}

TEST(ProtocolMessage, DifferentFieldValuesAreNotEqual)
{
    MessageMsg original;
    original.subscriptionId = msgbus::SubscriptionId{1};
    original.messageId = msgbus::MessageId{2};
    original.topic = "orders.created";
    original.headers = {{"content-type", "json"}};
    original.payload = msgbus::toBytes("{}");

    MessageMsg copy = original;
    EXPECT_EQ(copy, original);

    copy.payload = msgbus::toBytes("[]"); // only the last field differs
    EXPECT_NE(copy, original);
}

TEST(ProtocolMessage, VariantsCompareTypeFirst)
{
    // Two default messages of different types are never equal, even with no fields.
    const ProtocolMessage ok = OkMsg{};
    const ProtocolMessage disconnect = DisconnectMsg{};

    EXPECT_NE(ok, disconnect);
    EXPECT_EQ(ok, ProtocolMessage{OkMsg{}});
}

} // namespace
