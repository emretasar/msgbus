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

BufferReader::BufferReader(std::span<const std::byte> data) : data_(data) {}

std::uint8_t BufferReader::u8()
{
    return static_cast<std::uint8_t>(readBigEndian(1));
}

std::uint16_t BufferReader::u16()
{
    return static_cast<std::uint16_t>(readBigEndian(2));
}

std::uint32_t BufferReader::u32()
{
    return static_cast<std::uint32_t>(readBigEndian(4));
}

std::uint64_t BufferReader::u64()
{
    return readBigEndian(8);
}

std::string BufferReader::str()
{
    const std::uint16_t length = u16();

    std::string text;
    text.reserve(length);
    for (std::byte byte : consume(length)) {
        text.push_back(static_cast<char>(byte));
    }
    return text;
}

Bytes BufferReader::bytes()
{
    const std::uint32_t length = u32();

    // consume() checks the length first, so a broken length prefix (e.g. 4 GiB)
    // throws here instead of allocating a huge vector.
    const std::span<const std::byte> data = consume(length);
    return Bytes(data.begin(), data.end());
}

Headers BufferReader::headers()
{
    const std::uint16_t count = u16();

    Headers entries;
    for (std::uint16_t index = 0; index < count; ++index) {
        std::string key = str();
        std::string value = str();

        if (entries.contains(key)) {
            const std::string message = "header \"" + key + "\" appears more than once";
            throw ProtocolError(ErrorCode::MalformedFrame, message);
        }
        entries.emplace(std::move(key), std::move(value));
    }
    return entries;
}

std::size_t BufferReader::remaining() const noexcept
{
    return data_.size() - position_;
}

std::uint64_t BufferReader::readBigEndian(std::size_t byteCount)
{
    // The first byte is the most significant one. Each step shifts the value
    // so far one byte to the left and adds the next byte at the bottom.
    std::uint64_t value = 0;
    for (std::byte byte : consume(byteCount)) {
        value = (value << 8) | std::to_integer<std::uint64_t>(byte);
    }
    return value;
}

std::span<const std::byte> BufferReader::consume(std::size_t count)
{
    if (count > remaining()) {
        const std::string message = "need " + std::to_string(count) + " more bytes, but only " +
                                    std::to_string(remaining()) + " are left";
        throw ProtocolError(ErrorCode::MalformedFrame, message);
    }

    const std::span<const std::byte> result = data_.subspan(position_, count);
    position_ += count;
    return result;
}

} // namespace msgbus::protocol
