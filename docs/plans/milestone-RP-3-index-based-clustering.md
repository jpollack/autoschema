# RP-3: Index-Based Clustering — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace `ObjectObservation` copies throughout the clustering pipeline (Pass 2) with index-based references into the collector's data, eliminating the single largest unnecessary copy in the pipeline.

**Architecture:** Define an `IndexCluster` struct that stores `vector<size_t>` (indices into the objects vector) instead of `vector<ObjectObservation>`. Change `jaccard_cluster()`, `partition_by_field()`, `refine_by_values()`, `detect_variants()`, and `NodeVariants` to use `IndexCluster`. The Refiner (Pass 3) reads `IndexCluster`s and resolves indices back to `ObjectObservation` references when building `RegisteredType`s. The key insight: the objects vector is `const&` throughout — all functions reference the collector's data. By storing indices instead of copies, clustering becomes a lightweight integer-shuffling operation.

**Tech Stack:** C++20, nlohmann/json, GoogleTest, CMake

---

## Task 1: Define IndexCluster struct and update jaccard_cluster return type

**Files:**
- Modify: `src/analysis/jaccard_cluster.h`
- Modify: `src/analysis/jaccard_cluster.cpp`
- Modify: `tests/analysis/jaccard_cluster_test.cpp`

**Step 1: Add IndexCluster to jaccard_cluster.h**

Replace the entire `src/analysis/jaccard_cluster.h` with:

```cpp
// src/analysis/jaccard_cluster.h
#pragma once

#include "analysis/collection_node.h"
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace autoschema {

struct Discriminator;  // forward declaration

// A cluster of object indices with metadata. Indices reference the objects vector
// passed to the clustering/detection functions.
struct IndexCluster {
    std::vector<size_t> object_indices;
    std::set<std::string> field_union;
    std::optional<Discriminator> discriminator;
    double confidence = 1.0;
    bool confidence_is_set = false;

    // Compute field_union from the referenced objects.
    void compute_field_union(const std::vector<ObjectObservation>& objects);
};

// Compute Jaccard similarity between two field sets: |intersection| / |union|.
double jaccard_similarity(const std::set<std::string>& a, const std::set<std::string>& b);

// Cluster objects by field-set similarity using agglomerative clustering.
// Returns IndexClusters with indices into the objects vector.
// threshold: minimum Jaccard similarity for merging (default 0.8).
std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold = 0.8);

} // namespace autoschema
```

Note: We forward-declare `Discriminator` and include `collection_node.h` (for `ObjectObservation`). The `type_cluster.h` include is removed — `IndexCluster` replaces `TypeCluster` in the clustering pipeline.

**Step 2: Update jaccard_cluster.cpp**

Replace `src/analysis/jaccard_cluster.cpp` with:

```cpp
// src/analysis/jaccard_cluster.cpp
#include "analysis/jaccard_cluster.h"
#include <map>

namespace autoschema {

void IndexCluster::compute_field_union(const std::vector<ObjectObservation>& objects) {
    field_union.clear();
    for (size_t idx : object_indices) {
        field_union.insert(objects[idx].field_names.begin(),
                           objects[idx].field_names.end());
    }
}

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

std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold) {
    if (objects.empty()) return {};

    // Step 1: Group objects with identical field sets (deduplication optimization).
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
        cluster_groups.erase(cluster_groups.begin() + static_cast<ptrdiff_t>(best_j));
        cluster_field_unions.erase(cluster_field_unions.begin() + static_cast<ptrdiff_t>(best_j));
    }

    // Step 3: Build IndexCluster results — just collect indices, no copies.
    std::vector<IndexCluster> result;
    result.reserve(cluster_groups.size());
    for (size_t ci = 0; ci < cluster_groups.size(); ++ci) {
        IndexCluster ic;
        for (size_t gi : cluster_groups[ci]) {
            for (size_t oi : groups[gi].object_indices) {
                ic.object_indices.push_back(oi);
            }
        }
        ic.field_union = cluster_field_unions[ci];
        result.push_back(std::move(ic));
    }

    return result;
}

} // namespace autoschema
```

The key change is in Step 3: instead of `tc.objects.push_back(objects[oi])` (copying ObjectObservation), we do `ic.object_indices.push_back(oi)` (storing an integer).

**Step 3: Update jaccard_cluster_test.cpp**

All tests that access `.objects` on clusters must change to access `.object_indices`. The test creates `ObjectObservation` vectors and passes them to `jaccard_cluster()`, then checks results.

