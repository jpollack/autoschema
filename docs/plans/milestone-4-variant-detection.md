# Milestone 4: Pass 2 — Variant Detection Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** At each collection node that contains objects, determine how many distinct object types exist and which objects belong to which type. This is the core variant detection pass: discriminator detection, Jaccard clustering, and value-based refinement.

**Architecture:** Four new components under `src/analysis/`: Discriminator (finds discriminator fields), JaccardCluster (field-set similarity clustering), ValueRefinement (splits clusters by value distributions), and VariantDetector (Pass 2 driver that orchestrates the algorithm). The VariantDetector takes a `CollectionNode` tree (from Pass 1) and produces `TypeCluster` results at each node that contains objects.

**Tech Stack:** C++20, nlohmann/json, GoogleTest

---

## Task 1: TypeCluster and Discriminator Data Structures

**Files:**
- Create: `src/analysis/type_cluster.h`
- Create: `tests/analysis/type_cluster_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the header with TypeCluster and Discriminator structs**

```cpp
// src/analysis/type_cluster.h
#pragma once

#include "analysis/collection_node.h"
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace autoschema {

// Identifies a discriminator field and the value for this cluster.
struct Discriminator {
    std::string field;
    std::string value;
};

// A cluster of objects that share a common type.
struct TypeCluster {
    std::vector<ObjectObservation> objects;
    std::set<std::string> field_union;  // union of all field names in cluster
    std::optional<Discriminator> discriminator;

    // Compute field_union from objects.
    void compute_field_union();
};

} // namespace autoschema
```

**Step 2: Write the implementation**

```cpp
// src/analysis/type_cluster.cpp
#include "analysis/type_cluster.h"

namespace autoschema {

void TypeCluster::compute_field_union() {
    field_union.clear();
    for (const auto& obs : objects) {
        field_union.insert(obs.field_names.begin(), obs.field_names.end());
    }
}

} // namespace autoschema
```

**Step 3: Write the tests**

```cpp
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
```

**Step 4: Add to CMakeLists.txt files**

Add `src/analysis/type_cluster.cpp` to `autoschema_lib` in root `CMakeLists.txt`.
Add `analysis/type_cluster_test.cpp` to `autoschema_tests` in `tests/CMakeLists.txt`.

**Step 5: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass including the 3 new TypeCluster tests.

**Step 6: Commit**

```bash
git add src/analysis/type_cluster.h src/analysis/type_cluster.cpp \
        tests/analysis/type_cluster_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add TypeCluster and Discriminator data structures"
```

---

## Task 2: Jaccard Similarity Utility Function

**Files:**
- Create: `src/analysis/jaccard_cluster.h`
- Create: `src/analysis/jaccard_cluster.cpp`
- Create: `tests/analysis/jaccard_cluster_test.cpp`
- Modify: `CMakeLists.txt` (add source)
- Modify: `tests/CMakeLists.txt` (add test)

**Step 1: Write the header**

```cpp
// src/analysis/jaccard_cluster.h
#pragma once

#include "analysis/type_cluster.h"
#include "analysis/collection_node.h"
#include <set>
#include <string>
#include <vector>
#include <map>

namespace autoschema {

// Compute Jaccard similarity between two field sets: |intersection| / |union|.
double jaccard_similarity(const std::set<std::string>& a, const std::set<std::string>& b);

// Cluster objects by field-set similarity using agglomerative clustering.
// Optimization: groups objects with identical field sets first, then clusters the groups.
// threshold: minimum Jaccard similarity for merging (default 0.8).
std::vector<TypeCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                          double threshold = 0.8);

} // namespace autoschema
```

**Step 2: Write the failing tests for jaccard_similarity**

```cpp
// tests/analysis/jaccard_cluster_test.cpp
#include <gtest/gtest.h>
#include "analysis/jaccard_cluster.h"
#include <nlohmann/json.hpp>

using autoschema::jaccard_similarity;
using autoschema::jaccard_cluster;
using autoschema::ObjectObservation;
using autoschema::TypeCluster;
using json = nlohmann::json;

// --- Jaccard similarity tests ---

TEST(JaccardSimilarityTest, IdenticalSets) {
    std::set<std::string> a = {"name", "age", "email"};
    std::set<std::string> b = {"name", "age", "email"};
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 1.0);
}

TEST(JaccardSimilarityTest, DisjointSets) {
    std::set<std::string> a = {"name", "age"};
    std::set<std::string> b = {"tax_id", "revenue"};
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.0);
}

TEST(JaccardSimilarityTest, OverlappingSets) {
    std::set<std::string> a = {"name", "age", "email"};
    std::set<std::string> b = {"name", "age", "phone"};
    // intersection = {name, age} = 2, union = {name, age, email, phone} = 4
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.5);
}

TEST(JaccardSimilarityTest, BothEmpty) {
    std::set<std::string> a;
    std::set<std::string> b;
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 1.0);
}

TEST(JaccardSimilarityTest, OneEmpty) {
    std::set<std::string> a = {"name"};
    std::set<std::string> b;
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.0);
}

TEST(JaccardSimilarityTest, SubsetRelation) {
    std::set<std::string> a = {"name", "age"};
    std::set<std::string> b = {"name", "age", "email", "phone"};
    // intersection = 2, union = 4
    EXPECT_DOUBLE_EQ(jaccard_similarity(a, b), 0.5);
}
```

**Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R JaccardSimilarity`
Expected: FAIL — functions not defined.

**Step 4: Implement jaccard_similarity**

```cpp
// src/analysis/jaccard_cluster.cpp
#include "analysis/jaccard_cluster.h"
#include <algorithm>

namespace autoschema {

double jaccard_similarity(const std::set<std::string>& a, const std::set<std::string>& b) {
    if (a.empty() && b.empty()) return 1.0;

    size_t intersection_size = 0;
    for (const auto& s : a) {
        if (b.count(s)) ++intersection_size;
    }

    size_t union_size = a.size() + b.size() - intersection_size;
    if (union_size == 0) return 1.0;

    return static_cast<double>(intersection_size) / static_cast<double>(union_size);
}

} // namespace autoschema
```

**Step 5: Build and run similarity tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R JaccardSimilarity`
Expected: All 6 JaccardSimilarity tests PASS.

**Step 6: Commit**

```bash
git add src/analysis/jaccard_cluster.h src/analysis/jaccard_cluster.cpp \
        tests/analysis/jaccard_cluster_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add Jaccard similarity function"
```

---

## Task 3: Jaccard Clustering Algorithm

**Files:**
- Modify: `src/analysis/jaccard_cluster.cpp` (add clustering implementation)
- Modify: `tests/analysis/jaccard_cluster_test.cpp` (add clustering tests)

**Step 1: Write the failing tests for jaccard_cluster**

Add these tests to `tests/analysis/jaccard_cluster_test.cpp`:

```cpp
// Helper to create an ObjectObservation with given field names
static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values = {}) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// --- Clustering tests ---

