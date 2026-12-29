#pragma once

// Test helper: a client that speaks the msgbus protocol directly, frame by frame.
// Integration tests use it to talk to a server before the real client library
// exists (T27), and to send things the real client never would, like garbage
// bytes or frames in the wrong order.
//
// Every call that waits takes a timeout, so a broken server makes a test fail
// instead of hanging. RawClient has its own io_context and runs it only while
// one of its own calls is waiting; there is no background thread.
//
// Not thread-safe: use one RawClient from one thread.

#include "msgbus/protocol/frame.hpp"
#include "msgbus/protocol/frame_reader.hpp"
#include "msgbus/protocol/messages.hpp"

#include <asio.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace msgbus::testing {

class RawClient
{
public:
    RawClient();
    ~RawClient(); // closes the socket if it is still open

    RawClient(const RawClient&) = delete;
    RawClient& operator=(const RawClient&) = delete;

    // Connects to 127.0.0.1:port. Throws std::system_error if nobody listens there.
    void connect(std::uint16_t port);

    // Encodes `message` into a frame and writes it to the socket.
    void send(const protocol::ProtocolMessage& message, std::uint32_t correlationId = 0);

    // Writes bytes exactly as given, e.g. half a frame, or bytes that aren't a frame.
    void sendRaw(std::span<const std::byte> bytes);

    // Waits for the next frame and decodes it. Returns nullopt if no complete
    // frame arrives within `timeout`, or if the server closed the connection.
    // Throws ProtocolError if the bytes that arrive aren't a valid frame.
    [[nodiscard]] std::optional<protocol::ProtocolMessage>
    receive(std::chrono::milliseconds timeout);

    // The header of the frame receive() returned last, e.g. to check its correlation id.
    [[nodiscard]] const protocol::FrameHeader& lastHeader() const noexcept { return lastHeader_; }

    // Waits until the server closes the connection. Frames that arrive before
    // that are thrown away. Returns false if it is still open after `timeout`.
    [[nodiscard]] bool waitClosed(std::chrono::milliseconds timeout);

    // Closes our side of the connection, as a client that disconnects would.
    void close();

private:
    enum class ReadResult
    {
        GotBytes, // new bytes were fed to the frame reader
        TimedOut, // nothing arrived before the deadline
        Closed,   // the server closed the connection (or a socket error happened)
    };

    // Reads whatever arrives next, waiting at most until `deadline`.
    ReadResult readSome(std::chrono::steady_clock::time_point deadline);

    asio::io_context io_;
    asio::ip::tcp::socket socket_;
    protocol::FrameReader frameReader_;
    std::vector<std::byte> chunk_;
    protocol::FrameHeader lastHeader_;
    bool closedByServer_ = false;
};

} // namespace msgbus::testing
