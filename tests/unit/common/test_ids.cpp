#include "msgbus/common/ids.hpp"

#include <gtest/gtest.h>

#include <spdlog/fmt/fmt.h>
#include <spdlog/spdlog.h>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace {

using msgbus::IdGenerator;
using msgbus::MessageId;
using msgbus::SessionId;
using msgbus::SubscriptionId;

// Compile-time checks: these lines are the test. If one is wrong, the test
// file doesn't compile.
// Different id types can't be converted into each other, in either direction ...
static_assert(!std::is_convertible_v<SessionId, SubscriptionId>);
static_assert(!std::is_convertible_v<SubscriptionId, SessionId>);
static_assert(!std::is_assignable_v<SubscriptionId&, SessionId>);
// ... nor can they be compared with each other, even though they share IdBase.
template <typename A, typename B>
concept CanCompareEqual = requires(A a, B b) { a == b; };
template <typename A, typename B>
concept CanCompareLess = requires(A a, B b) { a < b; };
static_assert(CanCompareEqual<SessionId, SessionId>);
static_assert(CanCompareLess<SessionId, SessionId>);
static_assert(!CanCompareEqual<SessionId, SubscriptionId>);
static_assert(!CanCompareLess<SessionId, SubscriptionId>);
static_assert(!CanCompareEqual<MessageId, SessionId>);
static_assert(!CanCompareLess<MessageId, SessionId>);
// A plain number doesn't silently become an id (the constructor is explicit) ...
static_assert(!std::is_convertible_v<std::uint64_t, SessionId>);
// ... but you can build one on purpose.
static_assert(std::is_constructible_v<SessionId, std::uint64_t>);
// IdBase can't be used on its own: not created, not sliced out of an id, and an
// id can't be overwritten with another kind of id through an IdBase reference.
static_assert(!std::is_default_constructible_v<msgbus::IdBase>);
static_assert(!std::is_constructible_v<msgbus::IdBase, std::uint64_t>);
static_assert(!std::is_constructible_v<msgbus::IdBase, SessionId>);
static_assert(!std::is_assignable_v<msgbus::IdBase&, SubscriptionId>);
// An id is as cheap as the number inside it.
static_assert(sizeof(SessionId) == sizeof(std::uint64_t));
static_assert(std::is_trivially_copyable_v<SessionId>);

TEST(Id, DefaultIsInvalid)
{
    const SessionId id;
    EXPECT_FALSE(id.valid());
    EXPECT_EQ(id.value(), 0U);
}

TEST(Id, NonZeroIsValid)
{
    const SessionId id{42};
    EXPECT_TRUE(id.valid());
    EXPECT_EQ(id.value(), 42U);
}

TEST(Id, EqualityAndOrdering)
{
    const SessionId one{1};
    const SessionId otherOne{1};
    const SessionId two{2};

    EXPECT_EQ(one, otherOne);
    EXPECT_NE(one, two);
    EXPECT_LT(one, two);
    EXPECT_LE(one, otherOne);
    EXPECT_GT(two, one);
    EXPECT_GE(two, one);
}

TEST(Id, WorksInUnorderedContainers)
{
    std::unordered_set<SubscriptionId> ids;
    ids.insert(SubscriptionId{1});
    ids.insert(SubscriptionId{2});
    ids.insert(SubscriptionId{1}); // duplicate, ignored

    EXPECT_EQ(ids.size(), 2U);
    EXPECT_TRUE(ids.contains(SubscriptionId{2}));
    EXPECT_FALSE(ids.contains(SubscriptionId{3}));

    std::unordered_map<SessionId, int> counts;
    counts[SessionId{7}] += 1;
    counts[SessionId{7}] += 1;
    EXPECT_EQ(counts.at(SessionId{7}), 2);
}

TEST(Id, FormatsAsItsNumber)
{
    EXPECT_EQ(fmt::format("{}", MessageId{123}), "123");
    EXPECT_EQ(fmt::format("[{:>4}]", MessageId{7}), "[   7]"); // format specs work too
    spdlog::debug("spdlog can print ids: {}", SessionId{5});   // must compile
}

// The three id classes are written out separately, so check that all of them
// behave the same way.
template <typename Id> void expectBasicIdBehaviour()
{
    EXPECT_FALSE(Id{}.valid());
    EXPECT_TRUE(Id{1}.valid());
    EXPECT_EQ(Id{1}.value(), 1U);
    EXPECT_EQ(Id{1}, Id{1});
    EXPECT_LT(Id{1}, Id{2});
    EXPECT_EQ(fmt::format("{}", Id{9}), "9");
    EXPECT_EQ(std::unordered_set<Id>({Id{1}, Id{1}, Id{2}}).size(), 2U);
}

TEST(Id, AllIdTypesBehaveTheSame)
{
    expectBasicIdBehaviour<SessionId>();
    expectBasicIdBehaviour<SubscriptionId>();
    expectBasicIdBehaviour<MessageId>();
}

TEST(IdGenerator, StartsAtOneAndIncrements)
{
    IdGenerator<SessionId> generator;
    EXPECT_EQ(generator.next(), SessionId{1});
    EXPECT_EQ(generator.next(), SessionId{2});
    EXPECT_EQ(generator.next(), SessionId{3});
}

TEST(IdGenerator, NeverReturnsAnInvalidId)
{
    IdGenerator<MessageId> generator;
    for (int i = 0; i < 1000; ++i) {
        EXPECT_TRUE(generator.next().valid());
    }
}

TEST(IdGenerator, GeneratorsAreIndependent)
{
    IdGenerator<SessionId> sessions;
    IdGenerator<SubscriptionId> subscriptions;
    (void)sessions.next();
    (void)sessions.next();
    EXPECT_EQ(subscriptions.next(), SubscriptionId{1});
    EXPECT_EQ(sessions.next(), SessionId{3});
}

} // namespace