TEST(JaccardClusterTest, EmptyInput) {
    auto clusters = jaccard_cluster({});
    EXPECT_TRUE(clusters.empty());
}

TEST(JaccardClusterTest, SingleObject) {
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"})
    };
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 1u);
    EXPECT_EQ(clusters[0].field_union, (std::set<std::string>{"name", "age"}));
}

TEST(JaccardClusterTest, IdenticalFieldSets) {
    // All objects have the same fields — one cluster
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age", "email"}),
        make_obs({"name", "age", "email"}),
        make_obs({"name", "age", "email"})
    };
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 3u);
}

TEST(JaccardClusterTest, TwoDistinctTypes) {
    // User-like and org-like objects with very different field sets
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "email", "age"}),
        make_obs({"name", "email", "age"}),
        make_obs({"name", "tax_id", "employee_count"}),
        make_obs({"name", "tax_id", "employee_count"})
    };
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 2u);
    // Each cluster should have 2 objects
    // Sort by cluster size for deterministic assertions
    std::sort(clusters.begin(), clusters.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.field_union < b.field_union;
              });
    EXPECT_EQ(clusters[0].objects.size(), 2u);
    EXPECT_EQ(clusters[1].objects.size(), 2u);
}

TEST(JaccardClusterTest, HighOverlapMerges) {
    // Objects with very similar field sets (above 0.8 threshold) should merge
    // {a, b, c, d, e} vs {a, b, c, d, f} => Jaccard = 4/6 = 0.67 — below 0.8, separate clusters
    // {a, b, c, d, e} vs {a, b, c, d, e, f} => Jaccard = 5/6 = 0.83 — above 0.8, merge
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "e", "f"})
    };
    auto clusters = jaccard_cluster(objects, 0.8);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 2u);
}

TEST(JaccardClusterTest, LowOverlapSplits) {
    // Jaccard = 4/6 = 0.67 — below 0.8, separate clusters
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "f"})
    };
    auto clusters = jaccard_cluster(objects, 0.8);
    ASSERT_EQ(clusters.size(), 2u);
}

TEST(JaccardClusterTest, ThreeDistinctTypes) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name", "email"}),         // user
        make_obs({"type", "name", "email"}),         // user
        make_obs({"type", "name", "tax_id"}),        // org
        make_obs({"type", "name", "tax_id"}),        // org
        make_obs({"type", "timestamp", "level", "msg"})  // log
    };
    auto clusters = jaccard_cluster(objects);
    EXPECT_EQ(clusters.size(), 3u);
}

TEST(JaccardClusterTest, HashGroupOptimization) {
    // Many objects with identical field sets — should still produce correct clusters quickly
    std::vector<ObjectObservation> objects;
    for (int i = 0; i < 100; ++i) {
        objects.push_back(make_obs({"name", "age", "email"}));
    }
    for (int i = 0; i < 100; ++i) {
        objects.push_back(make_obs({"name", "tax_id", "revenue"}));
    }
    auto clusters = jaccard_cluster(objects);
    ASSERT_EQ(clusters.size(), 2u);
    // Sort to get deterministic order
    std::sort(clusters.begin(), clusters.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.objects.size() > b.objects.size() ||
                         (a.objects.size() == b.objects.size() && a.field_union < b.field_union);
              });
    EXPECT_EQ(clusters[0].objects.size(), 100u);
    EXPECT_EQ(clusters[1].objects.size(), 100u);
}

TEST(JaccardClusterTest, CustomThreshold) {
    // With a low threshold (0.5), these should merge
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}),
        make_obs({"a", "b", "c", "d", "f"})
    };
    auto clusters = jaccard_cluster(objects, 0.5);
    ASSERT_EQ(clusters.size(), 1u);
}
```

**Step 2: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R JaccardCluster`
Expected: FAIL — jaccard_cluster not implemented.

**Step 3: Implement jaccard_cluster**

Add to `src/analysis/jaccard_cluster.cpp`:

```cpp
std::vector<TypeCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                          double threshold) {
    if (objects.empty()) return {};

    // Step 1: Group objects with identical field sets (hash-grouping optimization).
    // Use a sorted vector of field names as the key.
    struct FieldSetGroup {
        std::set<std::string> field_set;
        std::vector<size_t> object_indices;
    };

    std::map<std::set<std::string>, std::vector<size_t>> field_set_map;
    for (size_t i = 0; i < objects.size(); ++i) {
        field_set_map[objects[i].field_names].push_back(i);
    }

    // Build groups
    std::vector<FieldSetGroup> groups;
    groups.reserve(field_set_map.size());
    for (auto& [field_set, indices] : field_set_map) {
        groups.push_back({field_set, std::move(indices)});
    }

    // Step 2: Agglomerative clustering on the distinct groups.
    // Each cluster is a list of group indices.
    std::vector<std::vector<size_t>> cluster_groups;
    cluster_groups.reserve(groups.size());
    for (size_t i = 0; i < groups.size(); ++i) {
        cluster_groups.push_back({i});
    }

    // Cache the field-set union for each cluster
    std::vector<std::set<std::string>> cluster_field_unions;
    cluster_field_unions.reserve(groups.size());
    for (const auto& g : groups) {
        cluster_field_unions.push_back(g.field_set);
    }

    while (cluster_groups.size() > 1) {
        double best_sim = 0.0;
        size_t best_i = 0, best_j = 0;

        for (size_t i = 0; i < cluster_groups.size(); ++i) {
            for (size_t j = i + 1; j < cluster_groups.size(); ++j) {
                double sim = jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
                if (sim > best_sim) {
                    best_sim = sim;
                    best_i = i;
                    best_j = j;
                }
            }
        }

        if (best_sim < threshold) break;

        // Merge best_j into best_i
        for (size_t gi : cluster_groups[best_j]) {
            cluster_groups[best_i].push_back(gi);
        }
        // Update field-set union
        cluster_field_unions[best_i].insert(
            cluster_field_unions[best_j].begin(),
            cluster_field_unions[best_j].end());

        // Remove best_j
        cluster_groups.erase(cluster_groups.begin() + best_j);
        cluster_field_unions.erase(cluster_field_unions.begin() + best_j);
    }

    // Step 3: Build TypeCluster results.
    std::vector<TypeCluster> result;
    result.reserve(cluster_groups.size());
    for (size_t ci = 0; ci < cluster_groups.size(); ++ci) {
        TypeCluster tc;
        for (size_t gi : cluster_groups[ci]) {
            for (size_t oi : groups[gi].object_indices) {
                tc.objects.push_back(objects[oi]);
            }
        }
        tc.field_union = cluster_field_unions[ci];
        result.push_back(std::move(tc));
    }

    return result;
}
```

