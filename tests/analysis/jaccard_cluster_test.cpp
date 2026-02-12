// tests/analysis/jaccard_cluster_test.cpp
#include <gtest/gtest.h>
#include "analysis/jaccard_cluster.h"
#include <nlohmann/json.hpp>

using autoschema::jaccard_similarity;
using autoschema::jaccard_cluster;
using autoschema::ObjectObservation;
using autoschema::TypeCluster;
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
