// tests/analysis/collector_test.cpp
#include <gtest/gtest.h>
#include "analysis/collector.h"
#include <nlohmann/json.hpp>

using autoschema::Collector;
using json = nlohmann::json;

TEST(CollectorTest, EmptyRecords) {
    Collector c;
    int rc = c.collect({});
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 0u);
    EXPECT_TRUE(c.root().objects().empty());
}

TEST(CollectorTest, SingleFlatObject) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 1u);
    ASSERT_EQ(c.root().objects().size(), 1u);

    // Root should have field children for "name" and "age"
    auto& children = c.root().field_children();
    EXPECT_EQ(children.size(), 2u);
    EXPECT_TRUE(children.count("name"));
    EXPECT_TRUE(children.count("age"));

    // "name" child should have one string observation
    auto& name_node = children.at("name");
    EXPECT_EQ(name_node.visit_count(), 1u);
    EXPECT_EQ(name_node.scalars().string_count(), 1u);
    EXPECT_TRUE(name_node.scalars().string_values().count("Alice"));

    // "age" child should have one number observation
    auto& age_node = children.at("age");
    EXPECT_EQ(age_node.visit_count(), 1u);
    EXPECT_EQ(age_node.scalars().number_count(), 1u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 30.0);
}

TEST(CollectorTest, UniformFlatObjects) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}, {"age", 25}},
        {{"name", "Charlie"}, {"age", 35}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 3u);
    EXPECT_EQ(c.root().objects().size(), 3u);

    auto& name_node = c.root().field_children().at("name");
    EXPECT_EQ(name_node.visit_count(), 3u);
    EXPECT_EQ(name_node.scalars().string_count(), 3u);
    EXPECT_EQ(name_node.scalars().string_values().size(), 3u);

    auto& age_node = c.root().field_children().at("age");
    EXPECT_EQ(age_node.visit_count(), 3u);
    EXPECT_EQ(age_node.scalars().number_count(), 3u);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_min(), 25.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_max(), 35.0);
    EXPECT_DOUBLE_EQ(age_node.scalars().numeric_sum(), 90.0);
}

TEST(CollectorTest, OptionalFields) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}},
        {{"name", "Charlie"}, {"age", 35}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 3u);

    auto& age_node = c.root().field_children().at("age");
    EXPECT_EQ(age_node.visit_count(), 2u);
    EXPECT_EQ(age_node.absent_count(), 1u);
    EXPECT_EQ(age_node.scalars().number_count(), 2u);
}

TEST(CollectorTest, NullValues) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"email", nullptr}},
        {{"name", "Bob"}, {"email", "bob@example.com"}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    auto& email_node = c.root().field_children().at("email");
    EXPECT_EQ(email_node.visit_count(), 2u);
    EXPECT_EQ(email_node.null_count(), 1u);
    EXPECT_EQ(email_node.scalars().string_count(), 1u);
}

TEST(CollectorTest, ScalarRecords) {
    // Records that aren't objects — they're scalars at root
    Collector c;
    std::vector<json> records = {json(42), json("hello"), json(true)};
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(c.root().visit_count(), 3u);
    EXPECT_EQ(c.root().scalars().number_count(), 1u);
    EXPECT_EQ(c.root().scalars().string_count(), 1u);
    EXPECT_EQ(c.root().scalars().boolean_count(), 1u);
    EXPECT_TRUE(c.root().objects().empty());
}

TEST(CollectorTest, MixedTypesAtSameLocation) {
    // A field that has different types across records
    Collector c;
    std::vector<json> records = {
        {{"value", "text"}},
        {{"value", 42}},
        {{"value", true}}
    };
    int rc = c.collect(records);
    EXPECT_EQ(rc, 0);

    auto& val_node = c.root().field_children().at("value");
    EXPECT_EQ(val_node.scalars().string_count(), 1u);
    EXPECT_EQ(val_node.scalars().number_count(), 1u);
    EXPECT_EQ(val_node.scalars().boolean_count(), 1u);
}
