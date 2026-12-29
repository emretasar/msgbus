#include "msgbus/common/errors.hpp"
#include "msgbus/common/message.hpp"
#include "msgbus/net/connection.hpp"
#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/frame_reader.hpp"
#include "recording_handler.hpp"
#include "run_until.hpp"
#include "socket_pair.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <vector>

namespace {

using msgbus::Bytes;
using msgbus::ErrorCode;
using msgbus::net::Connection;
using msgbus::net::ConnectionHandler;
using msgbus::protocol::Frame;
using msgbus::protocol::FrameReader;
using msgbus::protocol::kHeaderSize;
using msgbus::protocol::MessageType;
using msgbus::testing::makeSocketPair;
using msgbus::testing::RecordingHandler;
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

// Does nothing; for tests that only care about the write side or about lifetime.
class IgnoreEverything : public ConnectionHandler
{
public:
    void onFrame(Frame&&) override {}
    void onClosed(std::error_code) override {}
};

// Starts `connection` with `handler`, and lets the handler check the strand.
void startRecording(const std::shared_ptr<Connection>& connection,
                    const std::shared_ptr<RecordingHandler>& handler)
{
    handler->connection = connection;
    connection->start(handler);
}

class ConnectionTest : public ::testing::Test
{
protected:
    asio::io_context io;
    msgbus::testing::SocketPair sockets = makeSocketPair(io);
    std::shared_ptr<RecordingHandler> handler = std::make_shared<RecordingHandler>();
};

TEST_F(ConnectionTest, ThreeFramesInOneWrite)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    const std::vector<Frame> sent = {makeFrame(1, "one"), makeFrame(2, "two"), makeFrame(3, "")};
    asio::write(sockets.peer, asio::buffer(toWire(sent)));

    ASSERT_TRUE(runUntil(io, [&] { return handler->frames.size() == 3; }));
    EXPECT_EQ(handler->frames, sent);
    EXPECT_TRUE(handler->alwaysCalledOnStrand);
}

TEST_F(ConnectionTest, OneFrameByteByByte)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    const Frame sent = makeFrame(7, "hello");
    const Bytes wire = toWire({sent});

    for (std::size_t index = 0; index < wire.size(); ++index) {
        asio::write(sockets.peer, asio::buffer(&wire[index], 1));
        io.run_for(std::chrono::milliseconds(2)); // let the connection read this byte
        if (index + 1 < wire.size()) {
            ASSERT_TRUE(handler->frames.empty())
                << "frame delivered after " << index + 1 << " of " << wire.size() << " bytes";
        }
    }

    ASSERT_TRUE(runUntil(io, [&] { return handler->frames.size() == 1; }));
    EXPECT_EQ(handler->frames.front(), sent);
}

TEST_F(ConnectionTest, PeerClosesGivesEof)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    sockets.peer.shutdown(asio::ip::tcp::socket::shutdown_send);
    sockets.peer.close();

    ASSERT_TRUE(runUntil(io, [&] { return handler->closeCount > 0; }));
    EXPECT_EQ(handler->closeCount, 1);
    EXPECT_EQ(handler->closeReason, asio::error::eof);
}

TEST_F(ConnectionTest, BadMagicClosesWithMalformedFrame)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    // What a web browser would send if pointed at the broker's port.
    const std::string http = "GET / HTTP/1.1\r\nHost: x\r\n\r\n";
    asio::write(sockets.peer, asio::buffer(http));

    ASSERT_TRUE(runUntil(io, [&] { return handler->closeCount > 0; }));
    EXPECT_EQ(handler->closeCount, 1);
    EXPECT_EQ(handler->closeReason, ErrorCode::MalformedFrame);
    EXPECT_TRUE(handler->frames.empty());
}

TEST_F(ConnectionTest, CloseTwiceCallsHandlerOnce)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    asio::post(connection->executor(), [connection] {
        connection->close(ErrorCode::Ok);
        connection->close(ErrorCode::InternalError); // ignored: already closed
    });

    ASSERT_TRUE(runUntil(io, [&] { return handler->closeCount > 0; }));
    io.run_for(std::chrono::milliseconds(20)); // give a wrong second call time to show up
    EXPECT_EQ(handler->closeCount, 1);
    EXPECT_EQ(handler->closeReason, ErrorCode::Ok);
}

