// tests/analysis/jaccard_cluster_test.cpp
#include <gtest/gtest.h>
#include "analysis/jaccard_cluster.h"
#include <nlohmann/json.hpp>

using autoschema::jaccard_similarity;
using autoschema::jaccard_cluster;
using autoschema::ObjectObservation;
using autoschema::IndexCluster;
using json = nlohmann::json;

// --- Jaccard similarity tests ---

TEST(JaccardSimilarityTest, IdenticalSets) {
    std::set<std::string> a = {"name", "age", "email"};
    std::set<std::string> b = {"name", "age", "email"};
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 1.0);
}

TEST(JaccardSimilarityTest, DisjointSets) {
    std::set<std::string> a = {"name", "age"};
    std::set<std::string> b = {"tax_id", "revenue"};
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.0);
}

TEST(JaccardSimilarityTest, OverlappingSets) {
    std::set<std::string> a = {"name", "age", "email"};
    std::set<std::string> b = {"name", "age", "phone"};
    // intersection = {name, age} = 2, union = {name, age, email, phone} = 4
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.5);
}

TEST(JaccardSimilarityTest, BothEmpty) {
    std::set<std::string> a;
    std::set<std::string> b;
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 1.0);
}

TEST(JaccardSimilarityTest, OneEmpty) {
    std::set<std::string> a = {"name"};
    std::set<std::string> b;
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.0);
}

TEST(JaccardSimilarityTest, SubsetRelation) {
    std::set<std::string> a = {"name", "age"};
    std::set<std::string> b = {"name", "age", "email", "phone"};
    // intersection = 2, union = 4
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.5);
}

// Helper to create an ObjectObservation with given field names
static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values = {}) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// --- Clustering tests ---

TEST(JaccardClusterTest, EmptyInput) {
    auto clusters = jaccard_cluster({});
    EXPECT_TRUE(clusters.empty());
}

TEST(JaccardClusterTest, SingleObject) {
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"})
    };
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].object_indices.size(), 1u);
    EXPECT_EQ(clusters[0].field_union, (std::set<std::string>{"name", "age"}));
}

TEST(JaccardClusterTest, IdenticalFieldSets) {
    // All objects have the same fields — one cluster
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age", "email"}),
        make_obs({"name", "age", "email"}),
        make_obs({"name", "age", "email"})
    };
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].object_indices.size(), 3u);
}

TEST(JaccardClusterTest, TwoDistinctTypes) {
    // User-like and org-like objects with very different field sets
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "email", "age"}),
        make_obs({"name", "email", "age"}),
        make_obs({"name", "tax_id", "employee_count"}),
        make_obs({"name", "tax_id", "employee_count"})
    };
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 2u);
    // Each cluster should have 2 objects
    // Sort by field_union for deterministic assertions
    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.field_union < b.field_union;
              });
    EXPECT_EQ(clusters[0].object_indices.size(), 2u);
    EXPECT_EQ(clusters[1].object_indices.size(), 2u);
}

TEST(JaccardClusterTest, HighOverlapMerges) {
    // Objects with very similar field sets (above 0.8 threshold) should merge
    // {a, b, c, d, e} vs {a, b, c, d, e, f} => Jaccard = 5/6 = 0.83 — above 0.8, merge
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "e", "f"})
    };
    auto clusters = jaccard_cluster(objects, 0.8);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].object_indices.size(), 2u);
}

TEST(JaccardClusterTest, LowOverlapSplits) {
    // Jaccard = 4/6 = 0.67 — below 0.8, separate clusters
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "f"})
    };
    auto clusters = jaccard_cluster(objects, 0.8);
    ASSERT_EQ(clusters.size(), 2u);
}

TEST(JaccardClusterTest, ThreeDistinctTypes) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name", "email"}),         // user
        make_obs({"type", "name", "email"}),         // user
        make_obs({"type", "name", "tax_id"}),        // org
        make_obs({"type", "name", "tax_id"}),        // org
        make_obs({"type", "timestamp", "level", "msg"})  // log
    };
    auto clusters = jaccard_cluster(objects);
    EXPECT_EQ(clusters.size(), 3u);
}

TEST(JaccardClusterTest, HashGroupOptimization) {
    // Many objects with identical field sets — should still produce correct clusters quickly
    std::vector<ObjectObservation> objects;
    for (int i = 0; i < 100; ++i) {
        objects.push_back(make_obs({"name", "age", "email"}));
    }
    for (int i = 0; i < 100; ++i) {
        objects.push_back(make_obs({"name", "tax_id", "revenue"}));
    }
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 2u);
    // Sort to get deterministic order
    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size() ||
                         (a.object_indices.size() == b.object_indices.size() && a.field_union < b.field_union);
              });
    EXPECT_EQ(clusters[0].object_indices.size(), 100u);
    EXPECT_EQ(clusters[1].object_indices.size(), 100u);
}

TEST(JaccardClusterTest, CustomThreshold) {
    // With a low threshold (0.5), these should merge
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "f"})
    };
    auto clusters = jaccard_cluster(objects, 0.5);
    ASSERT_EQ(clusters.size(), 1u);
}

TEST(JaccardClusterTest, MultiStepMergeChain) {
    // 4 groups that merge in a chain with threshold=0.6:
    // A: {a,b,c,d,e}       B: {a,b,c,d,f}       Jaccard(A,B)=4/6=0.67
    // C: {a,b,c,d,e,f,g}   D: {x,y,z}
    // Merge order: A+B (0.67), then AB+C (union {a,b,c,d,e,f} vs C: 6/7=0.857), D stays separate.
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),           // group A
        make_obs({"a", "b", "c", "d", "f"}),           // group B
        make_obs({"a", "b", "c", "d", "e", "f", "g"}), // group C
        make_obs({"x", "y", "z"}),                      // group D
    };
    auto clusters = jaccard_cluster(objects, 0.6);

    // Sort by size descending for deterministic assertions
    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size();
              });

    ASSERT_EQ(clusters.size(), 2u);
    EXPECT_EQ(clusters[0].object_indices.size(), 3u); // A+B+C merged
    EXPECT_EQ(clusters[1].object_indices.size(), 1u); // D alone
    // Merged cluster's field union should be the union of A, B, C
    std::set<std::string> expected_union = {"a", "b", "c", "d", "e", "f", "g"};
    EXPECT_EQ(clusters[0].field_union, expected_union);
}

TEST(JaccardClusterTest, AllBelowThresholdEarlyTermination) {
    // 4 completely disjoint field sets — no pair exceeds any threshold
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b"}),
        make_obs({"c", "d"}),
        make_obs({"e", "f"}),
        make_obs({"g", "h"}),
    };
    auto clusters = jaccard_cluster(objects, 0.8);
    EXPECT_EQ(clusters.size(), 4u);
}
