// tests/analysis/type_cluster_test.cpp
#include <gtest/gtest.h>
#include "analysis/type_cluster.h"

using autoschema::TypeCluster;
using autoschema::ObjectObservation;
using autoschema::Discriminator;

TEST(TypeClusterTest, EmptyCluster) {
    TypeCluster tc;
    EXPECT_TRUE(tc.objects.empty());
    EXPECT_TRUE(tc.field_union.empty());
    EXPECT_FALSE(tc.discriminator.has_value());
}

TEST(TypeClusterTest, ComputeFieldUnion) {
    TypeCluster tc;
    ObjectObservation obs1;
    obs1.field_names = {"name", "age"};
    ObjectObservation obs2;
    obs2.field_names = {"name", "email"};
    tc.objects = {obs1, obs2};
    tc.compute_field_union();
    EXPECT_EQ(tc.field_union.size(), 3u);
    EXPECT_TRUE(tc.field_union.count("name"));
    EXPECT_TRUE(tc.field_union.count("age"));
    EXPECT_TRUE(tc.field_union.count("email"));
}

TEST(TypeClusterTest, DiscriminatorOptional) {
    TypeCluster tc;
    EXPECT_FALSE(tc.discriminator.has_value());
    tc.discriminator = Discriminator{"type", "user"};
    EXPECT_TRUE(tc.discriminator.has_value());
    EXPECT_EQ(tc.discriminator->field, "type");
    EXPECT_EQ(tc.discriminator->value, "user");
}
