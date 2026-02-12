# Milestone 5: Pass 3 — Contextual Refinement Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Compare types across different parts of the tree. Merge equivalent types that appear at different context paths into a single type entry. Build the final type registry with integer indices, structural relationships, and recursive-structure support.

**Architecture:** Three new components under `src/analysis/`: TypeEquivalence (compares two TypeClusters from different contexts), TypeRegistry (flat array of finalized types with integer indices, context paths, field-to-child-type mappings), and Refiner (Pass 3 driver that collects all clusters from Pass 2, runs pairwise equivalence checks, merges/splits, records structural relationships, and populates the registry). The input is `std::vector<NodeVariants>` from `VariantDetector::detect_all()`. The output is a `TypeRegistry`.

**Tech Stack:** C++20, nlohmann/json, GoogleTest

---

## Task 1: TypeEquivalence — Header, Tests, and Implementation

**Files:**
- Create: `src/analysis/type_equivalence.h`
- Create: `src/analysis/type_equivalence.cpp`
- Create: `tests/analysis/type_equivalence_test.cpp`
- Modify: `CMakeLists.txt` (add source to `autoschema_lib`)
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header**

```cpp
// src/analysis/type_equivalence.h
#pragma once

#include "analysis/type_cluster.h"
#include <set>
#include <string>

namespace autoschema {

// Compare two TypeClusters from different context paths.
// Equivalent if:
//   1. Jaccard similarity of field sets > 0.9
//   2. If both have discriminators, the discriminator field name is the same
// Returns true if the two clusters represent the same logical type.
bool types_are_equivalent(const TypeCluster& a, const TypeCluster& b);

} // namespace autoschema
```

**Step 2: Write the failing tests**

```cpp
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
    // 9 shared fields, 1 different => Jaccard = 9/11 = 0.818 < 0.9? No.
    // 9 shared, each has 1 extra => union=11, intersection=9, J=9/11=0.818 < 0.9
    // Need 10 shared, 1 extra => union=11, intersection=10, J=10/11=0.909 > 0.9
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
    // 3 shared out of 5 total => J = 3/5 = 0.6 < 0.9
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
```

**Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R TypeEquivalence`
Expected: Compilation fails (type_equivalence.h doesn't exist yet)

**Step 4: Write the implementation**

```cpp
// src/analysis/type_equivalence.cpp
#include "analysis/type_equivalence.h"
#include "analysis/jaccard_cluster.h"  // for jaccard_similarity

namespace autoschema {

bool types_are_equivalent(const TypeCluster& a, const TypeCluster& b) {
    // Both empty field sets => equivalent (both are empty object types)
    if (a.field_union.empty() && b.field_union.empty()) {
        return true;
    }

    // Check Jaccard similarity of field sets > 0.9
    double sim = jaccard_similarity(a.field_union, b.field_union);
    if (sim <= 0.9) {
        return false;
    }

    // If both have discriminators, the field name must match
    if (a.discriminator.has_value() && b.discriminator.has_value()) {
        if (a.discriminator->field != b.discriminator->field) {
            return false;
        }
    }

    return true;
}

} // namespace autoschema
```

**Step 5: Add to CMakeLists.txt files**

Add `src/analysis/type_equivalence.cpp` to `autoschema_lib` in root `CMakeLists.txt`.
Add `analysis/type_equivalence_test.cpp` to `autoschema_tests` in `tests/CMakeLists.txt`.

**Step 6: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R TypeEquivalence`
Expected: All 8 tests PASS

**Step 7: Commit**

```bash
git add src/analysis/type_equivalence.h src/analysis/type_equivalence.cpp \
        tests/analysis/type_equivalence_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add type equivalence checker for cross-context type comparison"
```

---

## Task 2: TypeRegistry — Header and Data Structures

**Files:**
- Create: `src/analysis/type_registry.h`
- Create: `tests/analysis/type_registry_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header**

```cpp
// src/analysis/type_registry.h
#pragma once

