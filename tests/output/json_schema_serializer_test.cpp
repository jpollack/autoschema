// tests/output/json_schema_serializer_test.cpp
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include "output/json_schema_serializer.h"
#include "analysis/type_registry.h"
#include "analysis/context_path.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"

using json = nlohmann::json;
using namespace autoschema;

static StringInternTable g_intern;

namespace {

// Build a ContextPath from a dot-separated string like "root", "root.address", "root.items"
ContextPath make_context(const std::string& path) {
    ContextPath cp;  // "root"
    if (path == "root" || path.empty()) return cp;
    // Skip "root." prefix
    std::string rest = path.substr(5);  // skip "root."
    size_t pos = 0;
    while (pos < rest.size()) {
        size_t dot = rest.find('.', pos);
        std::string segment = rest.substr(pos, dot - pos);
        // Check for [] suffix
        if (segment.size() >= 2 && segment.substr(segment.size() - 2) == "[]") {
            cp = cp.child_field(segment.substr(0, segment.size() - 2));
            cp = cp.child_element();
        } else {
            cp = cp.child_field(segment);
        }
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    return cp;
}

// Helper: create a simple RegisteredType with one context and no discriminator
RegisteredType make_simple_type(const std::string& context,
                                std::initializer_list<const char*> fields,
                                size_t count = 1) {
    RegisteredType rt;
    rt.contexts.push_back(make_context(context));
    rt.field_union = autoschema::test::intern_fields(fields, g_intern);
    rt.count = count;
    return rt;
}

} // namespace

TEST(JsonSchemaSerializerTest, EmptyRegistry) {
    TypeRegistry reg;
    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 0, InputFormat::empty);

    EXPECT_EQ(output["$schema"], "https://json-schema.org/draft/2020-12/schema");
    EXPECT_TRUE(output.contains("x-autoschema-meta"));
    EXPECT_EQ(output["x-autoschema-meta"]["total_records"], 0);
}

TEST(JsonSchemaSerializerTest, SingleTypeAllRequired) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name", "age"}, 10);

    FieldDescriptor fd_name;
    fd_name.presence = 1.0;
    fd_name.count = 10;
    fd_name.is_uniform_type = true;
    fd_name.uniform_type.is_primitive = true;
    fd_name.uniform_type.primitive_name = "string";
    fd_name.has_string_stats = true;
    fd_name.min_length = 3;
    fd_name.max_length = 10;
    rt.field_descriptors[g_intern.intern("name")] = fd_name;

    FieldDescriptor fd_age;
    fd_age.presence = 1.0;
    fd_age.count = 10;
    fd_age.is_uniform_type = true;
    fd_age.uniform_type.is_primitive = true;
    fd_age.uniform_type.primitive_name = "integer";
    fd_age.has_number_stats = true;
    fd_age.is_integer = true;
    fd_age.num_min = 18;
    fd_age.num_max = 65;
    rt.field_descriptors[g_intern.intern("age")] = fd_age;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 10, InputFormat::ndjson);

    ASSERT_TRUE(output.contains("$defs"));
    ASSERT_TRUE(output["$defs"].contains("root"));
    EXPECT_EQ(output["$ref"], "#/$defs/root");

    auto& schema = output["$defs"]["root"];
    EXPECT_EQ(schema["type"], "object");
    ASSERT_TRUE(schema.contains("required"));
    EXPECT_EQ(schema["required"].size(), 2u);
    EXPECT_EQ(schema["properties"]["name"]["type"], "string");
    EXPECT_EQ(schema["properties"]["name"]["minLength"], 3);
    EXPECT_EQ(schema["properties"]["name"]["maxLength"], 10);
    EXPECT_EQ(schema["properties"]["age"]["type"], "integer");
    EXPECT_EQ(schema["properties"]["age"]["minimum"], 18);
    EXPECT_EQ(schema["properties"]["age"]["maximum"], 65);
}

