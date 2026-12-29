#include "msgbus/net/tcp_server.hpp"

#include <chrono>
#include <spdlog/spdlog.h>
#include <system_error>
#include <utility>

namespace msgbus::net {

TcpServer::TcpServer(asio::io_context& io, NewConnectionHandler& handler)
    : io_(io), strand_(asio::make_strand(io)), acceptor_(strand_), handler_(handler)
{}

TcpServer::~TcpServer()
{
    std::error_code ignored;
    acceptor_.close(ignored);
}

void TcpServer::listen(const asio::ip::tcp::endpoint& endpoint)
{
    acceptor_.open(endpoint.protocol());

#ifndef _WIN32
    // Lets the broker restart right away on the same port. Without it, Linux
    // refuses the port for about a minute after a restart (TIME_WAIT).
    // Not on Windows: there the same option lets a second program take over a
    // port that is already in use, and Windows doesn't have the restart problem.
    acceptor_.set_option(asio::socket_base::reuse_address(true));
#endif

    acceptor_.bind(endpoint);
    acceptor_.listen();
    localPort_ = acceptor_.local_endpoint().port();

    spdlog::info("listening on {}:{}", endpoint.address().to_string(), localPort_);
    asio::co_spawn(strand_, acceptLoop(), asio::detached);
}

void TcpServer::stop()
{
    // Closing the acceptor cancels the pending accept, so the loop wakes up with
    // operation_aborted and ends.
    std::error_code ignored;
    acceptor_.close(ignored);
}

asio::awaitable<void> TcpServer::acceptLoop()
{
    while (true) {
        // The new socket gets the io_context's plain executor, not our strand:
        // each Connection makes its own strand from it. If it used our strand,
        // every connection would run one after another through the server.
        auto [error, socket] = co_await acceptor_.async_accept(io_.get_executor(),
                                                               asio::as_tuple(asio::use_awaitable));

        if (error == asio::error::operation_aborted) {
            co_return; // stop() was called; don't touch any member after this
        }
        if (!acceptor_.is_open()) {
            co_return;
        }
        if (error) {
            // E.g. the process ran out of file handles. Log it, wait a moment so
            // we don't spin on the same error, and keep accepting.
            spdlog::warn("accept failed: {}", error.message());
            asio::steady_timer pause(strand_, std::chrono::milliseconds(100));
            co_await pause.async_wait(asio::as_tuple(asio::use_awaitable));
            continue;
        }

        auto connection = std::make_shared<Connection>(std::move(socket));
        spdlog::debug("accepted connection from {}", connection->remoteEndpoint());
        handler_.onNewConnection(std::move(connection));
    }
}

} // namespace msgbus::net
