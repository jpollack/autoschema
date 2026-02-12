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
