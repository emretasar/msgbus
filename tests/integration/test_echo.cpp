// Integration test for the network layer: a TcpServer whose connections send
// every frame straight back, and real clients (RawClient) talking to it over
// 127.0.0.1. The server runs on 4 threads, so strands matter here.

#include "msgbus/common/errors.hpp"
#include "msgbus/common/message.hpp"
#include "msgbus/net/connection.hpp"
#include "msgbus/net/tcp_server.hpp"
#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/messages.hpp"
#include "raw_client.hpp"

#include <gtest/gtest.h>

#include <asio.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace {

using namespace std::chrono_literals;
using msgbus::ErrorCode;
using msgbus::net::Connection;
using msgbus::net::ConnectionHandler;
using msgbus::net::NewConnectionHandler;
using msgbus::net::TcpServer;
using msgbus::protocol::Frame;
using msgbus::protocol::ProtocolMessage;
using msgbus::protocol::PublishMsg;
using msgbus::testing::RawClient;

// Sends every frame it receives back on the same connection.
// Plays the part the broker's Session will play.
class EchoSession : public ConnectionHandler
{
public:
    explicit EchoSession(std::shared_ptr<Connection> connection)
        : connection_(std::move(connection))
    {}

    void onFrame(Frame&& frame) override { connection_->send(std::move(frame)); }

    void onClosed(std::error_code) override {}

private:
    std::shared_ptr<Connection> connection_; // the cycle is broken by Connection::close()
};

// Starts an EchoSession for every new connection, and remembers the
// connections so the test can close them all at the end.
// Plays the part BrokerServer will play. All its methods run on the server strand.
class EchoServer : public NewConnectionHandler
{
public:
    void onNewConnection(std::shared_ptr<Connection> connection) override
    {
        auto session = std::make_shared<EchoSession>(connection);
        asio::post(connection->executor(), [connection, session] { connection->start(session); });
        connections_.push_back(connection);
    }

    // Closes every connection that is still open. Each close() runs on that
    // connection's own strand.
    void closeAll()
    {
        for (const std::weak_ptr<Connection>& weak : connections_) {
            if (std::shared_ptr<Connection> connection = weak.lock()) {
                asio::post(connection->executor(),
                           [connection] { connection->close(ErrorCode::Ok); });
            }
        }
    }

private:
    // weak_ptr: remembering a connection must not keep it alive.
    std::vector<std::weak_ptr<Connection>> connections_;
};

// A PUBLISH whose payload says which client sent it and which frame it is,
// e.g. "client 3 frame 7", so a test can tell every echoed frame apart.
PublishMsg numberedPublish(int client, int frame)
{
    PublishMsg publish;
    publish.topic = "echo";
    publish.payload =
        msgbus::toBytes("client " + std::to_string(client) + " frame " + std::to_string(frame));
    return publish;
}

class EchoTest : public ::testing::Test
{
protected:
    static constexpr int kServerThreads = 4;

    void SetUp() override
    {
        server.listen({asio::ip::make_address("127.0.0.1"), 0});
        for (int index = 0; index < kServerThreads; ++index) {
            threads.emplace_back([this] { io.run(); });
        }
    }

    void TearDown() override
    {
        stopServerAndCloseConnections();
        // With the acceptor and every connection closed, and the work guard
        // gone, there is no work left, so io.run() returns on every thread.
        keepRunning.reset();
        for (std::thread& thread : threads) {
            thread.join();
        }
    }

    // Stops accepting and closes every server-side connection. Safe to call twice.
    void stopServerAndCloseConnections()
    {
        std::promise<void> done;
        asio::post(server.executor(), [&] {
            server.stop();
            echoServer.closeAll();
            done.set_value();
        });
        done.get_future().wait();
    }

    asio::io_context io;
    // Keeps io.run() going even when there is nothing to do for a moment, e.g.
    // after a test closed all connections but TearDown still has to post to the server.
    asio::executor_work_guard<asio::io_context::executor_type> keepRunning{io.get_executor()};
    EchoServer echoServer;
    TcpServer server{io, echoServer};
    std::vector<std::thread> threads;
};

