#include "msgbus/common/errors.hpp"

#include <gtest/gtest.h>

#include <string>
#include <system_error>
#include <vector>

namespace {

using msgbus::ErrorCode;
using msgbus::ProtocolError;

const std::vector<ErrorCode> kAllErrorCodes = {
    ErrorCode::Ok,
    ErrorCode::MalformedFrame,
    ErrorCode::UnsupportedVersion,
    ErrorCode::FrameTooLarge,
    ErrorCode::NotConnected,
    ErrorCode::AlreadyConnected,
    ErrorCode::InvalidName,
    ErrorCode::UnknownSubscription,
    ErrorCode::NotSupported,
    ErrorCode::SlowConsumer,
    ErrorCode::InternalError,
    ErrorCode::Timeout,
    ErrorCode::ConnectionClosed,
    ErrorCode::ConnectFailed,
};

TEST(ErrorCode, ConvertsToStdErrorCode)
{
    const std::error_code ec = ErrorCode::InvalidName; // must compile without a cast

    EXPECT_EQ(ec.value(), 6);
    EXPECT_EQ(&ec.category(), &msgbus::errorCategory());
    EXPECT_EQ(ec, ErrorCode::InvalidName);
}

TEST(ErrorCode, CategoryIsNamedMsgbus)
{
    EXPECT_STREQ(msgbus::errorCategory().name(), "msgbus");
}

TEST(ErrorCode, EveryCodeHasAMessage)
{
    for (ErrorCode code : kAllErrorCodes) {
        const std::error_code ec = code;
        SCOPED_TRACE("code " + std::to_string(ec.value()));
        EXPECT_FALSE(ec.message().empty());
        EXPECT_NE(ec.message(), "unknown error");
    }
}

TEST(ErrorCode, ReadableMessage)
{
    const std::error_code ec = ErrorCode::FrameTooLarge;
    EXPECT_EQ(ec.message(), "frame too large");
}

TEST(ErrorCode, UnknownValueGivesUnknownError)
{
    const std::error_code ec(0x7777, msgbus::errorCategory());
    EXPECT_EQ(ec.message(), "unknown error");
}

TEST(ErrorCode, ValueTooBigForSixteenBitsGivesUnknownError)
{
    // 0x10001 would wrap to 1 (MalformedFrame) if the range were not checked.
    const std::error_code ec(0x10001, msgbus::errorCategory());
    EXPECT_EQ(ec.message(), "unknown error");
}

TEST(ErrorCode, OkMeansNoError)
{
    const std::error_code ok = ErrorCode::Ok;
    const std::error_code failed = ErrorCode::InternalError;

    EXPECT_FALSE(ok); // an error_code is "true" only when it holds an error
    EXPECT_TRUE(failed);
}

TEST(ErrorCode, WireCodesKeepTheirNumbers)
{
    // These numbers are part of the network protocol and must never change.
    EXPECT_EQ(static_cast<int>(ErrorCode::MalformedFrame), 1);
    EXPECT_EQ(static_cast<int>(ErrorCode::SlowConsumer), 9);
    EXPECT_EQ(static_cast<int>(ErrorCode::InternalError), 100);
    EXPECT_EQ(static_cast<int>(ErrorCode::Timeout), 1000);
}

TEST(ProtocolError, CarriesCodeAndMessage)
{
    const ProtocolError error(ErrorCode::FrameTooLarge, "frame is 2 MiB, limit is 1 MiB");

    EXPECT_EQ(error.code(), ErrorCode::FrameTooLarge);
    EXPECT_STREQ(error.what(), "frame is 2 MiB, limit is 1 MiB");
}

TEST(ProtocolError, CanBeCaughtAsStdException)
{
    try {
        throw ProtocolError(ErrorCode::MalformedFrame, "truncated payload");
    } catch (const std::exception& error) {
        EXPECT_STREQ(error.what(), "truncated payload");
        return;
    }
    FAIL() << "ProtocolError was not caught as std::exception";
}

} // namespace
