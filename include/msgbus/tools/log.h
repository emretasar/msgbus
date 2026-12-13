#pragma once

#include <spdlog/spdlog.h>
#include <string>

namespace msgbus::tools::log {

// Settings for init(). The defaults are fine for most programs.
struct Options
{
    std::string logger_name = "msgbus";
    std::string file_path = "logs/msgbus.log";   // relative to the working directory
    std::size_t max_file_size = 5 * 1024 * 1024; // rotate after 5 MB ...
    std::size_t max_files = 3;                   // ... and keep 3 old files
#ifdef NDEBUG
    spdlog::level::level_enum level = spdlog::level::info; // Release builds
#else
    spdlog::level::level_enum level = spdlog::level::debug; // Debug builds
#endif
};

// Creates the "msgbus" logger and makes it spdlog's default, so plain
// spdlog::info(...), spdlog::debug(...) etc. go to it from anywhere.
// It writes to two places:
//   - the console, with colors
//   - a rotating log file (logs/msgbus.log by default)
// The SPDLOG_LEVEL environment variable overrides the level,
// e.g. `set SPDLOG_LEVEL=trace` (cmd) or `$env:SPDLOG_LEVEL="trace"` (PowerShell).
// Call it once, at the start of main().
void init(const Options& options = {});

// Flushes and closes all loggers. Call it at the end of main().
void shutdown();

} // namespace msgbus::tools::log
