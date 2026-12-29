#include "msgbus/common/errors.hpp"
#include "msgbus/common/message.hpp"
#include "msgbus/net/connection.hpp"
#include "msgbus/protocol/frame.hpp"
#include "run_until.hpp"
#include "socket_pair.hpp"

#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace {

using msgbus::Bytes;
using msgbus::ErrorCode;
using msgbus::net::Connection;
using msgbus::protocol::Frame;
using msgbus::protocol::kHeaderSize;
using msgbus::protocol::MessageType;
using msgbus::testing::makeSocketPair;
using msgbus::testing::runUntil;

Frame makeFrame(std::uint32_t correlationId, const std::string& payloadText)
{
    Frame frame;
    frame.header.type = MessageType::Publish;
    frame.header.correlationId = correlationId;
    frame.header.payloadLength = static_cast<std::uint32_t>(payloadText.size());
    frame.payload = msgbus::toBytes(payloadText);
    return frame;
}

// The bytes of one or more frames as the peer writes them to the socket.
Bytes toWire(const std::vector<Frame>& frames)
{
    Bytes wire;
    for (const Frame& frame : frames) {
        std::array<std::byte, kHeaderSize> header{};
        frame.header.encode(header);
        wire.insert(wire.end(), header.begin(), header.end());
        wire.insert(wire.end(), frame.payload.begin(), frame.payload.end());
    }
    return wire;
}

// Records what the Connection reports, so the tests can check it.
struct Recorder
{
    std::vector<Frame> frames;
    int closeCount = 0;
    std::optional<std::error_code> closeReason;
    bool handlersRanOnStrand = true;
};

// Starts `connection` with handlers that write into `recorder`.
void startRecording(const std::shared_ptr<Connection>& connection, Recorder& recorder)
{
    // The handlers capture a weak_ptr: holding a shared_ptr here would keep the
    // Connection alive and spoil the lifetime test.
    std::weak_ptr<Connection> weak = connection;

    connection->start(
        [&recorder, weak](Frame&& frame) {
            if (auto self = weak.lock()) {
                recorder.handlersRanOnStrand &= self->executor().running_in_this_thread();
            }
            recorder.frames.push_back(std::move(frame));
        },
        [&recorder](std::error_code reason) {
            ++recorder.closeCount;
            recorder.closeReason = reason;
        });
}

class ConnectionTest : public ::testing::Test
{
protected:
    asio::io_context io;
    msgbus::testing::SocketPair sockets = makeSocketPair(io);
    Recorder recorder;
};

TEST_F(ConnectionTest, ThreeFramesInOneWrite)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, recorder);

    const std::vector<Frame> sent = {makeFrame(1, "one"), makeFrame(2, "two"), makeFrame(3, "")};
    asio::write(sockets.peer, asio::buffer(toWire(sent)));

    ASSERT_TRUE(runUntil(io, [&] { return recorder.frames.size() == 3; }));
    EXPECT_EQ(recorder.frames, sent);
    EXPECT_TRUE(recorder.handlersRanOnStrand);
}

TEST_F(ConnectionTest, OneFrameByteByByte)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, recorder);

    const Frame sent = makeFrame(7, "hello");
    const Bytes wire = toWire({sent});

    for (std::size_t index = 0; index < wire.size(); ++index) {
        asio::write(sockets.peer, asio::buffer(&wire[index], 1));
        io.run_for(std::chrono::milliseconds(2)); // let the connection read this byte
        if (index + 1 < wire.size()) {
            ASSERT_TRUE(recorder.frames.empty())
                << "frame delivered after " << index + 1 << " of " << wire.size() << " bytes";
        }
    }

    ASSERT_TRUE(runUntil(io, [&] { return recorder.frames.size() == 1; }));
    EXPECT_EQ(recorder.frames.front(), sent);
}

TEST_F(ConnectionTest, PeerClosesGivesEof)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, recorder);

    sockets.peer.shutdown(asio::ip::tcp::socket::shutdown_send);
    sockets.peer.close();

    ASSERT_TRUE(runUntil(io, [&] { return recorder.closeCount > 0; }));
    EXPECT_EQ(recorder.closeCount, 1);
    EXPECT_EQ(recorder.closeReason, asio::error::eof);
}

TEST_F(ConnectionTest, BadMagicClosesWithMalformedFrame)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, recorder);

    // What a web browser would send if pointed at the broker's port.
    const std::string http = "GET / HTTP/1.1\r\nHost: x\r\n\r\n";
    asio::write(sockets.peer, asio::buffer(http));

    ASSERT_TRUE(runUntil(io, [&] { return recorder.closeCount > 0; }));
    EXPECT_EQ(recorder.closeCount, 1);
    EXPECT_EQ(recorder.closeReason, ErrorCode::MalformedFrame);
    EXPECT_TRUE(recorder.frames.empty());
}

TEST_F(ConnectionTest, CloseTwiceCallsHandlerOnce)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, recorder);

    asio::post(connection->executor(), [connection] {
        connection->close(ErrorCode::Ok);
        connection->close(ErrorCode::InternalError); // ignored: already closed
    });

    ASSERT_TRUE(runUntil(io, [&] { return recorder.closeCount > 0; }));
    io.run_for(std::chrono::milliseconds(20)); // give a wrong second call time to show up
    EXPECT_EQ(recorder.closeCount, 1);
    EXPECT_EQ(recorder.closeReason, ErrorCode::Ok);
}

TEST_F(ConnectionTest, HandlerCanCloseTheConnection)
{
    // A Session closes the connection from inside onFrame, e.g. on PUBLISH before
    // CONNECT. The frames after it in the same chunk must not be delivered.
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    std::weak_ptr<Connection> weak = connection;
    int framesSeen = 0;
    int closeCount = 0;

    connection->start(
        [&framesSeen, weak](Frame&&) {
            ++framesSeen;
            if (auto self = weak.lock()) {
                self->close(ErrorCode::NotConnected);
            }
        },
        [&closeCount](std::error_code) { ++closeCount; });

    asio::write(sockets.peer, asio::buffer(toWire({makeFrame(1, "a"), makeFrame(2, "b")})));

    ASSERT_TRUE(runUntil(io, [&] { return closeCount > 0; }));
    io.run_for(std::chrono::milliseconds(20));
    EXPECT_EQ(framesSeen, 1);
    EXPECT_EQ(closeCount, 1);
}

TEST_F(ConnectionTest, DestroyedAfterPeerDisconnects)
{
    std::weak_ptr<Connection> weak;
    {
        auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
        weak = connection;

        // Like a real Session: the handlers hold a shared_ptr to the Connection,
        // which is a cycle (Connection -> handler -> Connection). close() must break it.
        connection->start([connection](Frame&&) {}, [connection](std::error_code) {});
    } // our own pointer is gone; the handlers and the read loop still hold it

    ASSERT_FALSE(weak.expired());

    sockets.peer.close();
    EXPECT_TRUE(runUntil(io, [&] { return weak.expired(); }))
        << "the Connection is still alive after the peer disconnected";
}

} // namespace
