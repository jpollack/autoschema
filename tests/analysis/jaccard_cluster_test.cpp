// tests/analysis/jaccard_cluster_test.cpp
#include <gtest/gtest.h>
#include "analysis/jaccard_cluster.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using autoschema::jaccard_similarity;
using autoschema::jaccard_cluster;
using autoschema::ObjectObservation;
using autoschema::IndexCluster;
using json = nlohmann::json;

// --- Jaccard similarity tests ---

TEST(JaccardSimilarityTest, IdenticalSets) {
    autoschema::StringInternTable intern;
    auto a = autoschema::test::intern_fields({"name", "age", "email"}, intern);
    auto b = autoschema::test::intern_fields({"name", "age", "email"}, intern);
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 1.0);
}

TEST(JaccardSimilarityTest, DisjointSets) {
    autoschema::StringInternTable intern;
    auto a = autoschema::test::intern_fields({"name", "age"}, intern);
    auto b = autoschema::test::intern_fields({"tax_id", "revenue"}, intern);
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.0);
}

TEST(JaccardSimilarityTest, OverlappingSets) {
    autoschema::StringInternTable intern;
    auto a = autoschema::test::intern_fields({"name", "age", "email"}, intern);
    auto b = autoschema::test::intern_fields({"name", "age", "phone"}, intern);
    // intersection = {name, age} = 2, union = {name, age, email, phone} = 4
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.5);
}

TEST(JaccardSimilarityTest, BothEmpty) {
    std::vector<uint32_t> a;
    std::vector<uint32_t> b;
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 1.0);
}

TEST(JaccardSimilarityTest, OneEmpty) {
    autoschema::StringInternTable intern;
    auto a = autoschema::test::intern_fields({"name"}, intern);
    std::vector<uint32_t> b;
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.0);
}

TEST(JaccardSimilarityTest, SubsetRelation) {
    autoschema::StringInternTable intern;
    auto a = autoschema::test::intern_fields({"name", "age"}, intern);
    auto b = autoschema::test::intern_fields({"name", "age", "email", "phone"}, intern);
    // intersection = 2, union = 4
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.5);
}

// Global intern table for clustering tests
static autoschema::StringInternTable g_intern;

static ObjectObservation make_obs(std::initializer_list<const char*> fields) {
    return autoschema::test::make_obs_fields(fields, g_intern);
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
    auto expected = autoschema::test::intern_fields({"name", "age"}, g_intern);
    std::sort(expected.begin(), expected.end());
    auto actual = clusters[0].field_union;
    std::sort(actual.begin(), actual.end());
    EXPECT_EQ(actual, expected);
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
    auto expected_union = autoschema::test::intern_fields({"a", "b", "c", "d", "e", "f", "g"}, g_intern);
    std::sort(expected_union.begin(), expected_union.end());
    auto actual = clusters[0].field_union;
    std::sort(actual.begin(), actual.end());
    EXPECT_EQ(actual, expected_union);
}

TEST(JaccardClusterTest, BitsetJaccardProducesSameResults) {
    // This test verifies that the bitset-based clustering produces
    // identical results to the merge-scan approach. We use a known
    // input where the expected cluster count and composition are fixed.
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "e", "f"}),
        make_obs({"x", "y", "z"}),
    };
    auto clusters = jaccard_cluster(objects, 0.8, g_intern.size());
    ASSERT_EQ(clusters.size(), 2u);

    // Sort by size descending
    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size();
              });
    EXPECT_EQ(clusters[0].object_indices.size(), 2u); // a+b merged (J=5/6=0.83)
    EXPECT_EQ(clusters[1].object_indices.size(), 1u); // {x,y,z} alone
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

TEST(JaccardClusterTest, BitsetPathMatchesMergeScanPath) {
    // Run the same clustering with num_fields=0 (merge-scan) and
    // num_fields=g_intern.size() (bitset), compare results.
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "email", "age"}),
        make_obs({"name", "email", "age"}),
        make_obs({"name", "tax_id", "employee_count"}),
        make_obs({"name", "tax_id", "employee_count"}),
        make_obs({"type", "timestamp", "level", "msg"}),
    };

    auto clusters_scan = jaccard_cluster(objects, 0.8, 0);
    auto clusters_bitset = jaccard_cluster(objects, 0.8, g_intern.size());

    ASSERT_EQ(clusters_scan.size(), clusters_bitset.size());

    // Sort both by first object index for stable comparison
    auto sort_fn = [](const IndexCluster& a, const IndexCluster& b) {
        return a.object_indices.front() < b.object_indices.front();
    };
    std::sort(clusters_scan.begin(), clusters_scan.end(), sort_fn);
    std::sort(clusters_bitset.begin(), clusters_bitset.end(), sort_fn);

    for (size_t c = 0; c < clusters_scan.size(); ++c) {
        auto a = clusters_scan[c].object_indices;
        auto b = clusters_bitset[c].object_indices;
        std::sort(a.begin(), a.end());
        std::sort(b.begin(), b.end());
        EXPECT_EQ(a, b) << "Cluster " << c << " object indices differ";

        auto fa = clusters_scan[c].field_union;
        auto fb = clusters_bitset[c].field_union;
        std::sort(fa.begin(), fa.end());
        std::sort(fb.begin(), fb.end());
        EXPECT_EQ(fa, fb) << "Cluster " << c << " field_union differs";
    }
}

TEST(JaccardClusterTest, BitsetPathMultiStepMerge) {
    // Same as MultiStepMergeChain but with bitset path
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "f"}),
        make_obs({"a", "b", "c", "d", "e", "f", "g"}),
        make_obs({"x", "y", "z"}),
    };
    auto clusters = jaccard_cluster(objects, 0.6, g_intern.size());

    std::sort(clusters.begin(), clusters.end(),
              [](const IndexCluster& a, const IndexCluster& b) {
                  return a.object_indices.size() > b.object_indices.size();
              });

    ASSERT_EQ(clusters.size(), 2u);
    EXPECT_EQ(clusters[0].object_indices.size(), 3u);
    EXPECT_EQ(clusters[1].object_indices.size(), 1u);
}

TEST(JaccardClusterTest, SizeFilterSkipsObviousMismatches) {
    // Two groups: {a,b} and {a,b,c,d,e,f,g,h,i,j} — Jaccard = 2/10 = 0.2
    // Size filter: min/max = 2/10 = 0.2 < 0.8 threshold, should skip entirely.
    // Verify both paths still produce 2 clusters.
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b"}),
        make_obs({"a", "b", "c", "d", "e", "f", "g", "h", "i", "j"}),
    };
    auto clusters = jaccard_cluster(objects, 0.8, g_intern.size());
    EXPECT_EQ(clusters.size(), 2u);
}
