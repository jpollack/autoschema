// tests/analysis/extracted_value_test.cpp
#include <gtest/gtest.h>
#include "analysis/extracted_value.h"

using namespace autoschema;

TEST(ExtractedValueTest, NullValue) {
    ExtractedValue v{std::monostate{}};
    EXPECT_TRUE(ev_is_null(v));
    EXPECT_FALSE(ev_is_string(v));
    EXPECT_FALSE(ev_is_number(v));
    EXPECT_FALSE(ev_is_boolean(v));
    EXPECT_FALSE(ev_is_array(v));
    EXPECT_FALSE(ev_is_object(v));
}

TEST(ExtractedValueTest, StringValue) {
    ExtractedValue v{std::string("hello")};
    EXPECT_TRUE(ev_is_string(v));
    EXPECT_EQ(ev_get_string(v), "hello");
    EXPECT_FALSE(ev_is_null(v));
    EXPECT_FALSE(ev_is_number(v));
}

TEST(ExtractedValueTest, NumberValue) {
    ExtractedValue v{3.14};
    EXPECT_TRUE(ev_is_number(v));
    EXPECT_DOUBLE_EQ(ev_get_number(v), 3.14);
    EXPECT_FALSE(ev_is_string(v));
}

TEST(ExtractedValueTest, BooleanValue) {
    ExtractedValue v{true};
    EXPECT_TRUE(ev_is_boolean(v));
    EXPECT_TRUE(ev_get_boolean(v));
}

TEST(ExtractedValueTest, ArrayInfoValue) {
    ArrayInfo info;
    info.length = 5;
    info.type_counts = {3, 1, 0, 0, 0, 1};
    ExtractedValue v{info};
    EXPECT_TRUE(ev_is_array(v));
    EXPECT_EQ(ev_get_array(v).length, 5u);
    EXPECT_EQ(ev_get_array(v).type_counts[0], 3u);  // strings
    EXPECT_EQ(ev_get_array(v).type_counts[5], 1u);  // objects
}

TEST(ExtractedValueTest, ObjectTag) {
    ExtractedValue v{ObjectTag{}};
    EXPECT_TRUE(ev_is_object(v));
    EXPECT_FALSE(ev_is_string(v));
    EXPECT_FALSE(ev_is_null(v));
}

TEST(ExtractedValueTest, SortedVectorLookup) {
    // Simulate the sorted vector<pair<uint32_t, ExtractedValue>> lookup pattern
    std::vector<std::pair<uint32_t, ExtractedValue>> values;
    values.emplace_back(2, ExtractedValue{std::string("two")});
    values.emplace_back(5, ExtractedValue{10.0});
    values.emplace_back(8, ExtractedValue{std::monostate{}});

    // Lookup field_id=5
    auto it = ev_find(values, 5);
    ASSERT_NE(it, values.end());
    EXPECT_TRUE(ev_is_number(it->second));
    EXPECT_DOUBLE_EQ(ev_get_number(it->second), 10.0);

    // Lookup missing field_id=3
    auto it2 = ev_find(values, 3);
    EXPECT_EQ(it2, values.end());
}
