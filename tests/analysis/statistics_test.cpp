// tests/analysis/statistics_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using autoschema::StatisticsComputer;
using autoschema::TypeRegistry;
using autoschema::RegisteredType;
using autoschema::ObjectObservation;
using autoschema::ContextPath;
using autoschema::FieldDescriptor;
using json = nlohmann::json;

static autoschema::StringInternTable g_intern;

static ObjectObservation make_obs(const json& obj) {
    return autoschema::test::make_obs(obj, g_intern);
}

// Populate object_ptrs from a stable owned vector.
static void set_ptrs(RegisteredType& rt, const std::vector<ObjectObservation>& owned) {
    rt.object_ptrs.clear();
    for (const auto& o : owned) {
        rt.object_ptrs.push_back(&o);
    }
}

TEST(StatisticsComputerTest, EmptyRegistry) {
    TypeRegistry reg;
    StatisticsComputer sc;
    int rc = sc.compute(reg, g_intern);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(reg.size(), 0u);
}

TEST(StatisticsComputerTest, PresenceRate_AllPresent) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"name", "age"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}, {"age", 30}}),
        make_obs({{"name", "Bob"}, {"age", 25}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd_name = reg.at(0).field_descriptors.at(g_intern.find("name"));
    EXPECT_DOUBLE_EQ(fd_name.presence, 1.0);
    EXPECT_EQ(fd_name.count, 2u);

    const auto& fd_age = reg.at(0).field_descriptors.at(g_intern.find("age"));
    EXPECT_DOUBLE_EQ(fd_age.presence, 1.0);
    EXPECT_EQ(fd_age.count, 2u);
}

TEST(StatisticsComputerTest, PresenceRate_OptionalField) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"name", "phone"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}, {"phone", "+1-555"}}),
        make_obs({{"name", "Bob"}}),
        make_obs({{"name", "Carol"}}),
        make_obs({{"name", "Dave"}, {"phone", "+1-666"}})
    };
    set_ptrs(rt, owned);
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    EXPECT_DOUBLE_EQ(reg.at(0).field_descriptors.at(g_intern.find("name")).presence, 1.0);
    EXPECT_DOUBLE_EQ(reg.at(0).field_descriptors.at(g_intern.find("phone")).presence, 0.5);
}

TEST(StatisticsComputerTest, NullValuesNotCounted) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"name"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}}),
        make_obs({{"name", nullptr}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    // Presence is 1.0 (field present in both), but count is 1 (only non-null)
    EXPECT_DOUBLE_EQ(reg.at(0).field_descriptors.at(g_intern.find("name")).presence, 1.0);
    EXPECT_EQ(reg.at(0).field_descriptors.at(g_intern.find("name")).count, 1u);
}

// --- Task 7: String statistics tests ---

TEST(StatisticsComputerTest, StringStats_Basic) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"name"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}}),
        make_obs({{"name", "Bob"}}),
        make_obs({{"name", "Carol"}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("name"));
    EXPECT_TRUE(fd.has_string_stats);
    EXPECT_EQ(fd.unique_values, 3u);
    EXPECT_EQ(fd.min_length, 3u);  // "Bob"
    EXPECT_EQ(fd.max_length, 5u);  // "Alice" or "Carol"
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_EQ(fd.uniform_type.primitive_name, "string");
}

TEST(StatisticsComputerTest, StringStats_FormatDetection) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"email"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"email", "alice@example.com"}}),
        make_obs({{"email", "bob@example.com"}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("email"));
    EXPECT_EQ(fd.format, "email");
}

TEST(StatisticsComputerTest, StringStats_Categorical) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"status"}, g_intern);
    // 100 objects: 60 active, 30 inactive, 10 pending
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 60; ++i)
        owned.push_back(make_obs({{"status", "active"}}));
    for (int i = 0; i < 30; ++i)
        owned.push_back(make_obs({{"status", "inactive"}}));
    for (int i = 0; i < 10; ++i)
        owned.push_back(make_obs({{"status", "pending"}}));
    set_ptrs(rt, owned);
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("status"));
    EXPECT_EQ(fd.unique_values, 3u);
    // Categorical: 3 unique values in 100 records, ratio = 0.03 < 0.05
    EXPECT_FALSE(fd.value_distribution.empty());
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("active"), 0.6);
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("inactive"), 0.3);
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("pending"), 0.1);
}

TEST(StatisticsComputerTest, StringStats_SampleValues) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"id"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 20; ++i) {
        std::string id = "id_" + std::to_string(i);
        owned.push_back(make_obs({{"id", id}}));
    }
    set_ptrs(rt, owned);
    rt.count = 20;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    sc.set_sample_count(5);
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("id"));
    EXPECT_EQ(fd.sample_values.size(), 5u);
    // Freeform: 20 unique values, no value_distribution
    EXPECT_TRUE(fd.value_distribution.empty());
}

TEST(StatisticsComputerTest, StringStats_Constant) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"type"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"type", "user"}}),
        make_obs({{"type", "user"}}),
        make_obs({{"type", "user"}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("type"));
    EXPECT_EQ(fd.unique_values, 1u);
    EXPECT_FALSE(fd.value_distribution.empty());
    EXPECT_DOUBLE_EQ(fd.value_distribution.at("user"), 1.0);
}

