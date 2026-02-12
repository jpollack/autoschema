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