TEST(JsonSchemaSerializerTest, OptionalFieldNotRequired) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name", "phone"}, 10);

    FieldDescriptor fd_name;
    fd_name.presence = 1.0;
    fd_name.count = 10;
    fd_name.is_uniform_type = true;
    fd_name.uniform_type.is_primitive = true;
    fd_name.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd_name;

    FieldDescriptor fd_phone;
    fd_phone.presence = 0.5;
    fd_phone.count = 5;
    fd_phone.is_uniform_type = true;
    fd_phone.uniform_type.is_primitive = true;
    fd_phone.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("phone")] = fd_phone;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 10, InputFormat::ndjson);

    auto& required = output["$defs"]["root"]["required"];
    bool has_name = false, has_phone = false;
    for (const auto& r : required) {
        if (r == "name") has_name = true;
        if (r == "phone") has_phone = true;
    }
    EXPECT_TRUE(has_name);
    EXPECT_FALSE(has_phone);
}

TEST(JsonSchemaSerializerTest, BooleanField) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"active"}, 5);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "boolean";
    fd.has_boolean_stats = true;
    fd.true_rate = 0.6;
    rt.field_descriptors[g_intern.intern("active")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    EXPECT_EQ(output["$defs"]["root"]["properties"]["active"]["type"], "boolean");
}

TEST(JsonSchemaSerializerTest, NullableField) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"value"}, 10);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 7;  // 7 non-null + 3 null
    fd.is_uniform_type = false;
    TypeFrequency tf_str;
    tf_str.type_ref.is_primitive = true;
    tf_str.type_ref.primitive_name = "string";
    tf_str.frequency = 0.7;
    fd.mixed_types.push_back(tf_str);
    TypeFrequency tf_null;
    tf_null.type_ref.is_primitive = true;
    tf_null.type_ref.primitive_name = "null";
    tf_null.frequency = 0.3;
    fd.mixed_types.push_back(tf_null);
    rt.field_descriptors[g_intern.intern("value")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 10, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["value"];
    // Should be type array ["string", "null"]
    ASSERT_TRUE(prop.contains("type"));
    ASSERT_TRUE(prop["type"].is_array());
    EXPECT_EQ(prop["type"][0], "string");
    EXPECT_EQ(prop["type"][1], "null");
}

TEST(JsonSchemaSerializerTest, MixedNonNullTypes) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"data"}, 10);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 10;
    fd.is_uniform_type = false;
    TypeFrequency tf_str;
    tf_str.type_ref.is_primitive = true;
    tf_str.type_ref.primitive_name = "string";
    tf_str.frequency = 0.5;
    fd.mixed_types.push_back(tf_str);
    TypeFrequency tf_num;
    tf_num.type_ref.is_primitive = true;
    tf_num.type_ref.primitive_name = "number";
    tf_num.frequency = 0.5;
    fd.mixed_types.push_back(tf_num);
    rt.field_descriptors[g_intern.intern("data")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 10, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["data"];
    ASSERT_TRUE(prop.contains("oneOf"));
    EXPECT_EQ(prop["oneOf"].size(), 2u);
}

TEST(JsonSchemaSerializerTest, ObjectRefField) {
    TypeRegistry reg;

    // Type 0: root with a field "address" pointing to type 1
    RegisteredType rt_root = make_simple_type("root", {"name", "address"}, 5);
    FieldDescriptor fd_name;
    fd_name.presence = 1.0;
    fd_name.count = 5;
    fd_name.is_uniform_type = true;
    fd_name.uniform_type.is_primitive = true;
    fd_name.uniform_type.primitive_name = "string";
    rt_root.field_descriptors[g_intern.intern("name")] = fd_name;

    FieldDescriptor fd_addr;
    fd_addr.presence = 1.0;
    fd_addr.count = 5;
    fd_addr.is_uniform_type = true;
    fd_addr.uniform_type.is_primitive = false;
    fd_addr.uniform_type.type_index = 1;
    rt_root.field_descriptors[g_intern.intern("address")] = fd_addr;

    reg.add_type(std::move(rt_root));

    // Type 1: address
    RegisteredType rt_addr = make_simple_type("root.address", {"city", "zip"}, 5);
    FieldDescriptor fd_city;
    fd_city.presence = 1.0;
    fd_city.count = 5;
    fd_city.is_uniform_type = true;
    fd_city.uniform_type.is_primitive = true;
    fd_city.uniform_type.primitive_name = "string";
    rt_addr.field_descriptors[g_intern.intern("city")] = fd_city;
    rt_addr.field_descriptors[g_intern.intern("zip")] = fd_city;

    reg.add_type(std::move(rt_addr));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    EXPECT_EQ(output["$defs"]["root"]["properties"]["address"]["$ref"], "#/$defs/address");
}