// --- Task 8: Number, boolean, type detection tests ---

TEST(StatisticsComputerTest, NumberStats_Integer) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"age"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"age", 30}}),
        make_obs({{"age", 25}}),
        make_obs({{"age", 35}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("age"));
    EXPECT_TRUE(fd.has_number_stats);
    EXPECT_DOUBLE_EQ(fd.num_min, 25.0);
    EXPECT_DOUBLE_EQ(fd.num_max, 35.0);
    EXPECT_DOUBLE_EQ(fd.num_mean, 30.0);
    EXPECT_TRUE(fd.is_integer);
    EXPECT_EQ(fd.num_unique_values, 3u);
    // Since all integers, uniform type should be "integer"
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_EQ(fd.uniform_type.primitive_name, "integer");
}

TEST(StatisticsComputerTest, NumberStats_Float) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"score"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"score", 1.5}}),
        make_obs({{"score", 2.5}}),
        make_obs({{"score", 3.0}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("score"));
    EXPECT_TRUE(fd.has_number_stats);
    EXPECT_DOUBLE_EQ(fd.num_min, 1.5);
    EXPECT_DOUBLE_EQ(fd.num_max, 3.0);
    EXPECT_FALSE(fd.is_integer);
    EXPECT_EQ(fd.uniform_type.primitive_name, "number");
}

TEST(StatisticsComputerTest, BooleanStats) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"active"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"active", true}}),
        make_obs({{"active", true}}),
        make_obs({{"active", false}}),
        make_obs({{"active", true}})
    };
    set_ptrs(rt, owned);
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("active"));
    EXPECT_TRUE(fd.has_boolean_stats);
    EXPECT_DOUBLE_EQ(fd.true_rate, 0.75);
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_EQ(fd.uniform_type.primitive_name, "boolean");
}

TEST(StatisticsComputerTest, MixedTypes_StringAndNull) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"nickname"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"nickname", "Al"}}),
        make_obs({{"nickname", nullptr}}),
        make_obs({{"nickname", "Bob"}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("nickname"));
    EXPECT_FALSE(fd.is_uniform_type);
    ASSERT_EQ(fd.mixed_types.size(), 2u);
    // First should be string, second null (by construction in the code)
    EXPECT_EQ(fd.mixed_types[0].type_ref.primitive_name, "string");
    EXPECT_NEAR(fd.mixed_types[0].frequency, 2.0 / 3.0, 0.001);
    EXPECT_EQ(fd.mixed_types[1].type_ref.primitive_name, "null");
    EXPECT_NEAR(fd.mixed_types[1].frequency, 1.0 / 3.0, 0.001);
    // String stats should still be populated
    EXPECT_TRUE(fd.has_string_stats);
    EXPECT_EQ(fd.unique_values, 2u);
}

TEST(StatisticsComputerTest, MixedTypes_StringAndNumber) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"value"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"value", "text"}}),
        make_obs({{"value", 42}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("value"));
    EXPECT_FALSE(fd.is_uniform_type);
    ASSERT_EQ(fd.mixed_types.size(), 2u);
    EXPECT_EQ(fd.mixed_types[0].type_ref.primitive_name, "string");
    EXPECT_DOUBLE_EQ(fd.mixed_types[0].frequency, 0.5);
    EXPECT_EQ(fd.mixed_types[1].type_ref.primitive_name, "number");
    EXPECT_DOUBLE_EQ(fd.mixed_types[1].frequency, 0.5);
    // Both string and number stats populated
    EXPECT_TRUE(fd.has_string_stats);
    EXPECT_TRUE(fd.has_number_stats);
}

TEST(StatisticsComputerTest, ObjectFieldWithTypeRef) {
    TypeRegistry reg;

    // Type 0: parent with an "address" field pointing to type 1
    RegisteredType parent;
    parent.field_union = autoschema::test::intern_fields({"name", "address"}, g_intern);
    std::vector<ObjectObservation> parent_owned = {
        make_obs({
            {"name", "Alice"},
            {"address", json::object({{"street", "123 Main"}, {"city", "NY"}})}
        })
    };
    set_ptrs(parent, parent_owned);
    parent.count = 1;
    parent.field_type_refs[g_intern.intern("address")] = {1};
    reg.add_type(std::move(parent));

    // Type 1: address
    RegisteredType addr;
    addr.field_union = autoschema::test::intern_fields({"street", "city"}, g_intern);
    std::vector<ObjectObservation> addr_owned = {
        make_obs({{"street", "123 Main"}, {"city", "NY"}})
    };
    set_ptrs(addr, addr_owned);
    addr.count = 1;
    reg.add_type(std::move(addr));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("address"));
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_FALSE(fd.uniform_type.is_primitive);
    EXPECT_EQ(fd.uniform_type.type_index, 1u);
}

// --- Task 9: Array statistics tests ---

TEST(StatisticsComputerTest, ArrayStats_LengthStats) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"tags"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"tags", json::array({"a", "b"})}}),
        make_obs({{"tags", json::array({"c", "d", "e"})}}),
        make_obs({{"tags", json::array({"f"})}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("tags"));
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_EQ(fd.length_min, 1u);
    EXPECT_EQ(fd.length_max, 3u);
    EXPECT_DOUBLE_EQ(fd.length_mean, 2.0);
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_EQ(fd.uniform_element_type.primitive_name, "string");
}

