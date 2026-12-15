#include "Buffer.h"

#include <gtest/gtest.h>

#include <type_traits>
#include <utility>

namespace {

using msgbus::learning::Buffer;

Buffer make_buffer(std::size_t n)
{
    Buffer buffer(n);
    for (std::size_t i = 0; i < n; ++i) {
        buffer[i] = static_cast<int>(i + 1);
    }
    return buffer;
}

TEST(Buffer, DefaultIsEmpty)
{
    const Buffer buffer;
    EXPECT_EQ(buffer.size(), 0U);
    EXPECT_TRUE(buffer.empty());
}

TEST(Buffer, NewElementsAreZero)
{
    const Buffer buffer(3);
    ASSERT_EQ(buffer.size(), 3U);
    for (std::size_t i = 0; i < buffer.size(); ++i) {
        EXPECT_EQ(buffer[i], 0);
    }
}

TEST(Buffer, CopyConstructIsDeep)
{
    const Buffer original = make_buffer(3);
    Buffer copy(original);
    copy[0] = 42;
    EXPECT_EQ(copy.size(), 3U);
    EXPECT_EQ(original[0], 1); // original unchanged
    EXPECT_EQ(copy[1], 2);
}

TEST(Buffer, CopyAssignReplacesContents)
{
    const Buffer source = make_buffer(4);
    Buffer target(2);
    target = source;
    ASSERT_EQ(target.size(), 4U);
    EXPECT_EQ(target[3], 4);
}

TEST(Buffer, CopyAssignToSelfKeepsContents)
{
    Buffer buffer = make_buffer(2);
    Buffer& same = buffer;
    buffer = same;
    ASSERT_EQ(buffer.size(), 2U);
    EXPECT_EQ(buffer[1], 2);
}

TEST(Buffer, MoveConstructLeavesSourceEmpty)
{
    Buffer source = make_buffer(3);
    Buffer target(std::move(source));
    EXPECT_EQ(target.size(), 3U);
    EXPECT_EQ(target[2], 3);
    EXPECT_TRUE(source.empty()); // NOLINT(bugprone-use-after-move): checking moved-from state
}

TEST(Buffer, MoveAssignLeavesSourceEmpty)
{
    Buffer source = make_buffer(3);
    Buffer target(5);
    target = std::move(source);
    EXPECT_EQ(target.size(), 3U);
    EXPECT_EQ(target[0], 1);
    EXPECT_TRUE(source.empty()); // NOLINT(bugprone-use-after-move)
}

TEST(Buffer, MoveOperationsAreNoexcept)
{
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<Buffer>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<Buffer>);
}

} // namespace