TEST(JsonSchemaSerializerTest, DiscriminatorConst) {
    TypeRegistry reg;

    // Type 0: org
    RegisteredType rt_org = make_simple_type("root", {"type", "name"}, 2);
    rt_org.discriminator = Discriminator{"type", "org"};
    FieldDescriptor fd_type;
    fd_type.presence = 1.0;
    fd_type.count = 2;
    fd_type.is_uniform_type = true;
    fd_type.uniform_type.is_primitive = true;
    fd_type.uniform_type.primitive_name = "string";
    fd_type.has_string_stats = true;
    fd_type.cardinality = Cardinality::constant;
    fd_type.value_distribution["org"] = 1.0;
    rt_org.field_descriptors[g_intern.intern("type")] = fd_type;
    FieldDescriptor fd_name;
    fd_name.presence = 1.0;
    fd_name.count = 2;
    fd_name.is_uniform_type = true;
    fd_name.uniform_type.is_primitive = true;
    fd_name.uniform_type.primitive_name = "string";
    rt_org.field_descriptors[g_intern.intern("name")] = fd_name;
    reg.add_type(std::move(rt_org));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 2, InputFormat::ndjson);

    // Discriminator field should have const
    EXPECT_EQ(output["$defs"]["org"]["properties"]["type"]["const"], "org");
}

TEST(JsonSchemaSerializerTest, MultipleRootTypesOneOf) {
    TypeRegistry reg;

    RegisteredType rt0 = make_simple_type("root", {"type", "name"}, 2);
    rt0.discriminator = Discriminator{"type", "user"};
    FieldDescriptor fd0;
    fd0.presence = 1.0;
    fd0.count = 2;
    fd0.is_uniform_type = true;
    fd0.uniform_type.is_primitive = true;
    fd0.uniform_type.primitive_name = "string";
    rt0.field_descriptors[g_intern.intern("type")] = fd0;
    rt0.field_descriptors[g_intern.intern("name")] = fd0;
    reg.add_type(std::move(rt0));

    RegisteredType rt1 = make_simple_type("root", {"type", "id"}, 3);
    rt1.discriminator = Discriminator{"type", "org"};
    FieldDescriptor fd1;
    fd1.presence = 1.0;
    fd1.count = 3;
    fd1.is_uniform_type = true;
    fd1.uniform_type.is_primitive = true;
    fd1.uniform_type.primitive_name = "string";
    rt1.field_descriptors[g_intern.intern("type")] = fd1;
    rt1.field_descriptors[g_intern.intern("id")] = fd1;
    reg.add_type(std::move(rt1));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    ASSERT_TRUE(output.contains("oneOf"));
    EXPECT_EQ(output["oneOf"].size(), 2u);
    EXPECT_EQ(output["oneOf"][0]["$ref"], "#/$defs/user");
    EXPECT_EQ(output["oneOf"][1]["$ref"], "#/$defs/org");
    EXPECT_EQ(output["x-autoschema-discriminator"]["propertyName"], "type");
}

TEST(JsonSchemaSerializerTest, SingleRootTypeDirectRef) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 1);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 1;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 1, InputFormat::ndjson);

    EXPECT_TRUE(output.contains("$ref"));
    EXPECT_EQ(output["$ref"], "#/$defs/root");
    EXPECT_FALSE(output.contains("oneOf"));
}

TEST(JsonSchemaSerializerTest, ExtensionsDisabled) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 1);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 1;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaConfig config;
    config.extensions = false;
    JsonSchemaSerializer js(g_intern, config);
    json output = js.serialize(reg, 1, InputFormat::ndjson);

    EXPECT_FALSE(output.contains("x-autoschema-meta"));
    EXPECT_FALSE(output["$defs"]["root"].contains("x-autoschema"));
}

TEST(JsonSchemaSerializerTest, AdditionalPropertiesFalse) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 1);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 1;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaConfig config;
    config.additional_properties = false;
    JsonSchemaSerializer js(g_intern, config);
    json output = js.serialize(reg, 1, InputFormat::ndjson);

    EXPECT_EQ(output["$defs"]["root"]["additionalProperties"], false);
}