TEST(StatisticsComputerTest, ArrayStats_MixedElementTypes) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"data"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"data", json::array({1, "two", true})}})
    };
    set_ptrs(rt, owned);
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("data"));
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_FALSE(fd.has_uniform_element_type);
    EXPECT_EQ(fd.mixed_element_types.size(), 3u);  // number, string, boolean
}

TEST(StatisticsComputerTest, ArrayStats_EmptyArrays) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"items"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"items", json::array()}}),
        make_obs({{"items", json::array()}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("items"));
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_EQ(fd.length_min, 0u);
    EXPECT_EQ(fd.length_max, 0u);
    EXPECT_DOUBLE_EQ(fd.length_mean, 0.0);
}

TEST(StatisticsComputerTest, ArrayStats_NumberElements) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"scores"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"scores", json::array({95, 87, 92})}}),
        make_obs({{"scores", json::array({78, 88})}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("scores"));
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_EQ(fd.uniform_element_type.primitive_name, "number");
    EXPECT_EQ(fd.length_min, 2u);
    EXPECT_EQ(fd.length_max, 3u);
    EXPECT_DOUBLE_EQ(fd.length_mean, 2.5);
}

// --- Task 11: JSON-in-string and edge case tests ---

TEST(StatisticsComputerTest, JSONInStringDetection) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"payload"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"payload", R"({"key":"value"})"}}),
        make_obs({{"payload", R"({"other":123})"}}),
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("payload"));
    EXPECT_EQ(fd.format, "json");
}

TEST(StatisticsComputerTest, AllNullField) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"deleted_at"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"deleted_at", nullptr}}),
        make_obs({{"deleted_at", nullptr}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("deleted_at"));
    EXPECT_EQ(fd.count, 0u);  // non-null count
    EXPECT_DOUBLE_EQ(fd.presence, 1.0);
    EXPECT_FALSE(fd.has_string_stats);
    EXPECT_FALSE(fd.has_number_stats);
    EXPECT_FALSE(fd.has_boolean_stats);
    // All-null field should be classified as uniform type "null"
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_EQ(fd.uniform_type.primitive_name, "null");
}

TEST(StatisticsComputerTest, MultipleTypes) {
    // Verify statistics work correctly across multiple types in the registry
    TypeRegistry reg;

    RegisteredType rt1;
    rt1.field_union = autoschema::test::intern_fields({"name"}, g_intern);
    std::vector<ObjectObservation> owned1 = {make_obs({{"name", "Alice"}})};
    set_ptrs(rt1, owned1);
    rt1.count = 1;
    reg.add_type(std::move(rt1));

    RegisteredType rt2;
    rt2.field_union = autoschema::test::intern_fields({"score"}, g_intern);
    std::vector<ObjectObservation> owned2 = {make_obs({{"score", 100}})};
    set_ptrs(rt2, owned2);
    rt2.count = 1;
    reg.add_type(std::move(rt2));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    EXPECT_TRUE(reg.at(0).field_descriptors.at(g_intern.find("name")).has_string_stats);
    EXPECT_TRUE(reg.at(1).field_descriptors.at(g_intern.find("score")).has_number_stats);
}

TEST(StatisticsComputerTest, AlwaysEmptyArrayGetsUnknownElementType) {
    // Create a type with one field "tags" that is always an empty array
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.count = 2;
    rt.field_union = autoschema::test::intern_fields({"tags"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"tags", nlohmann::json::array()}}),
        make_obs({{"tags", nlohmann::json::array()}}),
    };
    set_ptrs(rt, owned);

    autoschema::TypeRegistry reg;
    reg.add_type(std::move(rt));

    autoschema::StatisticsComputer sc;
    int rc = sc.compute(reg, g_intern);
    ASSERT_EQ(rc, 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("tags"));
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_EQ(fd.length_min, 0u);
    EXPECT_EQ(fd.length_max, 0u);
    // Element type should be "unknown" for always-empty arrays
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_TRUE(fd.uniform_element_type.is_primitive);
    EXPECT_EQ(fd.uniform_element_type.primitive_name, "unknown");
}

TEST(StatisticsComputerTest, AlwaysNullFieldGetsNullType) {
    // Create a type where field "deleted_at" is always null
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.count = 3;
    rt.field_union = autoschema::test::intern_fields({"id", "deleted_at"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"id", "a"}, {"deleted_at", nullptr}}),
        make_obs({{"id", "b"}, {"deleted_at", nullptr}}),
        make_obs({{"id", "c"}, {"deleted_at", nullptr}}),
    };
    set_ptrs(rt, owned);

    autoschema::TypeRegistry reg;
    reg.add_type(std::move(rt));

    autoschema::StatisticsComputer sc;
    int rc = sc.compute(reg, g_intern);
    ASSERT_EQ(rc, 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("deleted_at"));
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_TRUE(fd.uniform_type.is_primitive);
    EXPECT_EQ(fd.uniform_type.primitive_name, "null");
    EXPECT_EQ(fd.count, 0u);  // count is non-null observations
    EXPECT_DOUBLE_EQ(fd.presence, 1.0);
}