In `tests/analysis/jaccard_cluster_test.cpp`, make these changes:

1. Replace `#include "analysis/type_cluster.h"` with `#include "analysis/jaccard_cluster.h"` (if not already).

2. Every assertion that checks `cluster.objects.size()` becomes `cluster.object_indices.size()`.

3. Every assertion that accesses `cluster.objects[i]` becomes an index check: verify the index is in `cluster.object_indices`, then look up in the original objects vector.

Specifically — for each test, change all occurrences of:
- `clusters[N].objects.size()` → `clusters[N].object_indices.size()`
- `clusters[N].objects[M].field_names` → `objects[clusters[N].object_indices[M]].field_names` (where `objects` is the input vector)

Since this is mechanical, the exact changes depend on the test structure. The pattern is consistent: replace `.objects` access with index resolution through the original vector.

**Step 4: Build and run jaccard_cluster tests**

Run: `cmake --build build && ctest --test-dir build -R JaccardCluster --output-on-failure`

Expected: All JaccardCluster tests pass.

**Step 5: Commit**

```bash
git add src/analysis/jaccard_cluster.h src/analysis/jaccard_cluster.cpp tests/analysis/jaccard_cluster_test.cpp
git commit -m "refactor: jaccard_cluster returns IndexCluster with indices instead of copies"
```

---

## Task 2: Update partition_by_field and measure_partition_distinctness to be index-based

**Files:**
- Modify: `src/analysis/discriminator.h`
- Modify: `src/analysis/discriminator.cpp`
- Modify: `tests/analysis/discriminator_test.cpp`

**Step 1: Update discriminator.h**

Change `partition_by_field` to return `map<string, vector<size_t>>` (indices) instead of `map<string, vector<ObjectObservation>>`. Change `measure_partition_distinctness` to accept `map<string, vector<size_t>>` plus the objects vector.

Replace the function declarations in `src/analysis/discriminator.h`:

```cpp
// Partition objects by the value of a given field.
// Objects missing the field or with non-string values are placed in a group keyed "".
// Returns indices into the objects vector.
std::map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    const std::string& field_name);

// Measure how distinct the field sets are across partitions.
// Returns a score in [0.0, 1.0] where 1.0 means perfectly distinct.
double measure_partition_distinctness(
    const std::map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects);
```

**Step 2: Update discriminator.cpp**

Replace `partition_by_field`:

```cpp
std::map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    const std::string& field_name) {

    std::map<std::string, std::vector<size_t>> result;
    for (size_t i = 0; i < objects.size(); ++i) {
        auto it = objects[i].field_values.find(field_name);
        if (it == objects[i].field_values.end() || !it->second.is_string()) {
            result[""].push_back(i);
        } else {
            result[it->second.get<std::string>()].push_back(i);
        }
    }
    return result;
}
```

Replace `measure_partition_distinctness`:

```cpp
double measure_partition_distinctness(
    const std::map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects) {

    if (partitions.size() < 2) return 0.0;

    // Compute the field-set union for each partition
    std::vector<std::set<std::string>> field_sets;
    for (const auto& [val, indices] : partitions) {
        std::set<std::string> fs;
        for (size_t idx : indices) {
            fs.insert(objects[idx].field_names.begin(), objects[idx].field_names.end());
        }
        field_sets.push_back(std::move(fs));
    }

    // Average pairwise symmetric difference ratio
    double total = 0.0;
    size_t pair_count = 0;
    for (size_t i = 0; i < field_sets.size(); ++i) {
        for (size_t j = i + 1; j < field_sets.size(); ++j) {
            double sim = jaccard_similarity(field_sets[i], field_sets[j]);
            total += (1.0 - sim);
            ++pair_count;
        }
    }
    return pair_count > 0 ? total / pair_count : 0.0;
}
```

Update `find_discriminator` to pass `objects` to `measure_partition_distinctness`:

Change line:
```cpp
        double distinctness = measure_partition_distinctness(partitions);
```
to:
```cpp
        double distinctness = measure_partition_distinctness(partitions, objects);
```

**Step 3: Update discriminator_test.cpp**

All tests that call `partition_by_field` and access the result's values as `vector<ObjectObservation>` must change to access them as `vector<size_t>`. The pattern:

- `result["value"].size()` stays the same (still checking partition size)
- `result["value"][0].field_names` → `objects[result["value"][0]].field_names` (resolve index)
- `measure_partition_distinctness(partitions)` → `measure_partition_distinctness(partitions, objects)`

