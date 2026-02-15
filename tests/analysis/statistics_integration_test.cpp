// tests/analysis/statistics_integration_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/string_intern.h"
#include "parser/json_parser.h"
#include "parser/input_reader.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <string>

using namespace autoschema;
using json = nlohmann::json;

TEST(StatisticsIntegrationTest, DesignDocExample) {
    // Read the design doc example
    std::string content, error;
    ASSERT_EQ(read_file(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
                         content, error), 0) << error;

    ParseResult result;
    ASSERT_EQ(parse_json(content, result, error), 0) << error;
    ASSERT_EQ(result.records.size(), 4u);

    // Pass 1: Collect
    StringInternTable intern;
    Collector collector(intern);
    ASSERT_EQ(collector.collect(result.records), 0);

    // Pass 2: Variant detection
    VariantDetector vd(intern);
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refinement
    Refiner refiner(intern);
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    // Pass 4: Statistics
    TypeRegistry& reg = refiner.registry_mut();
    StatisticsComputer sc;
    ASSERT_EQ(sc.compute(reg, intern), 0);

    // Should have 2 types (user and org)
    ASSERT_EQ(reg.size(), 2u);

    // Find user and org types by discriminator
    size_t user_idx = SIZE_MAX;
    size_t org_idx = SIZE_MAX;
    for (size_t i = 0; i < reg.size(); ++i) {
        if (reg.at(i).discriminator.has_value()) {
            if (reg.at(i).discriminator->value == "user") user_idx = i;
            if (reg.at(i).discriminator->value == "org") org_idx = i;
        }
    }
    ASSERT_NE(user_idx, SIZE_MAX);
    ASSERT_NE(org_idx, SIZE_MAX);

    // User type checks
    const auto& user = reg.at(user_idx);
    EXPECT_EQ(user.count, 2u);

    // email field should have format "email"
    ASSERT_TRUE(user.field_descriptors.count(intern.find("email")));
    EXPECT_EQ(user.field_descriptors.at(intern.find("email")).format, "email");
    EXPECT_DOUBLE_EQ(user.field_descriptors.at(intern.find("email")).presence, 1.0);

    // age field should be integer with correct stats
    ASSERT_TRUE(user.field_descriptors.count(intern.find("age")));
    const auto& age_fd = user.field_descriptors.at(intern.find("age"));
    EXPECT_TRUE(age_fd.has_number_stats);
    EXPECT_TRUE(age_fd.is_integer);
    EXPECT_DOUBLE_EQ(age_fd.num_min, 25.0);
    EXPECT_DOUBLE_EQ(age_fd.num_max, 30.0);
    EXPECT_DOUBLE_EQ(age_fd.num_mean, 27.5);
    EXPECT_TRUE(age_fd.is_uniform_type);
    EXPECT_EQ(age_fd.uniform_type.primitive_name, "integer");

    // phone field: present in 1 of 2 users
    ASSERT_TRUE(user.field_descriptors.count(intern.find("phone")));
    EXPECT_DOUBLE_EQ(user.field_descriptors.at(intern.find("phone")).presence, 0.5);

    // type field: constant "user"
    ASSERT_TRUE(user.field_descriptors.count(intern.find("type")));
    EXPECT_EQ(user.field_descriptors.at(intern.find("type")).unique_values, 1u);

    // Org type checks
    const auto& org = reg.at(org_idx);
    EXPECT_EQ(org.count, 2u);

    // employee_count should be integer
    ASSERT_TRUE(org.field_descriptors.count(intern.find("employee_count")));
    const auto& ec_fd = org.field_descriptors.at(intern.find("employee_count"));
    EXPECT_TRUE(ec_fd.has_number_stats);
    EXPECT_TRUE(ec_fd.is_integer);
    EXPECT_DOUBLE_EQ(ec_fd.num_min, 50.0);
    EXPECT_DOUBLE_EQ(ec_fd.num_max, 500.0);
    EXPECT_DOUBLE_EQ(ec_fd.num_mean, 275.0);

    // tax_id should be a string
    ASSERT_TRUE(org.field_descriptors.count(intern.find("tax_id")));
    EXPECT_TRUE(org.field_descriptors.at(intern.find("tax_id")).has_string_stats);
    EXPECT_EQ(org.field_descriptors.at(intern.find("tax_id")).unique_values, 2u);
}