**Step 4: Build and run clustering tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R JaccardCluster`
Expected: All JaccardCluster tests PASS.

**Step 5: Commit**

```bash
git add src/analysis/jaccard_cluster.cpp tests/analysis/jaccard_cluster_test.cpp
git commit -m "feat: implement Jaccard clustering with hash-group optimization"
```

---

## Task 4: Discriminator Detection

**Files:**
- Create: `src/analysis/discriminator.h`
- Create: `src/analysis/discriminator.cpp`
- Create: `tests/analysis/discriminator_test.cpp`
- Modify: `CMakeLists.txt` (add source)
- Modify: `tests/CMakeLists.txt` (add test)

**Step 1: Write the header**

```cpp
// src/analysis/discriminator.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/type_cluster.h"
#include <optional>
#include <string>
#include <vector>

namespace autoschema {

// Find the best discriminator field for a collection of objects.
// A discriminator is a field that:
//   1. Present in >= 95% of objects
//   2. Has string values with low cardinality (2-50 unique values)
//   3. Partitions the objects into groups with meaningfully different field sets
// Returns the field name, or nullopt if none found.
std::optional<std::string> find_discriminator(
    const std::vector<ObjectObservation>& objects);

// Partition objects by the value of a given field.
// Objects missing the field or with non-string values are placed in a group keyed "".
std::map<std::string, std::vector<ObjectObservation>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    const std::string& field_name);

// Measure how distinct the field sets are across partitions.
// Returns a score in [0.0, 1.0] where 1.0 means perfectly distinct.
// Uses the average pairwise "symmetric difference ratio" across partition field-set unions.
double measure_partition_distinctness(
    const std::map<std::string, std::vector<ObjectObservation>>& partitions);

} // namespace autoschema
```

**Step 2: Write the tests**

```cpp
// tests/analysis/discriminator_test.cpp
#include <gtest/gtest.h>
#include "analysis/discriminator.h"
#include <nlohmann/json.hpp>

using autoschema::find_discriminator;
using autoschema::partition_by_field;
using autoschema::measure_partition_distinctness;
using autoschema::ObjectObservation;
using json = nlohmann::json;

// Helper to create an ObjectObservation with field names and values
static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// --- partition_by_field tests ---

TEST(PartitionByFieldTest, SimplePartition) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"type", "name"}, {{"type", "org"}, {"name", "Acme"}}),
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Bob"}})
    };
    auto parts = partition_by_field(objects, "type");
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts["user"].size(), 2u);
    EXPECT_EQ(parts["org"].size(), 1u);
}

TEST(PartitionByFieldTest, MissingField) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"name"}, {{"name", "Bob"}})  // no "type" field
    };
    auto parts = partition_by_field(objects, "type");
    EXPECT_EQ(parts["user"].size(), 1u);
    EXPECT_EQ(parts[""].size(), 1u);  // missing field goes to "" group
}

TEST(PartitionByFieldTest, NonStringValue) {
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", json(42)}, {"name", "Alice"}})
    };
    auto parts = partition_by_field(objects, "type");
    EXPECT_EQ(parts[""].size(), 1u);  // non-string value goes to "" group
}

// --- measure_partition_distinctness tests ---

TEST(MeasureDistinctnessTest, PerfectlyDistinct) {
    // Two partitions with completely different field sets
    std::vector<ObjectObservation> users = {
        make_obs({"type", "name", "email", "age"}, {})
    };
    std::vector<ObjectObservation> orgs = {
        make_obs({"type", "name", "tax_id", "employee_count"}, {})
    };
    std::map<std::string, std::vector<ObjectObservation>> parts = {
        {"user", users}, {"org", orgs}
    };
    double d = measure_partition_distinctness(parts);
    EXPECT_GT(d, 0.3);  // Should be notably distinct
}

TEST(MeasureDistinctnessTest, IdenticalFieldSets) {
    // Two partitions with identical field sets — not distinct at all
    std::vector<ObjectObservation> group1 = {
        make_obs({"name", "age", "email"}, {})
    };
    std::vector<ObjectObservation> group2 = {
        make_obs({"name", "age", "email"}, {})
    };
    std::map<std::string, std::vector<ObjectObservation>> parts = {
        {"a", group1}, {"b", group2}
    };
    double d = measure_partition_distinctness(parts);
    EXPECT_DOUBLE_EQ(d, 0.0);
}

TEST(MeasureDistinctnessTest, SinglePartition) {
    std::vector<ObjectObservation> group = {
        make_obs({"name", "age"}, {})
    };
    std::map<std::string, std::vector<ObjectObservation>> parts = {
        {"a", group}
    };
    double d = measure_partition_distinctness(parts);
    EXPECT_DOUBLE_EQ(d, 0.0);  // single partition = no distinctness
}

// --- find_discriminator tests ---

TEST(FindDiscriminatorTest, ClearDiscriminator) {
    // "type" field cleanly partitions into user (email, age) and org (tax_id, employee_count)
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u1"}, {"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}}),
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u2"}, {"name", "Bob"}, {"email", "b@b.com"}, {"age", 25}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o1"}, {"name", "Acme"}, {"tax_id", "12-34"}, {"employee_count", 500}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o2"}, {"name", "Widgets"}, {"tax_id", "98-76"}, {"employee_count", 50}})
    };
    auto result = find_discriminator(objects);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "type");
}

TEST(FindDiscriminatorTest, NoDiscriminator) {
    // All objects have the same fields — no discriminator possible
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}}),
        make_obs({"name", "age"}, {{"name", "Charlie"}, {"age", 35}})
    };
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, FieldNotPresentEnough) {
    // "type" field present in only 50% of objects — below 95% threshold
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"name"}, {{"name", "Bob"}}),
        make_obs({"name"}, {{"name", "Charlie"}}),
        make_obs({"name"}, {{"name", "Diana"}})
    };
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, TooManyUniqueValues) {
    // Field has > 50 unique values — not a discriminator
    std::vector<ObjectObservation> objects;
    for (int i = 0; i < 60; ++i) {
        objects.push_back(make_obs(
            {"id", "name"},
            {{"id", "id-" + std::to_string(i)}, {"name", "Name" + std::to_string(i)}}));
    }
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, SingleUniqueValue) {
    // Field with only 1 unique value — not a discriminator (need >= 2)
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Alice"}}),
        make_obs({"type", "name"}, {{"type", "user"}, {"name", "Bob"}})
    };
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, NonStringField) {
    // "type" field has non-string values — not a discriminator candidate
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "name"}, {{"type", json(1)}, {"name", "Alice"}}),
        make_obs({"type", "name"}, {{"type", json(2)}, {"name", "Bob"}})
    };
    auto result = find_discriminator(objects);
    EXPECT_FALSE(result.has_value());
}