TEST(StatisticsComputerTest, EmptyObjectsProduceTypeWithZeroFields) {
    // Create a type with empty objects (no fields)
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.count = 2;
    rt.field_union = {};  // no fields
    std::vector<ObjectObservation> owned = {
        make_obs(json::object()),
        make_obs(json::object()),
    };
    set_ptrs(rt, owned);

    autoschema::TypeRegistry reg;
    reg.add_type(std::move(rt));

    autoschema::StatisticsComputer sc;
    int rc = sc.compute(reg, g_intern);
    ASSERT_EQ(rc, 0);

    // Type should exist with zero field descriptors
    EXPECT_EQ(reg.at(0).field_descriptors.size(), 0u);
    EXPECT_EQ(reg.at(0).count, 2u);
}

TEST(StatisticsComputerTest, CardinalityThresholdConfig) {
    // Build a type with a string field that has 6 unique values out of 200 observations
    RegisteredType type;
    type.index = 0;
    type.field_union = autoschema::test::intern_fields({"status"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 200; ++i) {
        std::string val = "val" + std::to_string(i % 6);
        owned.push_back(make_obs({{"status", val}}));
    }
    set_ptrs(type, owned);
    type.count = 200;

    TypeRegistry reg;
    reg.add_type(type);

    // With default threshold (50): 6 unique, ratio 0.03 -> categorical -> value_distribution present
    StatisticsComputer sc_default;
    sc_default.compute(reg, g_intern);
    EXPECT_FALSE(reg.at(0).field_descriptors.at(g_intern.find("status")).value_distribution.empty());

    // Reset by recomputing with threshold=5: 6 unique > 5 -> freeform -> no value_distribution
    TypeRegistry reg2;
    RegisteredType type2 = reg.at(0);
    type2.field_descriptors.clear();
    reg2.add_type(std::move(type2));

    StatisticsComputer sc_custom;
    sc_custom.set_cardinality_threshold(5);
    sc_custom.compute(reg2, g_intern);
    EXPECT_TRUE(reg2.at(0).field_descriptors.at(g_intern.find("status")).value_distribution.empty());
}

TEST(StatisticsComputerTest, ArrayElementTypeRef_UniformObjectArray) {
    // A type with an "items" array field containing objects.
    // array_element_type_refs maps "items" -> {1}.
    // After statistics, the FieldDescriptor should have
    // uniform_element_type.is_primitive == false, type_index == 1.
    TypeRegistry registry;

    // Type 0: root with "items" array
    RegisteredType root_type;
    root_type.contexts.push_back(ContextPath());
    root_type.count = 2;
    root_type.field_union = autoschema::test::intern_fields({"items"}, g_intern);
    root_type.array_element_type_refs[g_intern.intern("items")] = {1};

    std::vector<ObjectObservation> root_owned;
    root_owned.push_back(make_obs({{"items", json::parse(R"([{"sku":"A"},{"sku":"B"}])")}}));
    root_owned.push_back(make_obs({{"items", json::parse(R"([{"sku":"C"}])")}}));

    set_ptrs(root_type, root_owned);
    registry.add_type(std::move(root_type));

    // Type 1: item type (just needs to exist for the ref)
    RegisteredType item_type;
    item_type.contexts.push_back(ContextPath().child_field("items").child_element());
    item_type.count = 3;
    item_type.field_union = autoschema::test::intern_fields({"sku"}, g_intern);
    registry.add_type(std::move(item_type));

    StatisticsComputer stats;
    stats.compute(registry, g_intern);

    const auto& fd = registry.at(0).field_descriptors.at(g_intern.find("items"));
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_FALSE(fd.uniform_element_type.is_primitive);
    EXPECT_EQ(fd.uniform_element_type.type_index, 1u);
}

TEST(StatisticsComputerTest, ArrayElementTypeRef_MixedElementsWithObjectRefs) {
    // An array field containing a mix of objects and strings.
    // array_element_type_refs maps "data" -> {1, 2} (two polymorphic types).
    // The frequency for each type should be split evenly among the refs,
    // so that the total frequency sums to 1.0.
    TypeRegistry registry;

    // Type 0: root with "data" array containing 2 objects and 1 string
    RegisteredType root_type;
    root_type.contexts.push_back(ContextPath());
    root_type.count = 1;
    root_type.field_union = autoschema::test::intern_fields({"data"}, g_intern);
    root_type.array_element_type_refs[g_intern.intern("data")] = {1, 2};

    std::vector<ObjectObservation> root_owned;
    // 2 objects + 1 string = 3 total elements
    root_owned.push_back(make_obs({{"data", json::parse(R"([{"k":"v"}, {"k":"v2"}, "plain"])")}}));

    set_ptrs(root_type, root_owned);
    registry.add_type(std::move(root_type));

    // Types 1 and 2: polymorphic object types (just need to exist)
    RegisteredType type_a;
    type_a.count = 1;
    type_a.field_union = autoschema::test::intern_fields({"k"}, g_intern);
    registry.add_type(std::move(type_a));

    RegisteredType type_b;
    type_b.count = 1;
    type_b.field_union = autoschema::test::intern_fields({"k"}, g_intern);
    registry.add_type(std::move(type_b));

    StatisticsComputer stats;
    stats.compute(registry, g_intern);

    const auto& fd = registry.at(0).field_descriptors.at(g_intern.find("data"));
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_FALSE(fd.has_uniform_element_type);
    // 3 entries: type_a, type_b, string
    ASSERT_EQ(fd.mixed_element_types.size(), 3u);

    // Verify frequencies sum to 1.0
    double freq_sum = 0.0;
    for (const auto& tf : fd.mixed_element_types) {
        freq_sum += tf.frequency;
    }
    EXPECT_NEAR(freq_sum, 1.0, 1e-9);

    // 2 objects / 3 total = 0.6667 object share, split across 2 types = 0.3333 each
    // 1 string / 3 total = 0.3333
    for (const auto& tf : fd.mixed_element_types) {
        if (tf.type_ref.is_primitive) {
            EXPECT_EQ(tf.type_ref.primitive_name, "string");
            EXPECT_NEAR(tf.frequency, 1.0 / 3.0, 1e-9);
        } else {
            EXPECT_NEAR(tf.frequency, 1.0 / 3.0, 1e-9);
        }
    }
}

// --- FR-1 Task 2: Null count and null rate tests ---

TEST(StatisticsComputerTest, NullCount_FieldWithNulls) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"name"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}}),
        make_obs({{"name", nullptr}}),
        make_obs({{"name", "Carol"}}),
        make_obs({{"name", nullptr}})
    };
    set_ptrs(rt, owned);
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("name"));
    EXPECT_EQ(fd.null_count, 2u);
    EXPECT_DOUBLE_EQ(fd.null_rate, 0.5);
}