TEST_F(ConnectionTest, HandlerCanCloseTheConnection)
{
    // A Session closes the connection from inside onFrame, e.g. on PUBLISH before
    // CONNECT. The frames after it in the same chunk must not be delivered.
    class CloseOnFirstFrame : public RecordingHandler
    {
    public:
        void onFrame(Frame&& frame) override
        {
            RecordingHandler::onFrame(std::move(frame));
            if (std::shared_ptr<Connection> self = connection.lock()) {
                self->close(ErrorCode::NotConnected);
            }
        }
    };

    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    auto closer = std::make_shared<CloseOnFirstFrame>();
    startRecording(connection, closer);

    asio::write(sockets.peer, asio::buffer(toWire({makeFrame(1, "a"), makeFrame(2, "b")})));

    ASSERT_TRUE(runUntil(io, [&] { return closer->closeCount > 0; }));
    io.run_for(std::chrono::milliseconds(20));
    EXPECT_EQ(closer->frames.size(), 1U);
    EXPECT_EQ(closer->closeCount, 1);
    EXPECT_EQ(closer->closeReason, ErrorCode::NotConnected);
}

TEST_F(ConnectionTest, DestroyedAfterPeerDisconnects)
{
    std::weak_ptr<Connection> weak;
    {
        auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
        weak = connection;

        // Like a real Session: the handler holds a shared_ptr to the Connection,
        // which is a cycle (Connection -> handler -> Connection). close() must break it.
        class HoldsItsConnection : public IgnoreEverything
        {
        public:
            std::shared_ptr<Connection> connection;
        };
        auto holder = std::make_shared<HoldsItsConnection>();
        holder->connection = connection;
        connection->start(holder);
    } // our own pointers are gone; the cycle and the read loop still hold them

    ASSERT_FALSE(weak.expired());

    sockets.peer.close();
    EXPECT_TRUE(runUntil(io, [&] { return weak.expired(); }))
        << "the Connection is still alive after the peer disconnected";
}

// ---------------------------------------------------------------------------
// Write side (T14)
// ---------------------------------------------------------------------------

// Runs `function` on the connection's strand and returns its result. Connection
// methods must be called on the strand, so the tests do it this way too.
template <typename Function>
auto runOnStrand(asio::io_context& io, const std::shared_ptr<Connection>& connection,
                 Function function)
{
    std::optional<decltype(function())> result;
    asio::post(connection->executor(), [&] { result = function(); });
    runUntil(io, [&] { return result.has_value(); });
    return *result;
}

// The test's side of the socket: reads everything the Connection sends and cuts
// it into frames, like a real client would.
struct PeerInbox
{
    FrameReader frameReader;
    std::vector<Frame> frames;
    bool sawEof = false;
};

asio::awaitable<void> readIntoInbox(asio::ip::tcp::socket& peer, PeerInbox& inbox)
{
    std::vector<std::byte> chunk(64 * 1024);
    while (true) {
        auto [error, bytesRead] =
            co_await peer.async_read_some(asio::buffer(chunk), asio::as_tuple(asio::use_awaitable));
        if (error) {
            inbox.sawEof = (error == asio::error::eof);
            co_return;
        }
        inbox.frameReader.feed(std::span(chunk).first(bytesRead));
        while (std::optional<Frame> frame = inbox.frameReader.next()) {
            inbox.frames.push_back(std::move(*frame));
        }
    }
}

TEST_F(ConnectionTest, ThousandFramesArriveCompleteAndInOrder)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    PeerInbox inbox;
    asio::co_spawn(io, readIntoInbox(sockets.peer, inbox), asio::detached);

    // Random payload sizes from 0 to 4 KiB. A fixed seed makes every run the same.
    std::mt19937 random(42);
    std::uniform_int_distribution<std::size_t> payloadSize(0, 4096);

    std::vector<Frame> sent;
    for (std::uint32_t index = 0; index < 1000; ++index) {
        Frame frame;
        frame.header.type = MessageType::Message;
        frame.header.correlationId = index;
        frame.payload = Bytes(payloadSize(random), static_cast<std::byte>(index));
        frame.header.payloadLength = static_cast<std::uint32_t>(frame.payload.size());
        sent.push_back(frame);
    }

    // Queue all of them at once, so the write loop has to deal with a long outbox.
    const bool allQueued = runOnStrand(io, connection, [&] {
        bool ok = true;
        for (const Frame& frame : sent) {
            ok = ok && connection->send(frame);
        }
        return ok;
    });
    ASSERT_TRUE(allQueued);

    ASSERT_TRUE(
        runUntil(io, [&] { return inbox.frames.size() == sent.size(); }, std::chrono::seconds(10)));
    EXPECT_EQ(inbox.frames, sent);

    // The outbox must end up empty. Wait for it instead of checking once: the peer
    // can read the last byte before the Connection has handled the "write finished"
    // event that removes the frames from its outbox. On Windows this happens often.
    const auto outboxIsEmpty = [&] {
        return runOnStrand(io, connection, [&] { return connection->outboxBytes(); }) == 0;
    };
    EXPECT_TRUE(runUntil(io, outboxIsEmpty));
}

