// tests/output/serializer_test.cpp
#include <gtest/gtest.h>
#include "output/serializer.h"
#include "analysis/type_registry.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>

using namespace autoschema;
using json = nlohmann::json;

TEST(SerializerTest, EmptyRegistryProducesValidStructure) {
    TypeRegistry registry;
    Serializer serializer;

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
    rt.field_union = {"type", "name"};
    // No field_descriptors yet — this test verifies type-level fields only
    registry.add_type(std::move(rt));

    Serializer serializer;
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
    rt.field_union = {"a"};
    registry.add_type(std::move(rt));

    Serializer serializer;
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
    rt.field_union = {"id"};
    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 10, InputFormat::ndjson);

    EXPECT_EQ(output["types"][0]["contexts"], json::array({"root", "root.orders[]"}));
}

TEST(SerializerTest, FieldWithUniformPrimitiveType) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 3;
    rt.field_union = {"name"};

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
    rt.field_descriptors["name"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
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
    parent.field_union = {"address"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = false;
    fd.uniform_type.type_index = 1;
    parent.field_descriptors["address"] = fd;
    registry.add_type(std::move(parent));

    // Type 1: address
    RegisteredType child;
    child.contexts.push_back(ContextPath().child_field("address"));
    child.count = 2;
    child.field_union = {"street"};
    registry.add_type(std::move(child));

    Serializer serializer;
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["address"];
    EXPECT_EQ(field["type"], 1);  // integer reference to type index
}

TEST(SerializerTest, FieldWithMixedTypes) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 4;
    rt.field_union = {"value"};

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
    rt.field_descriptors["value"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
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
    rt.field_union = {"status"};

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
    rt.field_descriptors["status"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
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
    rt.field_union = {"email"};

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
    rt.field_descriptors["email"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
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
    rt.field_union = {"id"};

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
    rt.field_descriptors["id"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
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
    rt.field_union = {"id"};
    registry.add_type(std::move(rt));

    Serializer serializer;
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
    rt0.field_union = {"name", "email"};
    rt0.discriminator = Discriminator{"type", "user"};
    registry.add_type(std::move(rt0));

    RegisteredType rt1;
    rt1.contexts.push_back(ContextPath());  // "root"
    rt1.count = 1;
    rt1.field_union = {"name", "tax_id"};
    rt1.discriminator = Discriminator{"type", "org"};
    registry.add_type(std::move(rt1));

    Serializer serializer;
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
    root_type.field_union = {"items"};
    registry.add_type(std::move(root_type));

    // Type 1: nested type (not at root)
    RegisteredType nested_type;
    nested_type.contexts.push_back(ContextPath().child_field("items").child_element());
    nested_type.count = 10;
    nested_type.field_union = {"sku"};
    registry.add_type(std::move(nested_type));

    Serializer serializer;
    json output = serializer.serialize(registry, 5, InputFormat::ndjson);

    // Only type 0 is at root -> singular
    EXPECT_EQ(output["root"]["type"], 0);
    EXPECT_EQ(output["root"]["count"], 5);

    // Both types in the types array
    EXPECT_EQ(output["types"].size(), 2u);
}
