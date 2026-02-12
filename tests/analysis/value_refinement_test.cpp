// tests/analysis/value_refinement_test.cpp
#include <gtest/gtest.h>
#include "analysis/value_refinement.h"
#include <nlohmann/json.hpp>

using autoschema::refine_by_values;
using autoschema::TypeCluster;
using autoschema::ObjectObservation;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

TEST(ValueRefinementTest, NoRefinementNeeded) {
    // All objects have the same field set — no split possible
    TypeCluster tc;
    tc.objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].objects.size(), 2u);
}

TEST(ValueRefinementTest, EmptyCluster) {
    TypeCluster tc;
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_TRUE(result[0].objects.empty());
}

TEST(ValueRefinementTest, SingleObject) {
    TypeCluster tc;
    tc.objects = {
        make_obs({"name", "status"}, {{"name", "Alice"}, {"status", "active"}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
}

TEST(ValueRefinementTest, SplitByStatus) {
    // Objects in one cluster but with a "status" field that correlates with different field sets
    TypeCluster tc;
    tc.objects = {
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Alice"}, {"start_date", "2024-01-01"}}),
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Bob"}, {"start_date", "2024-02-01"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Charlie"}, {"end_date", "2024-03-01"}, {"reason", "resigned"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Diana"}, {"end_date", "2024-04-01"}, {"reason", "fired"}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 2u);
    // Each sub-cluster should have 2 objects
    std::sort(result.begin(), result.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.objects.size() > b.objects.size() ||
                         (a.objects.size() == b.objects.size() && a.field_union < b.field_union);
              });
    EXPECT_EQ(result[0].objects.size(), 2u);
    EXPECT_EQ(result[1].objects.size(), 2u);
}

TEST(ValueRefinementTest, HighCardinalityFieldIgnored) {
    // A field with high cardinality (e.g., "name" — all unique values) should not trigger refinement
    TypeCluster tc;
    tc.objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}}),
        make_obs({"name", "age"}, {{"name", "Charlie"}, {"age", 35}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
}
