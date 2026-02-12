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

TEST(RefinerTest, SameTypeAtTwoPaths_Merged) {
    // "address" at root.shipping_address and root.billing_address with identical fields
    NodeVariants nv1;
    nv1.context = ContextPath{}.child_field("shipping_address");
    nv1.clusters.push_back(make_cluster({
        make_obs({"street", "city", "state", "zip"}),
        make_obs({"street", "city", "state", "zip"})
    }));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("billing_address");
    nv2.clusters.push_back(make_cluster({
        make_obs({"street", "city", "state", "zip"}),
        make_obs({"street", "city", "state", "zip"}),
        make_obs({"street", "city", "state", "zip"})
    }));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv1, nv2}, root);
    EXPECT_EQ(result, 0);
    // Should be merged into ONE type with two contexts
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).count, 5u);
    EXPECT_EQ(refiner.registry().at(0).contexts.size(), 2u);
}

TEST(RefinerTest, DifferentTypesAtDifferentPaths_NotMerged) {
    // "user" at root, "product" at root.items[] — different fields
    NodeVariants nv1;
    nv1.context = ContextPath{};
    nv1.clusters.push_back(make_cluster({
        make_obs({"name", "email", "age"})
    }));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("items").child_element();
    nv2.clusters.push_back(make_cluster({
        make_obs({"sku", "price", "quantity"})
    }));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv1, nv2}, root);
    EXPECT_EQ(result, 0);
    // Should remain as TWO separate types
    ASSERT_EQ(refiner.registry().size(), 2u);
    EXPECT_EQ(refiner.registry().at(0).contexts.size(), 1u);
    EXPECT_EQ(refiner.registry().at(1).contexts.size(), 1u);
}

TEST(RefinerTest, TwoTypesAtSamePath_RemainSeparate) {
    // Two clusters at root (from discriminator split) — stay separate
    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters.push_back(make_cluster(
        {make_obs({"type", "name", "email"}),
         make_obs({"type", "name", "email"})},
        Discriminator{"type", "user"}));
    nv.clusters.push_back(make_cluster(
        {make_obs({"type", "name", "tax_id"}),
         make_obs({"type", "name", "tax_id"})},
        Discriminator{"type", "org"}));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv}, root);
    EXPECT_EQ(result, 0);
    // Same context, different clusters — remain separate
    ASSERT_EQ(refiner.registry().size(), 2u);
    EXPECT_TRUE(refiner.registry().at(0).discriminator.has_value());
    EXPECT_TRUE(refiner.registry().at(1).discriminator.has_value());
}

TEST(RefinerTest, MergePreservesDiscriminator) {
    // Same type at two paths, one has discriminator — merged type keeps discriminator
    NodeVariants nv1;
    nv1.context = ContextPath{};
    nv1.clusters.push_back(make_cluster(
        {make_obs({"type", "name", "email"})},
        Discriminator{"type", "user"}));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("related").child_element();
    nv2.clusters.push_back(make_cluster(
        {make_obs({"type", "name", "email"})}));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv1, nv2}, root);
    EXPECT_EQ(result, 0);
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_TRUE(refiner.registry().at(0).discriminator.has_value());
    EXPECT_EQ(refiner.registry().at(0).discriminator->field, "type");
    EXPECT_EQ(refiner.registry().at(0).discriminator->value, "user");
}

TEST(RefinerTest, StructuralRelationship_FieldPointsToType) {
    // Setup: use Collector + VariantDetector to build a realistic scenario.
    // Root objects have an "address" field that is always an object with {street, city, zip}.
    std::vector<json> records = {
        json::parse(R"({"name":"Alice","address":{"street":"123 Main","city":"NY","zip":"10001"}})"),
        json::parse(R"({"name":"Bob","address":{"street":"456 Oak","city":"LA","zip":"90001"}})")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);

    // Should have 2 types: root type (name, address) and address type (street, city, zip)
    ASSERT_EQ(refiner.registry().size(), 2u);

    // Find the root type (the one at context "root")
    size_t root_idx = SIZE_MAX;
    size_t addr_idx = SIZE_MAX;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") root_idx = i;
            if (ctx.str() == "root.address") addr_idx = i;
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);
    ASSERT_NE(addr_idx, SIZE_MAX);

    // The root type should have a field_type_ref mapping "address" -> addr_idx
    auto it = refiner.registry().at(root_idx).field_type_refs.find("address");
    ASSERT_NE(it, refiner.registry().at(root_idx).field_type_refs.end());
    EXPECT_EQ(it->second, addr_idx);
}

