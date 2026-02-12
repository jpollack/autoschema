// tests/analysis/variant_detector_test.cpp
#include <gtest/gtest.h>
#include "analysis/variant_detector.h"
#include "analysis/collector.h"
#include <nlohmann/json.hpp>

using autoschema::VariantDetector;
using autoschema::TypeCluster;
using autoschema::ObjectObservation;
using autoschema::NodeVariants;
using autoschema::Collector;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// --- detect_variants (single node) tests ---

TEST(VariantDetectorTest, EmptyObjects) {
    VariantDetector vd;
    auto clusters = vd.detect_variants({});
    EXPECT_TRUE(clusters.empty());
}

TEST(VariantDetectorTest, SingleObject) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 1u);
    EXPECT_FALSE(clusters[0].discriminator.has_value());
}

TEST(VariantDetectorTest, UniformObjects) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}}),
        make_obs({"name", "age"}, {{"name", "Charlie"}, {"age", 35}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 3u);
}

TEST(VariantDetectorTest, DiscriminatorBasedSplit) {
    VariantDetector vd;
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
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);

    // Both clusters should have discriminators
    for (const auto& c : clusters) {
        ASSERT_TRUE(c.discriminator.has_value());
        EXPECT_EQ(c.discriminator->field, "type");
    }

    // Sort by discriminator value for determinism
    std::sort(clusters.begin(), clusters.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.discriminator->value < b.discriminator->value;
              });
    EXPECT_EQ(clusters[0].discriminator->value, "org");
    EXPECT_EQ(clusters[0].objects.size(), 2u);
    EXPECT_EQ(clusters[1].discriminator->value, "user");
    EXPECT_EQ(clusters[1].objects.size(), 2u);
}

TEST(VariantDetectorTest, JaccardFallback) {
    // No discriminator field, but distinct field sets → Jaccard clustering
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "email", "age"}, {{"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}}),
        make_obs({"name", "email", "age"}, {{"name", "Bob"}, {"email", "b@b.com"}, {"age", 25}}),
        make_obs({"company", "tax_id", "revenue"}, {{"company", "Acme"}, {"tax_id", "12-34"}, {"revenue", 1000000}}),
        make_obs({"company", "tax_id", "revenue"}, {{"company", "Widgets"}, {"tax_id", "98-76"}, {"revenue", 500000}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);
    for (const auto& c : clusters) {
        EXPECT_EQ(c.objects.size(), 2u);
    }
}

TEST(VariantDetectorTest, DesignDocExample) {
    VariantDetector vd;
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
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);

    std::sort(clusters.begin(), clusters.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.discriminator->value < b.discriminator->value;
              });

    // Org cluster
    EXPECT_EQ(clusters[0].discriminator->value, "org");
    EXPECT_EQ(clusters[0].objects.size(), 2u);
    EXPECT_TRUE(clusters[0].field_union.count("tax_id"));
    EXPECT_TRUE(clusters[0].field_union.count("employee_count"));

    // User cluster
    EXPECT_EQ(clusters[1].discriminator->value, "user");
    EXPECT_EQ(clusters[1].objects.size(), 2u);
    EXPECT_TRUE(clusters[1].field_union.count("email"));
    EXPECT_TRUE(clusters[1].field_union.count("age"));
}

// --- detect_all (recursive) tests ---

TEST(VariantDetectorDetectAllTest, FlatUniformRecords) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}, {"age", 25}}
    };
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());

    // Only root has objects
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].context.str(), "root");
    EXPECT_EQ(results[0].clusters.size(), 1u);
    EXPECT_EQ(results[0].clusters[0].objects.size(), 2u);
}

TEST(VariantDetectorDetectAllTest, NestedArrayOfObjects) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"orders", json::array({{{"id", 1}}, {{"id", 2}}})}},
        {{"name", "Bob"}, {"orders", json::array({{{"id", 3}}})}}
    };
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());

    // Two nodes with objects: root and root.orders[]
    ASSERT_EQ(results.size(), 2u);

    // Sort by context path for determinism
    std::sort(results.begin(), results.end(),
              [](const NodeVariants& a, const NodeVariants& b) {
                  return a.context.str() < b.context.str();
              });

    EXPECT_EQ(results[0].context.str(), "root");
    EXPECT_EQ(results[0].clusters.size(), 1u);
    EXPECT_EQ(results[0].clusters[0].objects.size(), 2u);

    EXPECT_EQ(results[1].context.str(), "root.orders[]");
    EXPECT_EQ(results[1].clusters.size(), 1u);
    EXPECT_EQ(results[1].clusters[0].objects.size(), 3u);
}

