#include "msgbus/common/errors.hpp"
#include "msgbus/protocol/buffer.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>

namespace {

using msgbus::Bytes;
using msgbus::ErrorCode;
using msgbus::Headers;
using msgbus::ProtocolError;
using msgbus::protocol::BufferWriter;

// Lets the tests write expected output as hex numbers: bytesOf({0x12, 0x34}).
Bytes bytesOf(std::initializer_list<unsigned char> values)
{
    Bytes result;
    for (unsigned char value : values) {
        result.push_back(std::byte{value});
    }
    return result;
}

void expectMalformedFrame(const std::function<void()>& action)
{
    try {
        action();
    } catch (const ProtocolError& error) {
        EXPECT_EQ(error.code(), ErrorCode::MalformedFrame);
        return;
    }
    FAIL() << "expected ProtocolError(MalformedFrame), but nothing was thrown";
}

TEST(BufferWriter, U8)
{
    BufferWriter writer;
    writer.u8(0xAB);
    EXPECT_EQ(writer.take(), bytesOf({0xAB}));
}

TEST(BufferWriter, U16IsBigEndian)
{
    BufferWriter writer;
    writer.u16(0x1234);
    EXPECT_EQ(writer.take(), bytesOf({0x12, 0x34}));
}

TEST(BufferWriter, U32IsBigEndian)
{
    BufferWriter writer;
    writer.u32(1);
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x00, 0x00, 0x01}));
}

TEST(BufferWriter, U64IsBigEndian)
{
    BufferWriter writer;
    writer.u64(0x0102030405060708);
    EXPECT_EQ(writer.take(), bytesOf({0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}));
}

TEST(BufferWriter, MaxValues)
{
    BufferWriter writer;
    writer.u16(UINT16_MAX);
    writer.u64(UINT64_MAX);
    EXPECT_EQ(writer.take(), bytesOf({0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}));
}

TEST(BufferWriter, StrWritesLengthThenBytes)
{
    BufferWriter writer;
    writer.str("ab");
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x02, 0x61, 0x62})); // 'a' = 0x61, 'b' = 0x62
}

TEST(BufferWriter, EmptyStr)
{
    BufferWriter writer;
    writer.str("");
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x00}));
}

TEST(BufferWriter, StrLengthCountsBytesNotCharacters)
{
    BufferWriter writer;
    writer.str("\xC3\xA9"); // "é" is one character, but two bytes in UTF-8
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x02, 0xC3, 0xA9}));
}

TEST(BufferWriter, EmptyBytes)
{
    BufferWriter writer;
    writer.bytes({});
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x00, 0x00, 0x00}));
}

TEST(BufferWriter, BytesWritesLengthThenRawBytes)
{
    BufferWriter writer;
    writer.bytes(bytesOf({0x00, 0xFF, 0x7F}));
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x00, 0x00, 0x03, 0x00, 0xFF, 0x7F}));
}

TEST(BufferWriter, OneHeader)
{
    BufferWriter writer;
    writer.headers({{"k", "v"}});
    // count = 1, then key "k" (length 1, 'k' = 0x6B), then value "v" (length 1, 'v' = 0x76)
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x01, 0x00, 0x01, 0x6B, 0x00, 0x01, 0x76}));
}

TEST(BufferWriter, NoHeaders)
{
    BufferWriter writer;
    writer.headers({});
    EXPECT_EQ(writer.take(), bytesOf({0x00, 0x00}));
}

TEST(BufferWriter, HeadersAreWrittenInKeyOrder)
{
    // Headers is a std::map, so the output is the same no matter the insertion order.
    BufferWriter writer;
    writer.headers({{"b", "2"}, {"a", "1"}});
    EXPECT_EQ(writer.take(), bytesOf({
                                 0x00, 0x02,       // count = 2
                                 0x00, 0x01, 0x61, // key "a"
                                 0x00, 0x01, 0x31, // value "1"
                                 0x00, 0x01, 0x62, // key "b"
                                 0x00, 0x01, 0x32, // value "2"
                             }));
}

TEST(BufferWriter, ValuesAreWrittenInOrder)
{
    BufferWriter writer;
    writer.u8(0x01);
    writer.str("a");
    writer.u16(0x0203);
    EXPECT_EQ(writer.take(), bytesOf({0x01, 0x00, 0x01, 0x61, 0x02, 0x03}));
}

TEST(BufferWriter, StringOfMaxLengthIsAccepted)
{
    BufferWriter writer;
    writer.str(std::string(65'535, 'x'));

    const Bytes result = writer.take();
    ASSERT_EQ(result.size(), 2U + 65'535U);
    EXPECT_EQ(result[0], std::byte{0xFF}); // length 65535 = 0xFFFF
    EXPECT_EQ(result[1], std::byte{0xFF});
}

TEST(BufferWriter, TooLongStringThrows)
{
    BufferWriter writer;
    const std::string tooLong(65'536, 'x');
    expectMalformedFrame([&] { writer.str(tooLong); });
}

TEST(BufferWriter, TooLongHeaderValueThrows)
{
    BufferWriter writer;
    const Headers headers = {{"key", std::string(65'536, 'x')}};
    expectMalformedFrame([&] { writer.headers(headers); });
}

TEST(BufferWriter, TooManyHeadersThrows)
{
    Headers headers;
    for (int index = 0; index < 65'536; ++index) {
        headers.emplace(std::to_string(index), "");
    }

    BufferWriter writer;
    expectMalformedFrame([&] { writer.headers(headers); });
}

TEST(BufferWriter, FailedWriteKeepsEarlierValues)
{
    BufferWriter writer;
    writer.u8(0x01);

    // The bad value comes after a good entry ("a" sorts before "b").
    const Headers headers = {{"a", "ok"}, {"b", std::string(65'536, 'x')}};
    expectMalformedFrame([&] { writer.headers(headers); });

    EXPECT_EQ(writer.take(), bytesOf({0x01})); // nothing from the failed call
}

TEST(BufferWriter, TakeLeavesWriterEmpty)
{
    BufferWriter writer;
    writer.u16(0x1234);
    EXPECT_EQ(writer.take(), bytesOf({0x12, 0x34}));

    EXPECT_TRUE(writer.take().empty());

    writer.u8(0x56); // the writer can be reused after take()
    EXPECT_EQ(writer.take(), bytesOf({0x56}));
}

} // namespace
