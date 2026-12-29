#pragma once

#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/frame_reader.hpp"

#include <asio.hpp>
#include <cstdint>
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

// One TCP connection. It reads bytes from the socket, cuts them into frames with
// a FrameReader, and hands each frame to the FrameHandler. (Sending frames is
// added in T14.)
//
// Lifetime: always create it with std::make_shared. While the read loop runs it
// holds a shared_ptr to the Connection itself, so the object stays alive as long
// as the socket is open, even if nobody else holds a pointer to it. After close()
// the loop ends and the handlers are dropped, so the last pointer can go away.
//
// Threading: every Connection has its own strand. All methods except executor()
// must be called on that strand, e.g. with asio::post(connection->executor(), ...).
// The handlers are always called on the strand too.
class Connection : public std::enable_shared_from_this<Connection>
{
public:
    using Strand = asio::strand<asio::any_io_executor>;

    explicit Connection(asio::ip::tcp::socket socket,
                        std::uint32_t maxFrameSize = protocol::kDefaultMaxFrameSize);

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // Starts reading. Call it once, right after make_shared.
    void start(FrameHandler onFrame, CloseHandler onClose);

    // Closes the socket and calls the CloseHandler with `reason`. Calling it again
    // does nothing, so the CloseHandler runs exactly once.
    void close(std::error_code reason);

    // The strand this connection runs on. Safe to call from any thread.
    [[nodiscard]] Strand executor() const noexcept { return strand_; }

    // The peer's address, e.g. "127.0.0.1:51234", for log messages.
    [[nodiscard]] const std::string& remoteEndpoint() const noexcept { return remoteEndpoint_; }

private:
    asio::awaitable<void> readLoop();

    Strand strand_;
    asio::ip::tcp::socket socket_;
    protocol::FrameReader frameReader_;
    std::string remoteEndpoint_;

    FrameHandler onFrame_;
    CloseHandler onClose_;
    bool closed_ = false;
};

} // namespace msgbus::net