TEST(FindDiscriminatorTest, DesignDocExample) {
    // The design doc user/org example
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u-001"}, {"name", "Alice"},
                  {"email", "alice@example.com"}, {"age", 30}}),
        make_obs({"type", "id", "name", "email", "age", "phone"},
                 {{"type", "user"}, {"id", "u-002"}, {"name", "Bob"},
                  {"email", "bob@example.com"}, {"age", 25}, {"phone", "+1-555-0102"}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o-001"}, {"name", "Acme Corp"},
                  {"tax_id", "12-3456789"}, {"employee_count", 500}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o-002"}, {"name", "Widgets Inc"},
                  {"tax_id", "98-7654321"}, {"employee_count", 50}})
    };
    auto result = find_discriminator(objects);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "type");
}
```

**Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R Discriminator`
Expected: FAIL — functions not defined.

**Step 4: Implement the discriminator functions**

```cpp
// src/analysis/discriminator.cpp
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include <algorithm>
#include <set>

namespace autoschema {

std::map<std::string, std::vector<ObjectObservation>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    const std::string& field_name) {

    std::map<std::string, std::vector<ObjectObservation>> result;
    for (const auto& obs : objects) {
        auto it = obs.field_values.find(field_name);
        if (it == obs.field_values.end() || !it->second.is_string()) {
            result[""].push_back(obs);
        } else {
            result[it->second.get<std::string>()].push_back(obs);
        }
    }
    return result;
}

double measure_partition_distinctness(
    const std::map<std::string, std::vector<ObjectObservation>>& partitions) {

    if (partitions.size() < 2) return 0.0;

    // Compute the field-set union for each partition
    std::vector<std::set<std::string>> field_sets;
    for (const auto& [val, objects] : partitions) {
        std::set<std::string> fs;
        for (const auto& obs : objects) {
            fs.insert(obs.field_names.begin(), obs.field_names.end());
        }
        field_sets.push_back(std::move(fs));
    }

    // Average pairwise symmetric difference ratio:
    // For each pair, symmetric_diff_size / union_size.
    double total = 0.0;
    size_t pair_count = 0;
    for (size_t i = 0; i < field_sets.size(); ++i) {
        for (size_t j = i + 1; j < field_sets.size(); ++j) {
            double sim = jaccard_similarity(field_sets[i], field_sets[j]);
            total += (1.0 - sim);  // distance = 1 - similarity
            ++pair_count;
        }
    }
    return pair_count > 0 ? total / pair_count : 0.0;
}

std::optional<std::string> find_discriminator(
    const std::vector<ObjectObservation>& objects) {

    if (objects.size() < 2) return std::nullopt;

    // Collect all field names across all objects
    std::set<std::string> all_fields;
    for (const auto& obs : objects) {
        all_fields.insert(obs.field_names.begin(), obs.field_names.end());
    }

    std::string best_field;
    double best_distinctness = 0.0;
    double min_distinctness = 0.15;  // minimum threshold for "meaningfully different"

    for (const auto& field : all_fields) {
        // Check presence >= 95%
        size_t present_count = 0;
        for (const auto& obs : objects) {
            if (obs.field_names.count(field)) ++present_count;
        }
        double presence = static_cast<double>(present_count) / objects.size();
        if (presence < 0.95) continue;

        // Check all present values are strings
        bool all_strings = true;
        std::set<std::string> unique_values;
        for (const auto& obs : objects) {
            auto it = obs.field_values.find(field);
            if (it == obs.field_values.end()) continue;
            if (!it->second.is_string()) {
                all_strings = false;
                break;
            }
            unique_values.insert(it->second.get<std::string>());
        }
        if (!all_strings) continue;

        // Check cardinality: 2-50 unique values
        if (unique_values.size() < 2 || unique_values.size() > 50) continue;

        // Partition and measure distinctness
        auto partitions = partition_by_field(objects, field);
        double distinctness = measure_partition_distinctness(partitions);
        if (distinctness > best_distinctness) {
            best_distinctness = distinctness;
            best_field = field;
        }
    }

    if (best_distinctness >= min_distinctness) {
        return best_field;
    }
    return std::nullopt;
}

} // namespace autoschema
```

**Step 5: Build and run discriminator tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R Discriminator`
Expected: All discriminator tests PASS.

**Step 6: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 7: Commit**

```bash
git add src/analysis/discriminator.h src/analysis/discriminator.cpp \
        tests/analysis/discriminator_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add discriminator detection for variant analysis"
```

---

## Task 5: Value-Based Refinement

**Files:**
- Create: `src/analysis/value_refinement.h`
- Create: `src/analysis/value_refinement.cpp`
- Create: `tests/analysis/value_refinement_test.cpp`
- Modify: `CMakeLists.txt` (add source)
- Modify: `tests/CMakeLists.txt` (add test)

**Step 1: Write the header**

```cpp
// src/analysis/value_refinement.h
#pragma once

#include "analysis/type_cluster.h"
#include <vector>

namespace autoschema {

// Within a cluster, check low-cardinality string fields for sub-populations
// with meaningfully different field sets. If found, split the cluster.
// Returns a vector of refined clusters (may be 1 if no refinement needed).
std::vector<TypeCluster> refine_by_values(const TypeCluster& cluster);

} // namespace autoschema
```

**Step 2: Write the tests**

```cpp
// tests/analysis/value_refinement_test.cpp
#include <gtest/gtest.h>
#include "analysis/value_refinement.h"
#include <nlohmann/json.hpp>

using autoschema::refine_by_values;
using autoschema::TypeCluster;
using autoschema::ObjectObservation;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

TEST(ValueRefinementTest, NoRefinementNeeded) {
    // All objects have the same field set — no split possible
    TypeCluster tc;
    tc.objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].objects.size(), 2u);
}

TEST(ValueRefinementTest, EmptyCluster) {
    TypeCluster tc;
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_TRUE(result[0].objects.empty());
}

