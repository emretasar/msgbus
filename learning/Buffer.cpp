#include "Buffer.h"

#include <algorithm>

namespace msgbus::learning {

// `explicit` and the default argument belong only in the header.
Buffer::Buffer(std::size_t n) : data_(n ? new int[n]{} : nullptr), size_(n) {}

Buffer::~Buffer()
{
    delete[] data_;
}

Buffer::Buffer(const Buffer& other)
    : data_(other.size_ ? new int[other.size_] : nullptr), size_(other.size_)
{
    std::copy(other.data_, other.data_ + size_, data_);
}

Buffer& Buffer::operator=(const Buffer& other)
{
    if (this == &other) {
        return *this;
    }
    // Allocate and copy first, so *this is unchanged if new throws.
    int* new_data = other.size_ ? new int[other.size_] : nullptr;
    std::copy(other.data_, other.data_ + other.size_, new_data);
    delete[] data_;
    data_ = new_data;
    size_ = other.size_;
    return *this;
}

Buffer::Buffer(Buffer&& other) noexcept : data_(other.data_), size_(other.size_)
{
    other.data_ = nullptr;
    other.size_ = 0;
}

Buffer& Buffer::operator=(Buffer&& other) noexcept
{
    if (this == &other) {
        return *this;
    }
    delete[] data_;
    data_ = other.data_;
    size_ = other.size_;
    other.data_ = nullptr;
    other.size_ = 0;
    return *this;
}

std::size_t Buffer::size() const noexcept
{
    return size_;
}

bool Buffer::empty() const noexcept
{
    return size_ == 0;
}

int& Buffer::operator[](std::size_t index) noexcept
{
    return data_[index];
}

const int& Buffer::operator[](std::size_t index) const noexcept
{
    return data_[index];
}

} // namespace msgbus::learning
