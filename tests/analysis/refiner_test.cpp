// tests/analysis/refiner_test.cpp
#include <gtest/gtest.h>
#include "analysis/refiner.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include <nlohmann/json.hpp>

using autoschema::Refiner;
using autoschema::TypeRegistry;
using autoschema::Collector;
using autoschema::VariantDetector;
using autoschema::NodeVariants;
using autoschema::TypeCluster;
using autoschema::ObjectObservation;
using autoschema::ContextPath;
using autoschema::Discriminator;
using autoschema::CollectionNode;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values = {}) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

static TypeCluster make_cluster(std::vector<ObjectObservation> objects,
                                 std::optional<Discriminator> disc = std::nullopt) {
    TypeCluster tc;
    tc.objects = std::move(objects);
    tc.discriminator = std::move(disc);
    tc.compute_field_union();
    return tc;
}

TEST(RefinerTest, EmptyInput) {
    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({}, root);
    EXPECT_EQ(result, 0);
    EXPECT_EQ(refiner.registry().size(), 0u);
}

TEST(RefinerTest, SingleTypeAtRoot) {
    // One node with one cluster of 3 objects
    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters.push_back(make_cluster({
        make_obs({"name", "age"}),
        make_obs({"name", "age"}),
        make_obs({"name", "age"})
    }));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv}, root);
    EXPECT_EQ(result, 0);
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).index, 0u);
    EXPECT_EQ(refiner.registry().at(0).count, 3u);
    ASSERT_EQ(refiner.registry().at(0).contexts.size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).contexts[0].str(), "root");
    EXPECT_EQ(refiner.registry().at(0).field_union.size(), 2u);
}