TEST(StatisticsComputerTest, NullCount_NoNulls) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"age"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"age", 30}}),
        make_obs({{"age", 25}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("age"));
    EXPECT_EQ(fd.null_count, 0u);
    EXPECT_DOUBLE_EQ(fd.null_rate, 0.0);
}

TEST(StatisticsComputerTest, NullCount_AllNull) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"x"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"x", nullptr}}),
        make_obs({{"x", nullptr}}),
        make_obs({{"x", nullptr}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("x"));
    EXPECT_EQ(fd.null_count, 3u);
    EXPECT_DOUBLE_EQ(fd.null_rate, 1.0);
}

// --- FR-1 Task 1: Standard deviation tests ---

TEST(StatisticsComputerTest, Stddev_BasicComputation) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 1}}),
        make_obs({{"val", 2}}),
        make_obs({{"val", 3}}),
        make_obs({{"val", 4}}),
        make_obs({{"val", 5}})
    };
    set_ptrs(rt, owned);
    rt.count = 5;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_TRUE(fd.has_number_stats);
    // Population stddev of {1,2,3,4,5} = sqrt(2) ≈ 1.41421356
    EXPECT_NEAR(fd.stddev, std::sqrt(2.0), 1e-9);
}

TEST(StatisticsComputerTest, Stddev_WelfordStability) {
    // Large offset dataset — naive (sum-of-squares) algorithm fails here
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 1000001}}),
        make_obs({{"val", 1000002}}),
        make_obs({{"val", 1000003}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    // Population stddev of {1000001,1000002,1000003} = sqrt(2/3) ≈ 0.81650
    double expected = std::sqrt(2.0 / 3.0);
    EXPECT_NEAR(fd.stddev, expected, 1e-6);
}

TEST(StatisticsComputerTest, Stddev_SingleValue) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 42}})
    };
    set_ptrs(rt, owned);
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_DOUBLE_EQ(fd.stddev, 0.0);
}

// --- FR-1 Task 4: Numeric cardinality classification tests ---

TEST(StatisticsComputerTest, NumCardinality_Constant) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 42}}),
        make_obs({{"val", 42}}),
        make_obs({{"val", 42}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_EQ(fd.num_cardinality, "constant");
}

TEST(StatisticsComputerTest, NumCardinality_Binary) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"flag"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 50; ++i) {
        owned.push_back(make_obs({{"flag", i % 2}}));
    }
    set_ptrs(rt, owned);
    rt.count = 50;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("flag"));
    EXPECT_EQ(fd.num_cardinality, "binary");
}

TEST(StatisticsComputerTest, NumCardinality_Categorical) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"rating"}, g_intern);
    std::vector<ObjectObservation> owned;
    // 5 distinct values across 200 records: ratio = 0.025 < 0.05 threshold
    for (int i = 0; i < 200; ++i) {
        owned.push_back(make_obs({{"rating", (i % 5) + 1}}));
    }
    set_ptrs(rt, owned);
    rt.count = 200;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("rating"));
    EXPECT_EQ(fd.num_cardinality, "categorical");
}

TEST(StatisticsComputerTest, NumCardinality_Continuous) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"score"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 100; ++i) {
        owned.push_back(make_obs({{"score", i * 1.1}}));
    }
    set_ptrs(rt, owned);
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("score"));
    EXPECT_EQ(fd.num_cardinality, "continuous");
}

// --- FR-1 Task 5: Type signature tests ---

TEST(StatisticsComputerTest, TypeSignature_SmallType) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"age", "email", "name"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}})
    };
    set_ptrs(rt, owned);
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);
    StatisticsComputer::generate_signatures(reg, g_intern);

    // All 3 fields fit (< 8 limit), so no truncation
    const auto& sig = reg.at(0).signature;
    EXPECT_FALSE(sig.empty());
    EXPECT_EQ(sig.front(), '{');
    EXPECT_EQ(sig.back(), '}');
    EXPECT_EQ(sig.find("..."), std::string::npos);
    // All fields present at 100%, so sorted alphabetically
    EXPECT_EQ(sig, "{age, email, name}");
}

