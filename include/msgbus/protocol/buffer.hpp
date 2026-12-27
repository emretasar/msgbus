#pragma once

#include "msgbus/common/message.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>

namespace msgbus::protocol {

// Size limits that come from the length prefixes in the wire format (design.md §4.2).
inline constexpr std::size_t kMaxStringLength = std::numeric_limits<std::uint16_t>::max();
inline constexpr std::size_t kMaxHeaderCount = std::numeric_limits<std::uint16_t>::max();
inline constexpr std::size_t kMaxBytesLength = std::numeric_limits<std::uint32_t>::max();

// Builds a message payload by appending values in the msgbus wire format:
//   u8, u16, u32, u64  big-endian (most significant byte first)
//   str                u16 length, then the UTF-8 bytes
//   bytes              u32 length, then the raw bytes
//   headers            u16 count, then a str key and a str value for each entry
//
// A value that doesn't fit its length prefix throws ProtocolError(MalformedFrame).
// In that case nothing is appended, so the writer still holds the earlier values.
class BufferWriter
{
public:
    void u8(std::uint8_t value);
    void u16(std::uint16_t value);
    void u32(std::uint32_t value);
    void u64(std::uint64_t value);

    void str(std::string_view text);
    void bytes(std::span<const std::byte> data);
    void headers(const Headers& entries);

    // Returns everything written so far and leaves the writer empty, ready for reuse.
    [[nodiscard]] Bytes take();

private:
    void appendBigEndian(std::uint64_t value, int byteCount);

    Bytes buffer_;
};

// Reads values back from a payload, in the same format BufferWriter writes them.
// Values must be read in the order they were written; the bytes carry no labels.
//
// The reader does not copy the data: the bytes behind the span must stay alive
// while the reader is used. The values it returns (std::string, Bytes, Headers)
// are copies and can be kept after that.
//
// A read that would go past the end of the data throws ProtocolError(MalformedFrame)
// and never touches memory outside the span. After a throw the payload is broken,
// so stop reading it.
class BufferReader
{
public:
    explicit BufferReader(std::span<const std::byte> data);

    [[nodiscard]] std::uint8_t u8();
    [[nodiscard]] std::uint16_t u16();
    [[nodiscard]] std::uint32_t u32();
    [[nodiscard]] std::uint64_t u64();

    [[nodiscard]] std::string str();
    [[nodiscard]] Bytes bytes();
    [[nodiscard]] Headers headers(); // a key that appears twice throws MalformedFrame

    // Number of bytes not read yet.
    [[nodiscard]] std::size_t remaining() const noexcept;

private:
    std::uint64_t readBigEndian(std::size_t byteCount);

    // Returns the next `count` bytes and moves past them.
    // Throws if fewer than `count` bytes are left.
    std::span<const std::byte> consume(std::size_t count);

    std::span<const std::byte> data_;
    std::size_t position_ = 0; // index of the next byte to read
};

} // namespace msgbus::protocol
