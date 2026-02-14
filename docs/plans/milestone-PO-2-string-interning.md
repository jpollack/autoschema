# PO-2: String Interning Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace all `std::string` field-name keys with `uint32_t` interned IDs throughout the pipeline, eliminating 60%+ of string comparisons and copies.

**Architecture:** A global `StringInternTable` assigns sequential `uint32_t` IDs to field name strings. `ObjectObservation::field_names` becomes a sorted `vector<uint32_t>`, `field_values` becomes `unordered_map<uint32_t, json>`, and all downstream containers (`IndexCluster::field_union`, `RegisteredType::field_union`, `field_type_refs`, `array_element_type_refs`, `field_descriptors`) switch to `uint32_t` keys. Serializers resolve IDs back to strings for output. `field_children_` in `CollectionNode` stays as `map<string, CollectionNode>` (not on the hot path).

**Tech Stack:** C++20, nlohmann/json v3.11.3, GoogleTest v1.14.0

---

## Task 1: StringInternTable class + unit tests

This task is standalone and commits independently.

**Files:**
- Create: `src/analysis/string_intern.h`
- Create: `tests/analysis/string_intern_test.cpp`
- Modify: `CMakeLists.txt` (add test file)
- Modify: `tests/CMakeLists.txt` (add test file)

### Step 1: Write the failing tests

**File: `tests/analysis/string_intern_test.cpp`**

```cpp
// tests/analysis/string_intern_test.cpp
#include <gtest/gtest.h>
#include "analysis/string_intern.h"

using autoschema::StringInternTable;

TEST(StringInternTableTest, InternAndResolve) {
    StringInternTable table;
    uint32_t id = table.intern("hello");
    EXPECT_EQ(table.resolve(id), "hello");
}

TEST(StringInternTableTest, SequentialIds) {
    StringInternTable table;
    uint32_t a = table.intern("alpha");
    uint32_t b = table.intern("beta");
    uint32_t c = table.intern("gamma");
    EXPECT_EQ(a, 0u);
    EXPECT_EQ(b, 1u);
    EXPECT_EQ(c, 2u);
}

TEST(StringInternTableTest, DuplicateReturnsSameId) {
    StringInternTable table;
    uint32_t id1 = table.intern("hello");
    uint32_t id2 = table.intern("hello");
    EXPECT_EQ(id1, id2);
    EXPECT_EQ(table.size(), 1u);
}

TEST(StringInternTableTest, FindExisting) {
    StringInternTable table;
    table.intern("hello");
    uint32_t id = table.find("hello");
    EXPECT_NE(id, UINT32_MAX);
    EXPECT_EQ(table.resolve(id), "hello");
}

TEST(StringInternTableTest, FindNotFound) {
    StringInternTable table;
    uint32_t id = table.find("missing");
    EXPECT_EQ(id, UINT32_MAX);
}

TEST(StringInternTableTest, Size) {
    StringInternTable table;
    EXPECT_EQ(table.size(), 0u);
    table.intern("a");
    EXPECT_EQ(table.size(), 1u);
    table.intern("b");
    EXPECT_EQ(table.size(), 2u);
    table.intern("a");  // duplicate
    EXPECT_EQ(table.size(), 2u);
}

TEST(StringInternTableTest, InternStringView) {
    StringInternTable table;
    std::string s = "hello";
    std::string_view sv(s);
    uint32_t id = table.intern(sv);
    EXPECT_EQ(table.resolve(id), "hello");
}

TEST(StringInternTableTest, ManyStrings) {
    StringInternTable table;
    for (int i = 0; i < 1000; ++i) {
        std::string s = "field_" + std::to_string(i);
        uint32_t id = table.intern(s);
        EXPECT_EQ(id, static_cast<uint32_t>(i));
        EXPECT_EQ(table.resolve(id), s);
    }
    EXPECT_EQ(table.size(), 1000u);
}
```

### Step 2: Run tests to verify they fail