TEST(StatisticsComputerTest, TypeSignature_Truncated) {
    TypeRegistry reg;
    RegisteredType rt;
    // Create a type with 12 fields — signature should show top 8 by presence + "+4"
    std::vector<std::string> field_names;
    for (int i = 0; i < 12; ++i) {
        field_names.push_back("field_" + std::to_string(i));
    }
    // Intern fields manually since intern_fields takes initializer_list
    std::vector<uint32_t> field_ids;
    for (const auto& f : field_names) {
        field_ids.push_back(g_intern.intern(f));
    }
    std::sort(field_ids.begin(), field_ids.end());
    rt.field_union = field_ids;
    json obj;
    for (const auto& f : field_names) {
        obj[f] = "val";
    }
    std::vector<ObjectObservation> owned = { make_obs(obj) };
    set_ptrs(rt, owned);
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);
    StatisticsComputer::generate_signatures(reg, g_intern);

    const auto& sig = reg.at(0).signature;
    EXPECT_FALSE(sig.empty());
    EXPECT_EQ(sig.front(), '{');
    EXPECT_EQ(sig.back(), '}');
    // Should contain truncation indicator: 12 - 8 = 4
    EXPECT_NE(sig.find("...+4"), std::string::npos);
}

TEST(StatisticsComputerTest, TypeSignature_EmptyType) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {};
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);
    StatisticsComputer::generate_signatures(reg, g_intern);

    EXPECT_EQ(reg.at(0).signature, "{}");
}

TEST(StatisticsComputerTest, FormatDetection_RepeatedUUIDs) {
    // Verify that format detection works correctly when the same UUID
    // appears many times — the counting map optimization passes only
    // unique values to the format detector.
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"id"}, g_intern);
    std::string uuid = "550e8400-e29b-41d4-a716-446655440000";
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 100; ++i) {
        owned.push_back(make_obs({{"id", uuid}}));
    }
    set_ptrs(rt, owned);
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("id"));
    EXPECT_EQ(fd.format, "uuid") << "Should detect UUID format even with 100 identical values";
    EXPECT_EQ(fd.unique_values, 1u);
    EXPECT_EQ(fd.count, 100u);
}

// --- FR-3: Numeric format detection integration tests ---

TEST(StatisticsComputerTest, NumFormat_EpochSeconds) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"created_at"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 10; ++i) {
        owned.push_back(make_obs({{"created_at", 1700000000 + i * 1000}}));
    }
    set_ptrs(rt, owned);
    rt.count = 10;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("created_at"));
    EXPECT_EQ(fd.num_format, "epoch_seconds");
}

TEST(StatisticsComputerTest, NumFormat_PercentageFraction) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"rate"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 20; ++i) {
        owned.push_back(make_obs({{"rate", i * 0.05}}));
    }
    set_ptrs(rt, owned);
    rt.count = 20;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("rate"));
    EXPECT_EQ(fd.num_format, "percentage_fraction");
}

TEST(StatisticsComputerTest, NumFormat_Port) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"port"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"port", 80}}),
        make_obs({{"port", 443}}),
        make_obs({{"port", 8080}}),
        make_obs({{"port", 3000}})
    };
    set_ptrs(rt, owned);
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("port"));
    EXPECT_EQ(fd.num_format, "port");
}

TEST(StatisticsComputerTest, NumFormat_NoDetection_GenericIntegers) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"count"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 50; ++i) {
        owned.push_back(make_obs({{"count", i * 10}}));
    }
    set_ptrs(rt, owned);
    rt.count = 50;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("count"));
    EXPECT_TRUE(fd.num_format.empty());
}

// --- FR-3: Percentile tests ---

TEST(StatisticsComputerTest, Percentiles_SortedInput) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 1; i <= 100; ++i) {
        owned.push_back(make_obs({{"val", i}}));
    }
    set_ptrs(rt, owned);
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_TRUE(fd.has_percentiles);
    EXPECT_NEAR(fd.p50, 50.0, 2.0);
    EXPECT_NEAR(fd.p95, 95.0, 3.0);
    EXPECT_NEAR(fd.p99, 99.0, 2.0);
}

TEST(StatisticsComputerTest, Percentiles_SmallDataset) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 10}}),
        make_obs({{"val", 20}}),
        make_obs({{"val", 30}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_TRUE(fd.has_percentiles);
    EXPECT_DOUBLE_EQ(fd.p50, 20.0);
    EXPECT_DOUBLE_EQ(fd.p99, 30.0);
}

// --- Quality annotations: Empty string rate tests ---

TEST(StatisticsComputerTest, EmptyStringRate_HalfEmpty) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"label"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"label", ""}}),
        make_obs({{"label", "hello"}}),
        make_obs({{"label", ""}}),
        make_obs({{"label", "world"}})
    };
    set_ptrs(rt, owned);
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("label"));
    EXPECT_EQ(fd.empty_string_count, 2u);
    EXPECT_DOUBLE_EQ(fd.empty_string_rate, 0.5);
}

