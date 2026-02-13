// tests/config_test.cpp
#include <gtest/gtest.h>
#include "config.h"

TEST(ConfigTest, DefaultValues) {
    autoschema::AnalysisConfig config;
    EXPECT_DOUBLE_EQ(config.jaccard_threshold, 0.8);
    EXPECT_EQ(config.cardinality_threshold, 50);
    EXPECT_EQ(config.sample_count, 10);
    EXPECT_FALSE(config.compact);
}

TEST(ConfigTest, QuietDefaultFalse) {
    autoschema::AnalysisConfig config;
    EXPECT_FALSE(config.quiet);
}