TEST(RefinerTest, StructuralRelationship_ArrayOfObjects) {
    // Root objects have an "items" array of objects
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}]})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}]})")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);

    // Should have 2 types: root order type and item type
    ASSERT_EQ(refiner.registry().size(), 2u);

    // Verify each type exists at the right context path
    size_t root_idx = SIZE_MAX;
    size_t item_idx = SIZE_MAX;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") root_idx = i;
            if (ctx.str() == "root.items[]") item_idx = i;
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);
    ASSERT_NE(item_idx, SIZE_MAX);
    EXPECT_NE(root_idx, item_idx);
}

TEST(RefinerTest, SelfReferentialStructure) {
    // A tree node: { "value": "x", "children": [ { "value": "y", "children": [] } ] }
    // The children[] elements have the same fields as the parent.
    std::vector<json> records = {
        json::parse(R"({"value":"root","children":[{"value":"child1","children":[{"value":"leaf","children":[]}]}]})")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);

    // The tree node type at root and root.children[] should be merged
    // into a single type (identical fields: value, children)
    // With Jaccard = 1.0, they should be equivalent
    bool found_merged = false;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        const auto& rt = refiner.registry().at(i);
        bool has_root = false;
        bool has_children = false;
        for (const auto& ctx : rt.contexts) {
            if (ctx.str() == "root") has_root = true;
            if (ctx.str() == "root.children[]") has_children = true;
        }
        if (has_root && has_children) {
            found_merged = true;
            // Total count: 1 root + 1 child1 + 1 leaf = 3 objects
            EXPECT_EQ(rt.count, 3u);
        }
    }
    EXPECT_TRUE(found_merged);
}

TEST(RefinerTest, NoMergingNeeded) {
    // All types at distinct paths are genuinely different
    NodeVariants nv1;
    nv1.context = ContextPath{};
    nv1.clusters.push_back(make_cluster({
        make_obs({"name", "email"})
    }));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("items").child_element();
    nv2.clusters.push_back(make_cluster({
        make_obs({"sku", "price"})
    }));

    NodeVariants nv3;
    nv3.context = ContextPath{}.child_field("meta");
    nv3.clusters.push_back(make_cluster({
        make_obs({"version", "timestamp"})
    }));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv1, nv2, nv3}, root);
    EXPECT_EQ(result, 0);
    EXPECT_EQ(refiner.registry().size(), 3u);
}

TEST(RefinerTest, SingleObjectSingleType) {
    // One record => one type
    std::vector<json> records = {
        json::parse(R"({"x": 1, "y": 2})")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).count, 1u);
    EXPECT_EQ(refiner.registry().at(0).contexts[0].str(), "root");
}

TEST(RefinerTest, TypeIndicesAreSequential) {
    // Multiple types => sequential indices 0, 1, 2, ...
    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters.push_back(make_cluster({make_obs({"a", "b"})}));
    nv.clusters.push_back(make_cluster({make_obs({"x", "y"})}));
    nv.clusters.push_back(make_cluster({make_obs({"p", "q"})}));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv}, root);
    EXPECT_EQ(result, 0);
    ASSERT_EQ(refiner.registry().size(), 3u);
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        EXPECT_EQ(refiner.registry().at(i).index, i);
    }
}

TEST(RefinerTest, ConfidencePropagatedFromClustersToTypes) {
    // Create NodeVariants with clusters that have known confidence values
    TypeCluster tc1;
    tc1.objects = {
        make_obs({"a", "b"}, {{"a", 1}, {"b", 2}}),
    };
    tc1.field_union = {"a", "b"};
    tc1.confidence = 0.85;

    TypeCluster tc2;
    tc2.objects = {
        make_obs({"x", "y"}, {{"x", 1}, {"y", 2}}),
    };
    tc2.field_union = {"x", "y"};
    tc2.confidence = 0.7;

    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters = {tc1, tc2};

    CollectionNode root(ContextPath{});

    Refiner refiner;
    int rc = refiner.refine({nv}, root);
    ASSERT_EQ(rc, 0);

    ASSERT_EQ(refiner.registry().size(), 2u);
    EXPECT_DOUBLE_EQ(refiner.registry().at(0).confidence, 0.85);
    EXPECT_DOUBLE_EQ(refiner.registry().at(1).confidence, 0.7);
}

TEST(RefinerTest, StructuralRelationship_ArrayElementTypeRefs) {
    // Root objects have an "items" array of objects.
    // After refining, root type should have array_element_type_refs["items"] populated.
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}]})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}]})")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);

    // Should have 2 types: root order type and item type
    ASSERT_EQ(refiner.registry().size(), 2u);

    // Find root and item types
    size_t root_idx = SIZE_MAX;
    size_t item_idx = SIZE_MAX;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") root_idx = i;
            if (ctx.str() == "root.items[]") item_idx = i;
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);
    ASSERT_NE(item_idx, SIZE_MAX);

    // Root type should have array_element_type_refs["items"] = {item_idx}
    auto ref_it = refiner.registry().at(root_idx).array_element_type_refs.find("items");
    ASSERT_NE(ref_it, refiner.registry().at(root_idx).array_element_type_refs.end());
    ASSERT_EQ(ref_it->second.size(), 1u);
    EXPECT_EQ(ref_it->second[0], item_idx);
}

