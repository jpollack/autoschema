// tests/output/serializer_integration_test.cpp
#include <gtest/gtest.h>
#include "output/serializer.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "analysis/string_intern.h"
#include "parser/json_parser.h"
#include "parser/input_reader.h"
#include <nlohmann/json.hpp>
#include <cassert>
#include <string>

using namespace autoschema;
using json = nlohmann::json;

static StringInternTable g_intern;

// Helper: run the full pipeline on input and return the serialized output JSON.
static json run_pipeline(const std::vector<json>& records, InputFormat format) {
    // Pass 1: Collect
    Collector collector(g_intern);
    int rc = collector.collect(records);
    assert(rc == 0 && "collector.collect() failed");

    // Pass 2: Variant detection
    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refinement
    Refiner refiner(g_intern);
    rc = refiner.refine(node_variants, collector.root());
    assert(rc == 0 && "refiner.refine() failed");

    // Pass 4: Statistics
    TypeRegistry& reg = refiner.registry_mut();
    StatisticsComputer sc;
    rc = sc.compute(reg, g_intern);
    assert(rc == 0 && "sc.compute() failed");

    // Serialize
    Serializer serializer(g_intern);
    return serializer.serialize(reg, records.size(), format);
}

TEST(SerializerIntegrationTest, DesignDocExample) {
    // Read the design doc example
    std::string content, error;
    ASSERT_EQ(read_file(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
                         content, error), 0) << error;

    ParseResult result;
    ASSERT_EQ(parse_json(content, result, error), 0) << error;
    ASSERT_EQ(result.records.size(), 4u);

    json output = run_pipeline(result.records, result.format);

    // Verify top-level structure
    ASSERT_TRUE(output.contains("meta"));
    ASSERT_TRUE(output.contains("types"));
    ASSERT_TRUE(output.contains("root"));

    // Meta
    EXPECT_EQ(output["meta"]["total_records"], 4);
    EXPECT_EQ(output["meta"]["input_format"], "ndjson");

    // Types: should have 2 (user and org)
    ASSERT_EQ(output["types"].size(), 2u);

    // Find user and org types
    json user_type, org_type;
    for (const auto& t : output["types"]) {
        if (t["discriminator"].is_object() &&
            t["discriminator"]["value"] == "user") {
            user_type = t;
        }
        if (t["discriminator"].is_object() &&
            t["discriminator"]["value"] == "org") {
            org_type = t;
        }
    }
    ASSERT_FALSE(user_type.is_null());
    ASSERT_FALSE(org_type.is_null());

    // User type
    EXPECT_EQ(user_type["count"], 2);
    EXPECT_EQ(user_type["contexts"], json::array({"root"}));
    EXPECT_EQ(user_type["discriminator"]["field"], "type");

    // User fields
    const auto& uf = user_type["fields"];
    EXPECT_TRUE(uf.contains("type"));
    EXPECT_TRUE(uf.contains("id"));
    EXPECT_TRUE(uf.contains("name"));
    EXPECT_TRUE(uf.contains("email"));
    EXPECT_TRUE(uf.contains("age"));
    EXPECT_TRUE(uf.contains("phone"));

    // email should have format "email"
    EXPECT_EQ(uf["email"]["format"], "email");
    EXPECT_DOUBLE_EQ(uf["email"]["presence"].get<double>(), 1.0);

    // age: integer, min=25, max=30, mean=27.5
    EXPECT_EQ(uf["age"]["type"], "integer");
    EXPECT_TRUE(uf["age"]["is_integer"].get<bool>());
    EXPECT_EQ(uf["age"]["min"], 25);
    EXPECT_EQ(uf["age"]["max"], 30);
    EXPECT_DOUBLE_EQ(uf["age"]["mean"].get<double>(), 27.5);
    EXPECT_EQ(uf["age"]["unique_values"], 2);

    // phone: presence 0.5
    EXPECT_DOUBLE_EQ(uf["phone"]["presence"].get<double>(), 0.5);

    // type field: constant "user", value_distribution {"user": 1.0}
    EXPECT_EQ(uf["type"]["unique_values"], 1);
    EXPECT_TRUE(uf["type"].contains("value_distribution"));
    EXPECT_DOUBLE_EQ(uf["type"]["value_distribution"]["user"].get<double>(), 1.0);

    // Org type
    EXPECT_EQ(org_type["count"], 2);
    const auto& of = org_type["fields"];
    EXPECT_TRUE(of.contains("employee_count"));
    EXPECT_EQ(of["employee_count"]["type"], "integer");
    EXPECT_EQ(of["employee_count"]["min"], 50);
    EXPECT_EQ(of["employee_count"]["max"], 500);
    EXPECT_DOUBLE_EQ(of["employee_count"]["mean"].get<double>(), 275.0);

    // Root: multiple types
    ASSERT_TRUE(output["root"].contains("types"));
    EXPECT_EQ(output["root"]["count"], 4);
    ASSERT_EQ(output["root"]["types"].size(), 2u);

    // Verify output is valid JSON (round-trip)
    std::string serialized = output.dump(2);
    json reparsed = json::parse(serialized, nullptr, false);
    EXPECT_FALSE(reparsed.is_discarded());
}

TEST(SerializerIntegrationTest, SingleTypeSingleRecord) {
    std::vector<json> records = {
        json::parse(R"({"name":"Alice","age":30})")
    };

    json output = run_pipeline(records, InputFormat::single_object);

    EXPECT_EQ(output["meta"]["total_records"], 1);
    EXPECT_EQ(output["meta"]["input_format"], "single_object");
    ASSERT_EQ(output["types"].size(), 1u);
    EXPECT_EQ(output["root"]["type"], 0);
    EXPECT_EQ(output["root"]["count"], 1);
}

TEST(SerializerIntegrationTest, EmptyInput) {
    std::vector<json> records;

    json output = run_pipeline(records, InputFormat::empty);

    EXPECT_EQ(output["meta"]["total_records"], 0);
    EXPECT_EQ(output["types"].size(), 0u);
    EXPECT_EQ(output["root"]["count"], 0);
}

TEST(SerializerIntegrationTest, NestedObjectsWithArrays) {
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}]})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}]})")
    };

    json output = run_pipeline(records, InputFormat::json_array);

    EXPECT_EQ(output["meta"]["total_records"], 2);
    EXPECT_GE(output["types"].size(), 2u);  // at least order + item types

    // Find root type (order)
    size_t root_type_idx = output["root"]["type"].get<size_t>();
    const auto& root_type = output["types"][root_type_idx];
    EXPECT_TRUE(root_type["fields"].contains("items"));
    EXPECT_TRUE(root_type["fields"].contains("name"));

    // items field should have array stats
    const auto& items_field = root_type["fields"]["items"];
    EXPECT_TRUE(items_field.contains("length"));
    EXPECT_EQ(items_field["length"]["min"], 1);
    EXPECT_EQ(items_field["length"]["max"], 2);
}

TEST(SerializerIntegrationTest, RoundTripValidity) {
    // Any output we produce should be valid JSON that re-parses
    std::vector<json> records = {
        json::parse(R"({"id":"abc","score":95,"active":true,"tags":["x","y"]})"),
        json::parse(R"({"id":"def","score":80,"active":false,"tags":["z"]})")
    };

    json output = run_pipeline(records, InputFormat::ndjson);

    // Serialize to string
    std::string compact = output.dump();
    std::string pretty = output.dump(2);

    // Both should reparse
    EXPECT_FALSE(json::parse(compact, nullptr, false).is_discarded());
    EXPECT_FALSE(json::parse(pretty, nullptr, false).is_discarded());
}
