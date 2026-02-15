// tests/analysis/string_format_detector_test.cpp
#include <gtest/gtest.h>
#include "analysis/string_format_detector.h"

using autoschema::StringFormatDetector;

TEST(StringFormatDetectorTest, DetectsUUID) {
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000",
        "6ba7b810-9dad-11d1-80b4-00c04fd430c8"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "uuid");
}

TEST(StringFormatDetectorTest, DetectsEmail) {
    std::vector<std::string> values = {
        "alice@example.com",
        "bob.smith@company.org"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "email");
}

TEST(StringFormatDetectorTest, EmailWithPlus) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "user+tag@example.com", "email"));
}

TEST(StringFormatDetectorTest, EmailWithDots) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "first.last@sub.domain.org", "email"));
}

TEST(StringFormatDetectorTest, EmailNoAt) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "userexample.com", "email"));
}

TEST(StringFormatDetectorTest, EmailNoDomain) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@", "email"));
}

TEST(StringFormatDetectorTest, EmailNoLocal) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "@example.com", "email"));
}

TEST(StringFormatDetectorTest, EmailNoTLD) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@example", "email"));
}

TEST(StringFormatDetectorTest, EmailShortTLD) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@example.a", "email"));
}

TEST(StringFormatDetectorTest, EmailEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "email"));
}

TEST(StringFormatDetectorTest, EmailMultipleAts) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "user@@example.com", "email"));
}

TEST(StringFormatDetectorTest, EmailHyphenInDomain) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "user@my-domain.com", "email"));
}

TEST(StringFormatDetectorTest, MixedUUIDAndNonUUID_NoFormat) {
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000",
        "not-a-uuid"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, EmptyValues_NoFormat) {
    std::vector<std::string> values = {};
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, SingleUUID) {
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "uuid");
}

TEST(StringFormatDetectorTest, UUIDUpperCase) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "550E8400-E29B-41D4-A716-446655440000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDMixedCase) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "550e8400-E29B-41d4-a716-446655440000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDWrongLength) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-44665544000", "uuid"));
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-4466554400000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDWrongHyphenPositions) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e840-0e29b-41d4-a716-446655440000", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDNonHexChar) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-44665544000g", "uuid"));
}

TEST(StringFormatDetectorTest, UUIDEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "uuid"));
}

TEST(StringFormatDetectorTest, DetectsIPv4) {
    std::vector<std::string> values = {"192.168.1.1", "10.0.0.255"};
    EXPECT_EQ(StringFormatDetector::detect(values), "ipv4");
}

