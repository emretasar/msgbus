#pragma once

#include <cstddef>
#include <string_view>

namespace msgbus {

// Naming rules (design.md §4.4):
//   - a name is 1 to 255 bytes long
//   - it is made of segments separated by '.', e.g. "orders.eu.created"
//   - there are at most 32 segments
//   - a segment is one or more of: A-Z a-z 0-9 _ -

inline constexpr std::size_t kMaxNameLength = 255;
inline constexpr std::size_t kMaxNameSegments = 32;

// True if `name` can be used as a topic to publish to, e.g. "orders.eu.created".
[[nodiscard]] bool isValidTopic(std::string_view name);

// True if `name` can be used as a queue name. Same rules as a topic
// (queues and topics are separate, so the same name can be both).
[[nodiscard]] bool isValidQueueName(std::string_view name);

// True if `pattern` can be used to subscribe. Same rules as a topic, plus:
//   "*" as a whole segment matches exactly one segment:   "orders.*"
//   "#" as the last segment matches zero or more segments: "orders.#"
[[nodiscard]] bool isValidPattern(std::string_view pattern);

} // namespace msgbus
