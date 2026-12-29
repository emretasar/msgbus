#include "msgbus/net/connection.hpp"
#include "msgbus/net/tcp_server.hpp"
#include "msgbus/protocol/frame.hpp"
#include "recording_handler.hpp"
#include "run_until.hpp"

#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <set>
#include <system_error>
#include <vector>

namespace {

using asio::ip::tcp;
using msgbus::net::Connection;
using msgbus::net::NewConnectionHandler;
using msgbus::net::TcpServer;
using msgbus::testing::RecordingHandler;
using msgbus::testing::runUntil;

// 127.0.0.1, not 0.0.0.0: listening only on loopback doesn't trigger a
// Windows Firewall prompt. Port 0: the OS picks a free port.
const tcp::endpoint kAnyLoopbackPort{asio::ip::make_address("127.0.0.1"), 0};

tcp::endpoint serverEndpoint(const TcpServer& server)
{
    return {asio::ip::make_address("127.0.0.1"), server.localPort()};
}

// Runs server.stop() on the server's strand, as the threading rule asks.
void stopOnStrand(asio::io_context& io, TcpServer& server)
{
    bool stopped = false;
    asio::post(server.executor(), [&] {
        server.stop();
        stopped = true;
    });
    runUntil(io, [&] { return stopped; });
}

// The tests' NewConnectionHandler: keeps every new connection in a list, so the
// tests can count and use them.
class CollectConnections : public NewConnectionHandler
{
public:
    void onNewConnection(std::shared_ptr<Connection> connection) override
    {
        connections.push_back(std::move(connection));
    }

    std::vector<std::shared_ptr<Connection>> connections;
};

// Does nothing with new connections; for servers whose clients don't matter.
class IgnoreConnections : public NewConnectionHandler
{
public:
    void onNewConnection(std::shared_ptr<Connection>) override {}
};

class TcpServerTest : public ::testing::Test
{
protected:
    asio::io_context io;
    CollectConnections collector;
    std::vector<std::shared_ptr<Connection>>& accepted = collector.connections;
    TcpServer server{io, collector};
};

TEST_F(TcpServerTest, ListenPicksAPort)
{
    server.listen(kAnyLoopbackPort);
    EXPECT_NE(server.localPort(), 0);
}

TEST_F(TcpServerTest, TenClientsGiveTenConnections)
{
    server.listen(kAnyLoopbackPort);

    std::vector<tcp::socket> clients;
    for (int index = 0; index < 10; ++index) {
        clients.emplace_back(io);
        clients.back().connect(serverEndpoint(server));
    }

    ASSERT_TRUE(runUntil(io, [&] { return accepted.size() == 10; }));

    // Distinct objects, and each one belongs to a different client.
    std::set<Connection*> objects;
    std::set<std::string> peers;
    for (const auto& connection : accepted) {
        objects.insert(connection.get());
        peers.insert(connection->remoteEndpoint());
    }
    EXPECT_EQ(objects.size(), 10U);
    EXPECT_EQ(peers.size(), 10U);
}

TEST_F(TcpServerTest, AcceptedConnectionReceivesFrames)
{
    server.listen(kAnyLoopbackPort);

    tcp::socket client(io);
    client.connect(serverEndpoint(server));
    ASSERT_TRUE(runUntil(io, [&] { return accepted.size() == 1; }));

    auto handler = std::make_shared<RecordingHandler>();
    accepted.front()->start(handler);

    msgbus::protocol::FrameHeader ping;
    ping.type = msgbus::protocol::MessageType::Ping;
    std::array<std::byte, msgbus::protocol::kHeaderSize> bytes{};
    ping.encode(bytes);
    asio::write(client, asio::buffer(bytes));

    EXPECT_TRUE(runUntil(io, [&] { return handler->frames.size() == 1; }));
}

TEST_F(TcpServerTest, StopRefusesNewClients)
{
    server.listen(kAnyLoopbackPort);
    const tcp::endpoint endpoint = serverEndpoint(server);
    stopOnStrand(io, server);

    tcp::socket client(io);
    std::error_code error;
    client.connect(endpoint, error);
    EXPECT_EQ(error, asio::error::connection_refused);
}

TEST_F(TcpServerTest, StopTwiceIsHarmless)
{
    server.listen(kAnyLoopbackPort);
    stopOnStrand(io, server);
    stopOnStrand(io, server);
    io.run_for(std::chrono::milliseconds(20)); // the accept loop ends quietly
    SUCCEED();
}

TEST_F(TcpServerTest, StopKeepsExistingConnections)
{
    server.listen(kAnyLoopbackPort);
    tcp::socket client(io);
    client.connect(serverEndpoint(server));
    ASSERT_TRUE(runUntil(io, [&] { return accepted.size() == 1; }));

    stopOnStrand(io, server);

    // The accepted connection still works: it notices when the client leaves.
    auto handler = std::make_shared<RecordingHandler>();
    accepted.front()->start(handler);
    client.close();
    EXPECT_TRUE(runUntil(io, [&] { return handler->closeCount == 1; }));
}

TEST_F(TcpServerTest, ListenOnAPortInUseThrows)
{
    server.listen(kAnyLoopbackPort);

    IgnoreConnections ignore;
    TcpServer second(io, ignore);
    const tcp::endpoint samePort{asio::ip::make_address("127.0.0.1"), server.localPort()};
    EXPECT_THROW(second.listen(samePort), std::system_error);
}

} // namespace