TEST(JsonSchemaSerializerTest, CategoricalEnum) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"status"}, 100);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 100;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::categorical;
    fd.value_distribution["active"] = 0.5;
    fd.value_distribution["inactive"] = 0.3;
    fd.value_distribution["pending"] = 0.2;
    rt.field_descriptors[g_intern.intern("status")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 100, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["status"];
    ASSERT_TRUE(prop.contains("enum"));
    EXPECT_EQ(prop["enum"].size(), 3u);
}

TEST(JsonSchemaSerializerTest, StringFormatMapping) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"email_field"}, 5);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.format = "email";
    rt.field_descriptors[g_intern.intern("email_field")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    EXPECT_EQ(output["$defs"]["root"]["properties"]["email_field"]["format"], "email");
}

TEST(JsonSchemaSerializerTest, ArrayUniformItems) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"tags"}, 5);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "array";
    fd.has_array_stats = true;
    fd.length_min = 1;
    fd.length_max = 5;
    fd.has_uniform_element_type = true;
    fd.uniform_element_type.is_primitive = true;
    fd.uniform_element_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("tags")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["tags"];
    EXPECT_EQ(prop["type"], "array");
    EXPECT_EQ(prop["minItems"], 1);
    EXPECT_EQ(prop["maxItems"], 5);
    EXPECT_EQ(prop["items"]["type"], "string");
}

TEST(JsonSchemaSerializerTest, ArrayMixedItems) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"data"}, 5);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "array";
    fd.has_array_stats = true;
    fd.length_min = 1;
    fd.length_max = 3;
    fd.has_uniform_element_type = false;
    TypeFrequency tf_str;
    tf_str.type_ref.is_primitive = true;
    tf_str.type_ref.primitive_name = "string";
    tf_str.frequency = 0.6;
    fd.mixed_element_types.push_back(tf_str);
    TypeFrequency tf_num;
    tf_num.type_ref.is_primitive = true;
    tf_num.type_ref.primitive_name = "number";
    tf_num.frequency = 0.4;
    fd.mixed_element_types.push_back(tf_num);
    rt.field_descriptors[g_intern.intern("data")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["data"];
    EXPECT_EQ(prop["type"], "array");
    ASSERT_TRUE(prop["items"].contains("anyOf"));
    EXPECT_EQ(prop["items"]["anyOf"].size(), 2u);
}

TEST(JsonSchemaSerializerTest, TypeNameCollisionResolution) {
    TypeRegistry reg;

    // Two types both with context "root.items" but different discriminators
    RegisteredType rt0 = make_simple_type("root.items", {"name"}, 3);
    FieldDescriptor fd0;
    fd0.presence = 1.0;
    fd0.count = 3;
    fd0.is_uniform_type = true;
    fd0.uniform_type.is_primitive = true;
    fd0.uniform_type.primitive_name = "string";
    rt0.field_descriptors[g_intern.intern("name")] = fd0;
    reg.add_type(std::move(rt0));

    RegisteredType rt1 = make_simple_type("root.items", {"value"}, 2);
    FieldDescriptor fd1;
    fd1.presence = 1.0;
    fd1.count = 2;
    fd1.is_uniform_type = true;
    fd1.uniform_type.is_primitive = true;
    fd1.uniform_type.primitive_name = "number";
    rt1.field_descriptors[g_intern.intern("value")] = fd1;
    reg.add_type(std::move(rt1));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // Both should have unique names (items_0, items_1)
    ASSERT_TRUE(output.contains("$defs"));
    EXPECT_EQ(output["$defs"].size(), 2u);
    EXPECT_TRUE(output["$defs"].contains("items_0"));
    EXPECT_TRUE(output["$defs"].contains("items_1"));
}

TEST(JsonSchemaSerializerTest, NullType) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"deleted_at"}, 5);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 0;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "null";
    rt.field_descriptors[g_intern.intern("deleted_at")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    EXPECT_EQ(output["$defs"]["root"]["properties"]["deleted_at"]["type"], "null");
}

