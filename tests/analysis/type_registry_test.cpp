// tests/analysis/type_registry_test.cpp
#include <gtest/gtest.h>
#include "analysis/type_registry.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"

using autoschema::TypeRegistry;
using autoschema::RegisteredType;
using autoschema::ContextPath;
using autoschema::ObjectObservation;
using autoschema::Discriminator;

static autoschema::StringInternTable g_intern;

TEST(TypeRegistryTest, EmptyRegistry) {
    TypeRegistry reg;
    EXPECT_EQ(reg.size(), 0u);
    EXPECT_TRUE(reg.types().empty());
}

TEST(TypeRegistryTest, AddTypeAssignsIndex) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.index = 0;
    rt.contexts.push_back(ContextPath{});
    rt.count = 5;
    rt.field_union = autoschema::test::intern_fields({"name", "email"}, g_intern);
    size_t idx = reg.add_type(std::move(rt));
    EXPECT_EQ(idx, 0u);
    EXPECT_EQ(reg.size(), 1u);
    EXPECT_EQ(reg.at(0).count, 5u);
}

TEST(TypeRegistryTest, MultipleTypesGetSequentialIndices) {
    TypeRegistry reg;

    RegisteredType rt1;
    rt1.index = 0;
    rt1.count = 10;
    rt1.field_union = autoschema::test::intern_fields({"name", "email"}, g_intern);

    RegisteredType rt2;
    rt2.index = 0;
    rt2.count = 20;
    rt2.field_union = autoschema::test::intern_fields({"tax_id", "revenue"}, g_intern);

    size_t idx1 = reg.add_type(std::move(rt1));
    size_t idx2 = reg.add_type(std::move(rt2));
    EXPECT_EQ(idx1, 0u);
    EXPECT_EQ(idx2, 1u);
    EXPECT_EQ(reg.size(), 2u);
    EXPECT_EQ(reg.at(0).count, 10u);
    EXPECT_EQ(reg.at(1).count, 20u);
}

TEST(TypeRegistryTest, MutableAccess) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.index = 0;
    rt.count = 5;
    reg.add_type(std::move(rt));
    reg.at_mut(0).count = 99;
    EXPECT_EQ(reg.at(0).count, 99u);
}

TEST(TypeRegistryTest, FieldTypeRefs) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.index = 0;
    rt.count = 5;
    rt.field_type_refs[g_intern.intern("address")] = {1};
    rt.field_type_refs[g_intern.intern("billing")] = {2};
    reg.add_type(std::move(rt));
    ASSERT_EQ(reg.at(0).field_type_refs.at(g_intern.find("address")).size(), 1u);
    EXPECT_EQ(reg.at(0).field_type_refs.at(g_intern.find("address"))[0], 1u);
    ASSERT_EQ(reg.at(0).field_type_refs.at(g_intern.find("billing")).size(), 1u);
    EXPECT_EQ(reg.at(0).field_type_refs.at(g_intern.find("billing"))[0], 2u);
}

TEST(TypeRegistryTest, TypeWithDiscriminator) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.index = 0;
    rt.count = 3;
    rt.discriminator = Discriminator{"type", "user"};
    reg.add_type(std::move(rt));
    EXPECT_TRUE(reg.at(0).discriminator.has_value());
    EXPECT_EQ(reg.at(0).discriminator->field, "type");
    EXPECT_EQ(reg.at(0).discriminator->value, "user");
}

TEST(TypeRegistryTest, RegisteredTypeHasConfidenceField) {
    autoschema::RegisteredType rt;
    // Default confidence should be 1.0 (high confidence)
    EXPECT_DOUBLE_EQ(rt.confidence, 1.0);

    rt.confidence = 0.75;
    EXPECT_DOUBLE_EQ(rt.confidence, 0.75);
}

TEST(TypeRegistryTest, TypeWithMultipleContexts) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.index = 0;
    rt.count = 10;
    rt.contexts.push_back(ContextPath{});
    rt.contexts.push_back(ContextPath{}.child_field("items").child_element());
    reg.add_type(std::move(rt));
    EXPECT_EQ(reg.at(0).contexts.size(), 2u);
    EXPECT_EQ(reg.at(0).contexts[0].str(), "root");
    EXPECT_EQ(reg.at(0).contexts[1].str(), "root.items[]");
}

TEST(TypeRegistryTest, ClearObjectsEmptiesAllObjectVectors) {
    TypeRegistry reg;

    // Stable storage for ObjectObservation objects
    std::vector<ObjectObservation> owned1(2);
    owned1[0] = autoschema::test::make_obs(nlohmann::json::parse(R"({"name":"Alice","email":"alice@example.com"})"), g_intern);
    owned1[1] = owned1[0];

    std::vector<ObjectObservation> owned2(1);
    owned2[0] = autoschema::test::make_obs(nlohmann::json::parse(R"({"id":"123"})"), g_intern);

    // Add two types with object pointers
    RegisteredType rt1;
    rt1.index = 0;
    rt1.count = 2;
    rt1.field_union = autoschema::test::intern_fields({"name", "email"}, g_intern);
    rt1.object_ptrs = {&owned1[0], &owned1[1]};
    reg.add_type(std::move(rt1));

    RegisteredType rt2;
    rt2.index = 0;
    rt2.count = 1;
    rt2.field_union = autoschema::test::intern_fields({"id"}, g_intern);
    rt2.object_ptrs = {&owned2[0]};
    reg.add_type(std::move(rt2));

    // Verify object_ptrs exist
    EXPECT_EQ(reg.at(0).object_ptrs.size(), 2u);
    EXPECT_EQ(reg.at(1).object_ptrs.size(), 1u);

    // Clear objects
    reg.clear_objects();

    // Verify object_ptrs are cleared
    EXPECT_TRUE(reg.at(0).object_ptrs.empty());
    EXPECT_TRUE(reg.at(1).object_ptrs.empty());
    EXPECT_EQ(reg.at(0).object_ptrs.capacity(), 0u);
    EXPECT_EQ(reg.at(1).object_ptrs.capacity(), 0u);

    // Verify other fields are preserved
    EXPECT_EQ(reg.at(0).count, 2u);
    EXPECT_EQ(reg.at(0).field_union.size(), 2u);
    EXPECT_EQ(reg.at(1).count, 1u);
    EXPECT_EQ(reg.at(1).field_union.size(), 1u);
}