**Step 4: Build and run discriminator tests**

Run: `cmake --build build && ctest --test-dir build -R DiscriminatorTest --output-on-failure`

Expected: All DiscriminatorTest tests pass.

**Step 5: Commit**

```bash
git add src/analysis/discriminator.h src/analysis/discriminator.cpp tests/analysis/discriminator_test.cpp
git commit -m "refactor: partition_by_field returns indices instead of ObjectObservation copies"
```

---

## Task 3: Update refine_by_values to work with IndexCluster

**Files:**
- Modify: `src/analysis/value_refinement.h`
- Modify: `src/analysis/value_refinement.cpp`
- Modify: `tests/analysis/value_refinement_test.cpp`

**Step 1: Update value_refinement.h**

Change the signature to accept and return `IndexCluster`:

```cpp
// src/analysis/value_refinement.h
#pragma once

#include "analysis/jaccard_cluster.h"
#include "config.h"
#include <vector>

namespace autoschema {

// Within a cluster, check low-cardinality string fields for sub-populations
// with meaningfully different field sets. If found, split the cluster.
// Returns a vector of refined clusters (may be 1 if no refinement needed).
std::vector<IndexCluster> refine_by_values(const IndexCluster& cluster,
                                            const std::vector<ObjectObservation>& objects,
                                            const DiscriminatorConfig& dc = {});

} // namespace autoschema
```

**Step 2: Update value_refinement.cpp**

Replace with index-based implementation:

```cpp
// src/analysis/value_refinement.cpp
#include "analysis/value_refinement.h"
#include "analysis/discriminator.h"
#include <set>
#include <map>

namespace autoschema {

std::vector<IndexCluster> refine_by_values(const IndexCluster& cluster,
                                            const std::vector<ObjectObservation>& objects,
                                            const DiscriminatorConfig& dc) {
    if (cluster.object_indices.size() < 2) {
        return {cluster};
    }

    // Build a sub-vector of the objects this cluster references
    // (for partition_by_field which takes a vector<ObjectObservation>&)
    // Instead of copying, we call partition_by_field on the full objects vector
    // and then remap the indices.

    for (const auto& field : cluster.field_union) {
        // Count how many cluster objects have this field as a string
        std::set<std::string> unique_values;
        for (size_t idx : cluster.object_indices) {
            auto it = objects[idx].field_values.find(field);
            if (it == objects[idx].field_values.end()) continue;
            if (!it->second.is_string()) continue;
            unique_values.insert(it->second.get<std::string>());
            if (unique_values.size() > dc.max_cardinality) break;
        }

        if (unique_values.size() < 2 || unique_values.size() > dc.max_cardinality) continue;

        double ratio = static_cast<double>(unique_values.size()) / cluster.object_indices.size();
        if (ratio > 0.5) continue;

        // Partition this cluster's indices by the field value
        std::map<std::string, std::vector<size_t>> partitions;
        for (size_t idx : cluster.object_indices) {
            auto it = objects[idx].field_values.find(field);
            if (it == objects[idx].field_values.end() || !it->second.is_string()) {
                partitions[""].push_back(idx);
            } else {
                partitions[it->second.get<std::string>()].push_back(idx);
            }
        }

        // Extract missing partition
        std::vector<size_t> missing_indices;
        auto empty_it = partitions.find("");
        if (empty_it != partitions.end()) {
            missing_indices = std::move(empty_it->second);
            partitions.erase(empty_it);
        }

        if (partitions.size() < 2) continue;

        // Measure distinctness
        double distinctness = measure_partition_distinctness(partitions, objects);
        if (distinctness >= dc.min_distinctness) {
            std::vector<IndexCluster> result;
            for (auto& [val, indices] : partitions) {
                IndexCluster ic;
                ic.object_indices = std::move(indices);
                ic.compute_field_union(objects);
                ic.confidence = 1.0;
                ic.confidence_is_set = true;
                result.push_back(std::move(ic));
            }
            // Add missing indices to largest cluster
            if (!missing_indices.empty() && !result.empty()) {
                size_t largest = 0;
                for (size_t i = 1; i < result.size(); ++i) {
                    if (result[i].object_indices.size() > result[largest].object_indices.size()) {
                        largest = i;
                    }
                }
                for (size_t idx : missing_indices) {
                    result[largest].object_indices.push_back(idx);
                }
                result[largest].compute_field_union(objects);
            }
            return result;
        }
    }

    return {cluster};
}

} // namespace autoschema
```