#include "analysis/type_cluster.h"
#include "analysis/context_path.h"
#include "analysis/collection_node.h"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace autoschema {

// A finalized type in the registry with an integer index.
struct RegisteredType {
    size_t index;                                   // position in the types array
    std::vector<ContextPath> contexts;              // where in the tree this type was found
    size_t count;                                   // how many objects of this type
    std::set<std::string> field_union;              // union of all field names
    std::optional<Discriminator> discriminator;     // discriminator if detected
    std::vector<ObjectObservation> objects;          // member objects (for stats in Pass 4)

    // Field-to-child-type mappings: for each field, the index of the type
    // that its values belong to (only for object-valued fields).
    std::map<std::string, size_t> field_type_refs;
};

// Flat array of finalized types. The Milestone 5 output.
class TypeRegistry {
public:
    TypeRegistry() = default;

    // Add a type to the registry. Returns the assigned index.
    size_t add_type(RegisteredType type);

    // Access types
    const std::vector<RegisteredType>& types() const { return types_; }
    std::vector<RegisteredType>& types_mut() { return types_; }
    size_t size() const { return types_.size(); }
    const RegisteredType& at(size_t index) const { return types_.at(index); }
    RegisteredType& at_mut(size_t index) { return types_.at(index); }

private:
    std::vector<RegisteredType> types_;
};

} // namespace autoschema
```

**Step 2: Write the failing tests**

```cpp
// tests/analysis/type_registry_test.cpp
#include <gtest/gtest.h>
#include "analysis/type_registry.h"