TEST(ValueRefinementTest, SingleObject) {
    TypeCluster tc;
    tc.objects = {
        make_obs({"name", "status"}, {{"name", "Alice"}, {"status", "active"}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
}

TEST(ValueRefinementTest, SplitByStatus) {
    // Objects in one cluster but with a "status" field that correlates with different field sets
    TypeCluster tc;
    tc.objects = {
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Alice"}, {"start_date", "2024-01-01"}}),
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Bob"}, {"start_date", "2024-02-01"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Charlie"}, {"end_date", "2024-03-01"}, {"reason", "resigned"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Diana"}, {"end_date", "2024-04-01"}, {"reason", "fired"}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 2u);
    // Each sub-cluster should have 2 objects
    std::sort(result.begin(), result.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.objects.size() > b.objects.size() ||
                         (a.objects.size() == b.objects.size() && a.field_union < b.field_union);
              });
    EXPECT_EQ(result[0].objects.size(), 2u);
    EXPECT_EQ(result[1].objects.size(), 2u);
}

TEST(ValueRefinementTest, HighCardinalityFieldIgnored) {
    // A field with high cardinality (e.g., "name" — all unique values) should not trigger refinement
    TypeCluster tc;
    tc.objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}}),
        make_obs({"name", "age"}, {{"name", "Charlie"}, {"age", 35}})
    };
    tc.compute_field_union();
    auto result = refine_by_values(tc);
    ASSERT_EQ(result.size(), 1u);
}
```

**Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R ValueRefinement`
Expected: FAIL — function not defined.

**Step 4: Implement value-based refinement**

```cpp
// src/analysis/value_refinement.cpp
#include "analysis/value_refinement.h"
#include "analysis/discriminator.h"
#include <set>
#include <map>

namespace autoschema {

std::vector<TypeCluster> refine_by_values(const TypeCluster& cluster) {
    if (cluster.objects.size() < 2) {
        return {cluster};
    }

    // For each string field with low cardinality, check if partitions have different field sets
    // Collect candidate fields: low cardinality string fields
    for (const auto& field : cluster.field_union) {
        // Count how many objects have this field as a string
        std::set<std::string> unique_values;
        size_t string_count = 0;
        for (const auto& obs : cluster.objects) {
            auto it = obs.field_values.find(field);
            if (it == obs.field_values.end()) continue;
            if (!it->second.is_string()) continue;
            ++string_count;
            unique_values.insert(it->second.get<std::string>());
            if (unique_values.size() > 50) break;
        }

        // Skip if not low cardinality or not enough values
        if (unique_values.size() < 2 || unique_values.size() > 50) continue;

        // Skip if too many unique values relative to total objects (not enum-like)
        double ratio = static_cast<double>(unique_values.size()) / cluster.objects.size();
        if (ratio > 0.5) continue;

        // Partition by this field
        auto partitions = partition_by_field(cluster.objects, field);

        // Remove the "" (missing/non-string) partition from consideration
        partitions.erase("");

        if (partitions.size() < 2) continue;

        // Measure distinctness
        double distinctness = measure_partition_distinctness(partitions);
        if (distinctness >= 0.15) {
            // Split the cluster
            std::vector<TypeCluster> result;
            for (auto& [val, obs_list] : partitions) {
                TypeCluster tc;
                tc.objects = std::move(obs_list);
                tc.compute_field_union();
                result.push_back(std::move(tc));
            }
            // Add back objects from the "" group (if any) to the largest cluster
            auto it = partition_by_field(cluster.objects, field);
            auto missing_it = it.find("");
            if (missing_it != it.end() && !missing_it->second.empty() && !result.empty()) {
                // Find the largest cluster
                size_t largest = 0;
                for (size_t i = 1; i < result.size(); ++i) {
                    if (result[i].objects.size() > result[largest].objects.size()) {
                        largest = i;
                    }
                }
                for (auto& obs : missing_it->second) {
                    result[largest].objects.push_back(std::move(obs));
                }
                result[largest].compute_field_union();
            }
            return result;
        }
    }

    return {cluster};
}

} // namespace autoschema
```

**Step 5: Build and run refinement tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R ValueRefinement`
Expected: All ValueRefinement tests PASS.

**Step 6: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 7: Commit**

```bash
git add src/analysis/value_refinement.h src/analysis/value_refinement.cpp \
        tests/analysis/value_refinement_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add value-based cluster refinement"
```

---

## Task 6: VariantDetector — Pass 2 Driver

**Files:**
- Create: `src/analysis/variant_detector.h`
- Create: `src/analysis/variant_detector.cpp`
- Create: `tests/analysis/variant_detector_test.cpp`
- Modify: `CMakeLists.txt` (add source)
- Modify: `tests/CMakeLists.txt` (add test)

**Step 1: Write the header**

```cpp
// src/analysis/variant_detector.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/type_cluster.h"
#include "analysis/context_path.h"
#include <map>
#include <vector>

namespace autoschema {

// Result of variant detection at a single collection node.
struct NodeVariants {
    ContextPath context;
    std::vector<TypeCluster> clusters;
};

// Pass 2 driver: runs variant detection at every collection node with objects.
class VariantDetector {
public:
    // Configure the Jaccard clustering threshold (default 0.8).
    explicit VariantDetector(double jaccard_threshold = 0.8);

    // Detect variants for a set of objects at a single collection node.
    // This is the core algorithm from design doc Section 6.1.
    std::vector<TypeCluster> detect_variants(
        const std::vector<ObjectObservation>& objects) const;

    // Run variant detection recursively over the entire collection tree.
    // Returns results for every node that contains objects.
    std::vector<NodeVariants> detect_all(const CollectionNode& root) const;

private:
    void detect_recursive(const CollectionNode& node,
                          std::vector<NodeVariants>& results) const;
    double threshold_;
};

} // namespace autoschema
```

**Step 2: Write the tests**

```cpp
// tests/analysis/variant_detector_test.cpp
#include <gtest/gtest.h>
#include "analysis/variant_detector.h"
#include "analysis/collector.h"
#include <nlohmann/json.hpp>

using autoschema::VariantDetector;
using autoschema::TypeCluster;
using autoschema::ObjectObservation;
using autoschema::NodeVariants;
using autoschema::Collector;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// --- detect_variants (single node) tests ---

TEST(VariantDetectorTest, EmptyObjects) {
    VariantDetector vd;
    auto clusters = vd.detect_variants({});
    EXPECT_TRUE(clusters.empty());
}

TEST(VariantDetectorTest, SingleObject) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 1u);
    EXPECT_FALSE(clusters[0].discriminator.has_value());
}

TEST(VariantDetectorTest, UniformObjects) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
        make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}}),
        make_obs({"name", "age"}, {{"name", "Charlie"}, {"age", 35}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 3u);
}

TEST(VariantDetectorTest, DiscriminatorBasedSplit) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u1"}, {"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}}),
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u2"}, {"name", "Bob"}, {"email", "b@b.com"}, {"age", 25}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o1"}, {"name", "Acme"}, {"tax_id", "12-34"}, {"employee_count", 500}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o2"}, {"name", "Widgets"}, {"tax_id", "98-76"}, {"employee_count", 50}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);

    // Both clusters should have discriminators
    for (const auto& c : clusters) {
        ASSERT_TRUE(c.discriminator.has_value());
        EXPECT_EQ(c.discriminator->field, "type");
    }

    // Sort by discriminator value for determinism
    std::sort(clusters.begin(), clusters.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.discriminator->value < b.discriminator->value;
              });
    EXPECT_EQ(clusters[0].discriminator->value, "org");
    EXPECT_EQ(clusters[0].objects.size(), 2u);
    EXPECT_EQ(clusters[1].discriminator->value, "user");
    EXPECT_EQ(clusters[1].objects.size(), 2u);
}

