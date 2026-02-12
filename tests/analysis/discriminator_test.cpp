// tests/analysis/discriminator_test.cpp
#include <gtest/gtest.h>
#include "analysis/discriminator.h"
#include <nlohmann/json.hpp>

using autoschema::find_discriminator;
using autoschema::partition_by_field;
using autoschema::measure_partition_distinctness;
using autoschema::ObjectObservation;
using json = nlohmann::json;

// Helper to create an ObjectObservation with field names and values
static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// --- partition_by_field tests ---

TEST(PartitionByFieldTest, SimplePartition) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"type", "name"}, {{"type", "org"}, {"name", "Acme"}}),
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Bob"}})
    };
    auto parts = partition_by_field(objects, "type");
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts["user"].size(), 2u);
    EXPECT_EQ(parts["org"].size(), 1u);
}

TEST(PartitionByFieldTest, MissingField) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"name"}, {{"name", "Bob"}})  // no "type" field
    };
    auto parts = partition_by_field(objects, "type");
    EXPECT_EQ(parts["user"].size(), 1u);
    EXPECT_EQ(parts[""].size(), 1u);  // missing field goes to "" group
}

TEST(PartitionByFieldTest, NonStringValue) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", json(42)}, {"name", "Alice"}})
    };
    auto parts = partition_by_field(objects, "type");
    EXPECT_EQ(parts[""].size(), 1u);  // non-string value goes to "" group
}

// --- measure_partition_distinctness tests ---

TEST(MeasureDistinctnessTest, PerfectlyDistinct) {
    // Two partitions with completely different field sets
    std::vector<ObjectObservation> users = {
        make_obs({"type", "name", "email", "age"}, {})
    };
    std::vector<ObjectObservation> orgs = {
        make_obs({"type", "name", "tax_id", "employee_count"}, {})
    };
    std::map<std::string, std::vector<ObjectObservation>> parts = {
        {"user", users}, {"org", orgs}
    };
    double d = measure_partition_distinctness(parts);
    EXPECT_GT(d, 0.3);  // Should be notably distinct
}

TEST(MeasureDistinctnessTest, IdenticalFieldSets) {
    // Two partitions with identical field sets — not distinct at all
    std::vector<ObjectObservation> group1 = {
        make_obs({"name", "age", "email"}, {})
    };
    std::vector<ObjectObservation> group2 = {
        make_obs({"name", "age", "email"}, {})
    };
    std::map<std::string, std::vector<ObjectObservation>> parts = {
        {"a", group1}, {"b", group2}
    };
    double d = measure_partition_distinctness(parts);
    EXPECT_DOUBLE_EQ(d, 0.0);
}

TEST(MeasureDistinctnessTest, SinglePartition) {
    std::vector<ObjectObservation> group = {
        make_obs({"name", "age"}, {})
    };
    std::map<std::string, std::vector<ObjectObservation>> parts = {
        {"a", group}
    };
    double d = measure_partition_distinctness(parts);
    EXPECT_DOUBLE_EQ(d, 0.0);  // single partition = no distinctness
}

// --- find_discriminator tests ---

TEST(FindDiscriminatorTest, ClearDiscriminator) {
    // "type" field cleanly partitions into user (email, age) and org (tax_id, employee_count)
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u1"}, {"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}}),
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u2"}, {"name", "Bob"}, {"email", "b@b.com"}, {"age", 25}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o1"}, {"name", "Acme"}, {"tax_id", "12-34"}, {"employee_count", 500}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o2"}, {"name", "Widgets"}, {"tax_id", "98-76"}, {"employee_count", 50}})
    };
    auto result = find_discriminator(objects);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "type");
}

TEST(FindDiscriminatorTest, NoDiscriminator) {
    // All objects have the same fields — no discriminator possible
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}}),
        make_obs({"name", "age"}, {{"name", "Charlie"}, {"age", 35}})
    };
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, FieldNotPresentEnough) {
    // "type" field present in only 3 of 21 objects (14%) — below 95% threshold
    // Many objects with identical fields so no string field has low-enough cardinality
    // relative to partition distinctness to become a discriminator
    std::vector<ObjectObservation> objects;
    // 18 objects without "type"
    for (int i = 0; i < 18; ++i) {
        objects.push_back(make_obs(
            {"name", "age"},
            {{"name", "Name" + std::to_string(i)}, {"age", i}}));
    }
    // 3 objects with "type"
    for (int i = 0; i < 3; ++i) {
        objects.push_back(make_obs(
            {"type", "name", "age"},
            {{"type", "user"}, {"name", "TypedName" + std::to_string(i)}, {"age", 100 + i}}));
    }
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, TooManyUniqueValues) {
    // Field has > 50 unique values — not a discriminator
    std::vector<ObjectObservation> objects;
    for (int i = 0; i < 60; ++i) {
        objects.push_back(make_obs(
            {"id", "name"},
            {{"id", "id-" + std::to_string(i)}, {"name", "Name" + std::to_string(i)}}));
    }
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, SingleUniqueValue) {
    // Field with only 1 unique value — not a discriminator (need >= 2)
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Bob"}})
    };
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, NonStringField) {
    // "type" field has non-string values — not a discriminator candidate
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", json(1)}, {"name", "Alice"}}),
        make_obs({"type", "name"}, {{"type", json(2)}, {"name", "Bob"}})
    };
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, DesignDocExample) {
    // The design doc user/org example
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u-001"}, {"name", "Alice"},
                  {"email", "alice@example.com"}, {"age", 30}}),
        make_obs({"type", "id", "name", "email", "age", "phone"},
                 {{"type", "user"}, {"id", "u-002"}, {"name", "Bob"},
                  {"email", "bob@example.com"}, {"age", 25}, {"phone", "+1-555-0102"}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o-001"}, {"name", "Acme Corp"},
                  {"tax_id", "12-3456789"}, {"employee_count", 500}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o-002"}, {"name", "Widgets Inc"},
                  {"tax_id", "98-7654321"}, {"employee_count", 50}})
    };
    auto result = find_discriminator(objects);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "type");
}