TEST(JsonSchemaSerializerTest, NumberField) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"score"}, 5);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "number";
    fd.has_number_stats = true;
    fd.num_min = 0.5;
    fd.num_max = 99.9;
    fd.is_integer = false;
    rt.field_descriptors[g_intern.intern("score")] = fd;

    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["score"];
    EXPECT_EQ(prop["type"], "number");
    EXPECT_DOUBLE_EQ(prop["minimum"].get<double>(), 0.5);
    EXPECT_DOUBLE_EQ(prop["maximum"].get<double>(), 99.9);
}

TEST(JsonSchemaSerializerTest, RequiredThresholdConfigurable) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name", "phone"}, 10);

    FieldDescriptor fd_name;
    fd_name.presence = 0.8;
    fd_name.count = 8;
    fd_name.is_uniform_type = true;
    fd_name.uniform_type.is_primitive = true;
    fd_name.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd_name;

    FieldDescriptor fd_phone;
    fd_phone.presence = 0.7;
    fd_phone.count = 7;
    fd_phone.is_uniform_type = true;
    fd_phone.uniform_type.is_primitive = true;
    fd_phone.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("phone")] = fd_phone;

    reg.add_type(std::move(rt));

    // With threshold 0.75, "name" (0.8) should be required but not "phone" (0.7)
    JsonSchemaConfig config;
    config.required_threshold = 0.75;
    JsonSchemaSerializer js(g_intern, config);
    json output = js.serialize(reg, 10, InputFormat::ndjson);

    auto& required = output["$defs"]["root"]["required"];
    bool has_name = false, has_phone = false;
    for (const auto& r : required) {
        if (r == "name") has_name = true;
        if (r == "phone") has_phone = true;
    }
    EXPECT_TRUE(has_name);
    EXPECT_FALSE(has_phone);
}

TEST(JsonSchemaSerializerTest, ArrayWithObjectElementRef) {
    TypeRegistry reg;

    // Type 0: root with "items" array containing objects of type 1
    RegisteredType rt_root = make_simple_type("root", {"name", "items"}, 5);
    FieldDescriptor fd_name;
    fd_name.presence = 1.0;
    fd_name.count = 5;
    fd_name.is_uniform_type = true;
    fd_name.uniform_type.is_primitive = true;
    fd_name.uniform_type.primitive_name = "string";
    rt_root.field_descriptors[g_intern.intern("name")] = fd_name;

    FieldDescriptor fd_items;
    fd_items.presence = 1.0;
    fd_items.count = 5;
    fd_items.is_uniform_type = true;
    fd_items.uniform_type.is_primitive = true;
    fd_items.uniform_type.primitive_name = "array";
    fd_items.has_array_stats = true;
    fd_items.length_min = 1;
    fd_items.length_max = 5;
    fd_items.has_uniform_element_type = true;
    fd_items.uniform_element_type.is_primitive = false;
    fd_items.uniform_element_type.type_index = 1;
    rt_root.field_descriptors[g_intern.intern("items")] = fd_items;

    reg.add_type(std::move(rt_root));

    // Type 1: item
    RegisteredType rt_item = make_simple_type("root.items[]", {"sku", "qty"}, 10);
    FieldDescriptor fd_sku;
    fd_sku.presence = 1.0;
    fd_sku.count = 10;
    fd_sku.is_uniform_type = true;
    fd_sku.uniform_type.is_primitive = true;
    fd_sku.uniform_type.primitive_name = "string";
    rt_item.field_descriptors[g_intern.intern("sku")] = fd_sku;
    FieldDescriptor fd_qty;
    fd_qty.presence = 1.0;
    fd_qty.count = 10;
    fd_qty.is_uniform_type = true;
    fd_qty.uniform_type.is_primitive = true;
    fd_qty.uniform_type.primitive_name = "integer";
    fd_qty.has_number_stats = true;
    fd_qty.is_integer = true;
    fd_qty.num_min = 1;
    fd_qty.num_max = 10;
    rt_item.field_descriptors[g_intern.intern("qty")] = fd_qty;

    reg.add_type(std::move(rt_item));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // The items field should have items: { $ref: "#/$defs/items" }
    auto& prop = output["$defs"]["root"]["properties"]["items"];
    EXPECT_EQ(prop["type"], "array");
    ASSERT_TRUE(prop.contains("items"));
    EXPECT_EQ(prop["items"]["$ref"], "#/$defs/items");
}

