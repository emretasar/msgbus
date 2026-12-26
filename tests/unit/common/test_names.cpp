#include "msgbus/common/names.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <vector>

namespace {

struct NameCase
{
    std::string name;
    bool valid;
};

// "aaa...a" with the given number of characters.
std::string nameOfLength(std::size_t length)
{
    return std::string(length, 'a');
}

// "a.a.a...a" with the given number of segments.
std::string nameWithSegments(std::size_t segmentCount)
{
    std::string name = "a";
    for (std::size_t i = 1; i < segmentCount; ++i) {
        name += ".a";
    }
    return name;
}

// The rules for topic names, one row per case (from the T05 spec).
const std::vector<NameCase> kTopicCases = {
    {"orders", true},              // one segment
    {"orders.eu.created", true},   // several segments
    {"a-b_c.D9", true},            // every allowed kind of character
    {"", false},                   // empty
    {".orders", false},            // empty first segment
    {"orders.", false},            // empty last segment
    {"orders..eu", false},         // empty middle segment
    {"orders.*", false},           // wildcards are only for patterns
    {"orders.#", false},           // wildcards are only for patterns
    {"orders eu", false},          // space
    {"orders/eu", false},          // slash
    {"\xC3\xB6rders", false},      // "örders": non-ASCII letter
    {nameOfLength(255), true},     // longest allowed
    {nameOfLength(256), false},    // one byte too long
    {nameWithSegments(32), true},  // most segments allowed
    {nameWithSegments(33), false}, // one segment too many
};

// Extra rules for subscription patterns.
const std::vector<NameCase> kPatternCases = {
    {"orders.*", true},    // '*' = exactly one segment
    {"orders.#", true},    // '#' = zero or more segments, at the end
    {"*", true},           // any one-segment topic
    {"#", true},           // every topic
    {"*.eu.*", true},      // several '*'
    {"orders.*.#", true},  // '*' and '#' together
    {"orders.#.x", false}, // '#' must be the last segment
    {"#.orders", false},   // '#' must be the last segment
    {"orders.*x", false},  // '*' must be a whole segment
    {"orders.x#", false},  // '#' must be a whole segment
    {"orders.**", false},  // '*' must be a whole segment
    {"orders..*", false},  // empty segment
    {"", false},           // empty
};

TEST(Names, TopicRules)
{
    for (const NameCase& testCase : kTopicCases) {
        SCOPED_TRACE("topic: \"" + testCase.name + "\""); // shown if a check fails
        EXPECT_EQ(msgbus::isValidTopic(testCase.name), testCase.valid);
    }
}

TEST(Names, QueueNamesFollowTopicRules)
{
    for (const NameCase& testCase : kTopicCases) {
        SCOPED_TRACE("queue: \"" + testCase.name + "\"");
        EXPECT_EQ(msgbus::isValidQueueName(testCase.name), testCase.valid);
    }
}

TEST(Names, PatternRules)
{
    for (const NameCase& testCase : kPatternCases) {
        SCOPED_TRACE("pattern: \"" + testCase.name + "\"");
        EXPECT_EQ(msgbus::isValidPattern(testCase.name), testCase.valid);
    }
}

TEST(Names, EveryValidTopicIsAlsoAValidPattern)
{
    for (const NameCase& testCase : kTopicCases) {
        if (testCase.valid) {
            SCOPED_TRACE("topic as pattern: \"" + testCase.name + "\"");
            EXPECT_TRUE(msgbus::isValidPattern(testCase.name));
        }
    }
}

TEST(Names, PatternLengthAndSegmentLimits)
{
    EXPECT_TRUE(msgbus::isValidPattern(nameOfLength(255)));
    EXPECT_FALSE(msgbus::isValidPattern(nameOfLength(256)));
    EXPECT_TRUE(msgbus::isValidPattern(nameWithSegments(31) + ".#"));  // 32 segments
    EXPECT_FALSE(msgbus::isValidPattern(nameWithSegments(32) + ".#")); // 33 segments
}

} // namespace
