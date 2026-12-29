#pragma once

// Test helper: runs an io_context until a condition is true, or a timeout passes.
// Use it instead of io.run(), which would never return while a socket is open.

#include <asio.hpp>
#include <chrono>
#include <functional>

namespace msgbus::testing {

// Returns true if `done` became true, false on timeout.
inline bool runUntil(asio::io_context& io, const std::function<bool()>& done,
                     std::chrono::milliseconds timeout = std::chrono::seconds(2))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!done()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        if (io.stopped()) {
            io.restart(); // run_one_for() stops the context when it runs out of work
        }
        io.run_one_for(std::chrono::milliseconds(10));
    }
    return true;
}

} // namespace msgbus::testing