**Step 3: Update value_refinement_test.cpp**

Tests create `TypeCluster` objects; change them to create `IndexCluster` objects with indices into a shared objects vector. The pattern:

- Instead of `tc.objects = {...}`, create a `vector<ObjectObservation> objects` and set `ic.object_indices = {0, 1, 2, ...}`.
- Call `refine_by_values(ic, objects, dc)` instead of `refine_by_values(tc, dc)`.
- Check `.object_indices.size()` instead of `.objects.size()`.

**Step 4: Build and run value refinement tests**

Run: `cmake --build build && ctest --test-dir build -R ValueRefinement --output-on-failure`

Expected: All ValueRefinement tests pass.

**Step 5: Commit**

```bash
git add src/analysis/value_refinement.h src/analysis/value_refinement.cpp tests/analysis/value_refinement_test.cpp
git commit -m "refactor: refine_by_values works with IndexCluster indices"
```

---

## Task 4: Update variant_detector to use IndexCluster throughout

**Files:**
- Modify: `src/analysis/variant_detector.h`
- Modify: `src/analysis/variant_detector.cpp`
- Modify: `src/analysis/type_equivalence.h`
- Modify: `src/analysis/type_equivalence.cpp`
- Modify: `tests/analysis/variant_detector_test.cpp`

**Step 1: Update variant_detector.h**

Change `NodeVariants` and `detect_variants` to use `IndexCluster`:

```cpp
// src/analysis/variant_detector.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/context_path.h"
#include "config.h"
#include <vector>

namespace autoschema {

// Result of variant detection at a single collection node.
struct NodeVariants {
    ContextPath context;
    std::vector<IndexCluster> clusters;
};

// Pass 2 driver: runs variant detection at every collection node with objects.
class VariantDetector {
public:
    explicit VariantDetector(double jaccard_threshold = 0.8, size_t max_depth = 64,
                             const DiscriminatorConfig& dc = {});

    // Detect variants for a set of objects at a single collection node.
    std::vector<IndexCluster> detect_variants(
        const std::vector<ObjectObservation>& objects) const;

    // Run variant detection recursively over the entire collection tree.
    std::vector<NodeVariants> detect_all(const CollectionNode& root) const;

private:
    void detect_recursive(const CollectionNode& node,
                          std::vector<NodeVariants>& results,
                          size_t depth) const;
    double threshold_;
    size_t max_depth_;
    DiscriminatorConfig disc_config_;
};

} // namespace autoschema
```

**Step 2: Update variant_detector.cpp**

The discriminator path now returns `IndexCluster` instead of `TypeCluster`. The key changes:

