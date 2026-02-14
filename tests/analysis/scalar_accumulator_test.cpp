// tests/analysis/scalar_accumulator_test.cpp
#include <gtest/gtest.h>
#include "analysis/scalar_accumulator.h"
#include <nlohmann/json.hpp>

using autoschema::ScalarAccumulator;
using json = nlohmann::json;

TEST(ScalarAccumulatorTest, DefaultEmpty) {
    ScalarAccumulator acc;
    EXPECT_EQ(acc.total_count(), 0u);
    EXPECT_EQ(acc.string_count(), 0u);
    EXPECT_EQ(acc.number_count(), 0u);
    EXPECT_EQ(acc.boolean_count(), 0u);
    EXPECT_EQ(acc.null_count(), 0u);
}

TEST(ScalarAccumulatorTest, StringValues) {
    ScalarAccumulator acc;
    acc.observe(json("hello"));
    acc.observe(json("world"));
    acc.observe(json("hello"));  // duplicate
    EXPECT_EQ(acc.string_count(), 3u);
    EXPECT_EQ(acc.string_values().size(), 2u);  // unique
    EXPECT_TRUE(acc.string_values().count("hello"));
    EXPECT_TRUE(acc.string_values().count("world"));
}

TEST(ScalarAccumulatorTest, NumericStats) {
    ScalarAccumulator acc;
    acc.observe(json(10));
    acc.observe(json(20));
    acc.observe(json(30));
    EXPECT_EQ(acc.number_count(), 3u);
    EXPECT_DOUBLE_EQ(acc.numeric_min(), 10.0);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 30.0);
    EXPECT_DOUBLE_EQ(acc.numeric_sum(), 60.0);
    EXPECT_TRUE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, NumericWithFloats) {
    ScalarAccumulator acc;
    acc.observe(json(1));
    acc.observe(json(2.5));
    EXPECT_EQ(acc.number_count(), 2u);
    EXPECT_DOUBLE_EQ(acc.numeric_min(), 1.0);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 2.5);
    EXPECT_FALSE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, BooleanStats) {
    ScalarAccumulator acc;
    acc.observe(json(true));
    acc.observe(json(true));
    acc.observe(json(false));
    EXPECT_EQ(acc.boolean_count(), 3u);
    EXPECT_EQ(acc.true_count(), 2u);
}

TEST(ScalarAccumulatorTest, NullCounting) {
    ScalarAccumulator acc;
    acc.observe(json(nullptr));
    acc.observe(json(nullptr));
    EXPECT_EQ(acc.null_count(), 2u);
    EXPECT_EQ(acc.total_count(), 2u);
}

TEST(ScalarAccumulatorTest, MixedTypes) {
    ScalarAccumulator acc;
    acc.observe(json("text"));
    acc.observe(json(42));
    acc.observe(json(true));
    acc.observe(json(nullptr));
    EXPECT_EQ(acc.string_count(), 1u);
    EXPECT_EQ(acc.number_count(), 1u);
    EXPECT_EQ(acc.boolean_count(), 1u);
    EXPECT_EQ(acc.null_count(), 1u);
    EXPECT_EQ(acc.total_count(), 4u);
}

TEST(ScalarAccumulatorTest, IgnoresObjectsAndArrays) {
    ScalarAccumulator acc;
    acc.observe(json::object({{"key", "val"}}));
    acc.observe(json::array({1, 2, 3}));
    EXPECT_EQ(acc.total_count(), 0u);
}

TEST(ScalarAccumulatorTest, StringValuesCapped) {
    ScalarAccumulator acc;
    // Observe more unique strings than the cap
    for (size_t i = 0; i < ScalarAccumulator::kDefaultMaxStringValues + 10; ++i) {
        acc.observe(json("val_" + std::to_string(i)));
    }
    EXPECT_EQ(acc.string_count(), ScalarAccumulator::kDefaultMaxStringValues + 10);
    EXPECT_EQ(acc.string_values().size(), ScalarAccumulator::kDefaultMaxStringValues);
    EXPECT_TRUE(acc.string_values_capped());
}

TEST(ScalarAccumulatorTest, NegativeNumbers) {
    ScalarAccumulator acc;
    acc.observe(json(-5));
    acc.observe(json(10));
    EXPECT_DOUBLE_EQ(acc.numeric_min(), -5.0);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 10.0);
    EXPECT_DOUBLE_EQ(acc.numeric_sum(), 5.0);
}

// Typed observe methods (avoid nlohmann::json temporaries)

TEST(ScalarAccumulatorTest, ObserveStringTyped) {
    ScalarAccumulator acc;
    acc.observe_string("hello");
    acc.observe_string("world");
    acc.observe_string("hello");
    EXPECT_EQ(acc.string_count(), 3u);
    EXPECT_EQ(acc.string_values().size(), 2u);
    EXPECT_TRUE(acc.string_values().count("hello"));
    EXPECT_TRUE(acc.string_values().count("world"));
}

TEST(ScalarAccumulatorTest, ObserveNumberTyped) {
    ScalarAccumulator acc;
    acc.observe_number(10.0);
    acc.observe_number(20.0);
    acc.observe_number(2.5);
    EXPECT_EQ(acc.number_count(), 3u);
    EXPECT_DOUBLE_EQ(acc.numeric_min(), 2.5);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 20.0);
    EXPECT_DOUBLE_EQ(acc.numeric_sum(), 32.5);
    EXPECT_FALSE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, ObserveNumberTypedIntegers) {
    ScalarAccumulator acc;
    acc.observe_number(5.0);
    acc.observe_number(10.0);
    EXPECT_TRUE(acc.all_integers());
    acc.observe_number(3.14);
    EXPECT_FALSE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, ObserveBooleanTyped) {
    ScalarAccumulator acc;
    acc.observe_boolean(true);
    acc.observe_boolean(true);
    acc.observe_boolean(false);
    EXPECT_EQ(acc.boolean_count(), 3u);
    EXPECT_EQ(acc.true_count(), 2u);
}

TEST(ScalarAccumulatorTest, ObserveNullTyped) {
    ScalarAccumulator acc;
    acc.observe_null();
    acc.observe_null();
    EXPECT_EQ(acc.null_count(), 2u);
    EXPECT_EQ(acc.total_count(), 2u);
}
