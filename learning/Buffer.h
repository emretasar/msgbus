#pragma once

// Learning exercise, not part of the broker: a hand-written rule-of-five class.
// The protocol's byte buffers are BufferWriter/BufferReader in src/protocol/.

#include <cstddef>

namespace msgbus::learning {

// A fixed-size array of ints that owns its memory (RAII).
// Implements the rule of five: copy makes a deep copy, move steals the memory.
class Buffer
{
public:
    explicit Buffer(std::size_t n = 0);
    ~Buffer();

    Buffer(const Buffer& other);
    Buffer& operator=(const Buffer& other);

    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(Buffer&& other) noexcept;

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;

    // No bounds check, like std::vector::operator[].
    int& operator[](std::size_t index) noexcept;
    const int& operator[](std::size_t index) const noexcept;

private:
    int* data_;
    std::size_t size_;
};

} // namespace msgbus::learning