```cpp
// src/analysis/variant_detector.cpp
#include "analysis/variant_detector.h"
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/value_refinement.h"
#include <algorithm>

namespace autoschema {

VariantDetector::VariantDetector(double jaccard_threshold, size_t max_depth,
                                 const DiscriminatorConfig& dc)
    : threshold_(jaccard_threshold), max_depth_(max_depth), disc_config_(dc) {}

std::vector<IndexCluster> VariantDetector::detect_variants(
    const std::vector<ObjectObservation>& objects) const {

    if (objects.empty()) return {};

    // Step 1: Try discriminator detection (the clean case)
    auto disc_field = find_discriminator(objects, disc_config_);
    if (disc_field.has_value()) {
        auto partitions = partition_by_field(objects, *disc_field);
        std::vector<IndexCluster> clusters;
        for (auto& [value, group_indices] : partitions) {
            if (value.empty()) continue;
            IndexCluster ic;
            ic.object_indices = std::move(group_indices);
            ic.discriminator = Discriminator{*disc_field, value};
            ic.compute_field_union(objects);
            clusters.push_back(std::move(ic));
        }
        // Add objects missing the discriminator to the largest cluster
        auto missing_it = partitions.find("");
        if (missing_it != partitions.end() && !missing_it->second.empty() && !clusters.empty()) {
            size_t largest = 0;
            for (size_t i = 1; i < clusters.size(); ++i) {
                if (clusters[i].object_indices.size() > clusters[largest].object_indices.size()) {
                    largest = i;
                }
            }
            for (size_t idx : missing_it->second) {
                clusters[largest].object_indices.push_back(idx);
            }
            clusters[largest].compute_field_union(objects);
        }
        return clusters;
    }

    // Step 2: No discriminator — cluster by field-set similarity
    auto clusters = jaccard_cluster(objects, threshold_);

    // Step 3: Value-based refinement within each cluster
    std::vector<IndexCluster> refined;
    for (const auto& cluster : clusters) {
        auto sub_clusters = refine_by_values(cluster, objects, disc_config_);
        for (auto& sc : sub_clusters) {
            refined.push_back(std::move(sc));
        }
    }

    // Compute confidence for Jaccard-clustered results
    if (refined.size() == 1) {
        refined[0].confidence = 1.0;
    } else {
        for (size_t i = 0; i < refined.size(); ++i) {
            if (refined[i].confidence_is_set) continue;
            double min_distance = 1.0;
            for (size_t j = 0; j < refined.size(); ++j) {
                if (i == j) continue;
                double sim = jaccard_similarity(refined[i].field_union, refined[j].field_union);
                double dist = 1.0 - sim;
                if (dist < min_distance) min_distance = dist;
            }
            double threshold_distance = 1.0 - threshold_;
            if (threshold_distance > 0.0) {
                refined[i].confidence = std::min(1.0, min_distance / threshold_distance);
            } else {
                refined[i].confidence = 1.0;
            }
        }
    }

    return refined;
}

std::vector<NodeVariants> VariantDetector::detect_all(const CollectionNode& root) const {
    std::vector<NodeVariants> results;
    detect_recursive(root, results, 0);
    return results;
}

void VariantDetector::detect_recursive(const CollectionNode& node,
                                        std::vector<NodeVariants>& results,
                                        size_t depth) const {
    if (depth >= max_depth_) return;

    if (!node.objects().empty()) {
        NodeVariants nv;
        nv.context = node.context();
        nv.clusters = detect_variants(node.objects());
        results.push_back(std::move(nv));
    }

    for (const auto& [field_name, child] : node.field_children()) {
        detect_recursive(child, results, depth + 1);
    }

    if (node.has_element_child()) {
        detect_recursive(node.element_child(), results, depth + 1);
    }
}

} // namespace autoschema
```

**Step 3: Update type_equivalence to compare IndexCluster**

In `src/analysis/type_equivalence.h`:

```cpp
// src/analysis/type_equivalence.h
#pragma once

#include "analysis/jaccard_cluster.h"
#include <set>
#include <string>

namespace autoschema {

// Compare two IndexClusters from different context paths.
// Equivalent if:
//   1. Jaccard similarity of field sets > threshold
//   2. If both have discriminators, the discriminator field name is the same
bool types_are_equivalent(const IndexCluster& a, const IndexCluster& b,
                          double threshold = 0.9);

} // namespace autoschema
```

In `src/analysis/type_equivalence.cpp`:

```cpp
// src/analysis/type_equivalence.cpp
#include "analysis/type_equivalence.h"
#include "analysis/jaccard_cluster.h"

namespace autoschema {

bool types_are_equivalent(const IndexCluster& a, const IndexCluster& b,
                          double threshold) {
    if (a.field_union.empty() && b.field_union.empty()) {
        return true;
    }

    double sim = jaccard_similarity(a.field_union, b.field_union);
    if (sim <= threshold) {
        return false;
    }

    if (a.discriminator.has_value() && b.discriminator.has_value()) {
        if (a.discriminator->field != b.discriminator->field) {
            return false;
        }
    }

    return true;
}

} // namespace autoschema
```

**Step 4: Update variant_detector_test.cpp**

All tests that check `.objects` on clusters change to check `.object_indices`. The objects are still in the `CollectionNode`'s internal storage (returned by `node.objects()`), and `detect_variants` receives them by const ref. Tests that create `ObjectObservation` vectors and call `detect_variants()` directly: replace all `.objects.size()` with `.object_indices.size()` and all `.objects[N]` with `objects[clusters[M].object_indices[N]]`.

**Step 5: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -LE slow`

Expected: ALL tests pass. This is the critical verification step — the refiner and all downstream consumers must still work correctly.

**Step 6: Commit**

```bash
git add src/analysis/variant_detector.h src/analysis/variant_detector.cpp \
        src/analysis/type_equivalence.h src/analysis/type_equivalence.cpp \
        tests/analysis/variant_detector_test.cpp