TEST(StatisticsComputerTest, EmptyStringRate_NoEmpty) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"label"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"label", "a"}}),
        make_obs({{"label", "b"}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("label"));
    EXPECT_EQ(fd.empty_string_count, 0u);
    EXPECT_DOUBLE_EQ(fd.empty_string_rate, 0.0);
}

// --- Quality annotations: Field role wiring tests ---

TEST(StatisticsComputerTest, FieldRole_IdentifierWithUniqueStrings) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"user_id"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 20; ++i) {
        owned.push_back(make_obs({{"user_id", "uid_" + std::to_string(i)}}));
    }
    set_ptrs(rt, owned);
    rt.count = 20;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("user_id"));
    EXPECT_EQ(fd.field_role, "identifier");
}

TEST(StatisticsComputerTest, FieldRole_TimestampWithEpoch) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"created_at"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 10; ++i) {
        owned.push_back(make_obs({{"created_at", 1700000000 + i * 1000}}));
    }
    set_ptrs(rt, owned);
    rt.count = 10;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("created_at"));
    EXPECT_EQ(fd.field_role, "timestamp");
}

TEST(StatisticsComputerTest, FieldRole_NoRoleForGenericField) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"name"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}}),
        make_obs({{"name", "Bob"}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("name"));
    EXPECT_TRUE(fd.field_role.empty());
}

// --- Quality annotations: Outlier detection tests ---

TEST(StatisticsComputerTest, Outlier_WithExtremeValue) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned;
    // 49 values of 1.0, plus one extreme outlier at 1000
    for (int i = 0; i < 49; ++i) {
        owned.push_back(make_obs({{"val", 1}}));
    }
    owned.push_back(make_obs({{"val", 1000}}));
    set_ptrs(rt, owned);
    rt.count = 50;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_GT(fd.estimated_outlier_rate, 0.0);
}

TEST(StatisticsComputerTest, Outlier_AllSimilar) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 50; ++i) {
        owned.push_back(make_obs({{"val", 100 + (i % 3)}}));
    }
    set_ptrs(rt, owned);
    rt.count = 50;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_DOUBLE_EQ(fd.estimated_outlier_rate, 0.0);
}

TEST(StatisticsComputerTest, Outlier_TooFewObservations) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 10; ++i) {
        owned.push_back(make_obs({{"val", i}}));
    }
    set_ptrs(rt, owned);
    rt.count = 10;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    // welford_n < 30, so outlier rate should be 0
    EXPECT_DOUBLE_EQ(fd.estimated_outlier_rate, 0.0);
}

// --- Quality annotations: Sparse field detection tests ---

TEST(StatisticsComputerTest, Sparse_LowPresenceFieldIsSparse) {
    // 10 fields at 100% presence + 1 field at ~3% → that field is sparse
    TypeRegistry reg;
    RegisteredType rt;
    std::vector<std::string> field_names;
    for (int i = 0; i < 10; ++i) {
        field_names.push_back("common_" + std::to_string(i));
    }
    field_names.push_back("rare_field");

    std::vector<uint32_t> field_ids;
    for (const auto& f : field_names) {
        field_ids.push_back(g_intern.intern(f));
    }
    std::sort(field_ids.begin(), field_ids.end());
    rt.field_union = field_ids;

    // Build 100 observations: all have common_0..common_9, only 3 have rare_field
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 100; ++i) {
        json obj;
        for (int j = 0; j < 10; ++j) {
            obj["common_" + std::to_string(j)] = "val";
        }
        if (i < 3) {
            obj["rare_field"] = "rare";
        }
        owned.push_back(make_obs(obj));
    }
    set_ptrs(rt, owned);
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    // rare_field has presence 0.03, median is 1.0, threshold is 0.3 → sparse
    const auto& fd_rare = reg.at(0).field_descriptors.at(g_intern.find("rare_field"));
    EXPECT_TRUE(fd_rare.is_sparse);

    // common fields should NOT be sparse
    const auto& fd_common = reg.at(0).field_descriptors.at(g_intern.find("common_0"));
    EXPECT_FALSE(fd_common.is_sparse);
}

TEST(StatisticsComputerTest, Sparse_AllSimilarPresence_NoneMarked) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"a", "b", "c"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"a", 1}, {"b", 2}, {"c", 3}}),
        make_obs({{"a", 1}, {"b", 2}, {"c", 3}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    for (const auto& [fid, fd] : reg.at(0).field_descriptors) {
        EXPECT_FALSE(fd.is_sparse);
    }
}

TEST(StatisticsComputerTest, Sparse_AllLowPresence_NoneMarked) {
    // All fields have low presence → median < 0.5 → none marked sparse
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"x", "y", "z"}, g_intern);

    // 10 objects total, each field present only 2 times → presence 0.2
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 10; ++i) {
        json obj;
        if (i < 2) obj["x"] = "val";
        if (i >= 2 && i < 4) obj["y"] = "val";
        if (i >= 4 && i < 6) obj["z"] = "val";
        // Some objects may have no matching fields but we need at least one field per obs
        if (obj.empty()) {
            obj["x"] = nullptr;  // present but null
        }
        owned.push_back(make_obs(obj));
    }
    set_ptrs(rt, owned);
    rt.count = 10;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    for (const auto& [fid, fd] : reg.at(0).field_descriptors) {
        EXPECT_FALSE(fd.is_sparse) << "No field should be sparse when median presence < 0.5";
    }
}

