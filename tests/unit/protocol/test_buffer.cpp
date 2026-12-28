#include "msgbus/common/errors.hpp"
#include "msgbus/protocol/buffer.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using msgbus::Bytes;
using msgbus::ErrorCode;
using msgbus::Headers;
using msgbus::ProtocolError;
using msgbus::protocol::BufferReader;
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

// ---------------------------------------------------------------------------
// BufferReader
// ---------------------------------------------------------------------------

TEST(BufferReader, IntegersRoundTrip)
{
    BufferWriter writer;
    writer.u8(0xAB);
    writer.u16(0x1234);
    writer.u32(0x89ABCDEF);
    writer.u64(0x0102030405060708);
    const Bytes data = writer.take();

    BufferReader reader(data);
    EXPECT_EQ(reader.u8(), 0xAB);
    EXPECT_EQ(reader.u16(), 0x1234);
    EXPECT_EQ(reader.u32(), 0x89ABCDEFU);
    EXPECT_EQ(reader.u64(), 0x0102030405060708U);
}

TEST(BufferReader, MaxValuesRoundTrip)
{
    BufferWriter writer;
    writer.u8(UINT8_MAX);
    writer.u16(UINT16_MAX);
    writer.u32(UINT32_MAX);
    writer.u64(UINT64_MAX);
    const Bytes data = writer.take();

    BufferReader reader(data);
    EXPECT_EQ(reader.u8(), UINT8_MAX);
    EXPECT_EQ(reader.u16(), UINT16_MAX);
    EXPECT_EQ(reader.u32(), UINT32_MAX);
    EXPECT_EQ(reader.u64(), UINT64_MAX);
}

TEST(BufferReader, ReadsBigEndian)
{
    // Golden bytes, not produced by BufferWriter, so the reader is checked on its own.
    const Bytes data = bytesOf({0x12, 0x34, 0x00, 0x00, 0x00, 0x01});

    BufferReader reader(data);
    EXPECT_EQ(reader.u16(), 0x1234);
    EXPECT_EQ(reader.u32(), 1U);
}

TEST(BufferReader, StringsRoundTrip)
{
    BufferWriter writer;
    writer.str("hello");
    writer.str("");
    writer.str("h\xC3\xA9llo"); // "héllo" in UTF-8
    const Bytes data = writer.take();

    BufferReader reader(data);
    EXPECT_EQ(reader.str(), "hello");
    EXPECT_EQ(reader.str(), "");
    EXPECT_EQ(reader.str(), "h\xC3\xA9llo");
}

TEST(BufferReader, BytesRoundTrip)
{
    const Bytes payload = bytesOf({0x00, 0xFF, 0x00, 0x7F});

    BufferWriter writer;
    writer.bytes(payload);
    writer.bytes({});
    const Bytes data = writer.take();

    BufferReader reader(data);
    EXPECT_EQ(reader.bytes(), payload);
    EXPECT_TRUE(reader.bytes().empty());
}

TEST(BufferReader, HeadersRoundTrip)
{
    const Headers headers = {{"content-type", "json"}, {"trace-id", "abc123"}};

    BufferWriter writer;
    writer.headers(headers);
    writer.headers({});
    const Bytes data = writer.take();

    BufferReader reader(data);
    EXPECT_EQ(reader.headers(), headers);
    EXPECT_TRUE(reader.headers().empty());
}

TEST(BufferReader, MixedSequenceRoundTrips)
{
    const Headers headers = {{"k", "v"}};
    const Bytes payload = bytesOf({0xDE, 0xAD});

    BufferWriter writer;
    writer.u8(7);
    writer.str("orders.eu");
    writer.u32(42);
    writer.headers(headers);
    writer.bytes(payload);
    const Bytes data = writer.take();

    BufferReader reader(data);
    EXPECT_EQ(reader.u8(), 7);
    EXPECT_EQ(reader.str(), "orders.eu");
    EXPECT_EQ(reader.u32(), 42U);
    EXPECT_EQ(reader.headers(), headers);
    EXPECT_EQ(reader.bytes(), payload);
    EXPECT_EQ(reader.remaining(), 0U);
}