TEST(VariantDetectorTest, JaccardFallback) {
    // No discriminator field, but distinct field sets → Jaccard clustering
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"name", "email", "age"}, {{"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}}),
        make_obs({"name", "email", "age"}, {{"name", "Bob"}, {"email", "b@b.com"}, {"age", 25}}),
        make_obs({"company", "tax_id", "revenue"}, {{"company", "Acme"}, {"tax_id", "12-34"}, {"revenue", 1000000}}),
        make_obs({"company", "tax_id", "revenue"}, {{"company", "Widgets"}, {"tax_id", "98-76"}, {"revenue", 500000}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);
    // No discriminator — no field present in >= 95% of all objects that partitions cleanly
    for (const auto& c : clusters) {
        EXPECT_EQ(c.objects.size(), 2u);
    }
}

TEST(VariantDetectorTest, DesignDocExample) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"type", "id", "name", "email", "age"},
                 {{"type", "user"}, {"id", "u-001"}, {"name", "Alice"},
                  {"email", "alice@example.com"}, {"age", 30}}),
        make_obs({"type", "id", "name", "email", "age", "phone"},
                 {{"type", "user"}, {"id", "u-002"}, {"name", "Bob"},
                  {"email", "bob@example.com"}, {"age", 25}, {"phone", "+1-555-0102"}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o-001"}, {"name", "Acme Corp"},
                  {"tax_id", "12-3456789"}, {"employee_count", 500}}),
        make_obs({"type", "id", "name", "tax_id", "employee_count"},
                 {{"type", "org"}, {"id", "o-002"}, {"name", "Widgets Inc"},
                  {"tax_id", "98-7654321"}, {"employee_count", 50}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);

    std::sort(clusters.begin(), clusters.end(),
              [](const TypeCluster& a, const TypeCluster& b) {
                  return a.discriminator->value < b.discriminator->value;
              });

    // Org cluster
    EXPECT_EQ(clusters[0].discriminator->value, "org");
    EXPECT_EQ(clusters[0].objects.size(), 2u);
    EXPECT_TRUE(clusters[0].field_union.count("tax_id"));
    EXPECT_TRUE(clusters[0].field_union.count("employee_count"));

    // User cluster
    EXPECT_EQ(clusters[1].discriminator->value, "user");
    EXPECT_EQ(clusters[1].objects.size(), 2u);
    EXPECT_TRUE(clusters[1].field_union.count("email"));
    EXPECT_TRUE(clusters[1].field_union.count("age"));
}

// --- detect_all (recursive) tests ---

TEST(VariantDetectorDetectAllTest, FlatUniformRecords) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"age", 30}},
        {{"name", "Bob"}, {"age", 25}}
    };
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());

    // Only root has objects
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].context.str(), "root");
    EXPECT_EQ(results[0].clusters.size(), 1u);
    EXPECT_EQ(results[0].clusters[0].objects.size(), 2u);
}

TEST(VariantDetectorDetectAllTest, NestedArrayOfObjects) {
    Collector c;
    std::vector<json> records = {
        {{"name", "Alice"}, {"orders", json::array({{{"id", 1}}, {{"id", 2}}})}},
        {{"name", "Bob"}, {"orders", json::array({{{"id", 3}}})}}
    };
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());

    // Two nodes with objects: root and root.orders[]
    ASSERT_EQ(results.size(), 2u);

    // Sort by context path for determinism
    std::sort(results.begin(), results.end(),
              [](const NodeVariants& a, const NodeVariants& b) {
                  return a.context.str() < b.context.str();
              });

    EXPECT_EQ(results[0].context.str(), "root");
    EXPECT_EQ(results[0].clusters.size(), 1u);
    EXPECT_EQ(results[0].clusters[0].objects.size(), 2u);

    EXPECT_EQ(results[1].context.str(), "root.orders[]");
    EXPECT_EQ(results[1].clusters.size(), 1u);
    EXPECT_EQ(results[1].clusters[0].objects.size(), 3u);
}

TEST(VariantDetectorDetectAllTest, MixedTypesInNestedArray) {
    Collector c;
    std::vector<json> records = {
        {{"items", json::array({
            {{"type", "book"}, {"title", "Foo"}, {"isbn", "123"}},
            {{"type", "dvd"}, {"title", "Bar"}, {"duration", 120}}
        })}}
    };
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());

    // root and root.items[] both have objects
    ASSERT_EQ(results.size(), 2u);
    std::sort(results.begin(), results.end(),
              [](const NodeVariants& a, const NodeVariants& b) {
                  return a.context.str() < b.context.str();
              });

    // root.items[] should split into 2 clusters
    auto& items_variants = results[1];
    EXPECT_EQ(items_variants.context.str(), "root.items[]");
    EXPECT_EQ(items_variants.clusters.size(), 2u);
}

TEST(VariantDetectorDetectAllTest, ScalarOnlyNodesSkipped) {
    // Nodes with only scalar values should not produce variant results
    Collector c;
    std::vector<json> records = {json(42), json("hello")};
    c.collect(records);

    VariantDetector vd;
    auto results = vd.detect_all(c.root());
    EXPECT_TRUE(results.empty());  // root has no objects
}
```

**Step 3: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R VariantDetector`
Expected: FAIL — class not defined.

**Step 4: Implement VariantDetector**

