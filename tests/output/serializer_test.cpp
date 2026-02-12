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