TEST(JsonSchemaSerializerTest, TitleFromDiscriminatorValue) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 5);
    rt.discriminator = Discriminator{"type", "user_profile"};
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // Title should be capitalized: "User_profile"
    EXPECT_EQ(output["$defs"]["user_profile"]["title"], "User_profile");
}

TEST(JsonSchemaSerializerTest, TitleFromContextPath) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root.address", {"city"}, 3);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("city")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 3, InputFormat::ndjson);

    EXPECT_EQ(output["$defs"]["address"]["title"], "Address");
}

TEST(JsonSchemaSerializerTest, TitleAlwaysPresentEvenWithoutExtensions) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 1);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 1;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaConfig config;
    config.extensions = false;
    JsonSchemaSerializer js(g_intern, config);
    json output = js.serialize(reg, 1, InputFormat::ndjson);

    // title is a standard property, should always be present
    EXPECT_TRUE(output["$defs"]["root"].contains("title"));
    EXPECT_EQ(output["$defs"]["root"]["title"], "Root");
}

TEST(JsonSchemaSerializerTest, DescriptionWithDiscriminator) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"age", "name", "type"}, 100);
    rt.discriminator = Discriminator{"type", "user"};
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 100;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("age")] = fd;
    rt.field_descriptors[g_intern.intern("name")] = fd;
    rt.field_descriptors[g_intern.intern("type")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 100, InputFormat::ndjson);

    auto desc = output["$defs"]["user"]["description"].get<std::string>();
    // Should mention count and discriminator
    EXPECT_NE(desc.find("100 records"), std::string::npos);
    EXPECT_NE(desc.find("type=user"), std::string::npos);
    // Fields should be listed alphabetically
    EXPECT_NE(desc.find("age, name, type"), std::string::npos);
}

TEST(JsonSchemaSerializerTest, DescriptionWithoutDiscriminator) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"city", "zip"}, 50);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 50;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("city")] = fd;
    rt.field_descriptors[g_intern.intern("zip")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 50, InputFormat::ndjson);

    auto desc = output["$defs"]["root"]["description"].get<std::string>();
    EXPECT_NE(desc.find("50 records"), std::string::npos);
    EXPECT_NE(desc.find("city, zip"), std::string::npos);
    // Should NOT have discriminator mention
    EXPECT_EQ(desc.find("type="), std::string::npos);
}

TEST(JsonSchemaSerializerTest, ArrayWithMixedElementRefs) {
    TypeRegistry reg;

    // Type 0: root with "data" array containing mixed object types
    RegisteredType rt_root = make_simple_type("root", {"data"}, 5);
    FieldDescriptor fd_data;
    fd_data.presence = 1.0;
    fd_data.count = 5;
    fd_data.is_uniform_type = true;
    fd_data.uniform_type.is_primitive = true;
    fd_data.uniform_type.primitive_name = "array";
    fd_data.has_array_stats = true;
    fd_data.length_min = 1;
    fd_data.length_max = 3;
    fd_data.has_uniform_element_type = false;

    TypeFrequency tf1;
    tf1.type_ref.is_primitive = false;
    tf1.type_ref.type_index = 1;
    tf1.frequency = 0.6;
    fd_data.mixed_element_types.push_back(tf1);

    TypeFrequency tf2;
    tf2.type_ref.is_primitive = true;
    tf2.type_ref.primitive_name = "string";
    tf2.frequency = 0.4;
    fd_data.mixed_element_types.push_back(tf2);

    rt_root.field_descriptors[g_intern.intern("data")] = fd_data;
    reg.add_type(std::move(rt_root));

    // Type 1: item
    RegisteredType rt_item = make_simple_type("root.data[]", {"id"}, 3);
    FieldDescriptor fd_id;
    fd_id.presence = 1.0;
    fd_id.count = 3;
    fd_id.is_uniform_type = true;
    fd_id.uniform_type.is_primitive = true;
    fd_id.uniform_type.primitive_name = "string";
    rt_item.field_descriptors[g_intern.intern("id")] = fd_id;
    reg.add_type(std::move(rt_item));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // The data field should have items: { anyOf: [{$ref: "#/$defs/data"}, {type: "string"}] }
    auto& prop = output["$defs"]["root"]["properties"]["data"];
    EXPECT_EQ(prop["type"], "array");
    ASSERT_TRUE(prop["items"].contains("anyOf"));
    EXPECT_EQ(prop["items"]["anyOf"].size(), 2u);
    EXPECT_EQ(prop["items"]["anyOf"][0]["$ref"], "#/$defs/data");
    EXPECT_EQ(prop["items"]["anyOf"][1]["type"], "string");
}

