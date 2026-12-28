#include "msgbus/common/errors.hpp"
#include "msgbus/common/message.hpp"
#include "msgbus/protocol/frame_reader.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using msgbus::Bytes;
using msgbus::ErrorCode;
using msgbus::ProtocolError;
using msgbus::protocol::Frame;
using msgbus::protocol::FrameHeader;
using msgbus::protocol::FrameReader;
using msgbus::protocol::kHeaderSize;
using msgbus::protocol::MessageType;

Frame makeFrame(std::uint32_t correlationId, const std::string& payloadText)
{
    Frame frame;
    frame.header.type = MessageType::Publish;
    frame.header.correlationId = correlationId;
    frame.header.payloadLength = static_cast<std::uint32_t>(payloadText.size());
    frame.payload = msgbus::toBytes(payloadText);
    return frame;
}

// The bytes of a frame as they would arrive from the socket: header, then payload.
Bytes toWire(const Frame& frame)
{
    std::array<std::byte, kHeaderSize> header{};
    frame.header.encode(header);

    Bytes wire(header.begin(), header.end());
    wire.insert(wire.end(), frame.payload.begin(), frame.payload.end());
    return wire;
}

// Joins the wire bytes of several frames, like one big chunk from the socket.
Bytes toWire(const std::vector<Frame>& frames)
{
    Bytes wire;
    for (const Frame& frame : frames) {
        const Bytes one = toWire(frame);
        wire.insert(wire.end(), one.begin(), one.end());
    }
    return wire;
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

// Case 1
TEST(FrameReader, OneCompleteFrame)
{
    const Frame frame = makeFrame(1, "hello");

    FrameReader reader;
    reader.feed(toWire(frame));

    EXPECT_EQ(reader.next(), frame);
    EXPECT_EQ(reader.next(), std::nullopt);
}

// Case 2
TEST(FrameReader, OneByteAtATime)
{
    const Frame frame = makeFrame(2, "hello");
    const Bytes wire = toWire(frame);

    FrameReader reader;
    for (std::size_t index = 0; index + 1 < wire.size(); ++index) {
        reader.feed(std::span(wire).subspan(index, 1));
        ASSERT_EQ(reader.next(), std::nullopt)
            << "frame returned after only " << index + 1 << " of " << wire.size() << " bytes";
    }

    reader.feed(std::span(wire).last(1)); // the last byte completes the frame
    EXPECT_EQ(reader.next(), frame);
}

// Case 3
TEST(FrameReader, TwoFramesInOneChunk)
{
    const Frame first = makeFrame(1, "first");
    const Frame second = makeFrame(2, "second");

    FrameReader reader;
    reader.feed(toWire({first, second}));

    EXPECT_EQ(reader.next(), first);
    EXPECT_EQ(reader.next(), second);
    EXPECT_EQ(reader.next(), std::nullopt);
}

// Case 4
TEST(FrameReader, TwoAndAHalfFramesThenTheRest)
{
    const Frame first = makeFrame(1, "aaaa");
    const Frame second = makeFrame(2, "bbbb");
    const Frame third = makeFrame(3, "cccc");
    const Bytes wire = toWire({first, second, third});

    // Each frame is 16 + 4 = 20 bytes, so this cuts the third frame after 10 bytes,
    // in the middle of its header.
    const std::size_t splitAt = wire.size() - 10;
    const std::span<const std::byte> part1 = std::span(wire).first(splitAt);
    const std::span<const std::byte> part2 = std::span(wire).subspan(splitAt);

    FrameReader reader;
    reader.feed(part1);
    EXPECT_EQ(reader.next(), first);
    EXPECT_EQ(reader.next(), second);
    EXPECT_EQ(reader.next(), std::nullopt);

    reader.feed(part2);
    EXPECT_EQ(reader.next(), third);
    EXPECT_EQ(reader.next(), std::nullopt);
}

// Case 5
TEST(FrameReader, SplitBetweenHeaderAndPayload)
{
    const Frame frame = makeFrame(5, "payload");
    const Bytes wire = toWire(frame);

    FrameReader reader;
    reader.feed(std::span(wire).first(kHeaderSize)); // the header only
    EXPECT_EQ(reader.next(), std::nullopt);

    reader.feed(std::span(wire).subspan(kHeaderSize)); // the payload only
    EXPECT_EQ(reader.next(), frame);
}

// Case 6
TEST(FrameReader, EmptyPayload)
{
    Frame ping;
    ping.header.type = MessageType::Ping; // PING has no fields, so payloadLength is 0

    FrameReader reader;
    reader.feed(toWire(ping));

    const std::optional<Frame> received = reader.next();
    ASSERT_TRUE(received.has_value());
    EXPECT_EQ(received->header.type, MessageType::Ping);
    EXPECT_TRUE(received->payload.empty());
}

// Case 7a
TEST(FrameReader, PayloadOfExactlyMaxFrameSizeIsAccepted)
{
    const Frame frame = makeFrame(7, std::string(100, 'x'));

    FrameReader reader(100);
    reader.feed(toWire(frame));
    EXPECT_EQ(reader.next(), frame);
}

// Case 7b
TEST(FrameReader, PayloadOverMaxFrameSizeThrowsBeforePayloadArrives)
{
    const Frame frame = makeFrame(7, std::string(101, 'x'));
    const Bytes wire = toWire(frame);

    FrameReader reader(100);
    reader.feed(std::span(wire).first(kHeaderSize)); // only the header, no payload yet
    expectProtocolError(ErrorCode::FrameTooLarge, [&] { (void)reader.next(); });
}

// Case 8a
TEST(FrameReader, WrongMagicThrows)
{
    Frame frame = makeFrame(8, "x");
    frame.header.magic = 0x4745; // "GE", the start of an HTTP "GET"

    FrameReader reader;
    reader.feed(toWire(frame));
    expectProtocolError(ErrorCode::MalformedFrame, [&] { (void)reader.next(); });
}

// Case 8b
TEST(FrameReader, WrongVersionThrows)
{
    Frame frame = makeFrame(8, "x");
    frame.header.version = 2;

    FrameReader reader;
    reader.feed(toWire(frame));
    expectProtocolError(ErrorCode::UnsupportedVersion, [&] { (void)reader.next(); });
}

// Case 9
TEST(FrameReader, StaysFailedAfterAnError)
{
    Frame broken = makeFrame(9, "x");
    broken.header.version = 2;

    FrameReader reader;
    reader.feed(toWire(broken));
    expectProtocolError(ErrorCode::UnsupportedVersion, [&] { (void)reader.next(); });

    const std::size_t bufferedBeforeFeed = reader.bufferedBytes();
    reader.feed(toWire(makeFrame(10, "valid")));           // a valid frame doesn't help any more
    EXPECT_EQ(reader.bufferedBytes(), bufferedBeforeFeed); // and its bytes aren't kept
    expectProtocolError(ErrorCode::UnsupportedVersion, [&] { (void)reader.next(); });
    expectProtocolError(ErrorCode::UnsupportedVersion, [&] { (void)reader.next(); });
}

// Case 10a
TEST(FrameReader, BufferIsEmptyAfterManyFramesFedOneByOne)
{
    FrameReader reader;
    for (std::uint32_t index = 0; index < 10'000; ++index) {
        const Frame frame = makeFrame(index, "msg");
        reader.feed(toWire(frame));
        ASSERT_EQ(reader.next(), frame);
    }
    EXPECT_EQ(reader.bufferedBytes(), 0U);
}

// Case 10b
TEST(FrameReader, BufferIsEmptyAfterManyFramesFedTogether)
{
    std::vector<Frame> frames;
    for (std::uint32_t index = 0; index < 10'000; ++index) {
        frames.push_back(makeFrame(index, "msg"));
    }

    FrameReader reader;
    reader.feed(toWire(frames));
    for (const Frame& expected : frames) {
        ASSERT_EQ(reader.next(), expected);
    }
    EXPECT_EQ(reader.next(), std::nullopt);
    EXPECT_EQ(reader.bufferedBytes(), 0U);
}

TEST(FrameReader, BufferedBytesCountsUnreadBytes)
{
    const Bytes wire = toWire({makeFrame(1, "abc"), makeFrame(2, "de")}); // 19 + 18 bytes

    FrameReader reader;
    reader.feed(std::span(wire).first(25)); // the first frame plus 6 bytes of the second
    EXPECT_EQ(reader.bufferedBytes(), 25U);

    (void)reader.next();
    EXPECT_EQ(reader.bufferedBytes(), 6U);
}

} // namespace
