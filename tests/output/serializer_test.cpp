// tests/output/serializer_test.cpp
#include <gtest/gtest.h>
#include "output/serializer.h"
#include "analysis/type_registry.h"
#include "analysis/string_intern.h"
#include "parser/parse_result.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using namespace autoschema;
using json = nlohmann::json;

static autoschema::StringInternTable g_intern;

TEST(SerializerTest, EmptyRegistryProducesValidStructure) {
    TypeRegistry registry;
    Serializer serializer(g_intern);

    json output = serializer.serialize(registry, 0, InputFormat::ndjson);

    ASSERT_TRUE(output.contains("meta"));
    ASSERT_TRUE(output.contains("types"));
    ASSERT_TRUE(output.contains("root"));

    EXPECT_EQ(output["meta"]["total_records"], 0);
    EXPECT_EQ(output["meta"]["input_format"], "ndjson");
    EXPECT_TRUE(output["types"].is_array());
    EXPECT_EQ(output["types"].size(), 0u);
    EXPECT_EQ(output["root"]["count"], 0);
}

TEST(SerializerTest, SingleTypeWithDiscriminator) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());  // "root"
    rt.count = 5;
    rt.discriminator = Discriminator{"type", "user"};
    rt.field_union = autoschema::test::intern_fields({"type", "name"}, g_intern);
    // No field_descriptors yet — this test verifies type-level fields only
    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 5, InputFormat::ndjson);

    ASSERT_EQ(output["types"].size(), 1u);
    const auto& t = output["types"][0];
    EXPECT_EQ(t["contexts"], json::array({"root"}));
    EXPECT_EQ(t["count"], 5);
    EXPECT_EQ(t["discriminator"]["field"], "type");
    EXPECT_EQ(t["discriminator"]["value"], "user");
    EXPECT_TRUE(t["fields"].is_object());
}

TEST(SerializerTest, TypeWithoutDiscriminator) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 3;
    // No discriminator
    rt.field_union = autoschema::test::intern_fields({"a"}, g_intern);
    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 3, InputFormat::json_array);

    const auto& t = output["types"][0];
    EXPECT_TRUE(t["discriminator"].is_null());
}

TEST(SerializerTest, TypeWithMultipleContexts) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());  // "root"
    rt.contexts.push_back(ContextPath().child_field("orders").child_element());  // "root.orders[]"
    rt.count = 10;
    rt.field_union = autoschema::test::intern_fields({"id"}, g_intern);
    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 10, InputFormat::ndjson);

    EXPECT_EQ(output["types"][0]["contexts"], json::array({"root", "root.orders[]"}));
}

