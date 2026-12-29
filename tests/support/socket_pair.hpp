#pragma once

// Test helper: two TCP sockets connected to each other over 127.0.0.1.
// Tests use one side as the "peer" and give the other to the code under test.

#include <asio.hpp>

namespace msgbus::testing {

struct SocketPair
{
    asio::ip::tcp::socket peer;     // the test drives this side directly
    asio::ip::tcp::socket accepted; // hand this side to the code under test
};

inline SocketPair makeSocketPair(asio::io_context& io)
{
    // Port 0: the OS picks a free port, so parallel test runs never clash.
    asio::ip::tcp::acceptor acceptor(io, {asio::ip::make_address("127.0.0.1"), 0});

    asio::ip::tcp::socket peer(io);
    asio::ip::tcp::socket accepted(io);

    // Synchronous calls are fine: connect() completes against the listen
    // backlog before accept() runs.
    peer.connect(acceptor.local_endpoint());
    acceptor.accept(accepted);

    // Send every small write at once, so "one byte at a time" really sends single bytes.
    peer.set_option(asio::ip::tcp::no_delay(true));

    return SocketPair{std::move(peer), std::move(accepted)};
}

} // namespace msgbus::testing
