#pragma once

#include "msgbus/common/errors.hpp"
#include "msgbus/protocol/frame.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace msgbus::protocol {

// Cuts a TCP byte stream into frames. TCP delivers bytes in chunks of any size,
// so a chunk can hold part of a frame, one frame, or several frames.
//
// Usage: after every read from the socket, feed the bytes in, then call next()
// until it returns nullopt:
//
//     reader.feed(chunk);
//     while (std::optional<Frame> frame = reader.next()) {
//         handle(*frame);
//     }
//
// As soon as a frame header is complete, next() checks it, before waiting for
// the payload:
//   wrong magic                    -> ProtocolError(MalformedFrame)
//   wrong version                  -> ProtocolError(UnsupportedVersion)
//   payloadLength > maxFrameSize   -> ProtocolError(FrameTooLarge)
// After an error the stream can't be trusted any more, so the reader stays
// failed: every later next() throws the same error and feed() ignores new bytes.
class FrameReader
{
public:
    explicit FrameReader(std::uint32_t maxFrameSize = kDefaultMaxFrameSize);

    // Adds received bytes to the internal buffer.
    void feed(std::span<const std::byte> data);

    // Returns the next complete frame, or nullopt if more bytes are needed.
    [[nodiscard]] std::optional<Frame> next();

    // Bytes received but not yet returned as part of a frame.
    [[nodiscard]] std::size_t bufferedBytes() const noexcept;

private:
    void checkHeader(const FrameHeader& header);
    [[noreturn]] void fail(ErrorCode code, const std::string& message);

    std::uint32_t maxFrameSize_;
    Bytes buffer_;
    std::size_t readPosition_ = 0;       // bytes before this index were already returned
    std::optional<ProtocolError> error_; // set once the stream is broken
};

} // namespace msgbus::protocol
