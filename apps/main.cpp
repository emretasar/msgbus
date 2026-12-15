#include "Buffer.h"
#include "msgbus/common/logging.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace {

// Formats a Buffer as "[1, 2, 3]".
std::string to_string(const msgbus::learning::Buffer& buffer)
{
    std::string text = "[";
    for (std::size_t i = 0; i < buffer.size(); ++i) {
        if (i != 0) {
            text += ", ";
        }
        text += std::to_string(buffer[i]);
    }
    return text + "]";
}

void print(std::string_view name, const msgbus::learning::Buffer& buffer)
{
    spdlog::info("{} (size {}): {}", name, buffer.size(), to_string(buffer));
}

} // namespace

int main()
{
    msgbus::tools::log::init();
    spdlog::info("msgbus starting");

    using msgbus::learning::Buffer;

    spdlog::debug("1. Create a Buffer and fill it");
    Buffer a(5);
    for (std::size_t i = 0; i < a.size(); ++i) {
        a[i] = static_cast<int>(i * 10);
    }
    print("a", a);

    spdlog::debug("2. Copy-construct b from a (deep copy)");
    Buffer b(a);
    b[0] = 99; // changing b must not change a
    print("a", a);
    print("b", b);

    spdlog::debug("3. Copy-assign a to c (c had 2 elements before)");
    Buffer c(2);
    c = a;
    print("c", c);

    spdlog::debug("4. Move-construct d from b (d takes b's memory)");
    Buffer d(std::move(b));
    print("d", d);
    print("b after move", b);

    spdlog::debug("5. Move-assign c to e");
    Buffer e;
    e = std::move(c);
    print("e", e);
    print("c after move", c);

    if (!b.empty() || !c.empty()) {
        spdlog::error("a moved-from Buffer is not empty");
        msgbus::tools::log::shutdown();
        return 1;
    }

    spdlog::info("msgbus finished");
    msgbus::tools::log::shutdown();
    return 0;
}
