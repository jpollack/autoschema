// tests/analysis/statistics_single_pass_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include <nlohmann/json.hpp>

using autoschema::StatisticsComputer;
using autoschema::TypeRegistry;
using autoschema::RegisteredType;
using autoschema::ObjectObservation;
using autoschema::ContextPath;
using autoschema::FieldDescriptor;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// Populate object_ptrs from a stable owned vector.
static void set_ptrs(RegisteredType& rt, const std::vector<ObjectObservation>& owned) {
    rt.object_ptrs.clear();
    for (const auto& o : owned) {
        rt.object_ptrs.push_back(&o);
    }
}

// This test exercises every accumulation path simultaneously:
// string, number, boolean, array, object ref, null, absent fields, mixed types.
// The expected values were captured from the existing multi-pass implementation
// and must be reproduced exactly by the single-pass version.
TEST(StatisticsSinglePassTest, AllFieldTypes_IdenticalOutput) {
    TypeRegistry reg;

    // Type 0: referenced child type (for object ref and array element ref)
    RegisteredType child;
    child.field_union = {"sku"};
    child.count = 3;
    reg.add_type(std::move(child));

    // Type 1: complex parent type with every field type
    RegisteredType rt;
    rt.field_union = {"name", "score", "active", "tags", "address", "maybe_null", "mixed"};
    rt.field_type_refs["address"] = 0;  // object ref to type 0 (child)
    rt.array_element_type_refs["tags"] = {};  // no element type refs (string array)

    std::vector<ObjectObservation> owned;

    // Object 1: all fields present
    owned.push_back(make_obs(
        {"name", "score", "active", "tags", "address", "maybe_null", "mixed"},
        {
            {"name", "Alice"},
            {"score", 95.5},
            {"active", true},
            {"tags", json::array({"a", "b"})},
            {"address", json::object({{"sku", "X"}})},
            {"maybe_null", nullptr},
            {"mixed", "text"}
        }
    ));

    // Object 2: some fields absent, different values
    owned.push_back(make_obs(
        {"name", "score", "active", "tags", "mixed"},
        {
            {"name", "Bob"},
            {"score", 88.0},
            {"active", false},
            {"tags", json::array({"c", "d", "e"})},
            {"mixed", 42}
        }
    ));

    // Object 3: another variation
    owned.push_back(make_obs(
        {"name", "score", "active", "tags", "address", "maybe_null", "mixed"},
        {
            {"name", "Carol"},
            {"score", 100.0},
            {"active", true},
            {"tags", json::array({"f"})},
            {"address", json::object({{"sku", "Y"}})},
            {"maybe_null", "not null"},
            {"mixed", "more text"}
        }
    ));

    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& type = reg.at(1);

    // name: string, all present
    {
        const auto& fd = type.field_descriptors.at("name");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_EQ(fd.count, 3u);
        EXPECT_TRUE(fd.is_uniform_type);
        EXPECT_EQ(fd.uniform_type.primitive_name, "string");
        EXPECT_TRUE(fd.has_string_stats);
        EXPECT_EQ(fd.unique_values, 3u);
        EXPECT_EQ(fd.min_length, 3u);  // "Bob"
        EXPECT_EQ(fd.max_length, 5u);  // "Alice" or "Carol"
    }

    // score: float (not all integers), all present
    {
        const auto& fd = type.field_descriptors.at("score");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_EQ(fd.count, 3u);
        EXPECT_TRUE(fd.has_number_stats);
        EXPECT_FALSE(fd.is_integer);  // 95.5 is not integer
        EXPECT_DOUBLE_EQ(fd.num_min, 88.0);
        EXPECT_DOUBLE_EQ(fd.num_max, 100.0);
        EXPECT_EQ(fd.uniform_type.primitive_name, "number");
    }

    // active: boolean, all present
    {
        const auto& fd = type.field_descriptors.at("active");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_TRUE(fd.has_boolean_stats);
        EXPECT_NEAR(fd.true_rate, 2.0 / 3.0, 0.001);
    }

    // tags: array of strings, all present
    {
        const auto& fd = type.field_descriptors.at("tags");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_TRUE(fd.has_array_stats);
        EXPECT_EQ(fd.length_min, 1u);
        EXPECT_EQ(fd.length_max, 3u);
        EXPECT_DOUBLE_EQ(fd.length_mean, 2.0);
        EXPECT_TRUE(fd.has_uniform_element_type);
        EXPECT_EQ(fd.uniform_element_type.primitive_name, "string");
    }

    // address: object ref, present in 2/3
    {
        const auto& fd = type.field_descriptors.at("address");
        EXPECT_NEAR(fd.presence, 2.0 / 3.0, 0.001);
        EXPECT_TRUE(fd.is_uniform_type);
        EXPECT_FALSE(fd.uniform_type.is_primitive);
        EXPECT_EQ(fd.uniform_type.type_index, 0u);
    }

    // maybe_null: mixed string+null (1 null, 1 string in 2 present out of 3 total)
    {
        const auto& fd = type.field_descriptors.at("maybe_null");
        EXPECT_NEAR(fd.presence, 2.0 / 3.0, 0.001);
        EXPECT_FALSE(fd.is_uniform_type);
        ASSERT_EQ(fd.mixed_types.size(), 2u);
    }

    // mixed: string in obj1+obj3, number in obj2
    {
        const auto& fd = type.field_descriptors.at("mixed");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_FALSE(fd.is_uniform_type);
        EXPECT_TRUE(fd.has_string_stats);
        EXPECT_TRUE(fd.has_number_stats);
    }
}
