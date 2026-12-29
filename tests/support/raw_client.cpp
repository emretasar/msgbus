#include "raw_client.hpp"

#include "msgbus/protocol/codec.hpp"

#include <array>
#include <system_error>

namespace msgbus::testing {

namespace {

constexpr std::size_t kChunkSize = 64 * 1024;

} // namespace

RawClient::RawClient() : socket_(io_), chunk_(kChunkSize) {}

RawClient::~RawClient()
{
    close();
}

void RawClient::connect(std::uint16_t port)
{
    socket_.connect({asio::ip::make_address("127.0.0.1"), port}); // throws on failure
    socket_.set_option(asio::ip::tcp::no_delay(true));
}

void RawClient::send(const protocol::ProtocolMessage& message, std::uint32_t correlationId)
{
    const protocol::Frame frame = protocol::encode(message, correlationId);

    std::array<std::byte, protocol::kHeaderSize> header{};
    frame.header.encode(header);

    // One write call for header and payload together (a "gathered" write).
    const std::array<asio::const_buffer, 2> buffers = {asio::buffer(header),
                                                       asio::buffer(frame.payload)};
    asio::write(socket_, buffers);
}

void RawClient::sendRaw(std::span<const std::byte> bytes)
{
    asio::write(socket_, asio::buffer(bytes.data(), bytes.size()));
}

std::optional<protocol::ProtocolMessage> RawClient::receive(std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;

    while (true) {
        // A frame may already be complete from bytes read earlier.
        if (std::optional<protocol::Frame> frame = frameReader_.next()) {
            lastHeader_ = frame->header;
            return protocol::decode(*frame);
        }
        if (readSome(deadline) != ReadResult::GotBytes) {
            return std::nullopt;
        }
    }
}

bool RawClient::waitClosed(std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;

    while (!closedByServer_) {
        if (readSome(deadline) == ReadResult::TimedOut) {
            return false;
        }
        // Throw away complete frames; we only care about the close.
        while (frameReader_.next()) {
        }
    }
    return true;
}

void RawClient::close()
{
    std::error_code ignored;
    socket_.shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
    socket_.close(ignored);
}

RawClient::ReadResult RawClient::readSome(std::chrono::steady_clock::time_point deadline)
{
    if (closedByServer_) {
        return ReadResult::Closed;
    }

    // Start one asynchronous read. The lambda runs when it completes, and only
    // inside io_.run_...() below, on this thread.
    bool finished = false;
    std::error_code readError;
    std::size_t bytesRead = 0;
    socket_.async_read_some(asio::buffer(chunk_), [&](std::error_code error, std::size_t count) {
        finished = true;
        readError = error;
        bytesRead = count;
    });

    // Run the io_context until the read finishes or the deadline passes.
    io_.restart(); // needed because the previous run ended when it ran out of work
    io_.run_until(deadline);

    if (!finished) {
        // Timed out. Cancel the read and let its handler run (with
        // operation_aborted), so nothing still points at our local variables.
        socket_.cancel();
        io_.restart();
        io_.run();
        if (bytesRead == 0) {
            return ReadResult::TimedOut;
        }
        // Rare: bytes arrived just as we cancelled. Keep them.
    } else if (readError) {
        closedByServer_ = true; // eof, or the connection was reset
        return ReadResult::Closed;
    }

    frameReader_.feed(std::span(chunk_).first(bytesRead));
    return ReadResult::GotBytes;
}

} // namespace msgbus::testing
