#include "msgbus/protocol/buffer.hpp"

#include "msgbus/common/errors.hpp"

#include <string>
#include <utility>

namespace msgbus::protocol {

namespace {

void checkStringLength(std::string_view text)
{
    if (text.size() > kMaxStringLength) {
        throw ProtocolError(ErrorCode::MalformedFrame, 
            "string is " + std::to_string(text.size()) +
            " bytes, the limit is " + std::to_string(kMaxStringLength));
    }
}

} // namespace

void BufferWriter::u8(std::uint8_t value)
{
    appendBigEndian(value, 1);
}

void BufferWriter::u16(std::uint16_t value)
{
    appendBigEndian(value, 2);
}

void BufferWriter::u32(std::uint32_t value)
{
    appendBigEndian(value, 4);
}

void BufferWriter::u64(std::uint64_t value)
{
    appendBigEndian(value, 8);
}

void BufferWriter::str(std::string_view text)
{
    checkStringLength(text);

    u16(static_cast<std::uint16_t>(text.size()));
    for (char character : text) {
        buffer_.push_back(static_cast<std::byte>(character));
    }
}

void BufferWriter::bytes(std::span<const std::byte> data)
{
    if (data.size() > kMaxBytesLength) {
        throw ProtocolError(ErrorCode::MalformedFrame,
            "byte block is " + std::to_string(data.size()) + 
            " bytes, the limit is " + std::to_string(kMaxBytesLength));
    }

    u32(static_cast<std::uint32_t>(data.size()));
    buffer_.insert(buffer_.end(), data.begin(), data.end());
}

void BufferWriter::headers(const Headers& entries)
{
    if (entries.size() > kMaxHeaderCount) {
        throw ProtocolError(ErrorCode::MalformedFrame,
            "there are " + std::to_string(entries.size()) +
            " headers, the limit is " + std::to_string(kMaxHeaderCount));
    }

    // Check every key and value before writing anything, so that a bad entry
    // doesn't leave half of the headers in the buffer.
    for (const auto& [key, value] : entries) {
        checkStringLength(key);
        checkStringLength(value);
    }

    u16(static_cast<std::uint16_t>(entries.size()));
    for (const auto& [key, value] : entries) {
        str(key);
        str(value);
    }
}

Bytes BufferWriter::take()
{
    Bytes result = std::move(buffer_);
    buffer_.clear(); // a moved-from vector isn't guaranteed to be empty
    return result;
}

void BufferWriter::appendBigEndian(std::uint64_t value, int byteCount)
{
    // Most significant byte first. For byteCount 2 the shifts are 8, then 0.
    for (int index = byteCount - 1; index >= 0; --index) {
        const int shift = 8 * index;
        buffer_.push_back(static_cast<std::byte>(value >> shift));
    }
}

} // namespace msgbus::protocol