TEST(VariantDetectorDetectAllTest, MixedTypesInNestedArray) {
    Collector c;
    std::vector<json> records = {
        {{"items", json::array({
            {{"type", "book"}, {"title", "Foo"}, {"isbn", "123"}},
            {{"type", "dvd"}, {"title", "Bar"}, {"duration", 120}}
        })}}
    };
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());

    // root and root.items[] both have objects
    ASSERT_EQ(results.size(), 2u);
    std::sort(results.begin(), results.end(),
              [](const NodeVariants& a, const NodeVariants& b) {
                  return a.context.str() < b.context.str();
              });

    // root.items[] should split into 2 clusters
    auto& items_variants = results[1];
    EXPECT_EQ(items_variants.context.str(), "root.items[]");
    EXPECT_EQ(items_variants.clusters.size(), 2u);
}

TEST(VariantDetectorDetectAllTest, ScalarOnlyNodesSkipped) {
    // Nodes with only scalar values should not produce variant results
    Collector c;
    std::vector<json> records = {json(42), json("hello")};
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());
    EXPECT_TRUE(results.empty());  // root has no objects
}

TEST(VariantDetectorTest, AllIdenticalObjects) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects;
    for (int i = 0; i < 10; ++i) {
        objects.push_back(make_obs({"name", "age"}, {{"name", "Same"}, {"age", 30}}));
    }
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 10u);
}

TEST(VariantDetectorTest, EmptyObjectsInCollection) {
    // Objects with zero fields
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({}, {}),
        make_obs({}, {})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 2u);
}

TEST(VariantDetectorTest, ManySmallClusters) {
    // Three distinct types with no common fields
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"a1", "a2", "a3"}, {{"a1", "x"}, {"a2", "y"}, {"a3", "z"}}),
        make_obs({"b1", "b2", "b3"}, {{"b1", "x"}, {"b2", "y"}, {"b3", "z"}}),
        make_obs({"c1", "c2", "c3"}, {{"c1", "x"}, {"c2", "y"}, {"c3", "z"}})
    };
    auto clusters = vd.detect_variants(objects);
    EXPECT_EQ(clusters.size(), 3u);
}

TEST(VariantDetectorTest, DiscriminatorClustersHaveHighConfidence) {
    // Clean discriminator-based split → confidence 1.0
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Bob"}}),
        make_obs({"type", "name", "tax_id"}, {{"type", "org"}, {"name", "Acme"}, {"tax_id", "123"}}),
        make_obs({"type", "name", "tax_id"}, {{"type", "org"}, {"name", "Widgets"}, {"tax_id", "456"}}),
    };

    VariantDetector vd(0.8);
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);
    for (const auto& c : clusters) {
        EXPECT_DOUBLE_EQ(c.confidence, 1.0)
            << "Discriminator-based clusters should have confidence 1.0";
    }
}

TEST(VariantDetectorTest, JaccardClustersHaveLowerConfidence) {
    // Objects with completely disjoint fields — Jaccard clustering, not discriminator
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c"}, {{"a", 1}, {"b", 2}, {"c", 3}}),
        make_obs({"a", "b", "c"}, {{"a", 4}, {"b", 5}, {"c", 6}}),
        make_obs({"x", "y", "z"}, {{"x", 7}, {"y", 8}, {"z", 9}}),
        make_obs({"x", "y", "z"}, {{"x", 10}, {"y", 11}, {"z", 12}}),
    };

    VariantDetector vd(0.8);
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);
    // Jaccard clustering without discriminator → confidence <= 1.0
    for (const auto& c : clusters) {
        EXPECT_GT(c.confidence, 0.0);
        EXPECT_LE(c.confidence, 1.0);
    }
}

TEST(VariantDetectorTest, DetectAllRespectsMaxDepth) {
    // Build a collection tree with depth > 5: root -> a -> b -> c -> d -> e -> f (objects at each)
    nlohmann::json obj = {{"a", {{"b", {{"c", {{"d", {{"e", {{"f", {{"val", 1}}}}}}}}}}}}}};

    autoschema::Collector collector;
    collector.collect({obj});

    autoschema::VariantDetector vd(0.8, 3);  // max_depth = 3
    auto results = vd.detect_all(collector.root());

    // With max_depth=3, should not discover types deeper than 3 levels
    for (const auto& nv : results) {
        std::string ctx = nv.context.str();
        // Count the dots to approximate depth
        size_t dot_count = 0;
        for (char c : ctx) if (c == '.') ++dot_count;
        EXPECT_LE(dot_count, 3u) << "Should not recurse deeper than max_depth=3, got: " << ctx;
    }
}

