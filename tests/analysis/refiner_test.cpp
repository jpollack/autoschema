// tests/analysis/refiner_test.cpp
#include <gtest/gtest.h>
#include "analysis/refiner.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using autoschema::Refiner;
using autoschema::TypeRegistry;
using autoschema::Collector;
using autoschema::VariantDetector;
using autoschema::NodeVariants;
using autoschema::IndexCluster;
using autoschema::ObjectObservation;
using autoschema::ContextPath;
using autoschema::Discriminator;
using autoschema::CollectionNode;
using json = nlohmann::json;

static autoschema::StringInternTable g_intern;

// Build an IndexCluster from a list of ObjectObservation objects.
// The observations should already exist in a CollectionNode at the matching
// context. indices are 0..N-1 by default (assuming all objects at this context
// belong to this cluster).
static IndexCluster make_cluster(const std::vector<ObjectObservation>& objects,
                                  std::vector<size_t> indices,
                                  std::optional<Discriminator> disc = std::nullopt) {
    IndexCluster ic;
    ic.object_indices = std::move(indices);
    ic.discriminator = std::move(disc);
    ic.compute_field_union(objects);
    return ic;
}

// Helper to populate a CollectionNode with objects and return sequential indices.
static std::vector<size_t> add_objects_to_node(CollectionNode& node,
                                                const std::vector<json>& json_objects) {
    std::vector<size_t> indices;
    size_t start = node.objects().size();
    for (const auto& obj : json_objects) {
        node.observe_object(obj, g_intern);
        indices.push_back(start++);
    }
    return indices;
}

TEST(RefinerTest, EmptyInput) {
    Refiner refiner(g_intern);
    CollectionNode root(ContextPath{});
    int result = refiner.refine({}, root);
    EXPECT_EQ(result, 0);
    EXPECT_EQ(refiner.registry().size(), 0u);
}

TEST(RefinerTest, SingleTypeAtRoot) {
    // One node with one cluster of 3 objects
    CollectionNode root(ContextPath{});
    auto indices = add_objects_to_node(root, {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}, {"age", 25}},
        {{"name", "Charlie"}, {"age", 35}}
    });

    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters.push_back(make_cluster(root.objects(), indices));

    Refiner refiner(g_intern);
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
    CollectionNode root(ContextPath{});
    auto& shipping = root.get_field_child("shipping_address");
    auto& billing = root.get_field_child("billing_address");

    auto ship_idx = add_objects_to_node(shipping, {
        {{"street", "123 Main"}, {"city", "NY"}, {"state", "NY"}, {"zip", "10001"}},
        {{"street", "456 Oak"}, {"city", "LA"}, {"state", "CA"}, {"zip", "90001"}}
    });
    auto bill_idx = add_objects_to_node(billing, {
        {{"street", "789 Elm"}, {"city", "SF"}, {"state", "CA"}, {"zip", "94001"}},
        {{"street", "321 Pine"}, {"city", "CH"}, {"state", "IL"}, {"zip", "60601"}},
        {{"street", "654 Maple"}, {"city", "BOS"}, {"state", "MA"}, {"zip", "02101"}}
    });

    NodeVariants nv1;
    nv1.context = ContextPath{}.child_field("shipping_address");
    nv1.clusters.push_back(make_cluster(shipping.objects(), ship_idx));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("billing_address");
    nv2.clusters.push_back(make_cluster(billing.objects(), bill_idx));

    Refiner refiner(g_intern);
    int result = refiner.refine({nv1, nv2}, root);
    EXPECT_EQ(result, 0);
    // Should be merged into ONE type with two contexts
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).count, 5u);
    EXPECT_EQ(refiner.registry().at(0).contexts.size(), 2u);
}