```cpp
// src/analysis/variant_detector.cpp
#include "analysis/variant_detector.h"
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/value_refinement.h"

namespace autoschema {

VariantDetector::VariantDetector(double jaccard_threshold)
    : threshold_(jaccard_threshold) {}

std::vector<TypeCluster> VariantDetector::detect_variants(
    const std::vector<ObjectObservation>& objects) const {

    if (objects.empty()) return {};

    // Step 1: Try discriminator detection (the clean case)
    auto disc_field = find_discriminator(objects);
    if (disc_field.has_value()) {
        auto partitions = partition_by_field(objects, *disc_field);
        std::vector<TypeCluster> clusters;
        for (auto& [value, group_objects] : partitions) {
            if (value.empty()) continue;  // skip objects missing the discriminator
            TypeCluster tc;
            tc.objects = std::move(group_objects);
            tc.discriminator = Discriminator{*disc_field, value};
            tc.compute_field_union();
            clusters.push_back(std::move(tc));
        }
        // Add objects missing the discriminator to the largest cluster
        auto it = partition_by_field(objects, *disc_field);
        auto missing_it = it.find("");
        if (missing_it != it.end() && !missing_it->second.empty() && !clusters.empty()) {
            size_t largest = 0;
            for (size_t i = 1; i < clusters.size(); ++i) {
                if (clusters[i].objects.size() > clusters[largest].objects.size()) {
                    largest = i;
                }
            }
            for (auto& obs : missing_it->second) {
                clusters[largest].objects.push_back(std::move(obs));
            }
            clusters[largest].compute_field_union();
        }
        return clusters;
    }

    // Step 2: No discriminator — cluster by field-set similarity
    auto clusters = jaccard_cluster(objects, threshold_);

    // Step 3: Value-based refinement within each cluster
    std::vector<TypeCluster> refined;
    for (const auto& cluster : clusters) {
        auto sub_clusters = refine_by_values(cluster);
        for (auto& sc : sub_clusters) {
            refined.push_back(std::move(sc));
        }
    }

    return refined;
}

std::vector<NodeVariants> VariantDetector::detect_all(const CollectionNode& root) const {
    std::vector<NodeVariants> results;
    detect_recursive(root, results);
    return results;
}

void VariantDetector::detect_recursive(const CollectionNode& node,
                                        std::vector<NodeVariants>& results) const {
    // If this node has objects, run variant detection
    if (!node.objects().empty()) {
        NodeVariants nv;
        nv.context = node.context();
        nv.clusters = detect_variants(node.objects());
        results.push_back(std::move(nv));
    }

    // Recurse into field children
    for (const auto& [field_name, child] : node.field_children()) {
        detect_recursive(child, results);
    }

    // Recurse into element child
    if (node.has_element_child()) {
        detect_recursive(node.element_child(), results);
    }
}

} // namespace autoschema
```

**Step 5: Build and run variant detector tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R VariantDetector`
Expected: All VariantDetector tests PASS.

**Step 6: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 7: Commit**

```bash
git add src/analysis/variant_detector.h src/analysis/variant_detector.cpp \
        tests/analysis/variant_detector_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add VariantDetector Pass 2 driver"
```

---

## Task 7: Integration Test with Design Doc Example

**Files:**
- Create: `tests/analysis/variant_detector_integration_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test)

**Step 1: Write the integration test**

```cpp
// tests/analysis/variant_detector_integration_test.cpp
#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include <nlohmann/json.hpp>
#include <algorithm>

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

using autoschema::Collector;
using autoschema::VariantDetector;
using autoschema::ParseResult;
using autoschema::NodeVariants;
using json = nlohmann::json;

TEST(VariantDetectorIntegrationTest, DesignDocExample) {
    // Parse the design doc example NDJSON
    std::ifstream file(kTestDataDir + "/design_doc_example.ndjson");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 4u);

    // Pass 1: Collect
    Collector collector;
    rc = collector.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Pass 2: Detect variants
    VariantDetector detector;
    auto results = detector.detect_all(collector.root());

    // Should have variant results for root (the only node with objects)
    ASSERT_FALSE(results.empty());

    // Find root's results
    auto root_it = std::find_if(results.begin(), results.end(),
        [](const NodeVariants& nv) { return nv.context.str() == "root"; });
    ASSERT_NE(root_it, results.end());

    // Root should have exactly 2 clusters: user and org
    ASSERT_EQ(root_it->clusters.size(), 2u);

    auto clusters = root_it->clusters;
    std::sort(clusters.begin(), clusters.end(),
              [](const auto& a, const auto& b) {
                  return a.discriminator->value < b.discriminator->value;
              });

    // Org cluster
    EXPECT_EQ(clusters[0].discriminator->field, "type");
    EXPECT_EQ(clusters[0].discriminator->value, "org");
    EXPECT_EQ(clusters[0].objects.size(), 2u);
    EXPECT_TRUE(clusters[0].field_union.count("tax_id"));
    EXPECT_TRUE(clusters[0].field_union.count("employee_count"));
    EXPECT_TRUE(clusters[0].field_union.count("type"));
    EXPECT_TRUE(clusters[0].field_union.count("id"));
    EXPECT_TRUE(clusters[0].field_union.count("name"));

    // User cluster
    EXPECT_EQ(clusters[1].discriminator->field, "type");
    EXPECT_EQ(clusters[1].discriminator->value, "user");
    EXPECT_EQ(clusters[1].objects.size(), 2u);
    EXPECT_TRUE(clusters[1].field_union.count("email"));
    EXPECT_TRUE(clusters[1].field_union.count("age"));
    EXPECT_TRUE(clusters[1].field_union.count("type"));
    EXPECT_TRUE(clusters[1].field_union.count("id"));
    EXPECT_TRUE(clusters[1].field_union.count("name"));
    // phone is optional — present in one user
    EXPECT_TRUE(clusters[1].field_union.count("phone"));
}

TEST(VariantDetectorIntegrationTest, NestedOrdersExample) {
    std::ifstream file(kTestDataDir + "/nested_orders.json");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;

    // Pass 1
    Collector collector;
    rc = collector.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    // Pass 2
    VariantDetector detector;
    auto results = detector.detect_all(collector.root());

    // Should have variants at: root, root.orders[], root.orders[].items[], root.orders[].shipping
    EXPECT_GE(results.size(), 3u);

    // Sort for deterministic lookup
    std::sort(results.begin(), results.end(),
              [](const NodeVariants& a, const NodeVariants& b) {
                  return a.context.str() < b.context.str();
              });

    // All nodes should have exactly 1 cluster (no mixed types in this data)
    for (const auto& nv : results) {
        EXPECT_EQ(nv.clusters.size(), 1u) << "at context: " << nv.context.str();
    }
}

TEST(VariantDetectorIntegrationTest, LargeUniformData) {
    // Performance test: 1000 identical objects should cluster into 1 type quickly
    std::vector<json> records;
    records.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        records.push_back({{"id", i}, {"name", "Name" + std::to_string(i)}, {"active", true}});
    }

    Collector collector;
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    VariantDetector detector;
    auto results = detector.detect_all(collector.root());
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].clusters.size(), 1u);
    EXPECT_EQ(results[0].clusters[0].objects.size(), 1000u);
}

TEST(VariantDetectorIntegrationTest, LargeMixedData) {
    // Performance test: 500 objects of type A + 500 of type B with discriminator
    std::vector<json> records;
    records.reserve(1000);
    for (int i = 0; i < 500; ++i) {
        records.push_back({{"type", "user"}, {"name", "User" + std::to_string(i)},
                            {"email", "u" + std::to_string(i) + "@test.com"}});
    }
    for (int i = 0; i < 500; ++i) {
        records.push_back({{"type", "org"}, {"name", "Org" + std::to_string(i)},
                            {"tax_id", "TID" + std::to_string(i)}});
    }

    Collector collector;
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    VariantDetector detector;
    auto results = detector.detect_all(collector.root());
    ASSERT_EQ(results.size(), 1u);  // Only root has objects
    EXPECT_EQ(results[0].clusters.size(), 2u);

    std::sort(results[0].clusters.begin(), results[0].clusters.end(),
              [](const auto& a, const auto& b) {
                  return a.discriminator->value < b.discriminator->value;
              });
    EXPECT_EQ(results[0].clusters[0].discriminator->value, "org");
    EXPECT_EQ(results[0].clusters[0].objects.size(), 500u);
    EXPECT_EQ(results[0].clusters[1].discriminator->value, "user");
    EXPECT_EQ(results[0].clusters[1].objects.size(), 500u);
}
```

