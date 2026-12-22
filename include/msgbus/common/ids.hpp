#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace msgbus {

// Shared implementation for all identifier types.
// The value 0 means "no id".
class IdBase
{
public:
    [[nodiscard]] constexpr std::uint64_t value() const noexcept { return value_; }

    [[nodiscard]] constexpr bool valid() const noexcept { return value_ != 0; }

    // Public so the child classes' defaulted comparisons can use it. Ids of
    // different types still can't be compared: each child's own operator hides
    // this one and only accepts its own type.
    constexpr auto operator<=>(const IdBase&) const noexcept = default;

protected:
    // Protected: an IdBase can't be created, copied out of a child (slicing) or
    // assigned through on its own. Only the child id classes use these.
    constexpr IdBase() noexcept = default;
    constexpr explicit IdBase(std::uint64_t value) noexcept : value_(value) {}
    constexpr IdBase(const IdBase&) noexcept = default;
    constexpr IdBase& operator=(const IdBase&) noexcept = default;

private:
    std::uint64_t value_ = 0;
};

// One client connection on the broker.
class SessionId : public IdBase
{
public:
    constexpr SessionId() noexcept = default;
    constexpr explicit SessionId(std::uint64_t value) noexcept : IdBase(value) {}

    constexpr auto operator<=>(const SessionId&) const noexcept = default;
};

// One SUBSCRIBE request (a session can have many).
class SubscriptionId : public IdBase
{
public:
    constexpr SubscriptionId() noexcept = default;
    constexpr explicit SubscriptionId(std::uint64_t value) noexcept : IdBase(value) {}

    constexpr auto operator<=>(const SubscriptionId&) const noexcept = default;
};

// One published message.
class MessageId : public IdBase
{
public:
    constexpr MessageId() noexcept = default;
    constexpr explicit MessageId(std::uint64_t value) noexcept : IdBase(value) {}

    constexpr auto operator<=>(const MessageId&) const noexcept = default;
};

// Hands out 1, 2, 3, ... for one kind of id, e.g. IdGenerator<SessionId>.
// Not thread-safe: use each generator from one strand or thread only.
template <typename Id> class IdGenerator
{
public:
    [[nodiscard]] Id next() noexcept
    {
        ++lastValue_;
        return Id{lastValue_};
    }

private:
    std::uint64_t lastValue_ = 0;
};

// spdlog::info("{}", id) prints the id's number.
constexpr std::uint64_t format_as(const IdBase& id) noexcept
{
    return id.value();
}

// Shared hashing implementation.
struct IdHash
{
    std::size_t operator()(const IdBase& id) const noexcept
    {
        return std::hash<std::uint64_t>{}(id.value());
    }
};

} // namespace msgbus

template <> struct std::hash<msgbus::SessionId> : msgbus::IdHash
{};

template <> struct std::hash<msgbus::SubscriptionId> : msgbus::IdHash
{};

template <> struct std::hash<msgbus::MessageId> : msgbus::IdHash
{};