TEST(RefinerTest, TransitiveEquivalence_UnionFind) {
    // Three clusters at three different contexts:
    //   A: {a, b, c, d, e}  at context "x"
    //   B: {a, b, c, d, f}  at context "y"
    //   C: {a, b, c, d, e, f} at context "z"
    //
    // Jaccard similarities (threshold = 0.8):
    //   A vs C: |{a,b,c,d,e}| / |{a,b,c,d,e,f}| = 5/6 ≈ 0.833 > 0.8 — equivalent
    //   B vs C: |{a,b,c,d,f}| / |{a,b,c,d,e,f}| = 5/6 ≈ 0.833 > 0.8 — equivalent
    //   A vs B: |{a,b,c,d}| / |{a,b,c,d,e,f}| = 4/6 ≈ 0.667 < 0.8 — NOT equivalent
    //
    // Greedy algorithm: A≈C merge → group {A,C}. B vs A (representative): 0.667 < 0.8 → no merge.
    // Union-find: A≈C → unite(A,C). B≈C → unite(B,C). All three share a root → 1 group.
    NodeVariants nv1;
    nv1.context = ContextPath{}.child_field("x");
    nv1.clusters.push_back(make_cluster({
        make_obs({"a", "b", "c", "d", "e"})
    }));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("y");
    nv2.clusters.push_back(make_cluster({
        make_obs({"a", "b", "c", "d", "f"})
    }));

    NodeVariants nv3;
    nv3.context = ContextPath{}.child_field("z");
    nv3.clusters.push_back(make_cluster({
        make_obs({"a", "b", "c", "d", "e", "f"})
    }));

    Refiner refiner;
    refiner.set_equivalence_threshold(0.8);
    CollectionNode root(ContextPath{});

    int result = refiner.refine({nv1, nv2, nv3}, root);
    EXPECT_EQ(result, 0);

    // Union-find should merge all three into one group via transitive equivalence
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).count, 3u);
    EXPECT_EQ(refiner.registry().at(0).contexts.size(), 3u);
    // Field union should be the union of all three: {a, b, c, d, e, f}
    EXPECT_EQ(refiner.registry().at(0).field_union.size(), 6u);
}

TEST(RefinerTest, LowJaccardTypesRemainSeparate) {
    // Two clusters at different contexts: one has {a, b, c}, other has {a, b, d}
    // Jaccard = 2/4 = 0.5 < 0.9 => NOT merged (different types)
    NodeVariants nv1;
    nv1.context = ContextPath{}.child_field("x");
    nv1.clusters.push_back(make_cluster({make_obs({"a", "b", "c"})}));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("y");
    nv2.clusters.push_back(make_cluster({make_obs({"a", "b", "d"})}));

    Refiner refiner;
    CollectionNode root(ContextPath{});
    int result = refiner.refine({nv1, nv2}, root);
    EXPECT_EQ(result, 0);
    // With Jaccard 0.5 < 0.9, these are separate types
    ASSERT_EQ(refiner.registry().size(), 2u);
}

TEST(RefinerTest, OrderIndependence_ShuffledInput) {
    // Same three clusters as TransitiveEquivalence test, but in all 6 permutations.
    // With union-find, every permutation produces the same result.
    auto make_nv = [](const std::string& ctx_name, std::set<std::string> fields) {
        NodeVariants nv;
        nv.context = ContextPath{}.child_field(ctx_name);
        nv.clusters.push_back(make_cluster({make_obs(std::move(fields))}));
        return nv;
    };

    auto a = make_nv("x", {"a", "b", "c", "d", "e"});
    auto b = make_nv("y", {"a", "b", "c", "d", "f"});
    auto c = make_nv("z", {"a", "b", "c", "d", "e", "f"});

    // All 6 permutations of {a, b, c}
    std::vector<std::vector<NodeVariants>> permutations = {
        {a, b, c},
        {a, c, b},
        {b, a, c},
        {b, c, a},
        {c, a, b},
        {c, b, a},
    };

    for (size_t p = 0; p < permutations.size(); ++p) {
        Refiner refiner;
        refiner.set_equivalence_threshold(0.8);
        CollectionNode root(ContextPath{});
        int result = refiner.refine(permutations[p], root);
        ASSERT_EQ(result, 0) << "permutation " << p;
        ASSERT_EQ(refiner.registry().size(), 1u)
            << "permutation " << p << " produced " << refiner.registry().size() << " types instead of 1";
        EXPECT_EQ(refiner.registry().at(0).count, 3u)
            << "permutation " << p;
    }
}
