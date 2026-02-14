// tests/analysis/type_cluster_test.cpp
#include <gtest/gtest.h>
#include "analysis/jaccard_cluster.h"
#include "analysis/type_cluster.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"

using autoschema::IndexCluster;
using autoschema::ObjectObservation;
using autoschema::Discriminator;
using autoschema::StringInternTable;
using autoschema::test::has_field;

static StringInternTable g_intern;

TEST(IndexClusterTest, EmptyCluster) {
    IndexCluster ic;
    EXPECT_TRUE(ic.object_indices.empty());
    EXPECT_TRUE(ic.field_union.empty());
    EXPECT_FALSE(ic.discriminator.has_value());
    EXPECT_EQ(ic.confidence, 1.0);
    EXPECT_FALSE(ic.confidence_is_set);
}

TEST(IndexClusterTest, ComputeFieldUnion) {
    std::vector<ObjectObservation> objects;
    ObjectObservation obs1;
    obs1.field_ids = {g_intern.intern("name"), g_intern.intern("age")};
    std::sort(obs1.field_ids.begin(), obs1.field_ids.end());
    ObjectObservation obs2;
    obs2.field_ids = {g_intern.intern("name"), g_intern.intern("email")};
    std::sort(obs2.field_ids.begin(), obs2.field_ids.end());
    objects.push_back(std::move(obs1));
    objects.push_back(std::move(obs2));

    IndexCluster ic;
    ic.object_indices = {0, 1};
    ic.compute_field_union(objects);

    EXPECT_EQ(ic.field_union.size(), 3u);
    EXPECT_TRUE(has_field(ic.field_union, "name", g_intern));
    EXPECT_TRUE(has_field(ic.field_union, "age", g_intern));
    EXPECT_TRUE(has_field(ic.field_union, "email", g_intern));
}

TEST(IndexClusterTest, DiscriminatorOptional) {
    IndexCluster ic;
    EXPECT_FALSE(ic.discriminator.has_value());
    ic.discriminator = Discriminator{"type", "user"};
    EXPECT_TRUE(ic.discriminator.has_value());
    EXPECT_EQ(ic.discriminator->field, "type");
    EXPECT_EQ(ic.discriminator->value, "user");
}