TEST(StringFormatDetectorTest, IPv4AllZeros) {
    EXPECT_TRUE(StringFormatDetector::matches_format("0.0.0.0", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4MaxValues) {
    EXPECT_TRUE(StringFormatDetector::matches_format("255.255.255.255", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4OctetTooHigh) {
    EXPECT_FALSE(StringFormatDetector::matches_format("256.0.0.1", "ipv4"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1.2.3.999", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4TooFewOctets) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4TooManyOctets) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.1.1", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4LeadingZeros) {
    // The regex allows leading zeros like 01, 001 — hand-rolled must match
    EXPECT_TRUE(StringFormatDetector::matches_format("192.168.01.1", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4NonDigit) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.a", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4Empty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "ipv4"));
}

TEST(StringFormatDetectorTest, IPv4TrailingDot) {
    EXPECT_FALSE(StringFormatDetector::matches_format("192.168.1.1.", "ipv4"));
}

TEST(StringFormatDetectorTest, DetectsIPv6) {
    std::vector<std::string> values = {
        "2001:0db8:85a3:0000:0000:8a2e:0370:7334",
        "fe80:0000:0000:0000:0000:0000:0000:0001"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "ipv6");
}

TEST(StringFormatDetectorTest, IPv6FullForm) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:7334", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6AllZeros) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "0:0:0:0:0:0:0:0", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6AllMax) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "FFFF:FFFF:FFFF:FFFF:FFFF:FFFF:FFFF:FFFF", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6MixedCase) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2001:0DB8:85a3:0000:0000:8A2E:0370:7334", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6ShortGroups) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "1:2:3:4:5:6:7:8", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6Abbreviated) {
    EXPECT_TRUE(StringFormatDetector::matches_format("::1", "ipv6"));
    EXPECT_TRUE(StringFormatDetector::matches_format("::", "ipv6"));
    EXPECT_TRUE(StringFormatDetector::matches_format("fe80::1", "ipv6"));
    EXPECT_TRUE(StringFormatDetector::matches_format("2001:db8::1", "ipv6"));
    EXPECT_TRUE(StringFormatDetector::matches_format("2001:db8:85a3::8a2e:370:7334", "ipv6"));
    EXPECT_TRUE(StringFormatDetector::matches_format("::ffff:192.168.1.1", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6AbbreviatedInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format(":::1", "ipv6"));
    EXPECT_FALSE(StringFormatDetector::matches_format("2001:db8::85a3::1", "ipv6"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12345::1", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6TooFewGroups) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6TooManyGroups) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:7334:extra", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6NonHex) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:ZZZZ", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6GroupTooLong) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2001:0db8:85a3:0000:0000:8a2e:0370:73345", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6Empty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "ipv6"));
}

TEST(StringFormatDetectorTest, IPv6DoubleColonCompression) {
    // With :: support, this is valid (:: compresses one zero group)
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2001::85a3:0000:0000:8a2e:0370:7334", "ipv6"));
}

TEST(StringFormatDetectorTest, DetectsDateTime) {
    std::vector<std::string> values = {
        "2024-01-15T10:30:00Z",
        "2024-02-20T14:45:30+05:00"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "date-time");
}

TEST(StringFormatDetectorTest, DetectsDateTimeWithSpace) {
    std::vector<std::string> values = {
        "2024-01-15 10:30:00",
        "2024-02-20 14:45:30"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "date-time");
}

TEST(StringFormatDetectorTest, DateTimeFractionalSeconds) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15T10:30:00.123456Z", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeNoTimezone) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15T10:30:00", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeNegativeOffset) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15T10:30:00-05:00", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeSpaceSeparator) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "2024-01-15 10:30:00Z", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeTooShort) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2024-01-15T10:30", "date-time"));
}

TEST(StringFormatDetectorTest, DateTimeBadSeparator) {
    EXPECT_FALSE(StringFormatDetector::matches_format(
        "2024-01-15X10:30:00", "date-time"));
}

TEST(StringFormatDetectorTest, DetectsDate) {
    std::vector<std::string> values = {"2024-01-15", "2024-02-20"};
    EXPECT_EQ(StringFormatDetector::detect(values), "date");
}

TEST(StringFormatDetectorTest, DateValid) {
    EXPECT_TRUE(StringFormatDetector::matches_format("2024-01-15", "date"));
    EXPECT_TRUE(StringFormatDetector::matches_format("1999-12-31", "date"));
}

TEST(StringFormatDetectorTest, DateWrongLength) {
    EXPECT_FALSE(StringFormatDetector::matches_format("2024-01-1", "date"));
    EXPECT_FALSE(StringFormatDetector::matches_format("2024-01-150", "date"));
}

TEST(StringFormatDetectorTest, DateNonDigit) {
    EXPECT_FALSE(StringFormatDetector::matches_format("20X4-01-15", "date"));
}

TEST(StringFormatDetectorTest, DateWrongSeparator) {
    EXPECT_FALSE(StringFormatDetector::matches_format("2024/01/15", "date"));
}

TEST(StringFormatDetectorTest, DateEmpty) {
    EXPECT_FALSE(StringFormatDetector::matches_format("", "date"));
}

TEST(StringFormatDetectorTest, DetectsTime) {
    std::vector<std::string> values = {"10:30:00", "14:45:30.123"};
    EXPECT_EQ(StringFormatDetector::detect(values), "time");
}

TEST(StringFormatDetectorTest, TimeBasic) {
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("00:00:00", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("23:59:59", "time"));
}

TEST(StringFormatDetectorTest, TimeWithFractional) {
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00.123", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("23:59:59.1", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("23:59:59.123456789", "time"));
}

TEST(StringFormatDetectorTest, TimeWithTimezone) {
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00Z", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("00:00:00+05:30", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("00:00:00-05:30", "time"));
    EXPECT_TRUE(StringFormatDetector::matches_format("12:30:00.5+01:00", "time"));
}

TEST(StringFormatDetectorTest, TimeInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1:30:00", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:3:00", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:0", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("abc", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:00.", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:00+5:30", "time"));
    EXPECT_FALSE(StringFormatDetector::matches_format("12:30:00+05:3", "time"));
}

TEST(StringFormatDetectorTest, DetectsDuration) {
    std::vector<std::string> values = {"P1Y2M3D", "PT1H30M"};
    EXPECT_EQ(StringFormatDetector::detect(values), "duration");
}

TEST(StringFormatDetectorTest, DetectsURI) {
    std::vector<std::string> values = {
        "https://example.com/path",
        "http://api.example.org/v2/users"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "uri");
}

TEST(StringFormatDetectorTest, URIBasic) {
    EXPECT_TRUE(StringFormatDetector::matches_format("https://example.com", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("http://api.example.org/v2/users", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("ftp://x", "uri"));
}

TEST(StringFormatDetectorTest, URICustomScheme) {
    EXPECT_TRUE(StringFormatDetector::matches_format("custom+scheme://host/path?q=1", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("a://b", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("A://b", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("h2://host", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("my-scheme://x", "uri"));
    EXPECT_TRUE(StringFormatDetector::matches_format("my.scheme://x", "uri"));
}

TEST(StringFormatDetectorTest, URIInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("://no-scheme", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("http//missing-colon", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("not a uri", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1http://bad", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("http://", "uri"));
    EXPECT_FALSE(StringFormatDetector::matches_format("http://a b", "uri"));
}

TEST(StringFormatDetectorTest, DetectsJSON) {
    std::vector<std::string> values = {
        R"({"key": "value"})",
        R"({"nested": {"a": 1}})"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "json");
}

TEST(StringFormatDetectorTest, JSONArray) {
    std::vector<std::string> values = {
        R"([1, 2, 3])",
        R"(["a", "b"])"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "json");
}

TEST(StringFormatDetectorTest, PlainStringNotJSON) {
    std::vector<std::string> values = {"hello", "world"};
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, DateTimePriorityOverDate) {
    std::vector<std::string> values = {
        "2024-01-15T10:30:00Z",
        "2024-02-20T14:45:30Z"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "date-time");
}

TEST(StringFormatDetectorTest, EarlyElimination) {
    std::vector<std::string> values = {
        "550e8400-e29b-41d4-a716-446655440000",
        "just a regular string"
    };
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, MatchesFormatSingle) {
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "550e8400-e29b-41d4-a716-446655440000", "uuid"));
    EXPECT_FALSE(StringFormatDetector::matches_format("not-uuid", "uuid"));
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "alice@example.com", "email"));
    EXPECT_TRUE(StringFormatDetector::matches_format(
        "192.168.1.1", "ipv4"));
}

TEST(StringFormatDetectorTest, FormatPriorityOrder) {
    const auto& prio = StringFormatDetector::format_priority();
    ASSERT_EQ(prio.size(), 10u);
    EXPECT_EQ(prio[0], "uuid");
    EXPECT_EQ(prio[1], "email");
    EXPECT_EQ(prio[9], "json");
}

TEST(StringFormatDetectorTest, DurationRequiresP) {
    std::vector<std::string> values = {"PT"};
    EXPECT_EQ(StringFormatDetector::detect(values), "");
}

TEST(StringFormatDetectorTest, DurationWithSeconds) {
    std::vector<std::string> values = {"PT30S", "PT1H30M45.5S"};
    EXPECT_EQ(StringFormatDetector::detect(values), "duration");
}

TEST(StringFormatDetectorTest, DurationDateOnly) {
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1M", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1D", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3D", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P0Y", "duration"));
}

TEST(StringFormatDetectorTest, DurationTimeOnly) {
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1H", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1M", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT0S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1H30M", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT1H30M45.5S", "duration"));
}

TEST(StringFormatDetectorTest, DurationDateAndTime) {
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3DT4H5M6S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3DT4H5M6.7S", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1DT1H", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("PT0H0M0S", "duration"));
}

TEST(StringFormatDetectorTest, DurationDateWithTrailingT) {
    // The existing regex allows P1YT (T with no time components after it).
    // Our hand-rolled matcher must match this behavior for behavioral equivalence.
    EXPECT_TRUE(StringFormatDetector::matches_format("P1YT", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1DT", "duration"));
    EXPECT_TRUE(StringFormatDetector::matches_format("P1Y2M3DT", "duration"));
}

TEST(StringFormatDetectorTest, DurationInvalid) {
    EXPECT_FALSE(StringFormatDetector::matches_format("P", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("PT", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("1Y", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("PTS", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("P1X", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("", "duration"));
    EXPECT_FALSE(StringFormatDetector::matches_format("P30S", "duration"));
}