TEST(RefinerTest, DifferentTypesAtDifferentPaths_NotMerged) {
    // "user" at root, "product" at root.items[] — different fields
    CollectionNode root(ContextPath{});
    auto& items_field = root.get_field_child("items");
    auto& items_elem = items_field.get_element_child();

    auto root_idx = add_objects_to_node(root, {
        {{"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}}
    });
    auto item_idx = add_objects_to_node(items_elem, {
        {{"sku", "X1"}, {"price", 9.99}, {"quantity", 5}}
    });

    NodeVariants nv1;
    nv1.context = ContextPath{};
    nv1.clusters.push_back(make_cluster(root.objects(), root_idx));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("items").child_element();
    nv2.clusters.push_back(make_cluster(items_elem.objects(), item_idx));

    Refiner refiner(g_intern);
    int result = refiner.refine({nv1, nv2}, root);
    EXPECT_EQ(result, 0);
    // Should remain as TWO separate types
    ASSERT_EQ(refiner.registry().size(), 2u);
    EXPECT_EQ(refiner.registry().at(0).contexts.size(), 1u);
    EXPECT_EQ(refiner.registry().at(1).contexts.size(), 1u);
}

TEST(RefinerTest, TwoTypesAtSamePath_RemainSeparate) {
    // Two clusters at root (from discriminator split) — stay separate
    CollectionNode root(ContextPath{});
    auto all_idx = add_objects_to_node(root, {
        {{"type", "user"}, {"name", "Alice"}, {"email", "a@b.com"}},
        {{"type", "user"}, {"name", "Bob"}, {"email", "b@b.com"}},
        {{"type", "org"}, {"name", "Acme"}, {"tax_id", "123"}},
        {{"type", "org"}, {"name", "Corp"}, {"tax_id", "456"}}
    });

    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters.push_back(make_cluster(root.objects(), {0, 1}, Discriminator{"type", "user"}));
    nv.clusters.push_back(make_cluster(root.objects(), {2, 3}, Discriminator{"type", "org"}));

    Refiner refiner(g_intern);
    int result = refiner.refine({nv}, root);
    EXPECT_EQ(result, 0);
    // Same context, different clusters — remain separate
    ASSERT_EQ(refiner.registry().size(), 2u);
    EXPECT_TRUE(refiner.registry().at(0).discriminator.has_value());
    EXPECT_TRUE(refiner.registry().at(1).discriminator.has_value());
}

TEST(RefinerTest, MergePreservesDiscriminator) {
    // Same type at two paths, one has discriminator — merged type keeps discriminator
    CollectionNode root(ContextPath{});
    auto& related_field = root.get_field_child("related");
    auto& related_elem = related_field.get_element_child();

    auto root_idx = add_objects_to_node(root, {
        {{"type", "user"}, {"name", "Alice"}, {"email", "a@b.com"}}
    });
    auto related_idx = add_objects_to_node(related_elem, {
        {{"type", "user"}, {"name", "Bob"}, {"email", "b@b.com"}}
    });

    NodeVariants nv1;
    nv1.context = ContextPath{};
    nv1.clusters.push_back(make_cluster(root.objects(), root_idx, Discriminator{"type", "user"}));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("related").child_element();
    nv2.clusters.push_back(make_cluster(related_elem.objects(), related_idx));

    Refiner refiner(g_intern);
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

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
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
    auto it = refiner.registry().at(root_idx).field_type_refs.find(g_intern.find("address"));
    ASSERT_NE(it, refiner.registry().at(root_idx).field_type_refs.end());
    ASSERT_EQ(it->second.size(), 1u);
    EXPECT_EQ(it->second[0], addr_idx);
}

TEST(RefinerTest, StructuralRelationship_ArrayOfObjects) {
    // Root objects have an "items" array of objects
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}]})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}]})")
    };

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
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

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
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
    CollectionNode root(ContextPath{});
    auto& items_field = root.get_field_child("items");
    auto& items_elem = items_field.get_element_child();
    auto& meta = root.get_field_child("meta");

    auto root_idx = add_objects_to_node(root, {
        {{"name", "Alice"}, {"email", "a@b.com"}}
    });
    auto item_idx = add_objects_to_node(items_elem, {
        {{"sku", "X1"}, {"price", 9.99}}
    });
    auto meta_idx = add_objects_to_node(meta, {
        {{"version", "1.0"}, {"timestamp", "2024-01-01"}}
    });

    NodeVariants nv1;
    nv1.context = ContextPath{};
    nv1.clusters.push_back(make_cluster(root.objects(), root_idx));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("items").child_element();
    nv2.clusters.push_back(make_cluster(items_elem.objects(), item_idx));

    NodeVariants nv3;
    nv3.context = ContextPath{}.child_field("meta");
    nv3.clusters.push_back(make_cluster(meta.objects(), meta_idx));

    Refiner refiner(g_intern);
    int result = refiner.refine({nv1, nv2, nv3}, root);
    EXPECT_EQ(result, 0);
    EXPECT_EQ(refiner.registry().size(), 3u);
}