TEST(JsonSchemaSerializerTest, EnumValuesSorted) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"color"}, 30);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 30;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::categorical;
    // Insert in non-alphabetical order
    fd.value_distribution["red"] = 0.5;
    fd.value_distribution["blue"] = 0.3;
    fd.value_distribution["green"] = 0.2;
    rt.field_descriptors[g_intern.intern("color")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 30, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["color"];
    ASSERT_TRUE(prop.contains("enum"));
    EXPECT_EQ(prop["enum"].size(), 3u);
    // std::map sorts keys, so enum should be alphabetical
    EXPECT_EQ(prop["enum"][0], "blue");
    EXPECT_EQ(prop["enum"][1], "green");
    EXPECT_EQ(prop["enum"][2], "red");
}

TEST(JsonSchemaSerializerTest, ConstantStringGetsConst) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"version"}, 10);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 10;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::constant;
    fd.value_distribution["v2"] = 1.0;
    rt.field_descriptors[g_intern.intern("version")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 10, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["version"];
    EXPECT_EQ(prop["const"], "v2");
    EXPECT_FALSE(prop.contains("enum"));
}

TEST(JsonSchemaSerializerTest, OpenAPIDiscriminatorMapping) {
    TypeRegistry reg;

    // Type 0: user
    RegisteredType rt0 = make_simple_type("root", {"type", "name"}, 3);
    rt0.discriminator = Discriminator{"type", "user"};
    FieldDescriptor fd0;
    fd0.presence = 1.0;
    fd0.count = 3;
    fd0.is_uniform_type = true;
    fd0.uniform_type.is_primitive = true;
    fd0.uniform_type.primitive_name = "string";
    rt0.field_descriptors[g_intern.intern("type")] = fd0;
    rt0.field_descriptors[g_intern.intern("name")] = fd0;
    reg.add_type(std::move(rt0));

    // Type 1: org
    RegisteredType rt1 = make_simple_type("root", {"type", "id"}, 2);
    rt1.discriminator = Discriminator{"type", "org"};
    FieldDescriptor fd1;
    fd1.presence = 1.0;
    fd1.count = 2;
    fd1.is_uniform_type = true;
    fd1.uniform_type.is_primitive = true;
    fd1.uniform_type.primitive_name = "string";
    rt1.field_descriptors[g_intern.intern("type")] = fd1;
    rt1.field_descriptors[g_intern.intern("id")] = fd1;
    reg.add_type(std::move(rt1));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // Standard OpenAPI discriminator
    ASSERT_TRUE(output.contains("discriminator"));
    EXPECT_EQ(output["discriminator"]["propertyName"], "type");
    ASSERT_TRUE(output["discriminator"].contains("mapping"));
    EXPECT_EQ(output["discriminator"]["mapping"]["user"], "#/$defs/user");
    EXPECT_EQ(output["discriminator"]["mapping"]["org"], "#/$defs/org");

    // x-autoschema-discriminator still present (backward compat)
    EXPECT_TRUE(output.contains("x-autoschema-discriminator"));
}

TEST(JsonSchemaSerializerTest, NoDiscriminatorWhenSingleRootType) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 1);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 1;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 1, InputFormat::ndjson);

    EXPECT_FALSE(output.contains("discriminator"));
}

