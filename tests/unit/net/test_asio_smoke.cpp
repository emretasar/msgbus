// Smoke tests for the toolchain: prove that Asio, C++20 coroutines and the
// Winsock libraries work together on this compiler (T02). If these fail, the
// networking layer can't work, so fix the build before anything else.
#include <gtest/gtest.h>

#include <asio.hpp>
#include <chrono>

namespace {

using namespace std::chrono_literals;

TEST(AsioSmoke, CoroutineTimer)
{
    asio::io_context io;
    bool fired = false;

    auto waitTenMs = [&]() -> asio::awaitable<void> {
        asio::steady_timer timer(co_await asio::this_coro::executor, 10ms);
        co_await timer.async_wait(asio::use_awaitable);
        fired = true;
    };
    // asio::detached: we don't need the result; an exception would end the test anyway.
    asio::co_spawn(io, waitTenMs(), asio::detached);

    const auto start = std::chrono::steady_clock::now();
    io.run(); // returns when there is no more work, i.e. after the coroutine finished
    const auto elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(fired);
    EXPECT_GE(elapsed, 10ms);
}

TEST(AsioSmoke, LoopbackAccept)
{
    asio::io_context io;
    // Port 0: the OS picks a free port, so parallel test runs never clash.
    asio::ip::tcp::acceptor acceptor(io, {asio::ip::make_address("127.0.0.1"), 0});
    const asio::ip::tcp::endpoint serverEndpoint = acceptor.local_endpoint();
    ASSERT_NE(serverEndpoint.port(), 0);

    asio::ip::tcp::socket client(io);
    asio::ip::tcp::socket accepted(io);

    // Plain synchronous calls: connect() completes against the listen backlog
    // before accept() runs, so one thread is enough.
    client.connect(serverEndpoint);
    acceptor.accept(accepted);

    EXPECT_TRUE(client.is_open());
    EXPECT_TRUE(accepted.is_open());
    EXPECT_EQ(accepted.remote_endpoint(), client.local_endpoint());
}

} // namespace