TEST(RefinerTest, SingleObjectSingleType) {
    // One record => one type
    std::vector<json> records = {
        json::parse(R"({"x": 1, "y": 2})")
    };

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);
    ASSERT_EQ(refiner.registry().size(), 1u);
    EXPECT_EQ(refiner.registry().at(0).count, 1u);
    EXPECT_EQ(refiner.registry().at(0).contexts[0].str(), "root");
}

TEST(RefinerTest, TypeIndicesAreSequential) {
    // Multiple types => sequential indices 0, 1, 2, ...
    CollectionNode root(ContextPath{});
    auto all_idx = add_objects_to_node(root, {
        {{"a", 1}, {"b", 2}},
        {{"x", 1}, {"y", 2}},
        {{"p", 1}, {"q", 2}}
    });

    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters.push_back(make_cluster(root.objects(), {0}));
    nv.clusters.push_back(make_cluster(root.objects(), {1}));
    nv.clusters.push_back(make_cluster(root.objects(), {2}));

    Refiner refiner(g_intern);
    int result = refiner.refine({nv}, root);
    EXPECT_EQ(result, 0);
    ASSERT_EQ(refiner.registry().size(), 3u);
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        EXPECT_EQ(refiner.registry().at(i).index, i);
    }
}

TEST(RefinerTest, ConfidencePropagatedFromClustersToTypes) {
    // Create NodeVariants with clusters that have known confidence values
    CollectionNode root(ContextPath{});
    add_objects_to_node(root, {
        {{"a", 1}, {"b", 2}},
        {{"x", 1}, {"y", 2}}
    });

    IndexCluster ic1;
    ic1.object_indices = {0};
    ic1.field_union = autoschema::test::intern_fields({"a", "b"}, g_intern);
    ic1.confidence = 0.85;

    IndexCluster ic2;
    ic2.object_indices = {1};
    ic2.field_union = autoschema::test::intern_fields({"x", "y"}, g_intern);
    ic2.confidence = 0.7;

    NodeVariants nv;
    nv.context = ContextPath{};
    nv.clusters = {ic1, ic2};

    Refiner refiner(g_intern);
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

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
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
    auto ref_it = refiner.registry().at(root_idx).array_element_type_refs.find(g_intern.find("items"));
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
    // Union-find: A≈C → unite(A,C). B≈C → unite(B,C). All three share a root → 1 group.
    CollectionNode root(ContextPath{});
    auto& x_node = root.get_field_child("x");
    auto& y_node = root.get_field_child("y");
    auto& z_node = root.get_field_child("z");

    auto x_idx = add_objects_to_node(x_node, {
        {{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}, {"e", 5}}
    });
    auto y_idx = add_objects_to_node(y_node, {
        {{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}, {"f", 6}}
    });
    auto z_idx = add_objects_to_node(z_node, {
        {{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}, {"e", 5}, {"f", 6}}
    });

    NodeVariants nv1;
    nv1.context = ContextPath{}.child_field("x");
    nv1.clusters.push_back(make_cluster(x_node.objects(), x_idx));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("y");
    nv2.clusters.push_back(make_cluster(y_node.objects(), y_idx));

    NodeVariants nv3;
    nv3.context = ContextPath{}.child_field("z");
    nv3.clusters.push_back(make_cluster(z_node.objects(), z_idx));

    Refiner refiner(g_intern);
    refiner.set_equivalence_threshold(0.8);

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
    CollectionNode root(ContextPath{});
    auto& x_node = root.get_field_child("x");
    auto& y_node = root.get_field_child("y");

    auto x_idx = add_objects_to_node(x_node, {
        {{"a", 1}, {"b", 2}, {"c", 3}}
    });
    auto y_idx = add_objects_to_node(y_node, {
        {{"a", 1}, {"b", 2}, {"d", 4}}
    });

    NodeVariants nv1;
    nv1.context = ContextPath{}.child_field("x");
    nv1.clusters.push_back(make_cluster(x_node.objects(), x_idx));

    NodeVariants nv2;
    nv2.context = ContextPath{}.child_field("y");
    nv2.clusters.push_back(make_cluster(y_node.objects(), y_idx));

    Refiner refiner(g_intern);
    int result = refiner.refine({nv1, nv2}, root);
    EXPECT_EQ(result, 0);
    // With Jaccard 0.5 < 0.9, these are separate types
    ASSERT_EQ(refiner.registry().size(), 2u);
}