TEST(SerializerTest, FieldWithUniformPrimitiveType) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 3;
    rt.field_union = autoschema::test::intern_fields({"name"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 3;
    fd.min_length = 3;
    fd.max_length = 5;
    fd.sample_values = {"Alice", "Bob", "Carol"};
    rt.field_descriptors[g_intern.intern("name")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 3, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["name"];
    EXPECT_DOUBLE_EQ(field["presence"].get<double>(), 1.0);
    EXPECT_EQ(field["type"], "string");
    EXPECT_FALSE(field.contains("types"));  // singular, not plural
}

TEST(SerializerTest, FieldWithUniformObjectType) {
    TypeRegistry registry;

    // Type 0: parent
    RegisteredType parent;
    parent.contexts.push_back(ContextPath());
    parent.count = 2;
    parent.field_union = autoschema::test::intern_fields({"address"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = false;
    fd.uniform_type.type_index = 1;
    parent.field_descriptors[g_intern.intern("address")] = fd;
    registry.add_type(std::move(parent));

    // Type 1: address
    RegisteredType child;
    child.contexts.push_back(ContextPath().child_field("address"));
    child.count = 2;
    child.field_union = autoschema::test::intern_fields({"street"}, g_intern);
    registry.add_type(std::move(child));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["address"];
    EXPECT_EQ(field["type"], 1);  // integer reference to type index
}

TEST(SerializerTest, FieldWithMixedTypes) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 4;
    rt.field_union = autoschema::test::intern_fields({"value"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = false;

    TypeFrequency tf_str;
    tf_str.type_ref.is_primitive = true;
    tf_str.type_ref.primitive_name = "string";
    tf_str.frequency = 0.75;
    fd.mixed_types.push_back(tf_str);

    TypeFrequency tf_null;
    tf_null.type_ref.is_primitive = true;
    tf_null.type_ref.primitive_name = "null";
    tf_null.frequency = 0.25;
    fd.mixed_types.push_back(tf_null);

    fd.has_string_stats = true;
    fd.unique_values = 2;
    fd.min_length = 1;
    fd.max_length = 5;
    fd.sample_values = {"a", "hello"};
    rt.field_descriptors[g_intern.intern("value")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 4, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["value"];
    EXPECT_FALSE(field.contains("type"));  // plural, not singular
    ASSERT_TRUE(field.contains("types"));
    ASSERT_EQ(field["types"].size(), 2u);
    EXPECT_EQ(field["types"][0]["type"], "string");
    EXPECT_DOUBLE_EQ(field["types"][0]["frequency"].get<double>(), 0.75);
    EXPECT_EQ(field["types"][1]["type"], "null");
}

TEST(SerializerTest, StringFieldWithAllStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 10;
    rt.field_union = autoschema::test::intern_fields({"status"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 10;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 3;
    fd.min_length = 4;
    fd.max_length = 8;
    fd.format = "";  // no format
    fd.cardinality = Cardinality::categorical;
    fd.value_distribution = {{"active", 0.5}, {"inactive", 0.3}, {"pending", 0.2}};
    fd.sample_values = {"active", "inactive", "pending"};
    rt.field_descriptors[g_intern.intern("status")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 10, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["status"];
    EXPECT_EQ(field["unique_values"], 3);
    EXPECT_FALSE(field.contains("format"));  // empty format should be omitted
    EXPECT_TRUE(field.contains("value_distribution"));
    EXPECT_DOUBLE_EQ(field["value_distribution"]["active"].get<double>(), 0.5);
    EXPECT_EQ(field["sample_values"].size(), 3u);
}

TEST(SerializerTest, StringFieldWithFormat) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 2;
    rt.field_union = autoschema::test::intern_fields({"email"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 2;
    fd.min_length = 15;
    fd.max_length = 19;
    fd.format = "email";
    fd.cardinality = Cardinality::unique;  // not categorical, so no distribution
    fd.sample_values = {"alice@example.com", "bob@example.com"};
    rt.field_descriptors[g_intern.intern("email")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["email"];
    EXPECT_EQ(field["format"], "email");
    EXPECT_FALSE(field.contains("value_distribution"));  // unique, not categorical
    EXPECT_EQ(field["sample_values"].size(), 2u);
}

TEST(SerializerTest, HighCardinalityStringOmitsDistribution) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 100;
    rt.field_union = autoschema::test::intern_fields({"id"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 100;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 100;
    fd.min_length = 5;
    fd.max_length = 5;
    fd.cardinality = Cardinality::freeform;
    // No value_distribution for freeform
    fd.sample_values = {"id001"};
    rt.field_descriptors[g_intern.intern("id")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 100, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["id"];
    EXPECT_FALSE(field.contains("value_distribution"));
    EXPECT_EQ(field["unique_values"], 100);
}

TEST(SerializerTest, SingleTypeRoot) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());  // "root"
    rt.count = 10;
    rt.field_union = autoschema::test::intern_fields({"id"}, g_intern);
    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 10, InputFormat::ndjson);

    // Single type at root -> singular "type" key
    EXPECT_EQ(output["root"]["type"], 0);
    EXPECT_EQ(output["root"]["count"], 10);
    EXPECT_FALSE(output["root"].contains("types"));
}

TEST(SerializerTest, MultipleTypeRoot) {
    TypeRegistry registry;

    RegisteredType rt0;
    rt0.contexts.push_back(ContextPath());  // "root"
    rt0.count = 3;
    rt0.field_union = autoschema::test::intern_fields({"name", "email"}, g_intern);
    rt0.discriminator = Discriminator{"type", "user"};
    registry.add_type(std::move(rt0));

    RegisteredType rt1;
    rt1.contexts.push_back(ContextPath());  // "root"
    rt1.count = 1;
    rt1.field_union = autoschema::test::intern_fields({"name", "tax_id"}, g_intern);
    rt1.discriminator = Discriminator{"type", "org"};
    registry.add_type(std::move(rt1));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 4, InputFormat::ndjson);

    // Multiple types at root -> plural "types" key
    EXPECT_FALSE(output["root"].contains("type"));
    ASSERT_TRUE(output["root"].contains("types"));
    EXPECT_EQ(output["root"]["count"], 4);
    ASSERT_EQ(output["root"]["types"].size(), 2u);

    EXPECT_EQ(output["root"]["types"][0]["type"], 0);
    EXPECT_DOUBLE_EQ(output["root"]["types"][0]["frequency"].get<double>(), 0.75);
    EXPECT_EQ(output["root"]["types"][1]["type"], 1);
    EXPECT_DOUBLE_EQ(output["root"]["types"][1]["frequency"].get<double>(), 0.25);
}

TEST(SerializerTest, NestedTypeNotAtRoot) {
    TypeRegistry registry;

    // Type 0: root type
    RegisteredType root_type;
    root_type.contexts.push_back(ContextPath());  // "root"
    root_type.count = 5;
    root_type.field_union = autoschema::test::intern_fields({"items"}, g_intern);
    registry.add_type(std::move(root_type));

    // Type 1: nested type (not at root)
    RegisteredType nested_type;
    nested_type.contexts.push_back(ContextPath().child_field("items").child_element());
    nested_type.count = 10;
    nested_type.field_union = autoschema::test::intern_fields({"sku"}, g_intern);
    registry.add_type(std::move(nested_type));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 5, InputFormat::ndjson);

    // Only type 0 is at root -> singular
    EXPECT_EQ(output["root"]["type"], 0);
    EXPECT_EQ(output["root"]["count"], 5);

    // Both types in the types array
    EXPECT_EQ(output["types"].size(), 2u);
}

TEST(SerializerTest, NumberFieldStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 3;
    rt.field_union = autoschema::test::intern_fields({"age"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "integer";
    fd.has_number_stats = true;
    fd.num_min = 20;
    fd.num_max = 40;
    fd.num_mean = 30;
    fd.is_integer = true;
    fd.num_unique_values = 3;
    rt.field_descriptors[g_intern.intern("age")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 3, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["age"];
    EXPECT_EQ(field["type"], "integer");
    EXPECT_EQ(field["min"], 20);
    EXPECT_EQ(field["max"], 40);
    EXPECT_EQ(field["mean"], 30);
    EXPECT_EQ(field["is_integer"], true);
    EXPECT_EQ(field["unique_values"], 3);
}

TEST(SerializerTest, BooleanFieldStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 4;
    rt.field_union = autoschema::test::intern_fields({"active"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 4;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "boolean";
    fd.has_boolean_stats = true;
    fd.true_rate = 0.75;
    rt.field_descriptors[g_intern.intern("active")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 4, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["active"];
    EXPECT_EQ(field["type"], "boolean");
    EXPECT_DOUBLE_EQ(field["true_rate"].get<double>(), 0.75);
    EXPECT_FALSE(field.contains("min"));  // no number stats
}

TEST(SerializerTest, ArrayFieldStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 2;
    rt.field_union = autoschema::test::intern_fields({"tags"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "array";
    fd.has_array_stats = true;
    fd.length_min = 1;
    fd.length_max = 3;
    fd.length_mean = 2.0;
    fd.has_uniform_element_type = true;
    fd.uniform_element_type.is_primitive = true;
    fd.uniform_element_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("tags")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["tags"];
    EXPECT_EQ(field["type"], "array");
    EXPECT_EQ(field["length"]["min"], 1);
    EXPECT_EQ(field["length"]["max"], 3);
    EXPECT_DOUBLE_EQ(field["length"]["mean"].get<double>(), 2.0);
    EXPECT_EQ(field["element_type"], "string");
    EXPECT_FALSE(field.contains("element_types"));
}

TEST(SerializerTest, ArrayFieldWithMixedElementTypes) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 2;
    rt.field_union = autoschema::test::intern_fields({"data"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "array";
    fd.has_array_stats = true;
    fd.length_min = 2;
    fd.length_max = 2;
    fd.length_mean = 2.0;
    fd.has_uniform_element_type = false;

    TypeFrequency tf_str;
    tf_str.type_ref.is_primitive = true;
    tf_str.type_ref.primitive_name = "string";
    tf_str.frequency = 0.5;
    fd.mixed_element_types.push_back(tf_str);

    TypeFrequency tf_num;
    tf_num.type_ref.is_primitive = true;
    tf_num.type_ref.primitive_name = "number";
    tf_num.frequency = 0.5;
    fd.mixed_element_types.push_back(tf_num);

    rt.field_descriptors[g_intern.intern("data")] = fd;
    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["data"];
    EXPECT_FALSE(field.contains("element_type"));
    ASSERT_TRUE(field.contains("element_types"));
    EXPECT_EQ(field["element_types"].size(), 2u);
    EXPECT_EQ(field["element_types"][0]["type"], "string");
}

TEST(SerializerTest, ConfidenceSerializedWhenBelowOne) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 5;
    rt.field_union = autoschema::test::intern_fields({"a"}, g_intern);
    rt.confidence = 0.75;

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 5;
    fd.min_length = 1;
    fd.max_length = 3;
    fd.cardinality = Cardinality::unique;
    fd.sample_values = {"x"};
    rt.field_descriptors[g_intern.intern("a")] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    auto output = serializer.serialize(registry, 5, InputFormat::ndjson);

    // Confidence should appear in the type entry
    ASSERT_TRUE(output["types"][0].contains("confidence"));
    EXPECT_DOUBLE_EQ(output["types"][0]["confidence"].get<double>(), 0.75);
}

TEST(SerializerTest, ArrayFieldWithObjectElementTypeRef) {
    TypeRegistry registry;

    // Type 0: parent with "items" array pointing to type 1
    RegisteredType parent;
    parent.contexts.push_back(ContextPath());
    parent.count = 2;
    parent.field_union = autoschema::test::intern_fields({"items"}, g_intern);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "array";
    fd.has_array_stats = true;
    fd.length_min = 1;
    fd.length_max = 3;
    fd.length_mean = 2.0;
    fd.has_uniform_element_type = true;
    fd.uniform_element_type.is_primitive = false;
    fd.uniform_element_type.type_index = 1;
    parent.field_descriptors[g_intern.intern("items")] = fd;
    registry.add_type(std::move(parent));

    // Type 1: item
    RegisteredType child;
    child.contexts.push_back(ContextPath().child_field("items").child_element());
    child.count = 5;
    child.field_union = autoschema::test::intern_fields({"sku"}, g_intern);
    registry.add_type(std::move(child));

    Serializer serializer(g_intern);
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["items"];
    // element_type should be integer type ref, not "object" string
    EXPECT_EQ(field["element_type"], 1);
    EXPECT_FALSE(field.contains("element_types"));
}

TEST(SerializerTest, ConfidenceOmittedWhenOne) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 5;
    rt.field_union = {};
    rt.confidence = 1.0;
    registry.add_type(std::move(rt));

    Serializer serializer(g_intern);
    auto output = serializer.serialize(registry, 5, InputFormat::ndjson);

    // Confidence of 1.0 should be omitted
    EXPECT_FALSE(output["types"][0].contains("confidence"));
}
