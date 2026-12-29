#include "msgbus/net/connection.hpp"

#include "msgbus/common/errors.hpp"

#include <array>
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

Connection::Connection(asio::ip::tcp::socket socket, std::uint32_t maxFrameSize,
                       std::size_t outboxLimit)
    : strand_(asio::make_strand(socket.get_executor())), socket_(std::move(socket)),
      frameReader_(maxFrameSize), remoteEndpoint_(describeEndpoint(socket_)),
      outboxLimit_(outboxLimit), wakeWriter_(strand_, asio::steady_timer::time_point::max())
{}

void Connection::start(std::shared_ptr<ConnectionHandler> handler)
{
    handler_ = std::move(handler);

    // Send small frames right away instead of waiting to batch them (Nagle's
    // algorithm). A broker cares more about latency than about packet count.
    std::error_code ignored;
    socket_.set_option(asio::ip::tcp::no_delay(true), ignored);

    // Run both loops on our strand. `detached`: nobody waits for their result;
    // they report how they ended through close().
    asio::co_spawn(strand_, readLoop(), asio::detached);
    asio::co_spawn(strand_, writeLoop(), asio::detached);
}

bool Connection::send(protocol::Frame frame)
{
    if (closed_ || flushing_) {
        return false;
    }

    // The length on the wire must match the payload, or the peer loses track of
    // where frames start. Set it here instead of trusting the caller.
    frame.header.payloadLength = static_cast<std::uint32_t>(frame.payload.size());

    const std::size_t frameSize = protocol::kHeaderSize + frame.payload.size();
    if (outboxBytes_ + frameSize > outboxLimit_) {
        return false;
    }

    // Header and payload in one buffer, so the write loop writes one piece per frame.
    std::array<std::byte, protocol::kHeaderSize> header{};
    frame.header.encode(header);

    Bytes wire;
    wire.reserve(frameSize);
    wire.insert(wire.end(), header.begin(), header.end());
    wire.insert(wire.end(), frame.payload.begin(), frame.payload.end());

    outbox_.push_back(std::move(wire));
    outboxBytes_ += frameSize;

    wakeWriter_.cancel(); // if the write loop is sleeping, wake it up
    return true;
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

    // Wake the write loop if it is sleeping, so it sees closed_ and ends.
    // The outbox itself is not cleared here: a write that is still in progress
    // may be using its memory. It is freed together with the Connection.
    wakeWriter_.cancel();

    // Drop our pointer to the handler. The handler is usually the owner (the
    // Session), and the owner holds a shared_ptr to us; dropping it breaks that
    // cycle. It is moved into a local first, so it stays alive for this call.
    const std::shared_ptr<ConnectionHandler> handler = std::move(handler_);
    handler_ = nullptr;

    if (handler) {
        handler->onClosed(reason);
    }
}

void Connection::closeAfterFlush(std::error_code reason)
{
    if (closed_ || flushing_) {
        return;
    }
    flushing_ = true;
    flushReason_ = reason;

    wakeWriter_.cancel(); // the write loop closes the connection once the outbox is empty
}

asio::awaitable<void> Connection::readLoop()
{
    // Keeps this Connection alive until the loop ends, even if every other
    // shared_ptr to it is gone.
    const std::shared_ptr<Connection> self = shared_from_this();

    // Our own pointer to the handler, used for this whole loop. If the handler
    // calls close() from inside onFrame(), close() clears handler_; this copy
    // keeps the handler alive until its onFrame() has returned.
    const std::shared_ptr<ConnectionHandler> handler = handler_;

    std::vector<std::byte> chunk(kReadChunkSize);

    while (!closed_) {
        // as_tuple: return the error as a value instead of throwing it.
        auto [error, bytesRead] = co_await socket_.async_read_some(
            asio::buffer(chunk), asio::as_tuple(asio::use_awaitable));
        if (flushing_) {
            co_return; // closeAfterFlush() was called: ignore everything from now on
        }
        if (error) {
            close(error); // eof, connection reset, or operation_aborted after close()
            co_return;
        }

        frameReader_.feed(std::span(chunk).first(bytesRead));

        try {
            while (std::optional<protocol::Frame> frame = frameReader_.next()) {
                handler->onFrame(std::move(*frame));
                if (closed_ || flushing_) {
                    co_return; // the handler is closing the connection; drop the rest
                }
            }
        } catch (const ProtocolError& protocolError) {
            spdlog::debug("connection {}: {}", remoteEndpoint_, protocolError.what());
            close(make_error_code(protocolError.code()));
            co_return;
        }
    }
}

asio::awaitable<void> Connection::writeLoop()
{
    // Keeps this Connection alive until the loop ends (same as in readLoop).
    const std::shared_ptr<Connection> self = shared_from_this();

    while (!closed_) {
        if (outbox_.empty()) {
            if (flushing_) {
                close(flushReason_); // everything queued before closeAfterFlush() is sent
                co_return;
            }

            // Sleep until send(), closeAfterFlush() or close() cancels the timer.
            // The "operation aborted" result of the cancel is expected, so ignore it.
            wakeWriter_.expires_at(asio::steady_timer::time_point::max());
            co_await wakeWriter_.async_wait(asio::as_tuple(asio::use_awaitable));
            continue;
        }

        // Write every frame that is queued right now with one call ("gathered
        // write"). send() may add more frames while this write runs; that's safe,
        // because adding to the end of a deque doesn't move the existing elements.
        std::vector<asio::const_buffer> buffers;
        for (const Bytes& frame : outbox_) {
            buffers.push_back(asio::buffer(frame));
        }

        auto [error, bytesWritten] =
            co_await asio::async_write(socket_, buffers, asio::as_tuple(asio::use_awaitable));
        if (error) {
            close(error); // the peer is gone, or close() cancelled the write
            co_return;
        }

        // Only now remove the written frames; their memory had to stay valid
        // until the write finished.
        for (std::size_t written = 0; written < buffers.size(); ++written) {
            outboxBytes_ -= outbox_.front().size();
            outbox_.pop_front();
        }
    }
}

} // namespace msgbus::net
