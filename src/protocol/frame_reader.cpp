#include "msgbus/protocol/frame_reader.hpp"

#include <string>

namespace msgbus::protocol {

FrameReader::FrameReader(std::uint32_t maxFrameSize) : maxFrameSize_(maxFrameSize) {}

void FrameReader::feed(std::span<const std::byte> data)
{
    if (error_) {
        return; // the stream is broken; keeping more bytes would only waste memory
    }

    // Drop the bytes of frames that were already returned, so the buffer only
    // holds unread bytes and doesn't grow forever.
    const auto alreadyRead = static_cast<std::ptrdiff_t>(readPosition_);
    buffer_.erase(buffer_.begin(), buffer_.begin() + alreadyRead);
    readPosition_ = 0;

    buffer_.insert(buffer_.end(), data.begin(), data.end());
}

std::optional<Frame> FrameReader::next()
{
    if (error_) {
        throw *error_;
    }

    const std::span<const std::byte> unread = std::span(buffer_).subspan(readPosition_);

    // Step 1: wait for the complete 16-byte header.
    if (unread.size() < kHeaderSize) {
        return std::nullopt;
    }
    const FrameHeader header = FrameHeader::decode(unread.first<kHeaderSize>());

    // Step 2: check the header now, before waiting for (or allocating) the payload.
    checkHeader(header);

    // Step 3: wait for the complete payload.
    const std::size_t frameSize = kHeaderSize + header.payloadLength;
    if (unread.size() < frameSize) {
        return std::nullopt;
    }

    const std::span<const std::byte> payload = unread.subspan(kHeaderSize, header.payloadLength);
    Frame frame{header, Bytes(payload.begin(), payload.end())};

    // Step 4: mark the frame's bytes as read. If nothing is left, release them now.
    readPosition_ += frameSize;
    if (readPosition_ == buffer_.size()) {
        buffer_.clear();
        readPosition_ = 0;
    }

    return frame;
}

std::size_t FrameReader::bufferedBytes() const noexcept
{
    return buffer_.size() - readPosition_;
}

void FrameReader::checkHeader(const FrameHeader& header)
{
    if (header.magic != kMagic) {
        fail(ErrorCode::MalformedFrame,
             "bad magic " + std::to_string(header.magic) + ", this is not a msgbus stream");
    }
    if (header.version != kVersion) {
        fail(ErrorCode::UnsupportedVersion,
             "protocol version " + std::to_string(header.version) + " is not supported");
    }
    if (header.payloadLength > maxFrameSize_) {
        fail(ErrorCode::FrameTooLarge, "payload of " + std::to_string(header.payloadLength) +
                                           " bytes is over the limit of " +
                                           std::to_string(maxFrameSize_));
    }
}

void FrameReader::fail(ErrorCode code, const std::string& message)
{
    error_ = ProtocolError(code, message);
    throw *error_;
}

} // namespace msgbus::protocol
