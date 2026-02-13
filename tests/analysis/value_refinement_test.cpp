// tests/analysis/value_refinement_test.cpp
#include <gtest/gtest.h>
#include "analysis/value_refinement.h"
#include <nlohmann/json.hpp>

using autoschema::refine_by_values;
using autoschema::IndexCluster;
using autoschema::ObjectObservation;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

static IndexCluster make_index_cluster(const std::vector<ObjectObservation>& objects,
                                        std::vector<size_t> indices) {
    IndexCluster ic;
    ic.object_indices = std::move(indices);
    ic.compute_field_union(objects);
    return ic;
}

TEST(ValueRefinementTest, NoRefinementNeeded) {
    // All objects have the same field set — no split possible
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}})
    };
    auto ic = make_index_cluster(objects, {0, 1});
    auto result = refine_by_values(ic, objects);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].object_indices.size(), 2u);
}

TEST(ValueRefinementTest, EmptyCluster) {
    std::vector<ObjectObservation> objects;
    IndexCluster ic;
    auto result = refine_by_values(ic, objects);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_TRUE(result[0].object_indices.empty());
}

TEST(ValueRefinementTest, SingleObject) {
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "status"}, {{"name", "Alice"}, {"status", "active"}})
    };
    auto ic = make_index_cluster(objects, {0});
    auto result = refine_by_values(ic, objects);
    ASSERT_EQ(result.size(), 1u);
}

TEST(ValueRefinementTest, SplitByStatus) {
    // Objects in one cluster but with a "status" field that correlates with different field sets
    std::vector<ObjectObservation> objects = {
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Alice"}, {"start_date", "2024-01-01"}}),
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Bob"}, {"start_date", "2024-02-01"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Charlie"}, {"end_date", "2024-03-01"}, {"reason", "resigned"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Diana"}, {"end_date", "2024-04-01"}, {"reason", "fired"}})
    };
    auto ic = make_index_cluster(objects, {0, 1, 2, 3});
    auto result = refine_by_values(ic, objects);
    ASSERT_EQ(result.size(), 2u);
    // Each sub-cluster should have 2 objects
    std::sort(result.begin(), result.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size() ||
                         (a.object_indices.size() == b.object_indices.size() && a.field_union < b.field_union);
              });
    EXPECT_EQ(result[0].object_indices.size(), 2u);
    EXPECT_EQ(result[1].object_indices.size(), 2u);
}

TEST(ValueRefinementTest, HighCardinalityFieldIgnored) {
    // A field with high cardinality (e.g., "name" — all unique values) should not trigger refinement
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}}),
        make_obs({"name", "age"}, {{"name", "Charlie"}, {"age", 35}})
    };
    auto ic = make_index_cluster(objects, {0, 1, 2});
    auto result = refine_by_values(ic, objects);
    ASSERT_EQ(result.size(), 1u);
}
