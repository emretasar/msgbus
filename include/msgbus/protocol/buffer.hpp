#pragma once

#include "msgbus/common/message.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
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

} // namespace msgbus::protocol