TEST(JsonSchemaSerializerTest, NoDiscriminatorWhenDifferentFields) {
    // If root types don't share the same discriminator field, no discriminator object
    TypeRegistry reg;

    RegisteredType rt0 = make_simple_type("root", {"kind", "name"}, 3);
    rt0.discriminator = Discriminator{"kind", "user"};
    FieldDescriptor fd0;
    fd0.presence = 1.0;
    fd0.count = 3;
    fd0.is_uniform_type = true;
    fd0.uniform_type.is_primitive = true;
    fd0.uniform_type.primitive_name = "string";
    rt0.field_descriptors[g_intern.intern("kind")] = fd0;
    rt0.field_descriptors[g_intern.intern("name")] = fd0;
    reg.add_type(std::move(rt0));

    RegisteredType rt1 = make_simple_type("root", {"category", "id"}, 2);
    rt1.discriminator = Discriminator{"category", "org"};
    FieldDescriptor fd1;
    fd1.presence = 1.0;
    fd1.count = 2;
    fd1.is_uniform_type = true;
    fd1.uniform_type.is_primitive = true;
    fd1.uniform_type.primitive_name = "string";
    rt1.field_descriptors[g_intern.intern("category")] = fd1;
    rt1.field_descriptors[g_intern.intern("id")] = fd1;
    reg.add_type(std::move(rt1));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // Different discriminator fields → no discriminator object
    EXPECT_FALSE(output.contains("discriminator"));
}

TEST(JsonSchemaSerializerTest, MultiTypeFieldRef_OneOfWithRefs) {
    // A field with mixed_types pointing to multiple child types should produce oneOf with $refs
    TypeRegistry reg;

    // Type 0: root with "payload" field
    RegisteredType rt_root = make_simple_type("root", {"payload"}, 5);
    FieldDescriptor fd_payload;
    fd_payload.presence = 1.0;
    fd_payload.count = 5;
    fd_payload.is_uniform_type = false;
    TypeFrequency tf1;
    tf1.type_ref.is_primitive = false;
    tf1.type_ref.type_index = 1;
    tf1.frequency = 0.6;
    fd_payload.mixed_types.push_back(tf1);
    TypeFrequency tf2;
    tf2.type_ref.is_primitive = false;
    tf2.type_ref.type_index = 2;
    tf2.frequency = 0.4;
    fd_payload.mixed_types.push_back(tf2);
    rt_root.field_descriptors[g_intern.intern("payload")] = fd_payload;
    reg.add_type(std::move(rt_root));

    // Type 1: metric
    RegisteredType rt_metric = make_simple_type("root.payload", {"kind", "value"}, 3);
    rt_metric.discriminator = Discriminator{"kind", "metric"};
    FieldDescriptor fd_metric;
    fd_metric.presence = 1.0;
    fd_metric.count = 3;
    fd_metric.is_uniform_type = true;
    fd_metric.uniform_type.is_primitive = true;
    fd_metric.uniform_type.primitive_name = "string";
    rt_metric.field_descriptors[g_intern.intern("kind")] = fd_metric;
    rt_metric.field_descriptors[g_intern.intern("value")] = fd_metric;
    reg.add_type(std::move(rt_metric));

    // Type 2: event
    RegisteredType rt_event = make_simple_type("root.payload", {"kind", "source"}, 2);
    rt_event.discriminator = Discriminator{"kind", "event"};
    FieldDescriptor fd_event;
    fd_event.presence = 1.0;
    fd_event.count = 2;
    fd_event.is_uniform_type = true;
    fd_event.uniform_type.is_primitive = true;
    fd_event.uniform_type.primitive_name = "string";
    rt_event.field_descriptors[g_intern.intern("kind")] = fd_event;
    rt_event.field_descriptors[g_intern.intern("source")] = fd_event;
    reg.add_type(std::move(rt_event));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // payload property should have oneOf with $refs
    auto& prop = output["$defs"]["root"]["properties"]["payload"];
    ASSERT_TRUE(prop.contains("oneOf")) << "Multi-type field should use oneOf, got: " << prop.dump();
    EXPECT_EQ(prop["oneOf"].size(), 2u);
    EXPECT_TRUE(prop["oneOf"][0].contains("$ref"));
    EXPECT_TRUE(prop["oneOf"][1].contains("$ref"));
}

TEST(JsonSchemaSerializerTest, BareObjectField_ProducesTypeObject) {
    // A field typed "object" without a type ref should produce {"type": "object"}, not null
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"metadata"}, 5);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "object";
    rt.field_descriptors[g_intern.intern("metadata")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["metadata"];
    EXPECT_EQ(prop["type"], "object") << "Bare object field should produce {\"type\": \"object\"}, got: " << prop.dump();
}