Run: `cmake --build build && ctest --test-dir build -R StringInternTable --output-on-failure`
Expected: Build failure (header doesn't exist yet)

### Step 3: Write the implementation

**File: `src/analysis/string_intern.h`**

```cpp
// src/analysis/string_intern.h
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace autoschema {

class StringInternTable {
public:
    // Intern a string, returning its ID. If already interned, returns existing ID.
    uint32_t intern(const std::string& s) {
        auto it = forward_.find(s);
        if (it != forward_.end()) return it->second;
        uint32_t id = static_cast<uint32_t>(reverse_.size());
        forward_[s] = id;
        reverse_.push_back(s);
        return id;
    }

    uint32_t intern(std::string_view s) {
        // Use temporary string for lookup; unordered_map doesn't support heterogeneous lookup
        std::string key(s);
        return intern(key);
    }

    // Look up ID for an already-interned string. Returns UINT32_MAX if not found.
    uint32_t find(std::string_view s) const {
        std::string key(s);
        auto it = forward_.find(key);
        return it != forward_.end() ? it->second : UINT32_MAX;
    }

    // Resolve ID back to string.
    const std::string& resolve(uint32_t id) const {
        return reverse_[id];
    }

    size_t size() const { return reverse_.size(); }

private:
    std::unordered_map<std::string, uint32_t> forward_;
    std::vector<std::string> reverse_;
};

} // namespace autoschema
```

### Step 4: Add test to build system

**File: `tests/CMakeLists.txt`** — add `analysis/string_intern_test.cpp` to the test sources list, in the same section as other analysis test files.

### Step 5: Run tests to verify they pass

Run: `cmake --build build && ctest --test-dir build -R StringInternTable --output-on-failure`
Expected: All 8 StringInternTable tests PASS

### Step 6: Commit

```bash
git add src/analysis/string_intern.h tests/analysis/string_intern_test.cpp tests/CMakeLists.txt
git commit -m "feat(PO-2): add StringInternTable for field name interning"
```

---

## Task 2: Convert all data structures, consumers, and tests

This is a pervasive change — modifying `ObjectObservation` breaks compilation of all downstream consumers simultaneously. Following the established pattern from RP-3 and RP-5 (which also required coordinated multi-file changes), this task is implemented as a single compilation unit and committed as one atomic change.

**Files to modify:**
- `src/analysis/collection_node.h` — ObjectObservation struct
- `src/analysis/collection_node.cpp` — observe_object
- `src/analysis/collector.h` — Collector class (owns intern table ref)
- `src/analysis/collector.cpp` — thread intern table
- `src/analysis/jaccard_cluster.h` — IndexCluster, jaccard_similarity signature
- `src/analysis/jaccard_cluster.cpp` — integer vector jaccard, field_set_map
- `src/analysis/discriminator.h` — function signatures
- `src/analysis/discriminator.cpp` — use field_ids
- `src/analysis/value_refinement.cpp` — use field_ids
- `src/analysis/type_equivalence.cpp` — use integer jaccard
- `src/analysis/variant_detector.h` — VariantDetector stores intern table ref
- `src/analysis/variant_detector.cpp` — thread intern table
- `src/analysis/type_registry.h` — RegisteredType fields
- `src/analysis/refiner.h` — Refiner stores intern table ref
- `src/analysis/refiner.cpp` — use interned IDs
- `src/analysis/statistics.h` — (minor: compute_field_stats signature)
- `src/analysis/statistics.cpp` — use field IDs
- `src/output/serializer.h` — Serializer takes intern table
- `src/output/serializer.cpp` — resolve IDs
- `src/output/json_schema_serializer.h` — takes intern table
- `src/output/json_schema_serializer.cpp` — resolve IDs
- `src/main.cpp` — create intern table, thread through pipeline
- All test files that create ObjectObservation or RegisteredType objects

### Step 1: Create test helper `make_obs`

Every test file that creates `ObjectObservation` manually will use this helper. It lives in a shared test header.

**Create: `tests/test_helpers.h`**

```cpp
// tests/test_helpers.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>
#include <algorithm>

namespace autoschema {
namespace test {

// Create an ObjectObservation from a JSON object using a StringInternTable.
// This is the test equivalent of what CollectionNode::observe_object does.
inline ObjectObservation make_obs(const nlohmann::json& obj,
                                   StringInternTable& intern,
                                   const std::string& source_context = "") {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);
        obs.field_values[id] = val;
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    obs.source_context = source_context;
    return obs;
}

// Convenience overload: create from field names only (no values)
inline ObjectObservation make_obs_fields(const std::vector<std::string>& fields,
                                          StringInternTable& intern) {
    ObjectObservation obs;
    for (const auto& f : fields) {
        obs.field_ids.push_back(intern.intern(f));
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    return obs;
}

// Intern a set of field names and return sorted vector of IDs.
inline std::vector<uint32_t> intern_fields(const std::vector<std::string>& fields,
                                            StringInternTable& intern) {
    std::vector<uint32_t> ids;
    for (const auto& f : fields) {
        ids.push_back(intern.intern(f));
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

} // namespace test
} // namespace autoschema
```

### Step 2: Modify ObjectObservation

**File: `src/analysis/collection_node.h`**

Replace includes and the ObjectObservation struct:

```cpp
// src/analysis/collection_node.h
#pragma once

#include "analysis/context_path.h"
#include "analysis/scalar_accumulator.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>
#include <map>
#include <unordered_map>
#include <string>
#include <vector>
#include <memory>
#include <cassert>

namespace autoschema {

// An observation of a single object: its field IDs and raw field values.
struct ObjectObservation {
    std::vector<uint32_t> field_ids;  // sorted interned field name IDs
    std::unordered_map<uint32_t, nlohmann::json> field_values;  // keyed by interned field ID
    std::string source_context;  // parent context path (for context splitting)
};
```

Update `observe_object` signature:

```cpp
    // Record that this location was visited with an object value.
    void observe_object(const nlohmann::json& obj, StringInternTable& intern,
                        const std::string& source_context = "");
```

### Step 3: Modify CollectionNode::observe_object

**File: `src/analysis/collection_node.cpp`**

```cpp
#include "analysis/collection_node.h"
#include <algorithm>

namespace autoschema {

CollectionNode::CollectionNode(ContextPath context) : context_(std::move(context)) {}

void CollectionNode::observe_object(const nlohmann::json& obj, StringInternTable& intern,
                                     const std::string& source_context) {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);
        obs.field_values[id] = val;
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    obs.source_context = source_context;
    objects_.push_back(std::move(obs));
}

// ... rest unchanged (observe_scalar, observe_null, etc.)
```

### Step 4: Modify Collector

**File: `src/analysis/collector.h`**

```cpp
#pragma once

#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include <nlohmann/json.hpp>
#include <vector>

namespace autoschema {

class Collector {
public:
    explicit Collector(StringInternTable& intern_table);

    int collect(const std::vector<nlohmann::json>& records);

    const CollectionNode& root() const { return root_; }
    CollectionNode& root_mut() { return root_; }

    void set_max_depth(size_t depth) { max_depth_ = depth; }
    size_t max_depth() const { return max_depth_; }

private:
    void walk(const nlohmann::json& value, CollectionNode& node, size_t depth,
              const std::string& parent_context = "");
    void compute_absent_counts(CollectionNode& node);
    CollectionNode root_;
    StringInternTable& intern_table_;
    size_t max_depth_ = 64;
};

} // namespace autoschema
```

**File: `src/analysis/collector.cpp`**

```cpp
#include "analysis/collector.h"
#include <string>

namespace autoschema {

Collector::Collector(StringInternTable& intern_table)
    : root_(ContextPath()), intern_table_(intern_table) {}

int Collector::collect(const std::vector<nlohmann::json>& records) {
    for (const auto& record : records) {
        walk(record, root_, 0);
    }
    compute_absent_counts(root_);
    return 0;
}

void Collector::walk(const nlohmann::json& value, CollectionNode& node, size_t depth,
                     const std::string& parent_context) {
    if (depth >= max_depth_) return;

    node.increment_visit();

    if (value.is_null()) {
        node.observe_null();
        return;
    }

    if (value.is_object()) {
        node.observe_object(value, intern_table_, parent_context);
        const std::string& this_context = node.context().str();
        for (auto& [key, val] : value.items()) {
            auto& child = node.get_field_child(key);
            walk(val, child, depth + 1, this_context);
        }
        return;
    }

    if (value.is_array()) {
        if (!value.empty()) {
            auto& elem_node = node.get_element_child();
            const std::string& this_context = node.context().str();
            for (const auto& elem : value) {
                walk(elem, elem_node, depth + 1, this_context);
            }
        }
        return;
    }

    node.observe_scalar(value);
}

void Collector::compute_absent_counts(CollectionNode& node) {
    size_t parent_objects = node.objects().size();
    for (auto& [field_name, child] : node.field_children_mut()) {
        child.set_absent_count(parent_objects > child.visit_count()
                               ? parent_objects - child.visit_count()
                               : 0);
        compute_absent_counts(child);
    }
    if (node.has_element_child()) {
        compute_absent_counts(node.element_child_mut());
    }
}

} // namespace autoschema
```

### Step 5: Modify IndexCluster and jaccard_cluster

**File: `src/analysis/jaccard_cluster.h`**

```cpp
// src/analysis/jaccard_cluster.h
#pragma once

#include "analysis/collection_node.h"
#include "analysis/type_cluster.h"
#include <optional>
#include <string>
#include <vector>

namespace autoschema {

struct IndexCluster {
    std::vector<size_t> object_indices;
    std::vector<uint32_t> field_union;  // sorted interned IDs
    std::optional<Discriminator> discriminator;
    double confidence = 1.0;
    bool confidence_is_set = false;

    // Compute field_union from the referenced objects.
    void compute_field_union(const std::vector<ObjectObservation>& objects);
};

// Compute Jaccard similarity between two sorted integer vectors.
double jaccard_similarity(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b);

// Cluster objects by field-set similarity using agglomerative clustering.
std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold = 0.8);

} // namespace autoschema
```

**File: `src/analysis/jaccard_cluster.cpp`**

```cpp
// src/analysis/jaccard_cluster.cpp
#include "analysis/jaccard_cluster.h"
#include <algorithm>
#include <map>
#include <queue>
#include <set>

namespace autoschema {

void IndexCluster::compute_field_union(const std::vector<ObjectObservation>& objects) {
    std::set<uint32_t> ids;
    for (size_t idx : object_indices) {
        ids.insert(objects[idx].field_ids.begin(),
                   objects[idx].field_ids.end());
    }
    field_union.assign(ids.begin(), ids.end());
}

double jaccard_similarity(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.empty() && b.empty()) return 1.0;

    // Merge-style scan on sorted integer vectors
    size_t intersection_size = 0;
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) {
            ++intersection_size;
            ++i;
            ++j;
        } else if (a[i] < b[j]) {
            ++i;
        } else {
            ++j;
        }
    }

    size_t union_size = a.size() + b.size() - intersection_size;
    if (union_size == 0) return 1.0;

    return static_cast<double>(intersection_size) / static_cast<double>(union_size);
}

std::vector<IndexCluster> jaccard_cluster(const std::vector<ObjectObservation>& objects,
                                           double threshold) {
    if (objects.empty()) return {};

    // Step 1: Group objects with identical field sets (deduplication).
    struct FieldSetGroup {
        std::vector<uint32_t> field_set;  // sorted
        std::vector<size_t> object_indices;
    };

    std::map<std::vector<uint32_t>, std::vector<size_t>> field_set_map;
    for (size_t i = 0; i < objects.size(); ++i) {
        field_set_map[objects[i].field_ids].push_back(i);
    }

    std::vector<FieldSetGroup> groups;
    groups.reserve(field_set_map.size());
    for (auto& [field_set, indices] : field_set_map) {
        groups.push_back({field_set, std::move(indices)});
    }

    // Step 2: Heap-based agglomerative clustering on the distinct groups.
    const size_t n = groups.size();

    std::vector<bool> active(n, true);

    std::vector<std::vector<size_t>> cluster_members(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_members[i] = {i};
    }

    std::vector<std::vector<uint32_t>> cluster_field_unions(n);
    for (size_t i = 0; i < n; ++i) {
        cluster_field_unions[i] = groups[i].field_set;
    }

    struct HeapEntry {
        double similarity;
        size_t i;
        size_t j;
        bool operator<(const HeapEntry& other) const {
            return similarity < other.similarity;
        }
    };

    std::priority_queue<HeapEntry> heap;

    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            double sim = jaccard_similarity(cluster_field_unions[i], cluster_field_unions[j]);
            if (sim >= threshold) {
                heap.push({sim, i, j});
            }
        }
    }

    while (!heap.empty()) {
        auto [sim, ci, cj] = heap.top();
        heap.pop();

        if (!active[ci] || !active[cj]) continue;

        double current_sim = jaccard_similarity(cluster_field_unions[ci], cluster_field_unions[cj]);
        if (current_sim < threshold) continue;

        // Merge cj into ci
        for (size_t gi : cluster_members[cj]) {
            cluster_members[ci].push_back(gi);
        }
        // Union of sorted vectors
        std::vector<uint32_t> merged;
        std::set_union(cluster_field_unions[ci].begin(), cluster_field_unions[ci].end(),
                       cluster_field_unions[cj].begin(), cluster_field_unions[cj].end(),
                       std::back_inserter(merged));
        cluster_field_unions[ci] = std::move(merged);
        active[cj] = false;

        for (size_t k = 0; k < n; ++k) {
            if (k == ci || !active[k]) continue;
            double new_sim = jaccard_similarity(cluster_field_unions[ci], cluster_field_unions[k]);
            if (new_sim >= threshold) {
                heap.push({new_sim, std::min(ci, k), std::max(ci, k)});
            }
        }
    }

    // Step 3: Build IndexCluster results
    std::vector<IndexCluster> result;
    for (size_t ci = 0; ci < n; ++ci) {
        if (!active[ci]) continue;
        IndexCluster ic;
        for (size_t gi : cluster_members[ci]) {
            for (size_t oi : groups[gi].object_indices) {
                ic.object_indices.push_back(oi);
            }
        }
        ic.field_union = std::move(cluster_field_unions[ci]);
        result.push_back(std::move(ic));
    }

    return result;
}

} // namespace autoschema
```

### Step 6: Modify discriminator

**File: `src/analysis/discriminator.h`**

Change `partition_by_field` to take `uint32_t field_id`, and `find_discriminator` to return `std::optional<uint32_t>` and take a `StringInternTable&`:

```cpp
#pragma once

#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include "analysis/type_cluster.h"
#include "config.h"
#include <unordered_map>
#include <optional>
#include <string>
#include <vector>

namespace autoschema {

// Find the best discriminator field (returns interned field ID).
std::optional<uint32_t> find_discriminator(
    const std::vector<ObjectObservation>& objects,
    const StringInternTable& intern,
    const DiscriminatorConfig& dc = {});

// Partition objects by the string value of a given field (by ID).
std::unordered_map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    uint32_t field_id);

// Measure how distinct the field sets are across partitions.
double measure_partition_distinctness(
    const std::unordered_map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects);

} // namespace autoschema
```

**File: `src/analysis/discriminator.cpp`**

```cpp
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include <algorithm>
#include <set>

namespace autoschema {

std::unordered_map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    uint32_t field_id) {

    std::unordered_map<std::string, std::vector<size_t>> result;
    for (size_t i = 0; i < objects.size(); ++i) {
        auto it = objects[i].field_values.find(field_id);
        if (it == objects[i].field_values.end() || !it->second.is_string()) {
            result[""].push_back(i);
        } else {
            result[it->second.get<std::string>()].push_back(i);
        }
    }
    return result;
}

double measure_partition_distinctness(
    const std::unordered_map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects) {

    if (partitions.size() < 2) return 0.0;

    // Compute the field-set union for each partition as sorted vector<uint32_t>
    std::vector<std::vector<uint32_t>> field_sets;
    for (const auto& [val, indices] : partitions) {
        std::set<uint32_t> fs;
        for (size_t idx : indices) {
            fs.insert(objects[idx].field_ids.begin(), objects[idx].field_ids.end());
        }
        field_sets.emplace_back(fs.begin(), fs.end());
    }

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

std::optional<uint32_t> find_discriminator(
    const std::vector<ObjectObservation>& objects,
    const StringInternTable& intern,
    const DiscriminatorConfig& dc) {

    if (objects.size() < 2) return std::nullopt;

    // Collect all field IDs across all objects
    std::set<uint32_t> all_fields;
    for (const auto& obs : objects) {
        all_fields.insert(obs.field_ids.begin(), obs.field_ids.end());
    }

    uint32_t best_field_id = UINT32_MAX;
    double best_distinctness = 0.0;

    for (uint32_t field_id : all_fields) {
        // Check presence >= min_presence
        size_t present_count = 0;
        for (const auto& obs : objects) {
            if (std::binary_search(obs.field_ids.begin(), obs.field_ids.end(), field_id))
                ++present_count;
        }
        double presence = static_cast<double>(present_count) / objects.size();
        if (presence < dc.min_presence) continue;

        // Check all present values are strings
        bool all_strings = true;
        std::set<std::string> unique_values;
        for (const auto& obs : objects) {
            auto it = obs.field_values.find(field_id);
            if (it == obs.field_values.end()) continue;
            if (!it->second.is_string()) {
                all_strings = false;
                break;
            }
            unique_values.insert(it->second.get<std::string>());
        }
        if (!all_strings) continue;

        if (unique_values.size() < 2 || unique_values.size() > dc.max_cardinality) continue;

        auto partitions = partition_by_field(objects, field_id);
        partitions.erase("");
        if (partitions.size() < 2) continue;
        double distinctness = measure_partition_distinctness(partitions, objects);
        if (distinctness > best_distinctness) {
            best_distinctness = distinctness;
            best_field_id = field_id;
        }
    }

    if (best_distinctness >= dc.min_distinctness && best_field_id != UINT32_MAX) {
        return best_field_id;
    }
    return std::nullopt;
}

} // namespace autoschema
```

### Step 7: Modify value_refinement

**File: `src/analysis/value_refinement.cpp`**

```cpp
#include "analysis/value_refinement.h"
#include "analysis/discriminator.h"
#include <algorithm>
#include <set>

namespace autoschema {

std::vector<IndexCluster> refine_by_values(const IndexCluster& cluster,
                                            const std::vector<ObjectObservation>& objects,
                                            const StringInternTable& intern,
                                            const DiscriminatorConfig& dc) {
    if (cluster.object_indices.size() < 2) {
        return {cluster};
    }

    for (uint32_t field_id : cluster.field_union) {
        std::set<std::string> unique_values;
        for (size_t idx : cluster.object_indices) {
            auto it = objects[idx].field_values.find(field_id);
            if (it == objects[idx].field_values.end()) continue;
            if (!it->second.is_string()) continue;
            unique_values.insert(it->second.get<std::string>());
            if (unique_values.size() > dc.max_cardinality) break;
        }

        if (unique_values.size() < 2 || unique_values.size() > dc.max_cardinality) continue;

        double ratio = static_cast<double>(unique_values.size()) / cluster.object_indices.size();
        if (ratio > 0.5) continue;

        std::unordered_map<std::string, std::vector<size_t>> partitions;
        for (size_t idx : cluster.object_indices) {
            auto it = objects[idx].field_values.find(field_id);
            if (it == objects[idx].field_values.end() || !it->second.is_string()) {
                partitions[""].push_back(idx);
            } else {
                partitions[it->second.get<std::string>()].push_back(idx);
            }
        }

        std::vector<size_t> missing_indices;
        auto empty_it = partitions.find("");
        if (empty_it != partitions.end()) {
            missing_indices = std::move(empty_it->second);
            partitions.erase(empty_it);
        }

        if (partitions.size() < 2) continue;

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
            std::sort(result.begin(), result.end(),
                      [](const IndexCluster& a, const IndexCluster& b) {
                          if (a.object_indices.empty()) return false;
                          if (b.object_indices.empty()) return true;
                          return a.object_indices[0] < b.object_indices[0];
                      });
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

**File: `src/analysis/value_refinement.h`** — update signature:

```cpp
#pragma once

#include "analysis/jaccard_cluster.h"
#include "analysis/string_intern.h"
#include "config.h"
#include <vector>

namespace autoschema {

std::vector<IndexCluster> refine_by_values(const IndexCluster& cluster,
                                            const std::vector<ObjectObservation>& objects,
                                            const StringInternTable& intern,
                                            const DiscriminatorConfig& dc = {});

} // namespace autoschema
```

### Step 8: Modify type_equivalence

**File: `src/analysis/type_equivalence.cpp`**

```cpp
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

No change to type_equivalence.h (the function signature is unchanged — it takes `IndexCluster` which now has `vector<uint32_t>` field_union internally, and `Discriminator::field` remains a `std::string`).

### Step 9: Modify VariantDetector

**File: `src/analysis/variant_detector.h`**

```cpp
#pragma once

#include "analysis/collection_node.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/string_intern.h"
#include "analysis/context_path.h"
#include "config.h"
#include <vector>

namespace autoschema {

struct NodeVariants {
    ContextPath context;
    std::vector<IndexCluster> clusters;
};

class VariantDetector {
public:
    explicit VariantDetector(const StringInternTable& intern,
                             double jaccard_threshold = 0.8, size_t max_depth = 64,
                             const DiscriminatorConfig& dc = {});

    std::vector<IndexCluster> detect_variants(
        const std::vector<ObjectObservation>& objects) const;

    std::vector<NodeVariants> detect_all(const CollectionNode& root) const;

private:
    void detect_recursive(const CollectionNode& node,
                          std::vector<NodeVariants>& results,
                          size_t depth) const;
    const StringInternTable& intern_;
    double threshold_;
    size_t max_depth_;
    DiscriminatorConfig disc_config_;
};

} // namespace autoschema
```

**File: `src/analysis/variant_detector.cpp`**

```cpp
#include "analysis/variant_detector.h"
#include "analysis/discriminator.h"
#include "analysis/jaccard_cluster.h"
#include "analysis/value_refinement.h"
#include <algorithm>

namespace autoschema {

VariantDetector::VariantDetector(const StringInternTable& intern,
                                 double jaccard_threshold, size_t max_depth,
                                 const DiscriminatorConfig& dc)
    : intern_(intern), threshold_(jaccard_threshold), max_depth_(max_depth), disc_config_(dc) {}

std::vector<IndexCluster> VariantDetector::detect_variants(
    const std::vector<ObjectObservation>& objects) const {

    if (objects.empty()) return {};

    // Step 1: Try discriminator detection
    auto disc_field_id = find_discriminator(objects, intern_, disc_config_);
    if (disc_field_id.has_value()) {
        auto partitions = partition_by_field(objects, *disc_field_id);
        const std::string& disc_field_name = intern_.resolve(*disc_field_id);
        std::vector<IndexCluster> clusters;
        for (auto& [value, group_indices] : partitions) {
            if (value.empty()) continue;
            IndexCluster ic;
            ic.object_indices = std::move(group_indices);
            ic.discriminator = Discriminator{disc_field_name, value};
            ic.compute_field_union(objects);
            clusters.push_back(std::move(ic));
        }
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
        std::sort(clusters.begin(), clusters.end(),
                  [](const IndexCluster& a, const IndexCluster& b) {
                      if (a.discriminator.has_value() && b.discriminator.has_value())
                          return a.discriminator->value < b.discriminator->value;
                      return false;
                  });
        return clusters;
    }

    // Step 2: Cluster by field-set similarity
    auto clusters = jaccard_cluster(objects, threshold_);

    // Step 3: Value-based refinement
    std::vector<IndexCluster> refined;
    for (const auto& cluster : clusters) {
        auto sub_clusters = refine_by_values(cluster, objects, intern_, disc_config_);
        for (auto& sc : sub_clusters) {
            refined.push_back(std::move(sc));
        }
    }

    // Confidence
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

### Step 10: Modify RegisteredType

**File: `src/analysis/type_registry.h`**

```cpp
#pragma once

#include "analysis/type_cluster.h"
#include "analysis/context_path.h"
#include "analysis/collection_node.h"
#include "analysis/field_descriptor.h"
#include <cassert>
#include <unordered_map>
#include <string>
#include <vector>

namespace autoschema {

struct RegisteredType {
    size_t index = 0;
    std::vector<ContextPath> contexts;
    size_t count = 0;
    std::vector<uint32_t> field_union;  // sorted interned IDs
    std::optional<Discriminator> discriminator;
    std::vector<const ObjectObservation*> object_ptrs;

    std::unordered_map<uint32_t, size_t> field_type_refs;
    std::unordered_map<uint32_t, std::vector<size_t>> array_element_type_refs;

    double confidence = 1.0;

    std::unordered_map<uint32_t, FieldDescriptor> field_descriptors;
};

class TypeRegistry {
public:
    TypeRegistry() = default;

    size_t add_type(RegisteredType type);

    const std::vector<RegisteredType>& types() const { return types_; }
    std::vector<RegisteredType>& types_mut() { return types_; }
    size_t size() const { return types_.size(); }
    const RegisteredType& at(size_t index) const { assert(index < types_.size()); return types_[index]; }
    RegisteredType& at_mut(size_t index) { assert(index < types_.size()); return types_[index]; }

    void clear_objects() {
        for (auto& rt : types_) {
            rt.object_ptrs.clear();
            rt.object_ptrs.shrink_to_fit();
        }
    }

private:
    std::vector<RegisteredType> types_;
};

} // namespace autoschema
```

Remove `#include <map>` and `#include <set>` (no longer needed).

### Step 11: Modify Refiner

**File: `src/analysis/refiner.h`**

```cpp
#pragma once

#include "analysis/variant_detector.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include <unordered_map>
#include <vector>

namespace autoschema {

class Refiner {
public:
    explicit Refiner(const StringInternTable& intern);

    int refine(const std::vector<NodeVariants>& node_variants,
               const CollectionNode& root);

    const TypeRegistry& registry() const { return registry_; }
    TypeRegistry& registry_mut() { return registry_; }

    void set_max_depth(size_t d) { max_depth_ = d; }
    void set_equivalence_threshold(double t) { equivalence_threshold_ = t; }

private:
    using ContextTypeMap = std::unordered_map<std::string, std::vector<size_t>>;

    void detect_structural_refs(const CollectionNode& node,
                                const ContextTypeMap& context_to_types,
                                size_t depth = 0);
    void split_by_context();

    const StringInternTable& intern_;
    TypeRegistry registry_;
    size_t max_depth_ = 64;
    double equivalence_threshold_ = 0.9;
};

} // namespace autoschema
```

**File: `src/analysis/refiner.cpp`**

```cpp
#include "analysis/refiner.h"
#include "analysis/type_equivalence.h"
#include <numeric>
#include <map>
#include <set>
#include <cmath>
#include <algorithm>

namespace autoschema {

Refiner::Refiner(const StringInternTable& intern) : intern_(intern) {}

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

int Refiner::refine(const std::vector<NodeVariants>& node_variants,
                    const CollectionNode& root) {
    registry_ = TypeRegistry{};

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

    // Union-find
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
    for (auto& [root_val, members] : root_to_group) {
        groups.push_back(std::move(members));
    }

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

        // Build field_union from all clusters in the group
        std::set<uint32_t> field_ids;
        for (size_t idx : group) {
            const auto& cc = all_clusters[idx];
            if (cc.objects_ptr) {
                for (size_t oi : cc.cluster.object_indices) {
                    rt.object_ptrs.push_back(&(*cc.objects_ptr)[oi]);
                }
            }
            field_ids.insert(cc.cluster.field_union.begin(),
                             cc.cluster.field_union.end());
        }
        rt.field_union.assign(field_ids.begin(), field_ids.end());

        rt.count = rt.object_ptrs.size();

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

void Refiner::detect_structural_refs(const CollectionNode& node,
                                      const ContextTypeMap& context_to_types,
                                      size_t depth) {
    if (depth >= max_depth_) return;

    auto it = context_to_types.find(node.context().str());
    if (it != context_to_types.end()) {
        for (size_t type_idx : it->second) {
            auto& rt = registry_.at_mut(type_idx);

            for (const auto& [field_name, child] : node.field_children()) {
                uint32_t field_id = intern_.find(field_name);
                if (field_id == UINT32_MAX) continue;  // field not interned (shouldn't happen)

                auto child_it = context_to_types.find(child.context().str());
                if (child_it != context_to_types.end() && !child_it->second.empty()) {
                    if (child_it->second.size() == 1) {
                        rt.field_type_refs[field_id] = child_it->second[0];
                    }
                }

                if (child.has_element_child()) {
                    const auto& elem = child.element_child();
                    auto elem_it = context_to_types.find(elem.context().str());
                    if (elem_it != context_to_types.end() && !elem_it->second.empty()) {
                        rt.array_element_type_refs[field_id] = elem_it->second;
                    }
                }
            }
        }
    }

    for (const auto& [field_name, child] : node.field_children()) {
        detect_structural_refs(child, context_to_types, depth + 1);
    }
    if (node.has_element_child()) {
        detect_structural_refs(node.element_child(), context_to_types, depth + 1);
    }
}

void Refiner::split_by_context() {
    struct SplitCandidate {
        size_t original_index;
        std::map<std::string, std::vector<const ObjectObservation*>> groups;
    };
    std::vector<SplitCandidate> to_split;

    for (size_t i = 0; i < registry_.size(); ++i) {
        const auto& rt = registry_.at(i);

        if (rt.discriminator.has_value()) continue;

        std::map<std::string, std::vector<const ObjectObservation*>> groups;
        for (const auto* obs_ptr : rt.object_ptrs) {
            groups[obs_ptr->source_context].push_back(obs_ptr);
        }

        if (groups.size() <= 1) continue;

        {
            bool too_small = false;
            for (const auto& [ctx, obs_vec] : groups) {
                if (obs_vec.size() < 3) { too_small = true; break; }
            }
            if (too_small) continue;
        }

        bool divergent = false;

        for (uint32_t field_id : rt.field_union) {
            if (divergent) break;

            // Numeric means check
            std::vector<double> group_means;
            bool has_numbers = false;
            for (const auto& [ctx, obs_vec] : groups) {
                double sum = 0.0;
                size_t count = 0;
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = obs_ptr->field_values.find(field_id);
                    if (vit == obs_ptr->field_values.end()) continue;
                    if (vit->second.is_number()) {
                        sum += vit->second.get<double>();
                        count++;
                        has_numbers = true;
                    }
                }
                if (count > 0) {
                    group_means.push_back(sum / static_cast<double>(count));
                }
            }

            if (has_numbers && group_means.size() >= 2) {
                double gmin = *std::min_element(group_means.begin(), group_means.end());
                double gmax = *std::max_element(group_means.begin(), group_means.end());
                if (gmin < 0.0 && gmax > 0.0) {
                    divergent = true;
                    break;
                }
                double abs_min = std::abs(gmin);
                double abs_max = std::abs(gmax);
                if (abs_min > 0.0 && abs_max / abs_min > 5.0) {
                    divergent = true;
                    break;
                }
            }

            // String Jaccard check
            std::vector<std::set<std::string>> group_value_sets;
            bool has_strings = false;
            for (const auto& [ctx, obs_vec] : groups) {
                std::set<std::string> values;
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = obs_ptr->field_values.find(field_id);
                    if (vit == obs_ptr->field_values.end()) continue;
                    if (vit->second.is_string()) {
                        values.insert(vit->second.get_ref<const std::string&>());
                        has_strings = true;
                    }
                }
                if (!values.empty()) {
                    group_value_sets.push_back(std::move(values));
                }
            }

            if (has_strings && group_value_sets.size() >= 2) {
                std::set<std::string> all_values;
                for (const auto& vs : group_value_sets) {
                    all_values.insert(vs.begin(), vs.end());
                }
                if (all_values.size() <= 50) {
                    for (size_t a = 0; a < group_value_sets.size() && !divergent; ++a) {
                        for (size_t b = a + 1; b < group_value_sets.size() && !divergent; ++b) {
                            size_t intersection = 0;
                            for (const auto& v : group_value_sets[a]) {
                                if (group_value_sets[b].count(v)) intersection++;
                            }
                            size_t union_size = group_value_sets[a].size() +
                                                group_value_sets[b].size() - intersection;
                            double jaccard = union_size > 0
                                ? static_cast<double>(intersection) / static_cast<double>(union_size)
                                : 1.0;
                            if (jaccard < 0.3) {
                                divergent = true;
                            }
                        }
                    }
                }
            }
        }

        if (divergent) {
            to_split.push_back({i, std::move(groups)});
        }
    }

    if (to_split.empty()) return;

    std::set<size_t> split_indices;
    for (const auto& sc : to_split) {
        split_indices.insert(sc.original_index);
    }

    std::vector<RegisteredType> new_types;
    for (size_t i = 0; i < registry_.size(); ++i) {
        if (split_indices.count(i)) continue;
        new_types.push_back(std::move(registry_.types_mut()[i]));
    }

    for (const auto& sc : to_split) {
        const auto& orig = registry_.at(sc.original_index);
        for (const auto& [ctx, obs_vec] : sc.groups) {
            RegisteredType new_rt;
            new_rt.object_ptrs = obs_vec;
            new_rt.count = obs_vec.size();
            new_rt.confidence = orig.confidence;

            // Compute field union from this group's objects
            std::set<uint32_t> field_ids;
            for (const auto* obs_ptr : obs_vec) {
                field_ids.insert(obs_ptr->field_ids.begin(), obs_ptr->field_ids.end());
            }
            new_rt.field_union.assign(field_ids.begin(), field_ids.end());

            for (const auto& orig_ctx : orig.contexts) {
                const auto& cstr = orig_ctx.str();
                if (ctx.empty() || cstr.find(ctx) == 0) {
                    new_rt.contexts.push_back(orig_ctx);
                }
            }
            if (new_rt.contexts.empty()) {
                for (const auto& orig_ctx : orig.contexts) {
                    new_rt.contexts.push_back(orig_ctx);
                }
            }

            new_types.push_back(std::move(new_rt));
        }
    }

    TypeRegistry new_registry;
    for (auto& rt : new_types) {
        rt.field_type_refs.clear();
        rt.array_element_type_refs.clear();
        new_registry.add_type(std::move(rt));
    }
    registry_ = std::move(new_registry);
}

} // namespace autoschema
```

### Step 12: Modify statistics

**File: `src/analysis/statistics.h`** — change `compute_field_stats` signature:

```cpp
private:
    void compute_field_stats(RegisteredType& type, uint32_t field_id);
```

**File: `src/analysis/statistics.cpp`**

Change the outer loop and inner field lookup to use `uint32_t`:

```cpp
int StatisticsComputer::compute(TypeRegistry& registry) {
    for (size_t i = 0; i < registry.size(); ++i) {
        auto& type = registry.at_mut(i);
        for (uint32_t field_id : type.field_union) {
            compute_field_stats(type, field_id);
        }
    }
    return 0;
}

void StatisticsComputer::compute_field_stats(RegisteredType& type,
                                              uint32_t field_id) {
    FieldDescriptor fd;

    // --- Single-pass accumulators --- (same as before)
    size_t present_count = 0;
    size_t null_count = 0;
    size_t string_count = 0;
    size_t number_count = 0;
    size_t boolean_count = 0;
    size_t array_count = 0;
    size_t object_count = 0;

    std::unordered_map<std::string, size_t> string_counts;
    size_t min_str_len = SIZE_MAX;
    size_t max_str_len = 0;

    double nmin = std::numeric_limits<double>::infinity();
    double nmax = -std::numeric_limits<double>::infinity();
    double nsum = 0.0;
    bool all_int = true;
    std::unordered_set<double> unique_nums;

    size_t true_count = 0;

    size_t lmin = SIZE_MAX;
    size_t lmax = 0;
    size_t lsum = 0;
    std::array<size_t, 6> elem_type_counts = {};
    size_t total_elements = 0;

    // --- Single pass over type.object_ptrs ---
    for (const auto* obs_ptr : type.object_ptrs) {
        const auto& obs = *obs_ptr;
        auto vit = obs.field_values.find(field_id);
        if (vit == obs.field_values.end()) continue;
        present_count++;

        const auto& val = vit->second;

        if (val.is_null()) {
            null_count++;
        } else if (val.is_string()) {
            string_count++;
            const std::string& s = val.get_ref<const std::string&>();
            string_counts[s]++;
            if (s.size() < min_str_len) min_str_len = s.size();
            if (s.size() > max_str_len) max_str_len = s.size();
        } else if (val.is_number()) {
            number_count++;
            double v = val.get<double>();
            if (v < nmin) nmin = v;
            if (v > nmax) nmax = v;
            nsum += v;
            unique_nums.insert(v);
            if (!std::isfinite(v) || std::floor(v) != v) all_int = false;
        } else if (val.is_boolean()) {
            boolean_count++;
            if (val.get<bool>()) true_count++;
        } else if (val.is_array()) {
            array_count++;
            size_t len = val.size();
            if (len < lmin) lmin = len;
            if (len > lmax) lmax = len;
            lsum += len;
            for (const auto& elem : val) {
                total_elements++;
                if (elem.is_string()) elem_type_counts[0]++;
                else if (elem.is_number()) elem_type_counts[1]++;
                else if (elem.is_boolean()) elem_type_counts[2]++;
                else if (elem.is_null()) elem_type_counts[3]++;
                else if (elem.is_array()) elem_type_counts[4]++;
                else if (elem.is_object()) elem_type_counts[5]++;
            }
        } else if (val.is_object()) {
            object_count++;
        }
    }

    // --- Post-loop: compute derived statistics ---
    // (Same as before, except field_type_refs and array_element_type_refs
    //  lookups use field_id instead of field_name)

    fd.presence = type.count > 0
        ? static_cast<double>(present_count) / static_cast<double>(type.count)
        : 0.0;
    fd.count = present_count - null_count;

    size_t non_null = fd.count;
    std::vector<std::pair<std::string, size_t>> type_counts;
    if (string_count > 0) type_counts.push_back({"string", string_count});
    if (number_count > 0) type_counts.push_back({"number", number_count});
    if (boolean_count > 0) type_counts.push_back({"boolean", boolean_count});
    if (array_count > 0) type_counts.push_back({"array", array_count});
    if (object_count > 0) type_counts.push_back({"object", object_count});

    if (type_counts.empty()) {
        fd.is_uniform_type = true;
        fd.uniform_type.is_primitive = true;
        fd.uniform_type.primitive_name = "null";
    } else if (type_counts.size() == 1 && null_count == 0) {
        fd.is_uniform_type = true;
        fd.uniform_type.is_primitive = true;
        fd.uniform_type.primitive_name = type_counts[0].first;
        if (type_counts[0].first == "object") {
            auto ref_it = type.field_type_refs.find(field_id);
            if (ref_it != type.field_type_refs.end()) {
                fd.uniform_type.is_primitive = false;
                fd.uniform_type.type_index = ref_it->second;
            }
        }
    } else if (type_counts.size() == 1 && null_count > 0) {
        fd.is_uniform_type = false;
        size_t total_with_null = non_null + null_count;
        TypeFrequency tf;
        tf.type_ref.is_primitive = true;
        tf.type_ref.primitive_name = type_counts[0].first;
        if (type_counts[0].first == "object") {
            auto ref_it = type.field_type_refs.find(field_id);
            if (ref_it != type.field_type_refs.end()) {
                tf.type_ref.is_primitive = false;
                tf.type_ref.type_index = ref_it->second;
            }
        }
        tf.frequency = total_with_null > 0
            ? static_cast<double>(non_null) / static_cast<double>(total_with_null)
            : 0.0;
        fd.mixed_types.push_back(tf);

        TypeFrequency tf_null;
        tf_null.type_ref.is_primitive = true;
        tf_null.type_ref.primitive_name = "null";
        tf_null.frequency = total_with_null > 0
            ? static_cast<double>(null_count) / static_cast<double>(total_with_null)
            : 0.0;
        fd.mixed_types.push_back(tf_null);
    } else if (type_counts.size() > 1) {
        fd.is_uniform_type = false;
        size_t total = non_null + null_count;
        for (const auto& [tname, tcount] : type_counts) {
            TypeFrequency tf;
            tf.type_ref.is_primitive = true;
            tf.type_ref.primitive_name = tname;
            tf.frequency = total > 0
                ? static_cast<double>(tcount) / static_cast<double>(total)
                : 0.0;
            fd.mixed_types.push_back(tf);
        }
    }

    // String stats
    if (string_count > 0) {
        fd.has_string_stats = true;
        fd.unique_values = string_counts.size();
        fd.min_length = min_str_len == SIZE_MAX ? 0 : min_str_len;
        fd.max_length = max_str_len;

        std::vector<std::string> unique_strings_vec;
        unique_strings_vec.reserve(string_counts.size());
        for (const auto& [s, _] : string_counts) {
            unique_strings_vec.push_back(s);
        }
        fd.format = StringFormatDetector::detect(unique_strings_vec);

        Cardinality card = CardinalityClassifier::classify(
            string_counts.size(), string_count, cardinality_threshold_, categorical_ratio_);
        fd.cardinality = card;
        if (card == Cardinality::constant || card == Cardinality::categorical) {
            for (const auto& [val, cnt] : string_counts) {
                fd.value_distribution[val] =
                    static_cast<double>(cnt) / static_cast<double>(string_count);
            }
        }

        size_t samples_to_take = std::min(string_counts.size(), sample_count_);
        fd.sample_values.reserve(samples_to_take);
        auto it = string_counts.begin();
        for (size_t i = 0; i < samples_to_take; ++i, ++it) {
            fd.sample_values.push_back(it->first);
        }
        std::sort(fd.sample_values.begin(), fd.sample_values.end());
    }

    // Number stats
    if (number_count > 0) {
        fd.has_number_stats = true;
        fd.num_min = nmin;
        fd.num_max = nmax;
        fd.num_mean = nsum / static_cast<double>(number_count);
        fd.is_integer = all_int;
        fd.num_unique_values = unique_nums.size();
    }

    // Boolean stats
    if (boolean_count > 0) {
        fd.has_boolean_stats = true;
        fd.true_rate = static_cast<double>(true_count) / static_cast<double>(boolean_count);
    }

    // Array stats
    if (array_count > 0) {
        fd.has_array_stats = true;
        fd.length_min = lmin == SIZE_MAX ? 0 : lmin;
        fd.length_max = lmax;
        fd.length_mean = static_cast<double>(lsum) / static_cast<double>(array_count);

        static const char* type_names[] = {"string", "number", "boolean", "null", "array", "object"};

        size_t distinct_types = 0;
        for (size_t k = 0; k < 6; ++k) {
            if (elem_type_counts[k] > 0) distinct_types++;
        }

        if (distinct_types == 0) {
            fd.has_uniform_element_type = true;
            fd.uniform_element_type.is_primitive = true;
            fd.uniform_element_type.primitive_name = "unknown";
        } else if (distinct_types == 1) {
            fd.has_uniform_element_type = true;
            size_t type_idx = 0;
            for (size_t k = 0; k < 6; ++k) {
                if (elem_type_counts[k] > 0) { type_idx = k; break; }
            }
            const std::string elem_type_name = type_names[type_idx];
            if (elem_type_name == "object") {
                auto ref_it = type.array_element_type_refs.find(field_id);
                if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() == 1) {
                    fd.uniform_element_type.is_primitive = false;
                    fd.uniform_element_type.type_index = ref_it->second[0];
                } else if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() > 1) {
                    fd.has_uniform_element_type = false;
                    for (size_t tidx : ref_it->second) {
                        TypeFrequency tf;
                        tf.type_ref.is_primitive = false;
                        tf.type_ref.type_index = tidx;
                        tf.frequency = 1.0 / static_cast<double>(ref_it->second.size());
                        fd.mixed_element_types.push_back(tf);
                    }
                } else {
                    fd.uniform_element_type.is_primitive = true;
                    fd.uniform_element_type.primitive_name = "object";
                }
            } else {
                fd.uniform_element_type.is_primitive = true;
                fd.uniform_element_type.primitive_name = elem_type_name;
            }
        } else {
            fd.has_uniform_element_type = false;
            for (size_t k = 0; k < 6; ++k) {
                if (elem_type_counts[k] == 0) continue;
                const std::string tname = type_names[k];
                if (tname == "object") {
                    auto ref_it = type.array_element_type_refs.find(field_id);
                    if (ref_it != type.array_element_type_refs.end()) {
                        double per_type_count = static_cast<double>(elem_type_counts[k]) /
                                                static_cast<double>(ref_it->second.size());
                        for (size_t tidx : ref_it->second) {
                            TypeFrequency tf;
                            tf.type_ref.is_primitive = false;
                            tf.type_ref.type_index = tidx;
                            tf.frequency = total_elements > 0
                                ? per_type_count / static_cast<double>(total_elements)
                                : 0.0;
                            fd.mixed_element_types.push_back(tf);
                        }
                        continue;
                    }
                }
                TypeFrequency tf;
                tf.type_ref.is_primitive = true;
                tf.type_ref.primitive_name = tname;
                tf.frequency = total_elements > 0
                    ? static_cast<double>(elem_type_counts[k]) / static_cast<double>(total_elements)
                    : 0.0;
                fd.mixed_element_types.push_back(tf);
            }
        }
    }

    if (fd.is_uniform_type && fd.has_number_stats && fd.is_integer) {
        fd.uniform_type.primitive_name = "integer";
    }

    type.field_descriptors[field_id] = std::move(fd);
}
```

### Step 13: Modify serializers

Both serializers need to accept a `const StringInternTable&` and resolve field IDs to strings.

**File: `src/output/serializer.h`**

```cpp
#pragma once

#include "analysis/type_registry.h"
#include "analysis/string_intern.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>

namespace autoschema {

class Serializer {
public:
    explicit Serializer(const StringInternTable& intern);

    nlohmann::json serialize(const TypeRegistry& registry,
                             size_t total_records,
                             InputFormat format) const;

private:
    nlohmann::json serialize_field(const FieldDescriptor& fd) const;
    static nlohmann::json serialize_type_ref(const TypeRef& ref);
    const StringInternTable& intern_;
};

} // namespace autoschema
```

**File: `src/output/serializer.cpp`**

Key changes: constructor stores intern ref, `serialize()` resolves field IDs in `field_descriptors` to strings for output, `field_union` iteration resolves to strings.

```cpp
#include "output/serializer.h"

using json = nlohmann::json;

namespace autoschema {

Serializer::Serializer(const StringInternTable& intern) : intern_(intern) {}

json Serializer::serialize(const TypeRegistry& registry,
                           size_t total_records,
                           InputFormat format) const {
    json output;

    std::string format_str;
    switch (format) {
        case InputFormat::ndjson:        format_str = "ndjson"; break;
        case InputFormat::json_array:    format_str = "json_array"; break;
        case InputFormat::single_object: format_str = "single_object"; break;
        case InputFormat::empty:         format_str = "empty"; break;
    }
    output["meta"] = {{"total_records", total_records}, {"input_format", format_str}};

    json types_array = json::array();
    for (size_t i = 0; i < registry.size(); ++i) {
        const auto& rt = registry.at(i);
        json type_obj;

        json ctx_arr = json::array();
        for (const auto& ctx : rt.contexts) {
            ctx_arr.push_back(ctx.str());
        }
        type_obj["contexts"] = ctx_arr;

        type_obj["count"] = rt.count;

        if (rt.discriminator.has_value()) {
            type_obj["discriminator"] = {
                {"field", rt.discriminator->field},
                {"value", rt.discriminator->value}
            };
        } else {
            type_obj["discriminator"] = nullptr;
        }

        // Resolve field IDs to strings for output
        json fields_obj = json::object();
        for (const auto& [field_id, fd] : rt.field_descriptors) {
            const std::string& field_name = intern_.resolve(field_id);
            fields_obj[field_name] = serialize_field(fd);
        }
        type_obj["fields"] = fields_obj;

        if (rt.confidence < 1.0) {
            type_obj["confidence"] = rt.confidence;
        }

        types_array.push_back(std::move(type_obj));
    }
    output["types"] = types_array;

    // Root descriptor (unchanged logic)
    json root_obj;
    root_obj["count"] = total_records;

    std::vector<size_t> root_type_indices;
    for (size_t i = 0; i < registry.size(); ++i) {
        for (const auto& ctx : registry.at(i).contexts) {
            if (ctx.str() == "root") {
                root_type_indices.push_back(i);
                break;
            }
        }
    }

    if (root_type_indices.size() == 1) {
        root_obj["type"] = root_type_indices[0];
    } else if (root_type_indices.size() > 1) {
        json types_arr = json::array();
        size_t total_root_objects = 0;
        for (size_t idx : root_type_indices) {
            total_root_objects += registry.at(idx).count;
        }
        for (size_t idx : root_type_indices) {
            double freq = total_root_objects > 0
                ? static_cast<double>(registry.at(idx).count) /
                  static_cast<double>(total_root_objects)
                : 0.0;
            types_arr.push_back({{"type", idx}, {"frequency", freq}});
        }
        root_obj["types"] = types_arr;
    }

    output["root"] = root_obj;

    return output;
}

// serialize_type_ref and serialize_field are unchanged
json Serializer::serialize_type_ref(const TypeRef& ref) {
    if (ref.is_primitive) {
        return json(ref.primitive_name);
    }
    return json(ref.type_index);
}

json Serializer::serialize_field(const FieldDescriptor& fd) const {
    // ... (identical to current implementation — no field name resolution needed here,
    //      the field name was resolved in serialize() when iterating field_descriptors)
```

The `serialize_field` method body is identical to the current implementation — it only operates on `FieldDescriptor` values, not keys. Copy the existing `serialize_field` body verbatim.

**File: `src/output/json_schema_serializer.h`** — add intern table to constructor:

```cpp
class JsonSchemaSerializer {
public:
    explicit JsonSchemaSerializer(const StringInternTable& intern,
                                  const JsonSchemaConfig& config = {});
    // ... rest unchanged but add:
private:
    const StringInternTable& intern_;
    // ... existing members
```

**File: `src/output/json_schema_serializer.cpp`** — update constructor, resolve field IDs in `type_to_schema`:

Constructor:
```cpp
JsonSchemaSerializer::JsonSchemaSerializer(const StringInternTable& intern,
                                           const JsonSchemaConfig& config)
    : intern_(intern), config_(config) {}
```

In `type_to_schema`, change the field_descriptors iteration:
```cpp
    for (const auto& [field_id, fd] : rt.field_descriptors) {
        const std::string& field_name = intern_.resolve(field_id);
        properties[field_name] = field_to_schema(fd, type_names);

        if (fd.presence >= config_.required_threshold) {
            required_arr.push_back(field_name);
        }
    }
```

### Step 14: Modify main.cpp

```cpp
    // Before Collector:
    autoschema::StringInternTable intern_table;

    // Pass 1: Collect
    progress.start_phase("collect");
    autoschema::Collector collector(intern_table);
    collector.set_max_depth(config.max_depth);
    rc = collector.collect(result.records);
    // ... rest unchanged until Pass 2

    // Pass 2: Variant detection
    progress.start_phase("cluster");
    autoschema::VariantDetector vd(intern_table, config.jaccard_threshold, config.max_depth, config.discriminator);
    auto node_variants = vd.detect_all(collector.root());
    progress.end_phase();

    // Pass 3: Refinement
    progress.start_phase("refine");
    autoschema::Refiner refiner(intern_table);
    refiner.set_max_depth(config.max_depth);
    // ... rest unchanged

    // Serialize
    progress.start_phase("serialize");
    nlohmann::json output;
    if (config.output_format == "json-schema") {
        autoschema::JsonSchemaSerializer js(intern_table, js_config);
        output = js.serialize(reg, total_records, input_format);
    } else {
        autoschema::Serializer serializer(intern_table);
        output = serializer.serialize(reg, total_records, input_format);
    }
```

### Step 15: Update all test files

Every test that creates `ObjectObservation` manually needs to use the new `field_ids` / `field_values` format. Use the `make_obs` helper from `tests/test_helpers.h` where appropriate. Here is the pattern for each test file:

**General pattern:**
1. Add `#include "test_helpers.h"` and `#include "analysis/string_intern.h"`
2. Replace `make_obs(set<string>{...}, map<string,json>{...})` with:
   - `autoschema::test::make_obs(json::parse(R"({...})"), intern)` for objects with values
   - `autoschema::test::make_obs_fields({...}, intern)` for field-names-only objects
3. Add `autoschema::StringInternTable intern;` to each test fixture or test
4. Replace direct `field_union` assertions on `set<string>` with assertions on `vector<uint32_t>` (use `autoschema::test::intern_fields({...}, intern)` for expected values)
5. Replace `partition_by_field(objects, "type")` with `partition_by_field(objects, intern.find("type"))`
6. Replace `find_discriminator(objects)` with `find_discriminator(objects, intern)` and check result is uint32_t
7. For serializer tests: create `Serializer(intern)` and `JsonSchemaSerializer(intern, config)` instead of default constructors
8. For RegisteredType: use `field_union` as `vector<uint32_t>`, `field_descriptors`/`field_type_refs`/`array_element_type_refs` keyed by `uint32_t`

**Test files to update (and what changes):**

- `tests/analysis/collection_node_test.cpp` — `observe_object(obj)` → `observe_object(obj, intern)`, check `field_ids` and `field_values[id]` instead of `field_names` and `field_values.at("name")`
- `tests/analysis/collector_test.cpp` — `Collector()` → `Collector(intern)`
- `tests/analysis/collector_integration_test.cpp` — `Collector()` → `Collector(intern)`
- `tests/analysis/jaccard_cluster_test.cpp` — `make_obs(set{...})` → `make_obs_fields({...}, intern)`, `jaccard_similarity(set, set)` → `jaccard_similarity(vec, vec)`, `field_union` comparisons use `intern_fields()`
- `tests/analysis/discriminator_test.cpp` — `make_obs(set, map)` → `make_obs(json, intern)`, `partition_by_field(objs, "type")` → `partition_by_field(objs, intern.find("type"))`, `find_discriminator(objs)` → `find_discriminator(objs, intern)`
- `tests/analysis/value_refinement_test.cpp` — `refine_by_values(cluster, objs)` → `refine_by_values(cluster, objs, intern)`
- `tests/analysis/variant_detector_test.cpp` — `VariantDetector()` → `VariantDetector(intern)`
- `tests/analysis/variant_detector_integration_test.cpp` — same
- `tests/analysis/type_equivalence_test.cpp` — `field_union` is now `vector<uint32_t>`, `jaccard_similarity` takes `vector<uint32_t>`
- `tests/analysis/type_registry_test.cpp` — `field_union` is `vector<uint32_t>`, `field_descriptors`/refs keyed by `uint32_t`
- `tests/analysis/refiner_test.cpp` — `Refiner()` → `Refiner(intern)`, `Collector()` → `Collector(intern)`
- `tests/analysis/refiner_integration_test.cpp` — same
- `tests/analysis/statistics_test.cpp` — `field_union` and `field_descriptors` keyed by `uint32_t`
- `tests/analysis/statistics_integration_test.cpp` — same
- `tests/analysis/statistics_single_pass_test.cpp` — same
- `tests/analysis/context_splitting_test.cpp` — same pattern
- `tests/output/serializer_test.cpp` — `Serializer()` → `Serializer(intern)`, `RegisteredType` uses uint32_t keys
- `tests/output/serializer_integration_test.cpp` — same
- `tests/output/json_schema_serializer_test.cpp` — `JsonSchemaSerializer(config)` → `JsonSchemaSerializer(intern, config)`
- `tests/output/json_schema_serializer_integration_test.cpp` — same
- `tests/e2e/e2e_test.cpp` — no changes (tests the binary, not internal APIs)
- `tests/e2e/large_input_test.cpp` — no changes (tests the binary)

### Step 16: Build and run all tests

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All 442+ tests PASS

### Step 17: Commit

```bash
git add -A
git commit -m "feat(PO-2): replace string field keys with interned uint32_t IDs

String interning converts all field-name operations from O(L) string
comparisons to O(1) integer comparisons. ObjectObservation::field_names
(set<string>) replaced with field_ids (sorted vector<uint32_t>),
field_values keyed by uint32_t. IndexCluster/RegisteredType field_union
converted to sorted vector<uint32_t>. Jaccard similarity computed via
merge-scan on integer vectors. All downstream maps (field_type_refs,
array_element_type_refs, field_descriptors) use uint32_t keys.
Serializers resolve IDs back to strings for output."
```

---

## Task 3: Verification

### Step 1: Run full test suite

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests PASS

### Step 2: Verify E2E golden files

Run: `ctest --test-dir build -R E2ETest --output-on-failure`
Expected: All E2E tests PASS with byte-for-byte identical output

### Step 3: Run benchmark

Run: `cmake -B build_release -DCMAKE_BUILD_TYPE=Release && cmake --build build_release && taskset -c 5,11 ./build_release/autoschema ~/providers.json --timing 2>&1 >/dev/null`
Expected: Total time measurably lower than PO-1 baseline (~20s → ~13s target)

Record timing for docs/status.md.

### Step 4: Update docs/status.md

Set Phase to REVIEW and summarize what was done.

### Step 5: Commit status update

```bash
git add docs/status.md
git commit -m "docs: complete PO-2 implementation, advance to REVIEW phase"
```

---

## Completion Checklist

- [ ] StringInternTable class with intern/find/resolve/size methods
- [ ] 8+ unit tests for StringInternTable
- [ ] ObjectObservation uses field_ids (sorted vector<uint32_t>) and field_values keyed by uint32_t
- [ ] CollectionNode::observe_object takes StringInternTable& parameter
- [ ] Collector owns StringInternTable reference
- [ ] IndexCluster::field_union is sorted vector<uint32_t>
- [ ] jaccard_similarity operates on sorted integer vectors
- [ ] jaccard_cluster uses integer field sets and field_set_map keyed by vector<uint32_t>
- [ ] find_discriminator returns optional<uint32_t>, takes StringInternTable
- [ ] partition_by_field takes uint32_t field_id
- [ ] measure_partition_distinctness uses integer field sets
- [ ] refine_by_values takes StringInternTable
- [ ] type_equivalence uses integer jaccard (via IndexCluster change)
- [ ] VariantDetector takes StringInternTable, resolves disc field for Discriminator
- [ ] RegisteredType: field_union is vector<uint32_t>, maps keyed by uint32_t
- [ ] Refiner takes StringInternTable, uses interned IDs in detect_structural_refs and split_by_context
- [ ] StatisticsComputer::compute_field_stats takes uint32_t field_id
- [ ] Serializer takes StringInternTable, resolves IDs for output
- [ ] JsonSchemaSerializer takes StringInternTable, resolves IDs for output
- [ ] main.cpp creates StringInternTable and threads through all pipeline stages
- [ ] All 442+ existing tests pass with identical output
- [ ] All E2E golden files byte-for-byte identical
- [ ] Benchmark shows measurable improvement

## Deviations from Master Plan

- `field_children_` in CollectionNode stays as `map<string, CollectionNode>` per master plan decision (not on hot path)
- `Discriminator::field` stays as `std::string` (resolved at creation time in variant_detector) — minimal performance impact since it's set once per type, not per object
- Single commit for the big conversion (Tasks 2 steps 2-17) — same pattern as RP-3 and RP-5, avoids broken intermediate compilation states
- Test helper (`test_helpers.h`) added to reduce test boilerplate — not in master plan but necessary for maintainability