// Receives one frame and checks it is the PUBLISH numberedPublish(client, frame).
void expectEcho(RawClient& client, int clientNumber, int frameNumber)
{
    const std::optional<ProtocolMessage> reply = client.receive(2s);
    ASSERT_TRUE(reply.has_value()) << "client " << clientNumber << " frame " << frameNumber;
    EXPECT_EQ(*reply, ProtocolMessage(numberedPublish(clientNumber, frameNumber)));
    EXPECT_EQ(client.lastHeader().correlationId, static_cast<std::uint32_t>(frameNumber));
}

TEST_F(EchoTest, OneClientGetsHundredFramesBackInOrder)
{
    RawClient client;
    client.connect(server.localPort());

    for (int frame = 0; frame < 100; ++frame) {
        client.send(numberedPublish(0, frame), static_cast<std::uint32_t>(frame));
    }
    for (int frame = 0; frame < 100; ++frame) {
        expectEcho(client, 0, frame);
    }
}

TEST_F(EchoTest, HundredClientsEachGetTheirOwnFramesBack)
{
    constexpr int kClients = 100;
    constexpr int kFramesPerClient = 10;

    std::vector<std::unique_ptr<RawClient>> clients;
    for (int index = 0; index < kClients; ++index) {
        clients.push_back(std::make_unique<RawClient>());
        clients.back()->connect(server.localPort());
    }

    // Every client sends all its frames before anyone reads, so the server has
    // 100 busy connections at the same time, spread over its 4 threads.
    for (int index = 0; index < kClients; ++index) {
        RawClient& client = *clients[static_cast<std::size_t>(index)];
        for (int frame = 0; frame < kFramesPerClient; ++frame) {
            client.send(numberedPublish(index, frame), static_cast<std::uint32_t>(frame));
        }
    }

    for (int index = 0; index < kClients; ++index) {
        RawClient& client = *clients[static_cast<std::size_t>(index)];
        for (int frame = 0; frame < kFramesPerClient; ++frame) {
            expectEcho(client, index, frame);
        }
    }
}

TEST_F(EchoTest, ClientLeavingMidStreamDoesNotDisturbOthers)
{
    RawClient leaving;
    RawClient staying;
    leaving.connect(server.localPort());
    staying.connect(server.localPort());

    // The leaving client sends a few frames and then only half of the next one,
    // and disconnects without reading anything.
    for (int frame = 0; frame < 5; ++frame) {
        leaving.send(numberedPublish(1, frame), static_cast<std::uint32_t>(frame));
    }
    const msgbus::Bytes halfFrame(8, std::byte{0x4D});
    leaving.sendRaw(halfFrame);
    leaving.close();

    // The other client keeps being served...
    for (int frame = 0; frame < 10; ++frame) {
        staying.send(numberedPublish(2, frame), static_cast<std::uint32_t>(frame));
    }
    for (int frame = 0; frame < 10; ++frame) {
        expectEcho(staying, 2, frame);
    }

    // ...and new clients can still connect.
    RawClient newcomer;
    newcomer.connect(server.localPort());
    newcomer.send(numberedPublish(3, 0), 0);
    expectEcho(newcomer, 3, 0);
}

TEST_F(EchoTest, ReceiveReturnsNothingAfterTimeoutInsteadOfHanging)
{
    RawClient client;
    client.connect(server.localPort());

    const auto start = std::chrono::steady_clock::now();
    const std::optional<ProtocolMessage> reply = client.receive(100ms);
    const auto waited = std::chrono::steady_clock::now() - start;

    EXPECT_FALSE(reply.has_value());
    EXPECT_GE(waited, 100ms);
    EXPECT_LT(waited, 1s);

    // The client still works after a timeout.
    client.send(numberedPublish(0, 0), 0);
    expectEcho(client, 0, 0);
}

TEST_F(EchoTest, WaitClosedSeesTheServerClosing)
{
    RawClient client;
    client.connect(server.localPort());
    client.send(numberedPublish(0, 0), 0);
    expectEcho(client, 0, 0); // the connection is surely set up on the server now

    EXPECT_FALSE(client.waitClosed(50ms)); // nobody has closed it yet

    stopServerAndCloseConnections();
    EXPECT_TRUE(client.waitClosed(2s));
    EXPECT_FALSE(client.receive(50ms).has_value());
}

} // namespace
