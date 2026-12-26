#pragma once

#include "msgbus/common/ids.hpp"

#include <chrono>
#include <cstddef>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace msgbus {

// Raw message content. A payload can hold any bytes, including zeros, so it is
// not a std::string.
using Bytes = std::vector<std::byte>;

// Optional key/value metadata sent with a message, e.g. {"content-type", "json"}.
using Headers = std::map<std::string, std::string>;

// One published message, as the broker stores and delivers it.
struct Message
{
    MessageId id;
    std::string destination; // the topic it was published to
    Headers headers;
    Bytes payload;
    std::chrono::system_clock::time_point publishedAt;
};

// A message shared by everyone who needs it (e.g. all subscribers of a topic),
// so it is stored once and never copied. `const` because a delivered message must
// never change: one subscriber can't modify what the others receive.
using MessagePtr = std::shared_ptr<const Message>;

// Creates a shared message. publishedAt defaults to now.
[[nodiscard]] MessagePtr makeMessage(MessageId id, std::string destination, Headers headers, Bytes payload,
            std::chrono::system_clock::time_point publishedAt = std::chrono::system_clock::now());

// Copies the characters of a string into bytes, e.g. to use text as a payload.
[[nodiscard]] Bytes toBytes(std::string_view text);

// Copies bytes into a string, e.g. to print a text payload.
[[nodiscard]] std::string toString(std::span<const std::byte> bytes);

} // namespace msgbus