TEST(BufferReader, RemainingCountsUnreadBytes)
{
    BufferWriter writer;
    writer.u8(1);      // 1 byte
    writer.u16(2);     // 2 bytes
    writer.str("abc"); // 2 + 3 bytes
    writer.u64(4);     // 8 bytes
    const Bytes data = writer.take();

    BufferReader reader(data);
    EXPECT_EQ(reader.remaining(), 16U);
    (void)reader.u8();
    EXPECT_EQ(reader.remaining(), 15U);
    (void)reader.u16();
    EXPECT_EQ(reader.remaining(), 13U);
    (void)reader.str();
    EXPECT_EQ(reader.remaining(), 8U);
    (void)reader.u64();
    EXPECT_EQ(reader.remaining(), 0U);
}

TEST(BufferReader, EmptyDataThrows)
{
    BufferReader reader(Bytes{});
    EXPECT_EQ(reader.remaining(), 0U);
    expectMalformedFrame([&] { (void)reader.u8(); });
}

// One row per type: how to write a sample value, and how to read it back.
struct TypeCase
{
    std::string name;
    std::function<void(BufferWriter&)> write;
    std::function<void(BufferReader&)> read;
};

const std::vector<TypeCase> kTypeCases = {
    {"u8", [](BufferWriter& w) { w.u8(1); }, [](BufferReader& r) { (void)r.u8(); }},
    {"u16", [](BufferWriter& w) { w.u16(1); }, [](BufferReader& r) { (void)r.u16(); }},
    {"u32", [](BufferWriter& w) { w.u32(1); }, [](BufferReader& r) { (void)r.u32(); }},
    {"u64", [](BufferWriter& w) { w.u64(1); }, [](BufferReader& r) { (void)r.u64(); }},
    {"str", [](BufferWriter& w) { w.str("abc"); }, [](BufferReader& r) { (void)r.str(); }},
    {"bytes", [](BufferWriter& w) { w.bytes(bytesOf({1, 2, 3})); },
     [](BufferReader& r) { (void)r.bytes(); }},
    {"headers", [](BufferWriter& w) { w.headers({{"k", "v"}}); },
     [](BufferReader& r) { (void)r.headers(); }},
};

TEST(BufferReader, EveryTypeThrowsWhenLastByteIsMissing)
{
    for (const TypeCase& type : kTypeCases) {
        SCOPED_TRACE("type: " + type.name);

        BufferWriter writer;
        type.write(writer);
        Bytes data = writer.take();
        data.pop_back(); // cut the last byte

        BufferReader reader(data);
        expectMalformedFrame([&] { type.read(reader); });
    }
}

TEST(BufferReader, EveryTypeReadsExactlyWhatWasWritten)
{
    // The positive twin of the test above: with all bytes present, nothing throws
    // and nothing is left over.
    for (const TypeCase& type : kTypeCases) {
        SCOPED_TRACE("type: " + type.name);

        BufferWriter writer;
        type.write(writer);
        const Bytes data = writer.take();

        BufferReader reader(data);
        EXPECT_NO_THROW(type.read(reader));
        EXPECT_EQ(reader.remaining(), 0U);
    }
}

TEST(BufferReader, StringLengthBiggerThanDataThrows)
{
    // The length prefix says 10 bytes follow, but only 3 are there.
    const Bytes data = bytesOf({0x00, 0x0A, 0x61, 0x62, 0x63});

    BufferReader reader(data);
    expectMalformedFrame([&] { (void)reader.str(); });
}

TEST(BufferReader, HugeBytesLengthThrowsWithoutAllocating)
{
    // A broken or hostile length prefix of 4 GiB - 1, followed by 2 bytes.
    const Bytes data = bytesOf({0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x02});

    BufferReader reader(data);
    expectMalformedFrame([&] { (void)reader.bytes(); });
}

TEST(BufferReader, DuplicateHeaderKeyThrows)
{
    // BufferWriter can't produce this (Headers is a map), but a broken peer could.
    const Bytes data = bytesOf({
        0x00, 0x02,       // count = 2
        0x00, 0x01, 0x6B, // key "k"
        0x00, 0x01, 0x31, // value "1"
        0x00, 0x01, 0x6B, // key "k" again
        0x00, 0x01, 0x32, // value "2"
    });

    BufferReader reader(data);
    expectMalformedFrame([&] { (void)reader.headers(); });
}

} // namespace
