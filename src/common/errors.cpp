#include "msgbus/common/errors.hpp"

namespace msgbus {

namespace {

class MsgbusErrorCategory : public std::error_category
{
public:
    const char* name() const noexcept override { return "msgbus"; }

    std::string message(int value) const override
    {
        // An int may not fit in ErrorCode's 16 bits; it would wrap to another code.
        if (value < 0 || value > 0xFFFF) {
            return "unknown error";
        }

        switch (static_cast<ErrorCode>(value)) {
        case ErrorCode::Ok:
            return "ok";
        case ErrorCode::MalformedFrame:
            return "malformed frame";
        case ErrorCode::UnsupportedVersion:
            return "unsupported protocol version";
        case ErrorCode::FrameTooLarge:
            return "frame too large";
        case ErrorCode::NotConnected:
            return "not connected";
        case ErrorCode::AlreadyConnected:
            return "already connected";
        case ErrorCode::InvalidName:
            return "invalid name";
        case ErrorCode::UnknownSubscription:
            return "unknown subscription";
        case ErrorCode::NotSupported:
            return "not supported";
        case ErrorCode::SlowConsumer:
            return "slow consumer";
        case ErrorCode::InternalError:
            return "internal error";
        case ErrorCode::Timeout:
            return "timed out";
        case ErrorCode::ConnectionClosed:
            return "connection closed";
        case ErrorCode::ConnectFailed:
            return "could not connect";
        default:
            return "unknown error"; // a number that isn't in ErrorCode, e.g. from a newer broker
        }
    }
};

} // namespace

const std::error_category& errorCategory() noexcept
{
    static const MsgbusErrorCategory category; // one shared instance for the whole program
    return category;
}

std::error_code make_error_code(ErrorCode code) noexcept
{
    return {static_cast<int>(code), errorCategory()};
}

ProtocolError::ProtocolError(ErrorCode code, const std::string& message)
    : std::runtime_error(message), code_(code)
{}

} // namespace msgbus
