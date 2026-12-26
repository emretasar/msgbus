#include "msgbus/common/message.hpp"

#include <utility>

namespace msgbus {

MessagePtr makeMessage(MessageId id, std::string destination, Headers headers, Bytes payload,
                       std::chrono::system_clock::time_point publishedAt)
{
    Message message;
    message.id = id;
    message.destination = std::move(destination);
    message.headers = std::move(headers);
    message.payload = std::move(payload);
    message.publishedAt = publishedAt;
    return std::make_shared<const Message>(std::move(message));
}

Bytes toBytes(std::string_view text)
{
    Bytes bytes;
    bytes.reserve(text.size());
    for (char character : text) {
        bytes.push_back(static_cast<std::byte>(character));
    }
    return bytes;
}

std::string toString(std::span<const std::byte> bytes)
{
    std::string text;
    text.reserve(bytes.size());
    for (std::byte byte : bytes) {
        text.push_back(static_cast<char>(byte));
    }
    return text;
}

} // namespace msgbus
