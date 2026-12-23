#include "msgbus/common/message.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <string_view>
#include <type_traits>

namespace {

using msgbus::Bytes;
using msgbus::Headers;
using msgbus::Message;
using msgbus::MessageId;
using msgbus::MessagePtr;

using namespace std::string_view_literals;

// A message reached through a MessagePtr is read-only: it points to a const Message.
static_assert(std::is_same_v<MessagePtr::element_type, const Message>);

TEST(ByteHelpers, TextRoundTrips)
{
    EXPECT_EQ(msgbus::toString(msgbus::toBytes("hello")), "hello");
}

TEST(ByteHelpers, EmptyTextRoundTrips)
{
    EXPECT_TRUE(msgbus::toBytes("").empty());
    EXPECT_EQ(msgbus::toString(Bytes{}), "");
}

TEST(ByteHelpers, EmbeddedZeroAndUtf8RoundTrip)
{
    // "sv" keeps the \0 and the bytes after it; a plain "..." would stop at \0.
    const std::string_view text = "h\xC3\xA9llo\0x"sv; // "héllo", a zero byte, "x"
    const Bytes bytes = msgbus::toBytes(text);

    // h, C3, A9, l, l, o, \0, x: "é" is two bytes in UTF-8, so the zero is at index 6.
    ASSERT_EQ(bytes.size(), 8U); // ASSERT: stop here if wrong, before indexing below
    EXPECT_EQ(bytes[6], std::byte{0});
    EXPECT_EQ(bytes[7], std::byte{'x'});
    EXPECT_EQ(msgbus::toString(bytes), text);
}

TEST(ByteHelpers, BytesAreTheCharacterCodes)
{
    const Bytes bytes = msgbus::toBytes("AB");
    ASSERT_EQ(bytes.size(), 2U);
    EXPECT_EQ(bytes[0], std::byte{0x41});
    EXPECT_EQ(bytes[1], std::byte{0x42});
}

TEST(MakeMessage, SetsEveryField)
{
    const auto publishedAt = std::chrono::system_clock::time_point{std::chrono::seconds{1000}};
    const Headers headers{{"content-type", "text"}, {"source", "test"}};

    const MessagePtr message = msgbus::makeMessage(MessageId{7}, "orders.created", headers,
                                                   msgbus::toBytes("payload"), publishedAt);

    ASSERT_NE(message, nullptr);
    EXPECT_EQ(message->id, MessageId{7});
    EXPECT_EQ(message->destination, "orders.created");
    EXPECT_EQ(message->headers, headers);
    EXPECT_EQ(msgbus::toString(message->payload), "payload");
    EXPECT_EQ(message->publishedAt, publishedAt);
}

TEST(MakeMessage, PublishedAtDefaultsToNow)
{
    const auto before = std::chrono::system_clock::now();
    const MessagePtr message = msgbus::makeMessage(MessageId{1}, "t", {}, {});
    const auto after = std::chrono::system_clock::now();

    EXPECT_GE(message->publishedAt, before);
    EXPECT_LE(message->publishedAt, after);
}

TEST(MessagePtr, CopiesShareOneMessage)
{
    const MessagePtr first = msgbus::makeMessage(MessageId{1}, "t", {}, msgbus::toBytes("x"));
    const MessagePtr second = first; // NOLINT(performance-unnecessary-copy-initialization)

    EXPECT_EQ(first.use_count(), 2);
    EXPECT_EQ(first.get(), second.get()); // same object, not a copy
}

} // namespace
