#include "msgbus/common/names.hpp"

#include <vector>

namespace msgbus {

namespace {

bool isAllowedCharacter(char character)
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
           (character >= '0' && character <= '9') || character == '_' || character == '-';
}

// A normal segment like "orders" or "eu-west_1": not empty, allowed characters only.
bool isValidSegment(std::string_view segment)
{
    if (segment.empty()) {
        return false;
    }
    for (char character : segment) {
        if (!isAllowedCharacter(character)) {
            return false;
        }
    }
    return true;
}

// "orders.eu.created" -> {"orders", "eu", "created"}. Empty segments are kept,
// so "orders..eu" -> {"orders", "", "eu"} and the empty one is rejected later.
std::vector<std::string_view> splitIntoSegments(std::string_view name)
{
    std::vector<std::string_view> segments;
    std::size_t segmentStart = 0;
    while (true) {
        const std::size_t dot = name.find('.', segmentStart);
        if (dot == std::string_view::npos) {
            segments.push_back(name.substr(segmentStart));
            return segments;
        }
        segments.push_back(name.substr(segmentStart, dot - segmentStart));
        segmentStart = dot + 1;
    }
}

bool hasValidLength(std::string_view name)
{
    return !name.empty() && name.size() <= kMaxNameLength;
}

// Shared by topics and queue names: plain segments only, no wildcards.
bool isValidPlainName(std::string_view name)
{
    if (!hasValidLength(name)) {
        return false;
    }
    const std::vector<std::string_view> segments = splitIntoSegments(name);
    if (segments.size() > kMaxNameSegments) {
        return false;
    }
    for (std::string_view segment : segments) {
        if (!isValidSegment(segment)) {
            return false;
        }
    }
    return true;
}

} // namespace

bool isValidTopic(std::string_view name)
{
    return isValidPlainName(name);
}

bool isValidQueueName(std::string_view name)
{
    return isValidPlainName(name);
}

bool isValidPattern(std::string_view pattern)
{
    if (!hasValidLength(pattern)) {
        return false;
    }
    const std::vector<std::string_view> segments = splitIntoSegments(pattern);
    if (segments.size() > kMaxNameSegments) {
        return false;
    }
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const std::string_view segment = segments[i];
        const bool isLastSegment = (i == segments.size() - 1);

        if (segment == "*") {
            continue;
        }
        if (segment == "#" && isLastSegment) {
            continue;
        }
        if (!isValidSegment(segment)) {
            return false;
        }
    }
    return true;
}

} // namespace msgbus
