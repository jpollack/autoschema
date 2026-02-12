// tests/analysis/type_equivalence_test.cpp
#include <gtest/gtest.h>
#include "analysis/type_equivalence.h"
#include "analysis/type_cluster.h"

using autoschema::TypeCluster;
using autoschema::ObjectObservation;
using autoschema::Discriminator;
using autoschema::types_are_equivalent;

static TypeCluster make_cluster(std::set<std::string> fields,
                                 std::optional<Discriminator> disc = std::nullopt) {
    TypeCluster tc;
    ObjectObservation obs;
    obs.field_names = fields;
    tc.objects.push_back(obs);
    tc.field_union = std::move(fields);
    tc.discriminator = std::move(disc);
    return tc;
}

TEST(TypeEquivalenceTest, IdenticalFieldSetsAreEquivalent) {
    auto a = make_cluster({"name", "email", "age"});
    auto b = make_cluster({"name", "email", "age"});
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, HighOverlapIsEquivalent) {
    // 10 shared, 1 extra => union=11, intersection=10, J=10/11=0.909 > 0.9
    auto a = make_cluster({"f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10"});
    auto b = make_cluster({"f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "extra"});
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, LowOverlapNotEquivalent) {
    auto a = make_cluster({"name", "email", "age"});
    auto b = make_cluster({"tax_id", "employee_count", "revenue"});
    EXPECT_FALSE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, ModerateOverlapNotEquivalent) {
    // 2 shared out of 4 total => J = 2/4 = 0.5 < 0.9
    auto a = make_cluster({"name", "email", "age"});
    auto b = make_cluster({"name", "email", "phone"});
    EXPECT_FALSE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, SameDiscriminatorFieldAreEquivalent) {
    auto a = make_cluster({"type", "name", "email"},
                           Discriminator{"type", "user"});
    auto b = make_cluster({"type", "name", "email"},
                           Discriminator{"type", "admin"});
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, DifferentDiscriminatorFieldNotEquivalent) {
    auto a = make_cluster({"type", "kind", "name", "email"},
                           Discriminator{"type", "user"});
    auto b = make_cluster({"type", "kind", "name", "email"},
                           Discriminator{"kind", "admin"});
    EXPECT_FALSE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, OneHasDiscriminatorOtherDoesNot) {
    // One has a discriminator, the other doesn't — still equivalent if fields match
    auto a = make_cluster({"type", "name", "email"},
                           Discriminator{"type", "user"});
    auto b = make_cluster({"type", "name", "email"});
    EXPECT_TRUE(types_are_equivalent(a, b));
}

TEST(TypeEquivalenceTest, EmptyFieldSetsAreEquivalent) {
    auto a = make_cluster({});
    auto b = make_cluster({});
    EXPECT_TRUE(types_are_equivalent(a, b));
}
