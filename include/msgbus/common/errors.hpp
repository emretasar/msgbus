#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>

namespace msgbus {

// Every error msgbus can report. Codes below 1000 are sent over the network
// (in ERROR and DISCONNECT frames), so their numbers must never change.
// Codes from 1000 up only happen inside the client and are never sent.
enum class ErrorCode : std::uint16_t
{
    Ok = 0,                  // no error; also the reason for a normal disconnect
    MalformedFrame = 1,      // bytes that don't form a valid frame or message
    UnsupportedVersion = 2,  // the frame header has a protocol version we don't speak
    FrameTooLarge = 3,       // a frame is bigger than the agreed maximum size
    NotConnected = 4,        // a request arrived before CONNECT
    AlreadyConnected = 5,    // a second CONNECT on the same connection
    InvalidName = 6,         // a topic, queue or pattern breaks the naming rules
    UnknownSubscription = 7, // the subscription id doesn't exist
    NotSupported = 8,        // valid, but not implemented yet (e.g. wildcards in the MVP)
    SlowConsumer = 9,        // the client reads too slowly, so the broker disconnects it
    InternalError = 100,     // a bug or unexpected failure in the broker

    Timeout = 1000,          // client only: no reply in time
    ConnectionClosed = 1001, // client only: the connection closed while waiting
    ConnectFailed = 1002,    // client only: could not connect to the broker
};

// The category that turns an ErrorCode into a std::error_code, named "msgbus".
// error_code.message() gets its text from here.
[[nodiscard]] const std::error_category& errorCategory() noexcept;

// Lets you write `std::error_code ec = ErrorCode::InvalidName;`.
// The standard library finds this function by its name.
[[nodiscard]] std::error_code make_error_code(ErrorCode code) noexcept;

// Thrown when received bytes are invalid: a broken frame, an unknown message
// type, a bad name. Network code catches it and answers with an ERROR frame.
class ProtocolError : public std::runtime_error
{
public:
    ProtocolError(ErrorCode code, const std::string& message);

    [[nodiscard]] ErrorCode code() const noexcept { return code_; }

private:
    ErrorCode code_;
};

} // namespace msgbus

// Tells the standard library that ErrorCode is an error code enum, so it
// converts to std::error_code automatically (using make_error_code above).
template <> struct std::is_error_code_enum<msgbus::ErrorCode> : std::true_type
{};
