#pragma once

#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/frame_reader.hpp"

#include <asio.hpp>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <system_error>

namespace msgbus::net {

// Called once for every complete frame that arrives.
using FrameHandler = std::function<void(protocol::Frame&& frame)>;

// Called exactly once when the connection closes, with the reason:
//   asio::error::eof                 the peer closed the connection normally
//   an ErrorCode (MalformedFrame...)  the peer sent bytes that broke the protocol
//   any other error code             a socket error, or the reason passed to close()
using CloseHandler = std::function<void(std::error_code reason)>;

// One TCP connection.
//   Reading: bytes from the socket are cut into frames by a FrameReader, and each
//            frame is handed to the FrameHandler.
//   Writing: send() puts a frame into the outbox, a queue with a size limit. One
//            write loop takes frames out of the outbox and writes them to the socket.
//
// Lifetime: always create it with std::make_shared. While the read and write loops
// run they hold a shared_ptr to the Connection itself, so the object stays alive as
// long as the socket is open, even if nobody else holds a pointer to it. After
// close() both loops end and the handlers are dropped, so the last pointer can go away.
//
// Threading: every Connection has its own strand. All methods except executor()
// must be called on that strand, e.g. with asio::post(connection->executor(), ...).
// The handlers are always called on the strand too.
class Connection : public std::enable_shared_from_this<Connection>
{
public:
    using Strand = asio::strand<asio::any_io_executor>;

    static constexpr std::size_t kDefaultOutboxLimit = 8 * 1024 * 1024; // 8 MiB

    // maxFrameSize: incoming frames with a bigger payload close the connection.
    // outboxLimit:  send() refuses frames once this many bytes wait in the outbox.
    explicit Connection(asio::ip::tcp::socket socket,
                        std::uint32_t maxFrameSize = protocol::kDefaultMaxFrameSize,
                        std::size_t outboxLimit = kDefaultOutboxLimit);

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // Starts the read and write loops. Call it once, right after make_shared.
    void start(FrameHandler onFrame, CloseHandler onClose);

    // Queues a frame for sending and returns true. Returns false, and queues
    // nothing, if the outbox would grow over outboxLimit (the peer reads too
    // slowly) or if the connection is closed or closing. The caller decides what
    // to do then; the broker's Session disconnects the client.
    bool send(protocol::Frame frame);

    // Closes the socket right away and calls the CloseHandler with `reason`.
    // Frames still in the outbox are dropped. Calling close() again does nothing,
    // so the CloseHandler runs exactly once.
    void close(std::error_code reason);

    // Like close(), but first sends every frame already in the outbox. From this
    // call on, incoming frames are ignored and send() returns false. Use it so a
    // final ERROR or DISCONNECT frame actually reaches the peer.
    void closeAfterFlush(std::error_code reason);

    // Bytes waiting in the outbox (frames queued but not yet written to the socket).
    [[nodiscard]] std::size_t outboxBytes() const noexcept { return outboxBytes_; }

    // The strand this connection runs on. Safe to call from any thread.
    [[nodiscard]] Strand executor() const noexcept { return strand_; }

    // The peer's address, e.g. "127.0.0.1:51234", for log messages.
    [[nodiscard]] const std::string& remoteEndpoint() const noexcept { return remoteEndpoint_; }

private:
    asio::awaitable<void> readLoop();
    asio::awaitable<void> writeLoop();

    Strand strand_;
    asio::ip::tcp::socket socket_;
    protocol::FrameReader frameReader_;
    std::string remoteEndpoint_;

    FrameHandler onFrame_;
    CloseHandler onClose_;
    bool closed_ = false;

    // Write side. Each outbox entry is one complete frame: header + payload.
    std::deque<Bytes> outbox_;
    std::size_t outboxBytes_ = 0;
    std::size_t outboxLimit_;

    // The write loop sleeps on this timer while the outbox is empty. The timer
    // never expires by itself; send() and close() cancel it to wake the loop up.
    // (Asio has no condition variable for coroutines; this is the usual stand-in.)
    asio::steady_timer wakeWriter_;

    // Set by closeAfterFlush(): close with this reason once the outbox is empty.
    bool flushing_ = false;
    std::error_code flushReason_;
};

} // namespace msgbus::net
