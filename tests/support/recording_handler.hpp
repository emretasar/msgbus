#pragma once

// Test helper: a ConnectionHandler that writes down everything the Connection
// reports, so a test can check it afterwards.

#include "msgbus/net/connection.hpp"
#include "msgbus/protocol/frame.hpp"

#include <memory>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

namespace msgbus::testing {

class RecordingHandler : public net::ConnectionHandler
{
public:
    void onFrame(protocol::Frame&& frame) override
    {
        checkCalledOnStrand();
        frames.push_back(std::move(frame));
    }

    void onClosed(std::error_code reason) override
    {
        checkCalledOnStrand();
        ++closeCount;
        closeReason = reason;
    }

    std::vector<protocol::Frame> frames;
    int closeCount = 0;
    std::optional<std::error_code> closeReason;

    // Optional: set it to the Connection this handler is started on, and every
    // call checks that it runs on that Connection's strand.
    // A weak_ptr, so the handler doesn't keep the Connection alive.
    std::weak_ptr<net::Connection> connection;
    bool alwaysCalledOnStrand = true;

private:
    void checkCalledOnStrand()
    {
        if (std::shared_ptr<net::Connection> self = connection.lock()) {
            alwaysCalledOnStrand &= self->executor().running_in_this_thread();
        }
    }
};

} // namespace msgbus::testing