git commit -m "refactor: variant_detector and type_equivalence use IndexCluster throughout"
```

---

## Task 5: Update Refiner to consume IndexCluster from NodeVariants

**Files:**
- Modify: `src/analysis/refiner.h`
- Modify: `src/analysis/refiner.cpp`

**Step 1: Update refiner.cpp**

The refiner's `refine()` method iterates `node_variants` and copies `cluster.objects` into `RegisteredType::objects`. With `IndexCluster`, the refiner must resolve indices back to `ObjectObservation` references.

The key insight: each `NodeVariants` has a `context` that corresponds to a `CollectionNode`. The `detect_variants` call receives `node.objects()` — a `const vector<ObjectObservation>&`. The indices in `IndexCluster::object_indices` are into **that specific node's objects vector**. We need to pass the `CollectionNode` root so the refiner can look up the correct objects vector for each context.

Update the `ContextualCluster` struct and the loop that builds `RegisteredType`:

In `src/analysis/refiner.h`, the method signature already takes `const CollectionNode& root` — no change needed to the header.

In `src/analysis/refiner.cpp`, update `refine()`:

The `ContextualCluster` becomes:

```cpp
struct ContextualCluster {
    ContextPath context;
    IndexCluster cluster;
    const std::vector<ObjectObservation>* objects_ptr;  // pointer to the node's objects
};
```

We need a helper to find the `CollectionNode` for a given context path. The simplest approach: build a map from context path string to `const vector<ObjectObservation>*` by walking the tree once:

```cpp
static void build_objects_map(const CollectionNode& node,
                               std::map<std::string, const std::vector<ObjectObservation>*>& out) {
    if (!node.objects().empty()) {
        out[node.context().str()] = &node.objects();
    }
    for (const auto& [field_name, child] : node.field_children()) {
        build_objects_map(child, out);
    }
    if (node.has_element_child()) {
        build_objects_map(node.element_child(), out);
    }
}
```

Then in `refine()`:

```cpp
int Refiner::refine(const std::vector<NodeVariants>& node_variants,
                    const CollectionNode& root) {
    registry_ = TypeRegistry{};

    // Build context -> objects mapping
    std::map<std::string, const std::vector<ObjectObservation>*> objects_map;
    build_objects_map(root, objects_map);

    struct ContextualCluster {
        ContextPath context;
        IndexCluster cluster;
        const std::vector<ObjectObservation>* objects_ptr;
    };
    std::vector<ContextualCluster> all_clusters;

    for (const auto& nv : node_variants) {
        auto map_it = objects_map.find(nv.context.str());
        const std::vector<ObjectObservation>* obj_ptr = nullptr;
        if (map_it != objects_map.end()) {
            obj_ptr = map_it->second;
        }
        for (const auto& cluster : nv.clusters) {
            all_clusters.push_back({nv.context, cluster, obj_ptr});
        }
    }

    // Union-find (unchanged)
    std::vector<size_t> parent(all_clusters.size());
    std::iota(parent.begin(), parent.end(), size_t{0});

    auto find = [&](size_t x) -> size_t {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };

    auto unite = [&](size_t x, size_t y) {
        size_t rx = find(x), ry = find(y);
        if (rx != ry) parent[rx] = ry;
    };

    for (size_t i = 0; i < all_clusters.size(); ++i) {
        for (size_t j = i + 1; j < all_clusters.size(); ++j) {
            if (all_clusters[i].context == all_clusters[j].context) continue;
            if (types_are_equivalent(all_clusters[i].cluster,
                                     all_clusters[j].cluster,
                                     equivalence_threshold_)) {
                unite(i, j);
            }
        }
    }

    std::map<size_t, std::vector<size_t>> root_to_group;
    for (size_t i = 0; i < all_clusters.size(); ++i) {
        root_to_group[find(i)].push_back(i);
    }

    std::vector<std::vector<size_t>> groups;
    groups.reserve(root_to_group.size());
    for (auto& [root, members] : root_to_group) {
        groups.push_back(std::move(members));
    }

    // Build registered types — resolve indices to ObjectObservation copies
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

        // Resolve indices to actual ObjectObservation objects
        for (size_t idx : group) {
            const auto& cc = all_clusters[idx];
            if (cc.objects_ptr) {
                for (size_t oi : cc.cluster.object_indices) {
                    rt.objects.push_back((*cc.objects_ptr)[oi]);
                }
            }
            rt.field_union.insert(cc.cluster.field_union.begin(),
                                  cc.cluster.field_union.end());
        }

        rt.count = rt.objects.size();

        for (size_t idx : group) {
            if (all_clusters[idx].cluster.discriminator.has_value()) {
                rt.discriminator = all_clusters[idx].cluster.discriminator;
                break;
            }
        }

        double min_confidence = 1.0;
        for (size_t idx : group) {
            if (all_clusters[idx].cluster.confidence < min_confidence) {
                min_confidence = all_clusters[idx].cluster.confidence;
            }
        }
        rt.confidence = min_confidence;

        registry_.add_type(std::move(rt));
    }

    split_by_context();

    ContextTypeMap context_to_types;
    for (size_t i = 0; i < registry_.size(); ++i) {
        for (const auto& ctx : registry_.at(i).contexts) {
            context_to_types[ctx.str()].push_back(i);
        }
    }

    detect_structural_refs(root, context_to_types);
    return 0;
}
```

Note: `RegisteredType::objects` stays as `vector<ObjectObservation>` for now — that's RP-5's job to change to indices. Here in RP-3, we copy from the collector's data into the RegisteredType at the refiner boundary. The improvement is that Pass 2 (clustering) no longer copies — only the Refiner does one final copy.

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -LE slow`

