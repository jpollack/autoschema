// tests/output/json_schema_serializer_integration_test.cpp
//
// Full pipeline integration tests: parse → collect → detect → refine → stats → json-schema serialize
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "analysis/string_intern.h"
#include "output/json_schema_serializer.h"

using json = nlohmann::json;
using namespace autoschema;

static StringInternTable g_intern;

#ifndef TEST_DATA_DIR
#define TEST_DATA_DIR "test_data"
#endif

namespace {

std::string read_file(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

json run_pipeline_json_schema(const std::string& input_file,
                              const JsonSchemaConfig& js_config = {}) {
    std::string content = read_file(input_file);
    ParseResult result;
    std::string error;
    int rc = parse_json(content, result, error);
    if (rc != 0) return json();

    Collector collector(g_intern);
    rc = collector.collect(result.records);
    if (rc != 0) return json();

    VariantDetector vd(g_intern, 0.8);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
    rc = refiner.refine(node_variants, collector.root());
    if (rc != 0) return json();

    TypeRegistry& reg = refiner.registry_mut();
    StatisticsComputer sc;
    rc = sc.compute(reg, g_intern);
    if (rc != 0) return json();

    JsonSchemaSerializer js(g_intern, js_config);
    return js.serialize(reg, result.records.size(), result.format);
}

} // namespace

TEST(JsonSchemaIntegrationTest, DesignDocExample) {
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson");

    EXPECT_EQ(output["$schema"], "https://json-schema.org/draft/2020-12/schema");
    ASSERT_TRUE(output.contains("$defs"));
    // Should have 2 types: user and org
    EXPECT_EQ(output["$defs"].size(), 2u);
    EXPECT_TRUE(output["$defs"].contains("org"));
    EXPECT_TRUE(output["$defs"].contains("user"));

    // Root should be oneOf
    ASSERT_TRUE(output.contains("oneOf"));
    EXPECT_EQ(output["oneOf"].size(), 2u);

    // Discriminator
    EXPECT_EQ(output["x-autoschema-discriminator"]["propertyName"], "type");

    // Check that discriminator fields have const values
    EXPECT_EQ(output["$defs"]["org"]["properties"]["type"]["const"], "org");
    EXPECT_EQ(output["$defs"]["user"]["properties"]["type"]["const"], "user");

    // Check that email has format
    EXPECT_EQ(output["$defs"]["user"]["properties"]["email"]["format"], "email");
}

TEST(JsonSchemaIntegrationTest, NestedOrders) {
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/nested_orders.json");

    EXPECT_EQ(output["$schema"], "https://json-schema.org/draft/2020-12/schema");
    ASSERT_TRUE(output.contains("$defs"));
    // Should have multiple types for nested structure
    EXPECT_GE(output["$defs"].size(), 3u);

    // Root should be a direct $ref (single root type)
    EXPECT_TRUE(output.contains("$ref"));
    EXPECT_FALSE(output.contains("oneOf"));

    // Check for $ref to shipping type in orders
    bool has_shipping_ref = false;
    for (auto& [name, def] : output["$defs"].items()) {
        if (def.contains("properties") && def["properties"].contains("shipping")) {
            auto& shipping = def["properties"]["shipping"];
            if (shipping.contains("$ref")) {
                has_shipping_ref = true;
            }
        }
    }
    EXPECT_TRUE(has_shipping_ref) << "Should have a $ref to shipping type";
}

TEST(JsonSchemaIntegrationTest, SingleObject) {
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/single_object.json");

    EXPECT_EQ(output["$schema"], "https://json-schema.org/draft/2020-12/schema");
    ASSERT_TRUE(output.contains("$defs"));
    EXPECT_EQ(output["$defs"].size(), 1u);
    EXPECT_TRUE(output.contains("$ref"));

    // Should have properties for name, age, active
    auto& defs = output["$defs"];
    auto& first_type = defs.begin().value();
    EXPECT_TRUE(first_type["properties"].contains("name"));
    EXPECT_TRUE(first_type["properties"].contains("age"));
    EXPECT_TRUE(first_type["properties"].contains("active"));
}

TEST(JsonSchemaIntegrationTest, EmptyInput) {
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/empty.json");

    EXPECT_EQ(output["$schema"], "https://json-schema.org/draft/2020-12/schema");
    EXPECT_EQ(output["x-autoschema-meta"]["total_records"], 0);
}

TEST(JsonSchemaIntegrationTest, FR2ComposabilityFeatures) {
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson");

    // 1. Title on each $defs entry
    ASSERT_TRUE(output["$defs"]["user"].contains("title"));
    ASSERT_TRUE(output["$defs"]["org"].contains("title"));
    EXPECT_EQ(output["$defs"]["user"]["title"], "User");
    EXPECT_EQ(output["$defs"]["org"]["title"], "Org");

    // 2. Description on each type
    ASSERT_TRUE(output["$defs"]["user"].contains("description"));
    ASSERT_TRUE(output["$defs"]["org"].contains("description"));
    auto user_desc = output["$defs"]["user"]["description"].get<std::string>();
    EXPECT_NE(user_desc.find("type=user"), std::string::npos);
    auto org_desc = output["$defs"]["org"]["description"].get<std::string>();
    EXPECT_NE(org_desc.find("type=org"), std::string::npos);

    // 3. OpenAPI discriminator with mapping
    ASSERT_TRUE(output.contains("discriminator"));
    EXPECT_EQ(output["discriminator"]["propertyName"], "type");
    EXPECT_EQ(output["discriminator"]["mapping"]["user"], "#/$defs/user");
    EXPECT_EQ(output["discriminator"]["mapping"]["org"], "#/$defs/org");

    // 4. x-autoschema-discriminator backward compat
    EXPECT_TRUE(output.contains("x-autoschema-discriminator"));

    // 5. Const values for discriminator fields
    EXPECT_EQ(output["$defs"]["user"]["properties"]["type"]["const"], "user");
    EXPECT_EQ(output["$defs"]["org"]["properties"]["type"]["const"], "org");
}

TEST(JsonSchemaIntegrationTest, CategoricalEnumInJsonSchema) {
    // design_doc_example has discriminator field "type" with values "user" and "org"
    // The "type" field in each variant should have const (since it's constant per variant)
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson");

    // "type" field in user variant should be const "user"
    EXPECT_EQ(output["$defs"]["user"]["properties"]["type"]["const"], "user");
    // "type" field in org variant should be const "org"
    EXPECT_EQ(output["$defs"]["org"]["properties"]["type"]["const"], "org");
}

TEST(JsonSchemaIntegrationTest, NoExtensions) {
    JsonSchemaConfig config;
    config.extensions = false;
    json output = run_pipeline_json_schema(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", config);

    EXPECT_FALSE(output.contains("x-autoschema-meta"));
    EXPECT_FALSE(output.contains("x-autoschema-discriminator"));
    for (auto& [name, def] : output["$defs"].items()) {
        EXPECT_FALSE(def.contains("x-autoschema"))
            << "Type " << name << " should not have x-autoschema extensions";
    }
}
