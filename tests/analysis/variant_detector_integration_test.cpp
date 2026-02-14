// tests/analysis/variant_detector_integration_test.cpp
#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>
#include <algorithm>

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

static autoschema::StringInternTable g_intern;

using autoschema::Collector;
using autoschema::VariantDetector;
using autoschema::ParseResult;
using autoschema::NodeVariants;
using json = nlohmann::json;

TEST(VariantDetectorIntegrationTest, DesignDocExample) {
    // Parse the design doc example NDJSON
    std::ifstream file(kTestDataDir + "/design_doc_example.ndjson");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 4u);

    // Pass 1: Collect
    Collector collector(g_intern);
    rc = collector.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Pass 2: Detect variants
    VariantDetector detector(g_intern);
    auto results = detector.detect_all(collector.root());

    // Should have variant results for root (the only node with objects)
    ASSERT_FALSE(results.empty());

    // Find root's results
    auto root_it = std::find_if(results.begin(), results.end(),
        [](const NodeVariants& nv) { return nv.context.str() == "root"; });
    ASSERT_NE(root_it, results.end());

    // Root should have exactly 2 clusters: user and org
    ASSERT_EQ(root_it->clusters.size(), 2u);

    auto clusters = root_it->clusters;
    std::sort(clusters.begin(), clusters.end(),
              [](const auto& a, const auto& b) {
                  return a.discriminator->value < b.discriminator->value;
              });

    // Org cluster
    EXPECT_EQ(clusters[0].discriminator->field, "type");
    EXPECT_EQ(clusters[0].discriminator->value, "org");
    EXPECT_EQ(clusters[0].object_indices.size(), 2u);
    EXPECT_TRUE(autoschema::test::has_field(clusters[0].field_union, "tax_id", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[0].field_union, "employee_count", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[0].field_union, "type", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[0].field_union, "id", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[0].field_union, "name", g_intern));

    // User cluster
    EXPECT_EQ(clusters[1].discriminator->field, "type");
    EXPECT_EQ(clusters[1].discriminator->value, "user");
    EXPECT_EQ(clusters[1].object_indices.size(), 2u);
    EXPECT_TRUE(autoschema::test::has_field(clusters[1].field_union, "email", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[1].field_union, "age", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[1].field_union, "type", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[1].field_union, "id", g_intern));
    EXPECT_TRUE(autoschema::test::has_field(clusters[1].field_union, "name", g_intern));
    // phone is optional — present in one user
    EXPECT_TRUE(autoschema::test::has_field(clusters[1].field_union, "phone", g_intern));
}

TEST(VariantDetectorIntegrationTest, NestedOrdersExample) {
    std::ifstream file(kTestDataDir + "/nested_orders.json");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;

    // Pass 1
    Collector collector(g_intern);
    rc = collector.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Pass 2
    VariantDetector detector(g_intern);
    auto results = detector.detect_all(collector.root());

    // Should have variants at: root, root.orders[], root.orders[].items[], root.orders[].shipping
    EXPECT_GE(results.size(), 3u);

    // Sort for deterministic lookup
    std::sort(results.begin(), results.end(),
              [](const NodeVariants& a, const NodeVariants& b) {
                  return a.context.str() < b.context.str();
              });

    // All nodes should have exactly 1 cluster (no mixed types in this data)
    for (const auto& nv : results) {
        EXPECT_EQ(nv.clusters.size(), 1u) << "at context: " << nv.context.str();
    }
}

TEST(VariantDetectorIntegrationTest, LargeUniformData) {
    // Performance test: 1000 identical objects should cluster into 1 type quickly
    std::vector<json> records;
    records.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        records.push_back({{"id", i}, {"name", "Name" + std::to_string(i)}, {"active", true}});
    }

    Collector collector(g_intern);
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    VariantDetector detector(g_intern);
    auto results = detector.detect_all(collector.root());
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].clusters.size(), 1u);
    EXPECT_EQ(results[0].clusters[0].object_indices.size(), 1000u);
}

TEST(VariantDetectorIntegrationTest, LargeMixedData) {
    // Performance test: 500 objects of type A + 500 of type B with discriminator
    std::vector<json> records;
    records.reserve(1000);
    for (int i = 0; i < 500; ++i) {
        records.push_back({{"type", "user"}, {"name", "User" + std::to_string(i)},
                            {"email", "u" + std::to_string(i) + "@test.com"}});
    }
    for (int i = 0; i < 500; ++i) {
        records.push_back({{"type", "org"}, {"name", "Org" + std::to_string(i)},
                            {"tax_id", "TID" + std::to_string(i)}});
    }

    Collector collector(g_intern);
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    VariantDetector detector(g_intern);
    auto results = detector.detect_all(collector.root());
    ASSERT_EQ(results.size(), 1u);  // Only root has objects
    EXPECT_EQ(results[0].clusters.size(), 2u);

    std::sort(results[0].clusters.begin(), results[0].clusters.end(),
              [](const auto& a, const auto& b) {
                  return a.discriminator->value < b.discriminator->value;
              });
    EXPECT_EQ(results[0].clusters[0].discriminator->value, "org");
    EXPECT_EQ(results[0].clusters[0].object_indices.size(), 500u);
    EXPECT_EQ(results[0].clusters[1].discriminator->value, "user");
    EXPECT_EQ(results[0].clusters[1].object_indices.size(), 500u);
}

TEST(VariantDetectorIntegrationTest, MixedTypesNested) {
    std::ifstream file(kTestDataDir + "/mixed_types_nested.json");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 2u);

    Collector collector(g_intern);
    rc = collector.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    VariantDetector detector(g_intern);
    auto results = detector.detect_all(collector.root());

    // Find root.events[] results
    auto events_it = std::find_if(results.begin(), results.end(),
        [](const NodeVariants& nv) { return nv.context.str() == "root.events[]"; });
    ASSERT_NE(events_it, results.end());

    // Events should split into 3 clusters: click, view, purchase
    // "type" field is a discriminator
    ASSERT_EQ(events_it->clusters.size(), 3u);

    // All clusters should have discriminator on "type"
    for (const auto& cluster : events_it->clusters) {
        ASSERT_TRUE(cluster.discriminator.has_value());
        EXPECT_EQ(cluster.discriminator->field, "type");
    }

    // Verify discriminator values
    auto clusters = events_it->clusters;
    std::sort(clusters.begin(), clusters.end(),
              [](const auto& a, const auto& b) {
                  return a.discriminator->value < b.discriminator->value;
              });
    EXPECT_EQ(clusters[0].discriminator->value, "click");
    EXPECT_EQ(clusters[0].object_indices.size(), 3u);
    EXPECT_EQ(clusters[1].discriminator->value, "purchase");
    EXPECT_EQ(clusters[1].object_indices.size(), 1u);
    EXPECT_EQ(clusters[2].discriminator->value, "view");
    EXPECT_EQ(clusters[2].object_indices.size(), 3u);
}