Expected: ALL tests pass (435 total, 434 run).

**Step 3: Commit**

```bash
git add src/analysis/refiner.h src/analysis/refiner.cpp
git commit -m "refactor: Refiner consumes IndexCluster from NodeVariants, resolves indices"
```

---

## Task 6: Remove TypeCluster from the clustering pipeline

**Files:**
- Modify: `src/analysis/type_cluster.h`
- Modify: `src/analysis/type_cluster.cpp`

**Step 1: Check remaining TypeCluster usage**

At this point, `TypeCluster` should only be used by:
- `type_cluster.h` / `type_cluster.cpp` — the definition itself
- `type_registry.h` — includes `type_cluster.h` for the `Discriminator` struct
- Tests that might still reference it

The `Discriminator` struct lives in `type_cluster.h` and is used by `IndexCluster`, `RegisteredType`, and many other places. We should **move `Discriminator` to its own header** or keep it in `type_cluster.h` while removing the `TypeCluster` struct.

The simplest approach: keep `type_cluster.h` but it now only defines `Discriminator`. Rename would be nice but is scope creep — just remove `TypeCluster` struct and `compute_field_union` method.

Replace `src/analysis/type_cluster.h`:

```cpp
// src/analysis/type_cluster.h
#pragma once

#include <optional>
#include <string>

namespace autoschema {

// Identifies a discriminator field and the value for this cluster.
struct Discriminator {
    std::string field;
    std::string value;
};

} // namespace autoschema
```

Remove `src/analysis/type_cluster.cpp` (or empty it to just the namespace):

```cpp
// src/analysis/type_cluster.cpp
// TypeCluster removed in RP-3 — Discriminator is now a trivial struct.
```

**Step 2: Fix any remaining includes and references**

- `type_registry.h` includes `type_cluster.h` for `Discriminator` — still works since we kept `Discriminator` there.
- `jaccard_cluster.h` now forward-declares `Discriminator` — needs to include `type_cluster.h` instead. Update `jaccard_cluster.h` to replace `struct Discriminator;` forward declaration with `#include "analysis/type_cluster.h"`.

**Step 3: Update type_cluster_test.cpp**

The existing `TypeClusterTest` tests test `TypeCluster::compute_field_union()` which no longer exists. Replace them with tests for `IndexCluster::compute_field_union()`:

```cpp
#include <gtest/gtest.h>
#include "analysis/jaccard_cluster.h"
#include "analysis/type_cluster.h"

TEST(IndexClusterTest, EmptyCluster) {
    autoschema::IndexCluster ic;
    EXPECT_TRUE(ic.object_indices.empty());
    EXPECT_TRUE(ic.field_union.empty());
    EXPECT_FALSE(ic.discriminator.has_value());
    EXPECT_EQ(ic.confidence, 1.0);
    EXPECT_FALSE(ic.confidence_is_set);
}

TEST(IndexClusterTest, ComputeFieldUnion) {
    std::vector<autoschema::ObjectObservation> objects;
    autoschema::ObjectObservation obs1;
    obs1.field_names = {"name", "age"};
    autoschema::ObjectObservation obs2;
    obs2.field_names = {"name", "email"};
    objects.push_back(std::move(obs1));
    objects.push_back(std::move(obs2));

    autoschema::IndexCluster ic;
    ic.object_indices = {0, 1};
    ic.compute_field_union(objects);

    EXPECT_EQ(ic.field_union.size(), 3u);
    EXPECT_TRUE(ic.field_union.count("name"));
    EXPECT_TRUE(ic.field_union.count("age"));
    EXPECT_TRUE(ic.field_union.count("email"));
}

TEST(IndexClusterTest, DiscriminatorOptional) {
    autoschema::IndexCluster ic;
    EXPECT_FALSE(ic.discriminator.has_value());

    ic.discriminator = autoschema::Discriminator{"type", "user"};
    EXPECT_TRUE(ic.discriminator.has_value());
    EXPECT_EQ(ic.discriminator->field, "type");
    EXPECT_EQ(ic.discriminator->value, "user");
}
```

