#include "msgbus/common/logging.hpp"

#include <memory>
#include <spdlog/cfg/env.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <vector>

namespace msgbus::tools::log {

namespace {
constexpr const char* kDroppedLoggerName = "msgbus_after_shutdown";
} // namespace

void init(const Options& options)
{
    auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    // Short console lines: time, colored level, message.
    console_sink->set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");

    // The file gets more detail: date, logger name and thread id.
    // The folder is created if it doesn't exist.
    auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        options.file_path, options.max_file_size, options.max_files);
    file_sink->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%n] [%l] [thread %t] %v");

    std::vector<spdlog::sink_ptr> sinks{console_sink, file_sink};
    auto logger = std::make_shared<spdlog::logger>(options.logger_name, sinks.begin(), sinks.end());
    logger->set_level(options.level);
    logger->flush_on(spdlog::level::warn); // write warnings and errors to disk at once

    spdlog::set_default_logger(logger);
    spdlog::cfg::load_env_levels(); // SPDLOG_LEVEL=... overrides the level above
}

void shutdown()
{
    spdlog::shutdown();

    // spdlog::shutdown() also removes the default logger, and after that a plain
    // spdlog::info(...) would crash. Code can still log after shutdown(), e.g. a
    // destructor that runs at the end of main(), so install a logger with no
    // sinks: such late messages are simply dropped.
    spdlog::set_default_logger(std::make_shared<spdlog::logger>(kDroppedLoggerName));
}

} // namespace msgbus::tools::log