TEST(StatisticsIntegrationTest, NestedObjectWithArrays) {
    // Test nested structure with arrays
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}],"total":150.50})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}],"total":75.25})")
    };

    StringInternTable intern;
    Collector collector(intern);
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd(intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(intern);
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    TypeRegistry& reg = refiner.registry_mut();
    StatisticsComputer sc;
    ASSERT_EQ(sc.compute(reg, intern), 0);

    // Should have 2 types: order and item
    ASSERT_EQ(reg.size(), 2u);

    // Find the order type (at root context)
    size_t order_idx = SIZE_MAX;
    for (size_t i = 0; i < reg.size(); ++i) {
        for (const auto& ctx : reg.at(i).contexts) {
            if (ctx.str() == "root") { order_idx = i; break; }
        }
    }
    ASSERT_NE(order_idx, SIZE_MAX);

    // items field should have array stats
    const auto& items_fd = reg.at(order_idx).field_descriptors.at(intern.find("items"));
    EXPECT_TRUE(items_fd.has_array_stats);
    EXPECT_EQ(items_fd.length_min, 1u);
    EXPECT_EQ(items_fd.length_max, 2u);
    EXPECT_DOUBLE_EQ(items_fd.length_mean, 1.5);

    // total field should be number (float)
    const auto& total_fd = reg.at(order_idx).field_descriptors.at(intern.find("total"));
    EXPECT_TRUE(total_fd.has_number_stats);
    EXPECT_FALSE(total_fd.is_integer);
    EXPECT_DOUBLE_EQ(total_fd.num_min, 75.25);
    EXPECT_DOUBLE_EQ(total_fd.num_max, 150.50);
}

TEST(StatisticsIntegrationTest, AllFieldTypesPresent) {
    // A record with every field type: string, number, boolean, null, array, object
    std::vector<json> records = {
        json::parse(R"({
            "name": "test",
            "score": 95,
            "active": true,
            "tags": ["a", "b"],
            "meta": {"k": "v"},
            "note": null
        })"),
        json::parse(R"({
            "name": "test2",
            "score": 88,
            "active": false,
            "tags": ["c"],
            "meta": {"k": "v2"},
            "note": "something"
        })")
    };

    StringInternTable intern;
    Collector collector(intern);
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd(intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(intern);
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    TypeRegistry& reg = refiner.registry_mut();
    StatisticsComputer sc;
    ASSERT_EQ(sc.compute(reg, intern), 0);

    // Find root type
    size_t root_idx = SIZE_MAX;
    for (size_t i = 0; i < reg.size(); ++i) {
        for (const auto& ctx : reg.at(i).contexts) {
            if (ctx.str() == "root") { root_idx = i; break; }
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);

    const auto& rt = reg.at(root_idx);
    EXPECT_TRUE(rt.field_descriptors.at(intern.find("name")).has_string_stats);
    EXPECT_TRUE(rt.field_descriptors.at(intern.find("score")).has_number_stats);
    EXPECT_TRUE(rt.field_descriptors.at(intern.find("active")).has_boolean_stats);
    EXPECT_TRUE(rt.field_descriptors.at(intern.find("tags")).has_array_stats);

    // note: null in first record, string in second => mixed types
    const auto& note_fd = rt.field_descriptors.at(intern.find("note"));
    EXPECT_FALSE(note_fd.is_uniform_type);
    EXPECT_TRUE(note_fd.has_string_stats);
}