**Step 2: Build and run integration tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R VariantDetectorIntegration`
Expected: All integration tests PASS.

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 4: Commit**

```bash
git add tests/analysis/variant_detector_integration_test.cpp tests/CMakeLists.txt
git commit -m "test: add integration tests for Pass 2 variant detection"
```

---

## Task 8: Test Data for Multi-Variant Nested Structures

**Files:**
- Create: `test_data/mixed_types_nested.json`
- Modify: `tests/analysis/variant_detector_integration_test.cpp` (add test)

**Step 1: Create test data file**

```json
[
  {
    "id": 1,
    "events": [
      {"type": "click", "target": "button", "x": 100, "y": 200},
      {"type": "click", "target": "link", "x": 50, "y": 75},
      {"type": "view", "page": "/home", "duration": 30},
      {"type": "view", "page": "/about", "duration": 15}
    ]
  },
  {
    "id": 2,
    "events": [
      {"type": "click", "target": "image", "x": 300, "y": 400},
      {"type": "view", "page": "/products", "duration": 60},
      {"type": "purchase", "item": "widget", "amount": 29.99, "currency": "USD"}
    ]
  }
]
```

**Step 2: Add integration test for multi-variant nested data**

Add to `tests/analysis/variant_detector_integration_test.cpp`:

```cpp
TEST(VariantDetectorIntegrationTest, MixedTypesNested) {
    std::ifstream file(kTestDataDir + "/mixed_types_nested.json");
    ASSERT_TRUE(file.is_open());
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    ParseResult parse_result;
    std::string error;
    int rc = autoschema::parse_json(content, parse_result, error);
    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(parse_result.records.size(), 2u);

    Collector collector;
    rc = collector.collect(parse_result.records);
    ASSERT_EQ(rc, 0);

    VariantDetector detector;
    auto results = detector.detect_all(collector.root());

    // Find root.events[] results
    auto events_it = std::find_if(results.begin(), results.end(),
        [](const NodeVariants& nv) { return nv.context.str() == "root.events[]"; });
    ASSERT_NE(events_it, results.end());

    // Events should split into multiple clusters (click, view, purchase have different fields)
    // "type" field is a discriminator
    EXPECT_GE(events_it->clusters.size(), 2u);

    // All clusters should have discriminator on "type"
    for (const auto& cluster : events_it->clusters) {
        ASSERT_TRUE(cluster.discriminator.has_value());
        EXPECT_EQ(cluster.discriminator->field, "type");
    }
}
```

**Step 3: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R VariantDetectorIntegration`
Expected: All tests PASS.

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 5: Commit**

```bash
git add test_data/mixed_types_nested.json tests/analysis/variant_detector_integration_test.cpp
git commit -m "test: add multi-variant nested structure test data and test"
```

---

## Task 9: Edge Case Tests

**Files:**
- Modify: `tests/analysis/variant_detector_test.cpp` (add edge case tests)

**Step 1: Add edge case tests**

Add to `tests/analysis/variant_detector_test.cpp`:

```cpp
TEST(VariantDetectorTest, AllIdenticalObjects) {
    VariantDetector vd;
    std::vector<ObjectObservation> objects;
    for (int i = 0; i < 10; ++i) {
        objects.push_back(make_obs({"name", "age"}, {{"name", "Same"}, {"age", 30}}));
    }
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 10u);
}

TEST(VariantDetectorTest, EmptyObjectsInCollection) {
    // Objects with zero fields
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({}, {}),
        make_obs({}, {})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);
    EXPECT_EQ(clusters[0].objects.size(), 2u);
}

TEST(VariantDetectorTest, ManySmallClusters) {
    // Three distinct types with no common fields
    VariantDetector vd;
    std::vector<ObjectObservation> objects = {
        make_obs({"a1", "a2", "a3"}, {{"a1", "x"}, {"a2", "y"}, {"a3", "z"}}),
        make_obs({"b1", "b2", "b3"}, {{"b1", "x"}, {"b2", "y"}, {"b3", "z"}}),
        make_obs({"c1", "c2", "c3"}, {{"c1", "x"}, {"c2", "y"}, {"c3", "z"}})
    };
    auto clusters = vd.detect_variants(objects);
    EXPECT_EQ(clusters.size(), 3u);
}

TEST(VariantDetectorTest, CustomThreshold) {
    // With a very low threshold, objects that would normally be separate get merged
    VariantDetector vd(0.3);
    std::vector<ObjectObservation> objects = {
        make_obs({"a", "b", "c", "d", "e"}, {{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}, {"e", "5"}}),
        make_obs({"a", "b", "c", "d", "f"}, {{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}, {"f", "5"}})
    };
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 1u);  // 4/6 = 0.67 > 0.3 threshold
}
```

**Step 2: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R VariantDetector`
Expected: All tests PASS.

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 4: Commit**

```bash
git add tests/analysis/variant_detector_test.cpp
git commit -m "test: add edge case tests for variant detection"
```

---

## Completion Checklist

- [ ] `TypeCluster` and `Discriminator` structs defined and tested
- [ ] `jaccard_similarity()` function implemented and tested (6 tests)
- [ ] `jaccard_cluster()` implemented with hash-group optimization and tested (8+ tests)
- [ ] `find_discriminator()` implemented and tested (7+ tests)
- [ ] `partition_by_field()` and `measure_partition_distinctness()` implemented and tested
- [ ] `refine_by_values()` implemented and tested (5 tests)
- [ ] `VariantDetector` class with `detect_variants()` and `detect_all()` implemented and tested
- [ ] Integration test with design doc example (user/org → 2 clusters with discriminators)
- [ ] Integration test with nested orders data
- [ ] Integration test with multi-variant nested events data
- [ ] Performance test with 1000+ objects completes quickly
- [ ] Edge case tests: empty, single, identical, no fields
- [ ] All tests pass (existing + new)
- [ ] Build succeeds with no warnings