TEST(RefinerTest, OrderIndependence_ShuffledInput) {
    // Same three clusters as TransitiveEquivalence test, but in all 6 permutations.
    // With union-find, every permutation produces the same result.
    auto make_nv = [](CollectionNode& node, const std::string& ctx_name) {
        std::vector<size_t> indices;
        for (size_t i = 0; i < node.objects().size(); ++i) {
            indices.push_back(i);
        }
        NodeVariants nv;
        nv.context = ContextPath{}.child_field(ctx_name);
        nv.clusters.push_back(make_cluster(node.objects(), indices));
        return nv;
    };

    // Build the tree (same for all permutations)
    CollectionNode root(ContextPath{});
    auto& x_node = root.get_field_child("x");
    auto& y_node = root.get_field_child("y");
    auto& z_node = root.get_field_child("z");

    add_objects_to_node(x_node, {{{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}, {"e", 5}}});
    add_objects_to_node(y_node, {{{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}, {"f", 6}}});
    add_objects_to_node(z_node, {{{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}, {"e", 5}, {"f", 6}}});

    auto a = make_nv(x_node, "x");
    auto b = make_nv(y_node, "y");
    auto c = make_nv(z_node, "z");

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
        Refiner refiner(g_intern);
        refiner.set_equivalence_threshold(0.8);
        int result = refiner.refine(permutations[p], root);
        ASSERT_EQ(result, 0) << "permutation " << p;
        ASSERT_EQ(refiner.registry().size(), 1u)
            << "permutation " << p << " produced " << refiner.registry().size() << " types instead of 1";
        EXPECT_EQ(refiner.registry().at(0).count, 3u)
            << "permutation " << p;
    }
}

TEST(RefinerTest, PolymorphicNestedObject_MultiTypeFieldRef) {
    // Nested object field that clusters into 2+ child types should produce
    // field_type_refs with multiple entries (not silently dropped).
    std::vector<json> records = {
        json::parse(R"({"id":1,"payload":{"kind":"metric","name":"cpu","value":92.5}})"),
        json::parse(R"({"id":2,"payload":{"kind":"metric","name":"mem","value":71.0}})"),
        json::parse(R"({"id":3,"payload":{"kind":"metric","name":"disk","value":45.2}})"),
        json::parse(R"({"id":4,"payload":{"kind":"event","name":"deploy","timestamp":"2026-01-15T10:00:00Z","source":"ci"}})"),
        json::parse(R"({"id":5,"payload":{"kind":"event","name":"alert","timestamp":"2026-01-15T11:00:00Z","source":"monitor"}})")
    };

    Collector collector(g_intern);
    collector.collect(records);

    VariantDetector vd(g_intern);
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner(g_intern);
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);

    // Find the root type
    size_t root_idx = SIZE_MAX;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") { root_idx = i; break; }
        }
        if (root_idx != SIZE_MAX) break;
    }
    ASSERT_NE(root_idx, SIZE_MAX);

    // The root type should have field_type_refs for "payload"
    auto ref_it = refiner.registry().at(root_idx).field_type_refs.find(g_intern.find("payload"));
    ASSERT_NE(ref_it, refiner.registry().at(root_idx).field_type_refs.end())
        << "payload field should have type refs (not silently dropped)";
    // Should have 2+ child types (metric vs event)
    EXPECT_GE(ref_it->second.size(), 2u)
        << "Polymorphic payload should map to 2+ child types, got " << ref_it->second.size();
}
