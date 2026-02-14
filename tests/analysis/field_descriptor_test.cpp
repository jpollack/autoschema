// tests/analysis/field_descriptor_test.cpp
#include <gtest/gtest.h>
#include "analysis/type_registry.h"
#include "analysis/string_intern.h"

using autoschema::RegisteredType;
using autoschema::FieldDescriptor;
using autoschema::TypeRef;
using autoschema::TypeFrequency;
using autoschema::StringInternTable;

static StringInternTable g_intern;

TEST(FieldDescriptorTest, DefaultValues) {
    FieldDescriptor fd;
    EXPECT_DOUBLE_EQ(fd.presence, 0.0);
    EXPECT_EQ(fd.count, 0u);
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_TRUE(fd.format.empty());
    EXPECT_TRUE(fd.value_distribution.empty());
    EXPECT_TRUE(fd.sample_values.empty());
    EXPECT_FALSE(fd.has_string_stats);
    EXPECT_FALSE(fd.has_number_stats);
    EXPECT_FALSE(fd.has_boolean_stats);
    EXPECT_FALSE(fd.has_array_stats);
    EXPECT_DOUBLE_EQ(fd.true_rate, -1.0);
}

TEST(FieldDescriptorTest, TypeRefPrimitive) {
    TypeRef tr;
    tr.is_primitive = true;
    tr.primitive_name = "string";
    EXPECT_TRUE(tr.is_primitive);
    EXPECT_EQ(tr.primitive_name, "string");
}

TEST(FieldDescriptorTest, TypeRefIndex) {
    TypeRef tr;
    tr.is_primitive = false;
    tr.type_index = 3;
    EXPECT_FALSE(tr.is_primitive);
    EXPECT_EQ(tr.type_index, 3u);
}

TEST(FieldDescriptorTest, RegisteredTypeHasFieldDescriptors) {
    RegisteredType rt;
    uint32_t name_id = g_intern.intern("name");
    rt.field_descriptors[name_id] = FieldDescriptor{};
    rt.field_descriptors[name_id].presence = 1.0;
    rt.field_descriptors[name_id].count = 5;
    EXPECT_EQ(rt.field_descriptors.size(), 1u);
    EXPECT_DOUBLE_EQ(rt.field_descriptors.at(name_id).presence, 1.0);
    EXPECT_EQ(rt.field_descriptors.at(name_id).count, 5u);
}
