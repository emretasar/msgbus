#include "msgbus/net/connection.hpp"

#include "msgbus/common/errors.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <spdlog/spdlog.h>
#include <utility>
#include <vector>

namespace msgbus::net {

namespace {

// How many bytes one read from the socket asks for. Bigger chunks mean fewer
// system calls; 64 KiB is a common choice for TCP.
constexpr std::size_t kReadChunkSize = 64 * 1024;

std::string describeEndpoint(const asio::ip::tcp::socket& socket)
{
    std::error_code error;
    const asio::ip::tcp::endpoint endpoint = socket.remote_endpoint(error);
    if (error) {
        return "unknown";
    }
    return endpoint.address().to_string() + ":" + std::to_string(endpoint.port());
}

} // namespace

Connection::Connection(asio::ip::tcp::socket socket, std::uint32_t maxFrameSize)
    : strand_(asio::make_strand(socket.get_executor())), socket_(std::move(socket)),
      frameReader_(maxFrameSize), remoteEndpoint_(describeEndpoint(socket_))
{}

void Connection::start(FrameHandler onFrame, CloseHandler onClose)
{
    onFrame_ = std::move(onFrame);
    onClose_ = std::move(onClose);

    // Send small frames right away instead of waiting to batch them (Nagle's
    // algorithm). A broker cares more about latency than about packet count.
    std::error_code ignored;
    socket_.set_option(asio::ip::tcp::no_delay(true), ignored);

    // Run the read loop on our strand. `detached`: nobody waits for its result;
    // the loop reports how it ended through close().
    asio::co_spawn(strand_, readLoop(), asio::detached);
}

void Connection::close(std::error_code reason)
{
    if (closed_) {
        return;
    }
    closed_ = true;
    spdlog::debug("connection {} closed: {}", remoteEndpoint_, reason.message());

    // Closing the socket also cancels the pending read, so the read loop wakes
    // up with operation_aborted and ends.
    std::error_code ignored;
    socket_.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
    socket_.close(ignored);

    // Drop the handlers. They often hold a shared_ptr to the owner (the Session),
    // and the owner holds a shared_ptr to us; dropping them breaks that cycle.
    // The CloseHandler is moved into a local first, so it can still be called.
    CloseHandler onClose = std::move(onClose_);
    onClose_ = nullptr;
    onFrame_ = nullptr;

    if (onClose) {
        onClose(reason);
    }
}

asio::awaitable<void> Connection::readLoop()
{
    // Keeps this Connection alive until the loop ends, even if every other
    // shared_ptr to it is gone.
    const std::shared_ptr<Connection> self = shared_from_this();

    // A copy of the handler, used for this whole loop. If the handler calls
    // close(), close() clears onFrame_; calling through this copy means we never
    // destroy the std::function that is running at that moment.
    const FrameHandler onFrame = onFrame_;

    std::vector<std::byte> chunk(kReadChunkSize);

    while (!closed_) {
        // as_tuple: return the error as a value instead of throwing it.
        auto [error, bytesRead] = co_await socket_.async_read_some(
            asio::buffer(chunk), asio::as_tuple(asio::use_awaitable));
        if (error) {
            close(error); // eof, connection reset, or operation_aborted after close()
            co_return;
        }

        frameReader_.feed(std::span(chunk).first(bytesRead));

        try {
            while (std::optional<protocol::Frame> frame = frameReader_.next()) {
                onFrame(std::move(*frame));
                if (closed_) {
                    co_return; // the handler closed the connection; drop the rest
                }
            }
        } catch (const ProtocolError& protocolError) {
            spdlog::debug("connection {}: {}", remoteEndpoint_, protocolError.what());
            close(make_error_code(protocolError.code()));
            co_return;
        }
    }
}

} // namespace msgbus::net