TEST(StatisticsComputerTest, Percentiles_FloatValues) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"score"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 1000; ++i) {
        owned.push_back(make_obs({{"score", i * 0.1}}));
    }
    set_ptrs(rt, owned);
    rt.count = 1000;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("score"));
    EXPECT_TRUE(fd.has_percentiles);
    EXPECT_NEAR(fd.p50, 50.0, 1.0);
    EXPECT_NEAR(fd.p95, 95.0, 1.0);
    EXPECT_NEAR(fd.p99, 99.0, 1.0);
}

// --- Multi-type field ref tests ---

TEST(StatisticsComputerTest, MultiTypeFieldRef_UniformObject) {
    // A field that is always an object but maps to 2 child types.
    // Should produce mixed_types with count-based frequencies.
    TypeRegistry reg;

    // Type 0: parent with "payload" field pointing to types 1 and 2
    RegisteredType parent;
    parent.field_union = autoschema::test::intern_fields({"id", "payload"}, g_intern);
    std::vector<ObjectObservation> parent_owned = {
        make_obs({{"id", 1}, {"payload", json::object({{"kind", "metric"}, {"value", 42}})}}),
        make_obs({{"id", 2}, {"payload", json::object({{"kind", "metric"}, {"value", 99}})}}),
        make_obs({{"id", 3}, {"payload", json::object({{"kind", "metric"}, {"value", 55}})}}),
        make_obs({{"id", 4}, {"payload", json::object({{"kind", "event"}, {"source", "ci"}})}}),
        make_obs({{"id", 5}, {"payload", json::object({{"kind", "event"}, {"source", "monitor"}})}})
    };
    set_ptrs(parent, parent_owned);
    parent.count = 5;
    parent.field_type_refs[g_intern.intern("payload")] = {1, 2};
    reg.add_type(std::move(parent));

    // Type 1: metric (3 records)
    RegisteredType metric;
    metric.field_union = autoschema::test::intern_fields({"kind", "value"}, g_intern);
    metric.count = 3;
    reg.add_type(std::move(metric));

    // Type 2: event (2 records)
    RegisteredType event_type;
    event_type.field_union = autoschema::test::intern_fields({"kind", "source"}, g_intern);
    event_type.count = 2;
    reg.add_type(std::move(event_type));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("payload"));
    // Multi-type field ref should produce mixed_types
    EXPECT_FALSE(fd.is_uniform_type);
    ASSERT_EQ(fd.mixed_types.size(), 2u);

    // Frequencies should be count-based: 3/5 and 2/5
    EXPECT_FALSE(fd.mixed_types[0].type_ref.is_primitive);
    EXPECT_EQ(fd.mixed_types[0].type_ref.type_index, 1u);
    EXPECT_NEAR(fd.mixed_types[0].frequency, 3.0 / 5.0, 0.001);

    EXPECT_FALSE(fd.mixed_types[1].type_ref.is_primitive);
    EXPECT_EQ(fd.mixed_types[1].type_ref.type_index, 2u);
    EXPECT_NEAR(fd.mixed_types[1].frequency, 2.0 / 5.0, 0.001);

    // Frequencies should sum to 1.0
    double sum = 0.0;
    for (const auto& tf : fd.mixed_types) sum += tf.frequency;
    EXPECT_NEAR(sum, 1.0, 0.001);
}

TEST(StatisticsComputerTest, MultiTypeFieldRef_ObjectPlusNull) {
    // A field that is sometimes object (with 2 child types) and sometimes null.
    TypeRegistry reg;

    RegisteredType parent;
    parent.field_union = autoschema::test::intern_fields({"payload"}, g_intern);
    std::vector<ObjectObservation> parent_owned = {
        make_obs({{"payload", json::object({{"kind", "metric"}})}}),
        make_obs({{"payload", json::object({{"kind", "metric"}})}}),
        make_obs({{"payload", json::object({{"kind", "event"}})}}),
        make_obs({{"payload", nullptr}})
    };
    set_ptrs(parent, parent_owned);
    parent.count = 4;
    parent.field_type_refs[g_intern.intern("payload")] = {1, 2};
    reg.add_type(std::move(parent));

    RegisteredType metric;
    metric.count = 2;
    metric.field_union = autoschema::test::intern_fields({"kind"}, g_intern);
    reg.add_type(std::move(metric));

    RegisteredType event_type;
    event_type.count = 1;
    event_type.field_union = autoschema::test::intern_fields({"kind"}, g_intern);
    reg.add_type(std::move(event_type));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("payload"));
    EXPECT_FALSE(fd.is_uniform_type);
    // Should have 3 entries: type 1, type 2, null
    ASSERT_EQ(fd.mixed_types.size(), 3u);

    // Last entry should be null
    EXPECT_TRUE(fd.mixed_types.back().type_ref.is_primitive);
    EXPECT_EQ(fd.mixed_types.back().type_ref.primitive_name, "null");
    EXPECT_NEAR(fd.mixed_types.back().frequency, 0.25, 0.001);

    // Total should sum to 1.0
    double sum = 0.0;
    for (const auto& tf : fd.mixed_types) sum += tf.frequency;
    EXPECT_NEAR(sum, 1.0, 0.001);
}
