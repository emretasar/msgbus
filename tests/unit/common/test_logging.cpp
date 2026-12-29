#include "msgbus/common/logging.hpp"

#include <gtest/gtest.h>

#include <filesystem>

namespace {

namespace logging = msgbus::tools::log;

// Writes the log file into the system temp folder, so tests never touch logs/.
logging::Options testOptions()
{
    logging::Options options;
    options.logger_name = "msgbus_test";
    options.file_path = (std::filesystem::temp_directory_path() / "msgbus_test.log").string();
    return options;
}

TEST(Logging, InitAndShutdownTwiceInARow)
{
    for (int round = 0; round < 2; ++round) {
        logging::init(testOptions());
        spdlog::info("logging test, round {}", round);
        logging::shutdown();
    }
    SUCCEED(); // reaching this line without a crash is the test
}

TEST(Logging, InitTwiceWithoutShutdownReplacesLogger)
{
    logging::init(testOptions());
    logging::init(testOptions());
    ASSERT_NE(spdlog::default_logger(), nullptr);
    EXPECT_EQ(spdlog::default_logger()->name(), "msgbus_test");
    logging::shutdown();
}

TEST(Logging, LoggingAfterShutdownIsSafe)
{
    logging::init(testOptions());
    logging::shutdown();

    // Must not crash. Code like a Connection's close() may log after shutdown().
    spdlog::info("this message is dropped");
    SUCCEED();
}

} // namespace