TEST_F(ConnectionTest, SendRefusesFramesWhenOutboxIsFull)
{
    // Small socket buffers, so the operating system can't absorb much data and the
    // outbox fills up quickly. The peer never reads.
    sockets.accepted.set_option(asio::socket_base::send_buffer_size(4096));
    sockets.peer.set_option(asio::socket_base::receive_buffer_size(4096));

    constexpr std::size_t kLimit = 10 * 1024;
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted),
                                                   msgbus::protocol::kDefaultMaxFrameSize, kLimit);
    startRecording(connection, handler);

    Frame frame = makeFrame(1, std::string(1024, 'x'));

    bool refused = false;
    for (int attempt = 0; attempt < 10'000 && !refused; ++attempt) {
        refused = !runOnStrand(io, connection, [&] { return connection->send(frame); });
        io.poll(); // let the write loop move what it can into the socket
    }

    EXPECT_TRUE(refused) << "send() never returned false";
    EXPECT_LE(runOnStrand(io, connection, [&] { return connection->outboxBytes(); }), kLimit);
    EXPECT_EQ(handler->closeCount, 0); // a full outbox alone doesn't close the connection
}

TEST_F(ConnectionTest, CloseAfterFlushDeliversQueuedFramesThenEof)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    PeerInbox inbox;
    asio::co_spawn(io, readIntoInbox(sockets.peer, inbox), asio::detached);

    Frame error = makeFrame(5, "bad topic");
    error.header.type = MessageType::Error;

    asio::post(connection->executor(), [&] {
        connection->send(error);
        connection->closeAfterFlush(ErrorCode::InvalidName);
        EXPECT_FALSE(connection->send(makeFrame(6, "too late"))); // nothing after the last frame
    });

    ASSERT_TRUE(runUntil(io, [&] { return inbox.sawEof; }));
    ASSERT_EQ(inbox.frames.size(), 1U);
    EXPECT_EQ(inbox.frames.front(), error);
    EXPECT_EQ(handler->closeCount, 1);
    EXPECT_EQ(handler->closeReason, ErrorCode::InvalidName);
}

TEST_F(ConnectionTest, CloseAfterFlushWithEmptyOutboxClosesAtOnce)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    asio::post(connection->executor(), [&] { connection->closeAfterFlush(ErrorCode::Ok); });

    ASSERT_TRUE(runUntil(io, [&] { return handler->closeCount > 0; }));
    EXPECT_EQ(handler->closeReason, ErrorCode::Ok);
}

TEST_F(ConnectionTest, SendAfterCloseReturnsFalse)
{
    auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
    startRecording(connection, handler);

    const bool accepted = runOnStrand(io, connection, [&] {
        connection->close(ErrorCode::Ok);
        return connection->send(makeFrame(1, "x"));
    });

    EXPECT_FALSE(accepted);
}

TEST_F(ConnectionTest, DestroyedAfterCloseWhileFramesAreQueued)
{
    // Both loops must end on close(), even with a full outbox and a peer that
    // doesn't read, or they would keep the Connection alive forever.
    std::weak_ptr<Connection> weak;
    {
        auto connection = std::make_shared<Connection>(std::move(sockets.accepted));
        weak = connection;
        connection->start(std::make_shared<IgnoreEverything>());

        asio::post(connection->executor(), [connection] {
            for (int index = 0; index < 100; ++index) {
                connection->send(makeFrame(1, std::string(4096, 'x')));
            }
            connection->close(ErrorCode::Ok);
        });
    }

    EXPECT_TRUE(runUntil(io, [&] { return weak.expired(); }));
}

} // namespace