TEST(VariantDetectorTest, CustomThreshold) {
    // With a very low threshold, objects that would normally be separate get merged
    VariantDetector vd(0.3);
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}, {{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}, {"e", "5"}}),
        make_obs({"a", "b", "c", "d", "f"}, {{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}, {"f", "5"}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);  // 4/6 = 0.67 > 0.3 threshold
}

TEST(VariantDetectorTest, ValueRefinedSubClustersHaveHighConfidence) {
    // Three groups: two similar groups (A, A') that Jaccard-cluster together,
    // plus a dissimilar group B. "status" has <95% global presence (absent from B),
    // so discriminator detection skips it. Value refinement splits A+A' by "status"
    // because the "active" and "terminated" partitions have field-set distinctness >= 0.15.
    //
    // After the fix: value-refined sub-clusters get confidence 1.0.
    // Before the fix: confidence is computed as min_jaccard_distance/threshold_distance,
    // giving ~0.83 instead of 1.0.
    std::vector<ObjectObservation> objects = {
        // Group A: status=active, fields {status, name, amount, date, category}
        make_obs({"status", "name", "amount", "date", "category"},
                 {{"status", "active"}, {"name", "Alice"}, {"amount", 100}, {"date", "2024-01"}, {"category", "a"}}),
        make_obs({"status", "name", "amount", "date", "category"},
                 {{"status", "active"}, {"name", "Bob"}, {"amount", 200}, {"date", "2024-02"}, {"category", "b"}}),
        make_obs({"status", "name", "amount", "date", "category"},
                 {{"status", "active"}, {"name", "Charlie"}, {"amount", 300}, {"date", "2024-03"}, {"category", "c"}}),
        make_obs({"status", "name", "amount", "date", "category"},
                 {{"status", "active"}, {"name", "Dave"}, {"amount", 400}, {"date", "2024-04"}, {"category", "d"}}),
        // Group A': status=terminated, fields {status, name, amount, date, category, reason}
        make_obs({"status", "name", "amount", "date", "category", "reason"},
                 {{"status", "terminated"}, {"name", "Eve"}, {"amount", 500}, {"date", "2024-05"}, {"category", "e"}, {"reason", "quit"}}),
        make_obs({"status", "name", "amount", "date", "category", "reason"},
                 {{"status", "terminated"}, {"name", "Frank"}, {"amount", 600}, {"date", "2024-06"}, {"category", "f"}, {"reason", "fired"}}),
        make_obs({"status", "name", "amount", "date", "category", "reason"},
                 {{"status", "terminated"}, {"name", "Grace"}, {"amount", 700}, {"date", "2024-07"}, {"category", "g"}, {"reason", "left"}}),
        make_obs({"status", "name", "amount", "date", "category", "reason"},
                 {{"status", "terminated"}, {"name", "Heidi"}, {"amount", 800}, {"date", "2024-08"}, {"category", "h"}, {"reason", "done"}}),
        // Group B: completely different fields, no "status"
        make_obs({"x", "y", "z"},
                 {{"x", "p1"}, {"y", "q1"}, {"z", "r1"}}),
        make_obs({"x", "y", "z"},
                 {{"x", "p2"}, {"y", "q2"}, {"z", "r2"}}),
        make_obs({"x", "y", "z"},
                 {{"x", "p3"}, {"y", "q3"}, {"z", "r3"}}),
        make_obs({"x", "y", "z"},
                 {{"x", "p4"}, {"y", "q4"}, {"z", "r4"}}),
    };

    VariantDetector vd(0.8);
    auto clusters = vd.detect_variants(objects);
    // Expect 3 clusters: 2 from value refinement (active, terminated) + 1 (group B)
    ASSERT_EQ(clusters.size(), 3u);

    // Find the value-refined clusters (they have "status" in field_union)
    for (const auto& c : clusters) {
        if (c.field_union.count("status")) {
            EXPECT_DOUBLE_EQ(c.confidence, 1.0)
                << "Value-refined sub-clusters should have confidence 1.0, not low Jaccard distance";
        }
    }
}
