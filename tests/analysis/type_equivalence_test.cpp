// tests/analysis/type_equivalence_test.cpp
#include <gtest/gtest.h>
#include "analysis/type_equivalence.h"
#include "analysis/type_cluster.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"

using autoschema::IndexCluster;
using autoschema::Discriminator;
using autoschema::types_are_equivalent;

static IndexCluster make_cluster(std::vector<uint32_t> fields,
                                  std::optional<Discriminator> disc = std::nullopt) {
    IndexCluster ic;
    ic.field_union = std::move(fields);
    ic.discriminator = std::move(disc);
    return ic;
}

TEST(TypeEquivalenceTest, IdenticalFieldSetsAreEquivalent) {
    autoschema::StringInternTable intern;
    auto a = make_cluster(autoschema::test::intern_fields({"name", "email", "age"}, intern));
    auto b = make_cluster(autoschema::test::intern_fields({"name", "email", "age"}, intern));
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, HighOverlapIsEquivalent) {
    // 10 shared, 1 extra => union=11, intersection=10, J=10/11=0.909 > 0.9
    autoschema::StringInternTable intern;
    auto a = make_cluster(autoschema::test::intern_fields({"f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10"}, intern));
    auto b = make_cluster(autoschema::test::intern_fields({"f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "extra"}, intern));
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, LowOverlapNotEquivalent) {
    autoschema::StringInternTable intern;
    auto a = make_cluster(autoschema::test::intern_fields({"name", "email", "age"}, intern));
    auto b = make_cluster(autoschema::test::intern_fields({"tax_id", "employee_count", "revenue"}, intern));
    EXPECT_FALSE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, ModerateOverlapNotEquivalent) {
    // 2 shared out of 4 total => J = 2/4 = 0.5 < 0.9
    autoschema::StringInternTable intern;
    auto a = make_cluster(autoschema::test::intern_fields({"name", "email", "age"}, intern));
    auto b = make_cluster(autoschema::test::intern_fields({"name", "email", "phone"}, intern));
    EXPECT_FALSE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, SameDiscriminatorFieldAreEquivalent) {
    autoschema::StringInternTable intern;
    auto a = make_cluster(autoschema::test::intern_fields({"type", "name", "email"}, intern),
                           Discriminator{"type", "user"});
    auto b = make_cluster(autoschema::test::intern_fields({"type", "name", "email"}, intern),
                           Discriminator{"type", "admin"});
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, DifferentDiscriminatorFieldNotEquivalent) {
    autoschema::StringInternTable intern;
    auto a = make_cluster(autoschema::test::intern_fields({"type", "kind", "name", "email"}, intern),
                           Discriminator{"type", "user"});
    auto b = make_cluster(autoschema::test::intern_fields({"type", "kind", "name", "email"}, intern),
                           Discriminator{"kind", "admin"});
    EXPECT_FALSE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, OneHasDiscriminatorOtherDoesNot) {
    // One has a discriminator, the other doesn't — still equivalent if fields match
    autoschema::StringInternTable intern;
    auto a = make_cluster(autoschema::test::intern_fields({"type", "name", "email"}, intern),
                           Discriminator{"type", "user"});
    auto b = make_cluster(autoschema::test::intern_fields({"type", "name", "email"}, intern));
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, EmptyFieldSetsAreEquivalent) {
    auto a = make_cluster({});
    auto b = make_cluster({});
    EXPECT_TRUE(types_are_equivalent(a, b));
}