using autoschema::TypeRegistry;
using autoschema::RegisteredType;
using autoschema::ContextPath;
using autoschema::ObjectObservation;
using autoschema::Discriminator;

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
    rt.field_union = {"name", "email"};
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
    rt1.field_union = {"name", "email"};

    RegisteredType rt2;
    rt2.index = 0;
    rt2.count = 20;
    rt2.field_union = {"tax_id", "revenue"};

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
    rt.field_type_refs["address"] = 1;
    rt.field_type_refs["billing"] = 2;
    reg.add_type(std::move(rt));
    EXPECT_EQ(reg.at(0).field_type_refs.at("address"), 1u);
    EXPECT_EQ(reg.at(0).field_type_refs.at("billing"), 2u);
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
```

**Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R TypeRegistry`
Expected: Compilation fails (type_registry.h doesn't exist yet)

**Step 4: Write the implementation**

```cpp
// src/analysis/type_registry.cpp
#include "analysis/type_registry.h"

namespace autoschema {

size_t TypeRegistry::add_type(RegisteredType type) {
    size_t index = types_.size();
    type.index = index;
    types_.push_back(std::move(type));
    return index;
}

} // namespace autoschema
```

**Step 5: Add to CMakeLists.txt files**

Add `src/analysis/type_registry.cpp` to `autoschema_lib` in root `CMakeLists.txt`.
Add `analysis/type_registry_test.cpp` to `autoschema_tests` in `tests/CMakeLists.txt`.

**Step 6: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R TypeRegistry`
Expected: All 7 tests PASS

**Step 7: Commit**

```bash
git add src/analysis/type_registry.h src/analysis/type_registry.cpp \
        tests/analysis/type_registry_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add TypeRegistry data structure for finalized types"
```

---

## Task 3: Refiner — Header and Basic Scaffolding

**Files:**
- Create: `src/analysis/refiner.h`
- Create: `src/analysis/refiner.cpp`
- Create: `tests/analysis/refiner_test.cpp`
- Modify: `CMakeLists.txt` (add source to `autoschema_lib`)
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header**

```cpp
// src/analysis/refiner.h
#pragma once

#include "analysis/variant_detector.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include <vector>

namespace autoschema {

// Pass 3 driver: collects all TypeClusters from Pass 2, runs pairwise
// equivalence checks across different contexts, merges equivalent types,
// records structural relationships, and populates the type registry.
class Refiner {
public:
    Refiner() = default;

    // Run Pass 3 on the output of Pass 2.
    // node_variants: output of VariantDetector::detect_all()
    // root: the collection tree from Pass 1 (for structural relationship detection)
    // Returns 0 on success.
    int refine(const std::vector<NodeVariants>& node_variants,
               const CollectionNode& root);

    // Access the resulting type registry.
    const TypeRegistry& registry() const { return registry_; }

private:
    TypeRegistry registry_;
};

} // namespace autoschema
```

**Step 2: Write the failing test (simplest case: single type at root)**

```cpp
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
```

**Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RefinerTest`
Expected: Compilation fails (refiner.h doesn't exist yet)

**Step 4: Write minimal implementation**

```cpp
// src/analysis/refiner.cpp
#include "analysis/refiner.h"
#include "analysis/type_equivalence.h"

namespace autoschema {

int Refiner::refine(const std::vector<NodeVariants>& node_variants,
                    const CollectionNode& /*root*/) {
    registry_ = TypeRegistry{};

    // Collect all clusters with their context paths
    struct ContextualCluster {
        ContextPath context;
        TypeCluster cluster;
    };
    std::vector<ContextualCluster> all_clusters;

    for (const auto& nv : node_variants) {
        for (const auto& cluster : nv.clusters) {
            all_clusters.push_back({nv.context, cluster});
        }
    }

    // Pairwise equivalence: merge types from different contexts
    std::vector<bool> merged(all_clusters.size(), false);
    // Groups of equivalent clusters (indices into all_clusters)
    std::vector<std::vector<size_t>> groups;

    for (size_t i = 0; i < all_clusters.size(); ++i) {
        if (merged[i]) continue;

        std::vector<size_t> group = {i};

        for (size_t j = i + 1; j < all_clusters.size(); ++j) {
            if (merged[j]) continue;
            // Only merge across different contexts
            if (all_clusters[i].context == all_clusters[j].context) continue;

            if (types_are_equivalent(all_clusters[i].cluster, all_clusters[j].cluster)) {
                group.push_back(j);
                merged[j] = true;
            }
        }
        merged[i] = true;
        groups.push_back(std::move(group));
    }

    // Build registered types from groups
    for (const auto& group : groups) {
        RegisteredType rt;
        rt.index = 0;  // will be set by add_type

        // Collect unique contexts
        std::set<std::string> seen_contexts;
        for (size_t idx : group) {
            const auto& ctx = all_clusters[idx].context;
            if (seen_contexts.insert(ctx.str()).second) {
                rt.contexts.push_back(ctx);
            }
        }

        // Merge objects and field unions
        for (size_t idx : group) {
            const auto& cluster = all_clusters[idx].cluster;
            rt.objects.insert(rt.objects.end(),
                              cluster.objects.begin(),
                              cluster.objects.end());
            rt.field_union.insert(cluster.field_union.begin(),
                                  cluster.field_union.end());
        }

        rt.count = rt.objects.size();

        // Use the discriminator from the first cluster that has one
        for (size_t idx : group) {
            if (all_clusters[idx].cluster.discriminator.has_value()) {
                rt.discriminator = all_clusters[idx].cluster.discriminator;
                break;
            }
        }

        registry_.add_type(std::move(rt));
    }

    return 0;
}

} // namespace autoschema
```

**Step 5: Add to CMakeLists.txt files**

Add `src/analysis/refiner.cpp` to `autoschema_lib` in root `CMakeLists.txt`.
Add `analysis/refiner_test.cpp` to `autoschema_tests` in `tests/CMakeLists.txt`.

**Step 6: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RefinerTest`
Expected: Both tests PASS

**Step 7: Commit**

```bash
git add src/analysis/refiner.h src/analysis/refiner.cpp \
        tests/analysis/refiner_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add Refiner driver with basic type registration"
```

---

## Task 4: Refiner — Cross-Context Type Merging Tests

**Files:**
- Modify: `tests/analysis/refiner_test.cpp`

**Step 1: Add tests for cross-context merging**

Append to `tests/analysis/refiner_test.cpp`:

```cpp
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
```

**Step 2: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RefinerTest`
Expected: All 6 tests PASS (the implementation from Task 3 handles these cases)

**Step 3: Commit**

```bash
git add tests/analysis/refiner_test.cpp
git commit -m "test: add cross-context type merging tests for Refiner"
```

---

## Task 5: Refiner — Structural Relationship Detection

**Files:**
- Modify: `src/analysis/refiner.h`
- Modify: `src/analysis/refiner.cpp`
- Modify: `tests/analysis/refiner_test.cpp`

This task adds field-to-child-type mapping: when a type's field always contains objects of another registered type, we record that relationship in `field_type_refs`.

**Step 1: Add structural relationship tests**

Append to `tests/analysis/refiner_test.cpp`:

```cpp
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

    // Find types by context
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
```

**Step 2: Run tests to verify they fail (structural relationships not yet implemented)**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RefinerTest`
Expected: The structural relationship test will likely fail because `field_type_refs` is not populated.

**Step 3: Implement structural relationship detection**

Update `src/analysis/refiner.cpp` to add a second pass after building the registry that detects field-to-type mappings using the collection tree:

```cpp
// src/analysis/refiner.cpp
#include "analysis/refiner.h"
#include "analysis/type_equivalence.h"
#include <unordered_map>

namespace autoschema {

int Refiner::refine(const std::vector<NodeVariants>& node_variants,
                    const CollectionNode& root) {
    registry_ = TypeRegistry{};

    // Collect all clusters with their context paths
    struct ContextualCluster {
        ContextPath context;
        TypeCluster cluster;
    };
    std::vector<ContextualCluster> all_clusters;

    for (const auto& nv : node_variants) {
        for (const auto& cluster : nv.clusters) {
            all_clusters.push_back({nv.context, cluster});
        }
    }

    // Pairwise equivalence: merge types from different contexts
    std::vector<bool> merged(all_clusters.size(), false);
    std::vector<std::vector<size_t>> groups;

    for (size_t i = 0; i < all_clusters.size(); ++i) {
        if (merged[i]) continue;

        std::vector<size_t> group = {i};

        for (size_t j = i + 1; j < all_clusters.size(); ++j) {
            if (merged[j]) continue;
            if (all_clusters[i].context == all_clusters[j].context) continue;

            if (types_are_equivalent(all_clusters[i].cluster, all_clusters[j].cluster)) {
                group.push_back(j);
                merged[j] = true;
            }
        }
        merged[i] = true;
        groups.push_back(std::move(group));
    }

    // Build registered types from groups
    for (const auto& group : groups) {
        RegisteredType rt;
        rt.index = 0;

        std::set<std::string> seen_contexts;
        for (size_t idx : group) {
            const auto& ctx = all_clusters[idx].context;
            if (seen_contexts.insert(ctx.str()).second) {
                rt.contexts.push_back(ctx);
            }
        }

        for (size_t idx : group) {
            const auto& cluster = all_clusters[idx].cluster;
            rt.objects.insert(rt.objects.end(),
                              cluster.objects.begin(),
                              cluster.objects.end());
            rt.field_union.insert(cluster.field_union.begin(),
                                  cluster.field_union.end());
        }

        rt.count = rt.objects.size();

        for (size_t idx : group) {
            if (all_clusters[idx].cluster.discriminator.has_value()) {
                rt.discriminator = all_clusters[idx].cluster.discriminator;
                break;
            }
        }

        registry_.add_type(std::move(rt));
    }

    // Build context-path to type-index mapping for structural relationships
    // A context path may map to multiple type indices (if multiple clusters at same node)
    std::unordered_map<std::string, std::vector<size_t>, std::hash<std::string>> context_to_types;
    for (size_t i = 0; i < registry_.size(); ++i) {
        for (const auto& ctx : registry_.at(i).contexts) {
            context_to_types[ctx.str()].push_back(i);
        }
    }

    // Walk the collection tree to detect structural relationships
    detect_structural_refs(root, context_to_types);

    return 0;
}

} // namespace autoschema
```

Also update the header to declare the private helper:

Replace refiner.h with:

```cpp
// src/analysis/refiner.h
#pragma once

#include "analysis/variant_detector.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include <unordered_map>
#include <vector>

namespace autoschema {

class Refiner {
public:
    Refiner() = default;

    int refine(const std::vector<NodeVariants>& node_variants,
               const CollectionNode& root);

    const TypeRegistry& registry() const { return registry_; }

private:
    using ContextTypeMap = std::unordered_map<std::string, std::vector<size_t>>;

    void detect_structural_refs(const CollectionNode& node,
                                const ContextTypeMap& context_to_types);

    TypeRegistry registry_;
};

} // namespace autoschema
```

Add `detect_structural_refs` to `refiner.cpp`:

```cpp
void Refiner::detect_structural_refs(const CollectionNode& node,
                                      const ContextTypeMap& context_to_types) {
    // For each type registered at this context, check if its fields
    // point to other registered types (via field children or element children)
    auto it = context_to_types.find(node.context().str());
    if (it != context_to_types.end()) {
        for (size_t type_idx : it->second) {
            auto& rt = registry_.at_mut(type_idx);

            // Check field children: if a field child has objects (and thus types
            // in the registry), record the mapping
            for (const auto& [field_name, child] : node.field_children()) {
                // Direct object field
                auto child_it = context_to_types.find(child.context().str());
                if (child_it != context_to_types.end() && !child_it->second.empty()) {
                    // If exactly one type at this child context, it's a direct ref
                    if (child_it->second.size() == 1) {
                        rt.field_type_refs[field_name] = child_it->second[0];
                    }
                    // Multiple types = polymorphic field, skip for now (handled in Pass 4)
                }

                // Array field: check the element child of the array child
                if (child.has_element_child()) {
                    auto elem_it = context_to_types.find(
                        child.element_child().context().str());
                    if (elem_it != context_to_types.end() && !elem_it->second.empty()) {
                        // Array of objects — record the element type
                        // This will be used for array element_type in output
                        // For now we don't add it to field_type_refs since the field
                        // is an array, not a direct object reference
                    }
                }
            }
        }
    }

    // Recurse into children
    for (const auto& [field_name, child] : node.field_children()) {
        detect_structural_refs(child, context_to_types);
    }
    if (node.has_element_child()) {
        detect_structural_refs(node.element_child(), context_to_types);
    }
}
```

**Step 4: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RefinerTest`
Expected: All 8 tests PASS

**Step 5: Commit**

```bash
git add src/analysis/refiner.h src/analysis/refiner.cpp tests/analysis/refiner_test.cpp
git commit -m "feat: add structural relationship detection to Refiner"
```

---

## Task 6: Refiner — Self-Referential / Recursive Structure Support

**Files:**
- Modify: `tests/analysis/refiner_test.cpp`

This task verifies that self-referential structures (a tree node with `children: [same type]`) don't cause infinite loops and that the type can reference itself by index.

**Step 1: Add self-referential test**

Append to `tests/analysis/refiner_test.cpp`:

```cpp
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
```

**Step 2: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RefinerTest`
Expected: All 10 tests PASS

**Step 3: Commit**

```bash
git add tests/analysis/refiner_test.cpp
git commit -m "test: add self-referential and no-merge test cases for Refiner"
```

---

## Task 7: Refiner — Design Doc Example (User/Org Integration Test)

**Files:**
- Create: `tests/analysis/refiner_integration_test.cpp`
- Modify: `tests/CMakeLists.txt`

This task validates the full pipeline (Collect → Cluster → Refine) against the design doc's user/org example from Section 5.6.

**Step 1: Write the integration test**

```cpp
// tests/analysis/refiner_integration_test.cpp
#include <gtest/gtest.h>
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include <nlohmann/json.hpp>

using autoschema::Collector;
using autoschema::VariantDetector;
using autoschema::Refiner;
using json = nlohmann::json;

TEST(RefinerIntegrationTest, DesignDocUserOrgExample) {
    // The 4-record user/org example from design doc Section 5.6
    std::vector<json> records = {
        json::parse(R"({"type":"user","id":"u-001","name":"Alice","email":"alice@example.com","age":30})"),
        json::parse(R"({"type":"user","id":"u-002","name":"Bob","email":"bob@example.com","age":25,"phone":"+1-555-0102"})"),
        json::parse(R"({"type":"org","id":"o-001","name":"Acme Corp","tax_id":"12-3456789","employee_count":500})"),
        json::parse(R"({"type":"org","id":"o-002","name":"Widgets Inc","tax_id":"98-7654321","employee_count":50})")
    };

    // Pass 1: Collect
    Collector collector;
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    // Pass 2: Variant Detection
    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refine
    Refiner refiner;
    rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    const auto& registry = refiner.registry();

    // Should produce exactly 2 types
    ASSERT_EQ(registry.size(), 2u);

    // Both at context "root"
    EXPECT_EQ(registry.at(0).contexts.size(), 1u);
    EXPECT_EQ(registry.at(0).contexts[0].str(), "root");
    EXPECT_EQ(registry.at(1).contexts.size(), 1u);
    EXPECT_EQ(registry.at(1).contexts[0].str(), "root");

    // Find user and org types by discriminator
    size_t user_idx = SIZE_MAX;
    size_t org_idx = SIZE_MAX;
    for (size_t i = 0; i < registry.size(); ++i) {
        if (registry.at(i).discriminator.has_value()) {
            if (registry.at(i).discriminator->value == "user") user_idx = i;
            if (registry.at(i).discriminator->value == "org") org_idx = i;
        }
    }
    ASSERT_NE(user_idx, SIZE_MAX);
    ASSERT_NE(org_idx, SIZE_MAX);

    // User type: 2 objects, fields include type, id, name, email, age, phone
    EXPECT_EQ(registry.at(user_idx).count, 2u);
    EXPECT_TRUE(registry.at(user_idx).field_union.count("type"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("id"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("name"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("email"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("age"));
    EXPECT_TRUE(registry.at(user_idx).field_union.count("phone"));
    EXPECT_EQ(registry.at(user_idx).discriminator->field, "type");
    EXPECT_EQ(registry.at(user_idx).discriminator->value, "user");

    // Org type: 2 objects, fields include type, id, name, tax_id, employee_count
    EXPECT_EQ(registry.at(org_idx).count, 2u);
    EXPECT_TRUE(registry.at(org_idx).field_union.count("type"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("id"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("name"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("tax_id"));
    EXPECT_TRUE(registry.at(org_idx).field_union.count("employee_count"));
    EXPECT_EQ(registry.at(org_idx).discriminator->field, "type");
    EXPECT_EQ(registry.at(org_idx).discriminator->value, "org");
}

TEST(RefinerIntegrationTest, NestedObjectsWithArrays) {
    // Orders with line_items array, each item has product sub-object
    std::vector<json> records = {
        json::parse(R"({
            "order_id": "ord-1",
            "customer": "Alice",
            "items": [
                {"sku": "A1", "qty": 2, "product": {"name": "Widget", "price": 9.99}},
                {"sku": "B2", "qty": 1, "product": {"name": "Gadget", "price": 19.99}}
            ]
        })"),
        json::parse(R"({
            "order_id": "ord-2",
            "customer": "Bob",
            "items": [
                {"sku": "C3", "qty": 5, "product": {"name": "Doohickey", "price": 4.99}}
            ]
        })")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    // Should have 3 types: order, item, product
    ASSERT_EQ(refiner.registry().size(), 3u);

    // Verify each type exists at the right context path
    bool found_root = false, found_items = false, found_product = false;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") found_root = true;
            if (ctx.str() == "root.items[]") found_items = true;
            if (ctx.str() == "root.items[].product") found_product = true;
        }
    }
    EXPECT_TRUE(found_root);
    EXPECT_TRUE(found_items);
    EXPECT_TRUE(found_product);
}

TEST(RefinerIntegrationTest, SameAddressTypeMergedAcrossContexts) {
    // Objects with shipping_address and billing_address having identical structure
    std::vector<json> records = {
        json::parse(R"({
            "name": "Alice",
            "shipping_address": {"street": "123 Main", "city": "NY", "zip": "10001"},
            "billing_address": {"street": "456 Oak", "city": "LA", "zip": "90001"}
        })"),
        json::parse(R"({
            "name": "Bob",
            "shipping_address": {"street": "789 Pine", "city": "SF", "zip": "94102"},
            "billing_address": {"street": "321 Elm", "city": "SD", "zip": "92101"}
        })")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    // Should have 2 types: root type and a merged address type
    ASSERT_EQ(refiner.registry().size(), 2u);

    // Find the address type — it should have 2 contexts
    bool found_address_type = false;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        if (refiner.registry().at(i).contexts.size() == 2) {
            found_address_type = true;
            // Should have 4 objects total (2 shipping + 2 billing)
            EXPECT_EQ(refiner.registry().at(i).count, 4u);
            // Should have street, city, zip
            EXPECT_TRUE(refiner.registry().at(i).field_union.count("street"));
            EXPECT_TRUE(refiner.registry().at(i).field_union.count("city"));
            EXPECT_TRUE(refiner.registry().at(i).field_union.count("zip"));
        }
    }
    EXPECT_TRUE(found_address_type);
}
```

**Step 2: Add test file to CMakeLists.txt**

Add `analysis/refiner_integration_test.cpp` to `autoschema_tests` in `tests/CMakeLists.txt`.

**Step 3: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RefinerIntegration`
Expected: All 3 integration tests PASS

**Step 4: Commit**

```bash
git add tests/analysis/refiner_integration_test.cpp tests/CMakeLists.txt
git commit -m "test: add refiner integration tests including design doc example"
```

---

## Task 8: Full Pipeline Verification and Edge Cases

**Files:**
- Modify: `tests/analysis/refiner_test.cpp`

**Step 1: Add edge case tests**

Append to `tests/analysis/refiner_test.cpp`:

```cpp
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

TEST(RefinerTest, MergedTypeFieldUnionIsCombined) {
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
```

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS (existing + new)

**Step 3: Commit**

```bash
git add tests/analysis/refiner_test.cpp
git commit -m "test: add edge case tests for Refiner (single object, sequential indices, field union)"
```

---

## Task 9: Run Full Test Suite and Verify

**Step 1: Build from clean**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build`
Expected: Clean build, no warnings relevant to new code

**Step 2: Run all tests**

Run: `ctest --test-dir build --output-on-failure`
Expected: All tests pass (existing 143 + new ~25 = ~168 total)

**Step 3: Verify test count**

Run: `ctest --test-dir build --output-on-failure 2>&1 | tail -5`
Expected: "100% tests passed" with no failures

---

## Completion Checklist

- [ ] `type_equivalence.h` and `.cpp`: Jaccard > 0.9 comparison, discriminator field-name check
- [ ] `type_registry.h` and `.cpp`: `RegisteredType` struct, `TypeRegistry` class with `add_type`, sequential indices
- [ ] `refiner.h` and `.cpp`: Pass 3 driver — collect clusters, pairwise merging, structural relationships
- [ ] 8+ unit tests for TypeEquivalence covering identical, high-overlap, low-overlap, discriminator match/mismatch
- [ ] 7+ unit tests for TypeRegistry covering empty, add, sequential, mutable access, field refs, discriminator, contexts
- [ ] 10+ unit tests for Refiner covering empty, single type, cross-context merge, different types stay separate, same-path clusters stay separate, discriminator preservation, self-referential, no-merge-needed, sequential indices, field union
- [ ] 3+ integration tests covering design doc example, nested objects with arrays, address type merging
- [ ] All existing tests still pass
- [ ] No new compiler warnings
- [ ] Each component committed separately with descriptive messages