**Step 4: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -LE slow`

Expected: ALL tests pass. If any test still references `TypeCluster`, fix it.

**Step 5: Commit**

```bash
git add src/analysis/type_cluster.h src/analysis/type_cluster.cpp \
        src/analysis/jaccard_cluster.h tests/analysis/type_cluster_test.cpp
git commit -m "refactor: remove TypeCluster struct, keep Discriminator, IndexCluster replaces it"
```

---

## Task 7: Update remaining tests and integration tests

**Files:**
- Modify: `tests/analysis/variant_detector_integration_test.cpp`
- Modify: `tests/analysis/type_equivalence_test.cpp` (if exists)
- Modify: `tests/analysis/refiner_test.cpp` (if exists)
- Modify: any other test files that reference `TypeCluster`

**Step 1: Find all remaining TypeCluster references**

Run: `grep -rn "TypeCluster" tests/ src/`

Fix every remaining reference. In test files, `TypeCluster` should be replaced with `IndexCluster` where it was used for clustering results. In integration tests that go through the full pipeline, the changes should be minimal since the pipeline's entry and exit points haven't changed (collector input → serialized output).

**Step 2: Build and run ALL tests including E2E**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -LE slow`

Expected: ALL tests pass (435 total, 434 run).

**Step 3: Verify E2E output is identical**

Run the tool on all golden test fixtures and verify output hasn't changed:

```bash
for f in design_doc_example.ndjson nested_orders.json mixed_types_nested.json single_object.json simple_array.json with_comments.jsonc api_envelope.json string_formats.ndjson log_data.ndjson deep_nested.json empty.json always_empty_arrays.ndjson; do
  base=$(echo "$f" | sed 's/\.[^.]*$//').expected.json
  ./build/autoschema "test_data/$f" 2>/dev/null > /tmp/rp3_verify.json
  python3 -c "import json; a=json.load(open('/tmp/rp3_verify.json')); b=json.load(open('test_data/expected/$base')); assert a==b" && echo "OK: $f" || echo "FAIL: $f"
done
```

Expected: All 12 files print "OK".

**Step 4: Commit**

```bash
git add -A  # only test files should be modified
git commit -m "test: fix remaining TypeCluster references in integration tests"
```

---

## Task 8: Final verification and status update

**Files:**
- Modify: `docs/status.md`

**Step 1: Full rebuild and test**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure -LE slow`

Expected: ALL tests pass.

**Step 2: Update status**

Update `docs/status.md`: set Phase to REVIEW.

**Step 3: Commit**

```bash
git add docs/status.md
git commit -m "chore: update status to REVIEW phase, all RP-3 tasks complete"
```

---

## Completion Checklist

- [ ] `IndexCluster` struct defined with `vector<size_t> object_indices`
- [ ] `jaccard_cluster()` returns `vector<IndexCluster>` — no ObjectObservation copies
- [ ] `partition_by_field()` returns `map<string, vector<size_t>>` — no copies
- [ ] `refine_by_values()` accepts and returns `IndexCluster` — no copies
- [ ] `detect_variants()` returns `vector<IndexCluster>` — no copies
- [ ] `NodeVariants::clusters` is `vector<IndexCluster>`
- [ ] `type_equivalence` compares `IndexCluster` (field_union + discriminator)
- [ ] `Refiner::refine()` resolves indices to ObjectObservation at the RegisteredType boundary
- [ ] `TypeCluster` struct removed (only `Discriminator` remains in type_cluster.h)
- [ ] All existing tests pass (435 total)
- [ ] Output is byte-for-byte identical for all inputs (12 golden files verified)
- [ ] No new dependencies added
