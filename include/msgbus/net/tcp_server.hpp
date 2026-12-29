#pragma once

#include "msgbus/net/connection.hpp"

#include <asio.hpp>
#include <cstdint>
#include <memory>

namespace msgbus::net {

// Implemented by whoever takes care of new clients. TcpServer calls it once for
// every accepted connection; it doesn't know or care what happens next.
//   - The broker's implementation (BrokerServer, T21) wraps the connection in a
//     Session and starts it.
//   - The tests' implementations collect the connections, or echo every frame back.
class NewConnectionHandler
{
public:
    virtual ~NewConnectionHandler() = default;

    // Called on the server's strand with a Connection that is not started yet.
    // The handler becomes its owner and must call connection->start(...).
    // Calling start() right here is fine: no other code can reach the new
    // connection yet.
    virtual void onNewConnection(std::shared_ptr<Connection> connection) = 0;
};

// Listens on a TCP port and turns every accepted socket into a Connection.
//
// Threading: the accept loop runs on the server's own strand (executor()).
// listen() may be called before the io_context runs; after that, call stop()
// on executor(), e.g. asio::post(server.executor(), [&] { server.stop(); }).
// The NewConnectionHandler is called on that strand too.
//
// Lifetime: the NewConnectionHandler must outlive the TcpServer. Call stop() and
// let the io_context finish (or stop it) before the TcpServer is destroyed. The
// accept loop ends on its own after stop().
class TcpServer
{
public:
    using Strand = asio::strand<asio::any_io_executor>;

    TcpServer(asio::io_context& io, NewConnectionHandler& handler);
    ~TcpServer();

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    // Opens, binds and listens, then starts accepting. Throws std::system_error
    // if that fails, e.g. because the port is already in use. Port 0 lets the
    // operating system pick a free port; localPort() tells which one.
    void listen(const asio::ip::tcp::endpoint& endpoint);

    // The port the server listens on (useful after listening on port 0).
    [[nodiscard]] std::uint16_t localPort() const noexcept { return localPort_; }

    // Stops accepting new clients. Connections that already exist are not touched.
    // Calling it again does nothing.
    void stop();

    [[nodiscard]] Strand executor() const noexcept { return strand_; }

private:
    asio::awaitable<void> acceptLoop();

    asio::io_context& io_;
    Strand strand_;
    asio::ip::tcp::acceptor acceptor_;
    NewConnectionHandler& handler_;
    std::uint16_t localPort_ = 0;
};

} // namespace msgbus::net
