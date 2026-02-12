# Milestone 5: Single-Pass Statistics & Context Splitting

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Merge the 6 separate passes over `type.objects` in `compute_field_stats()` into a single loop, then implement context-based type splitting in the Refiner so objects at the same context path but from fundamentally different parent contexts can be split into separate types.

**Architecture:** Part 5a rewrites `StatisticsComputer::compute_field_stats()` to accumulate all per-field statistics in a single iteration over `type.objects`, with post-loop processing for format detection, cardinality, and value distribution. Part 5b adds a `source_context` field to `ObjectObservation`, sets it during collection, and implements `split_by_context()` in the Refiner to split types whose objects come from different parent contexts with divergent value distributions.

**Tech Stack:** C++20, nlohmann/json, GoogleTest, CMake FetchContent.

---

## Part 5a: Single-Pass Statistics

The current `compute_field_stats()` iterates over `type.objects` 6 separate times:
1. Lines 39-53: Count presence and JSON types
2. Lines 135-144: Collect string values and lengths
3. Lines 185-195: Collect number min/max/sum/is_integer
4. Lines 205-216: Count boolean trues
5. Lines 225-257: Collect array lengths and element types
6. Lines 159-161: Compute value distribution counts (over `all_strings`, not `type.objects`)

The single-pass version accumulates all of these in one loop over `type.objects`.

### Task 1: Write equivalence test for single-pass refactor

Verifies that the single-pass implementation produces identical output to the current multi-pass version for a complex type with all field types. This is a regression guard, not testing new behavior.

**Files:**
- Create: `tests/analysis/statistics_single_pass_test.cpp`
- Modify: `tests/CMakeLists.txt` (add the test file to the test target)

**Step 1: Write the test**

```cpp
// tests/analysis/statistics_single_pass_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include <nlohmann/json.hpp>

using autoschema::StatisticsComputer;
using autoschema::TypeRegistry;
using autoschema::RegisteredType;
using autoschema::ObjectObservation;
using autoschema::ContextPath;
using autoschema::FieldDescriptor;
using json = nlohmann::json;

static ObjectObservation make_obs(std::set<std::string> fields,
                                   std::map<std::string, json> values) {
    ObjectObservation obs;
    obs.field_names = std::move(fields);
    obs.field_values = std::move(values);
    return obs;
}

// This test exercises every accumulation path simultaneously:
// string, number, boolean, array, object ref, null, absent fields, mixed types.
// The expected values were captured from the existing multi-pass implementation
// and must be reproduced exactly by the single-pass version.
TEST(StatisticsSinglePassTest, AllFieldTypes_IdenticalOutput) {
    TypeRegistry reg;

    // Type 1: referenced child type (for object ref and array element ref)
    RegisteredType child;
    child.field_union = {"sku"};
    child.count = 3;
    reg.add_type(std::move(child));

    // Type 0: complex parent type with every field type
    RegisteredType rt;
    rt.field_union = {"name", "score", "active", "tags", "address", "maybe_null", "mixed"};
    rt.field_type_refs["address"] = 0;  // object ref to type 0 (child)
    rt.array_element_type_refs["tags"] = {};  // no element type refs (string array)

    // Object 1: all fields present
    rt.objects.push_back(make_obs(
        {"name", "score", "active", "tags", "address", "maybe_null", "mixed"},
        {
            {"name", "Alice"},
            {"score", 95.5},
            {"active", true},
            {"tags", json::array({"a", "b"})},
            {"address", json::object({{"sku", "X"}})},
            {"maybe_null", nullptr},
            {"mixed", "text"}
        }
    ));

    // Object 2: some fields absent, different values
    rt.objects.push_back(make_obs(
        {"name", "score", "active", "tags", "mixed"},
        {
            {"name", "Bob"},
            {"score", 88.0},
            {"active", false},
            {"tags", json::array({"c", "d", "e"})},
            {"mixed", 42}
        }
    ));

    // Object 3: another variation
    rt.objects.push_back(make_obs(
        {"name", "score", "active", "tags", "address", "maybe_null", "mixed"},
        {
            {"name", "Carol"},
            {"score", 100.0},
            {"active", true},
            {"tags", json::array({"f"})},
            {"address", json::object({{"sku", "Y"}})},
            {"maybe_null", "not null"},
            {"mixed", "more text"}
        }
    ));

    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& type = reg.at(1);

    // name: string, all present
    {
        const auto& fd = type.field_descriptors.at("name");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_EQ(fd.count, 3u);
        EXPECT_TRUE(fd.is_uniform_type);
        EXPECT_EQ(fd.uniform_type.primitive_name, "string");
        EXPECT_TRUE(fd.has_string_stats);
        EXPECT_EQ(fd.unique_values, 3u);
        EXPECT_EQ(fd.min_length, 3u);  // "Bob"
        EXPECT_EQ(fd.max_length, 5u);  // "Alice" or "Carol"
    }

    // score: float (not all integers), all present
    {
        const auto& fd = type.field_descriptors.at("score");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_EQ(fd.count, 3u);
        EXPECT_TRUE(fd.has_number_stats);
        EXPECT_FALSE(fd.is_integer);  // 95.5 is not integer
        EXPECT_DOUBLE_EQ(fd.num_min, 88.0);
        EXPECT_DOUBLE_EQ(fd.num_max, 100.0);
        EXPECT_EQ(fd.uniform_type.primitive_name, "number");
    }

    // active: boolean, all present
    {
        const auto& fd = type.field_descriptors.at("active");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_TRUE(fd.has_boolean_stats);
        EXPECT_NEAR(fd.true_rate, 2.0 / 3.0, 0.001);
    }

    // tags: array of strings, all present
    {
        const auto& fd = type.field_descriptors.at("tags");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_TRUE(fd.has_array_stats);
        EXPECT_EQ(fd.length_min, 1u);
        EXPECT_EQ(fd.length_max, 3u);
        EXPECT_DOUBLE_EQ(fd.length_mean, 2.0);
        EXPECT_TRUE(fd.has_uniform_element_type);
        EXPECT_EQ(fd.uniform_element_type.primitive_name, "string");
    }

    // address: object ref, present in 2/3
    {
        const auto& fd = type.field_descriptors.at("address");
        EXPECT_NEAR(fd.presence, 2.0 / 3.0, 0.001);
        EXPECT_TRUE(fd.is_uniform_type);
        EXPECT_FALSE(fd.uniform_type.is_primitive);
        EXPECT_EQ(fd.uniform_type.type_index, 0u);
    }

    // maybe_null: mixed string+null (1 null, 1 string in 2 present out of 3 total)
    {
        const auto& fd = type.field_descriptors.at("maybe_null");
        EXPECT_NEAR(fd.presence, 2.0 / 3.0, 0.001);
        EXPECT_FALSE(fd.is_uniform_type);
        ASSERT_EQ(fd.mixed_types.size(), 2u);
    }

    // mixed: string in obj1+obj3, number in obj2
    {
        const auto& fd = type.field_descriptors.at("mixed");
        EXPECT_DOUBLE_EQ(fd.presence, 1.0);
        EXPECT_FALSE(fd.is_uniform_type);
        EXPECT_TRUE(fd.has_string_stats);
        EXPECT_TRUE(fd.has_number_stats);
    }
}
```

**Step 2: Add the test file to tests/CMakeLists.txt**

Find the `add_executable(autoschema_tests ...)` call in `tests/CMakeLists.txt` and add `analysis/statistics_single_pass_test.cpp` to the source list.

**Step 3: Build and run the test**

Run: `cmake --build build && ctest --test-dir build -R StatisticsSinglePass --output-on-failure`
Expected: PASS (this test validates current behavior as a baseline)

**Step 4: Commit**

```bash
git add tests/analysis/statistics_single_pass_test.cpp tests/CMakeLists.txt
git commit -m "test: add single-pass statistics equivalence test"
```

---

### Task 2: Rewrite compute_field_stats() to single-pass

Replace the 6 separate loops over `type.objects` in `compute_field_stats()` with a single loop that accumulates all statistics simultaneously.

**Files:**
- Modify: `src/analysis/statistics.cpp`

**Step 1: Rewrite compute_field_stats()**

Replace the entire `compute_field_stats()` function body with:

```cpp
void StatisticsComputer::compute_field_stats(RegisteredType& type,
                                              const std::string& field_name) {
    FieldDescriptor fd;

    // --- Single-pass accumulators ---
    size_t present_count = 0;
    size_t null_count = 0;
    size_t string_count = 0;
    size_t number_count = 0;
    size_t boolean_count = 0;
    size_t array_count = 0;
    size_t object_count = 0;

    // String accumulators
    std::set<std::string> unique_strings;
    std::vector<std::string> all_strings;
    size_t min_str_len = SIZE_MAX;
    size_t max_str_len = 0;

    // Number accumulators
    double nmin = std::numeric_limits<double>::infinity();
    double nmax = -std::numeric_limits<double>::infinity();
    double nsum = 0.0;
    bool all_int = true;
    std::set<double> unique_nums;

    // Boolean accumulator
    size_t true_count = 0;

    // Array accumulators
    size_t lmin = SIZE_MAX;
    size_t lmax = 0;
    size_t lsum = 0;
    std::map<std::string, size_t> elem_type_counts;
    size_t total_elements = 0;

    // --- Single pass over type.objects ---
    for (const auto& obs : type.objects) {
        if (obs.field_names.count(field_name) == 0) continue;
        present_count++;

        auto vit = obs.field_values.find(field_name);
        if (vit == obs.field_values.end()) continue;

        const auto& val = vit->second;

        if (val.is_null()) {
            null_count++;
        } else if (val.is_string()) {
            string_count++;
            const std::string& s = val.get_ref<const std::string&>();
            all_strings.push_back(s);
            unique_strings.insert(s);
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
                if (elem.is_string()) elem_type_counts["string"]++;
                else if (elem.is_number()) elem_type_counts["number"]++;
                else if (elem.is_boolean()) elem_type_counts["boolean"]++;
                else if (elem.is_null()) elem_type_counts["null"]++;
                else if (elem.is_object()) elem_type_counts["object"]++;
                else if (elem.is_array()) elem_type_counts["array"]++;
            }
        } else if (val.is_object()) {
            object_count++;
        }
    }

    // --- Post-loop: compute derived statistics ---

    fd.presence = type.count > 0
        ? static_cast<double>(present_count) / static_cast<double>(type.count)
        : 0.0;
    fd.count = present_count - null_count;

    // Determine type(s)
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
            auto ref_it = type.field_type_refs.find(field_name);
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
            auto ref_it = type.field_type_refs.find(field_name);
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

    // String stats (post-loop)
    if (string_count > 0) {
        fd.has_string_stats = true;
        fd.unique_values = unique_strings.size();
        fd.min_length = min_str_len == SIZE_MAX ? 0 : min_str_len;
        fd.max_length = max_str_len;

        fd.format = StringFormatDetector::detect(all_strings);

        Cardinality card = CardinalityClassifier::classify(
            unique_strings, string_count, cardinality_threshold_, categorical_ratio_);
        fd.cardinality = card;
        if (card == Cardinality::constant || card == Cardinality::categorical) {
            std::map<std::string, size_t> counts;
            for (const auto& s : all_strings) {
                counts[s]++;
            }
            for (const auto& [val, cnt] : counts) {
                fd.value_distribution[val] =
                    static_cast<double>(cnt) / static_cast<double>(string_count);
            }
        }

        size_t samples_to_take = std::min(unique_strings.size(), sample_count_);
        auto it = unique_strings.begin();
        for (size_t i = 0; i < samples_to_take; ++i, ++it) {
            fd.sample_values.push_back(*it);
        }
    }

    // Number stats (post-loop)
    if (number_count > 0) {
        fd.has_number_stats = true;
        fd.num_min = nmin;
        fd.num_max = nmax;
        fd.num_mean = number_count > 0 ? nsum / static_cast<double>(number_count) : 0.0;
        fd.is_integer = all_int;
        fd.num_unique_values = unique_nums.size();
    }

    // Boolean stats (post-loop)
    if (boolean_count > 0) {
        fd.has_boolean_stats = true;
        fd.true_rate = boolean_count > 0
            ? static_cast<double>(true_count) / static_cast<double>(boolean_count)
            : 0.0;
    }

    // Array stats (post-loop)
    if (array_count > 0) {
        fd.has_array_stats = true;
        fd.length_min = lmin == SIZE_MAX ? 0 : lmin;
        fd.length_max = lmax;
        fd.length_mean = array_count > 0
            ? static_cast<double>(lsum) / static_cast<double>(array_count)
            : 0.0;

        if (elem_type_counts.empty()) {
            fd.has_uniform_element_type = true;
            fd.uniform_element_type.is_primitive = true;
            fd.uniform_element_type.primitive_name = "unknown";
        } else if (elem_type_counts.size() == 1) {
            fd.has_uniform_element_type = true;
            const std::string& elem_type_name = elem_type_counts.begin()->first;
            if (elem_type_name == "object") {
                auto ref_it = type.array_element_type_refs.find(field_name);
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
        } else if (elem_type_counts.size() > 1) {
            fd.has_uniform_element_type = false;
            for (const auto& [tname, tcount] : elem_type_counts) {
                if (tname == "object") {
                    auto ref_it = type.array_element_type_refs.find(field_name);
                    if (ref_it != type.array_element_type_refs.end()) {
                        double per_type_count = static_cast<double>(tcount) / static_cast<double>(ref_it->second.size());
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
                    ? static_cast<double>(tcount) / static_cast<double>(total_elements)
                    : 0.0;
                fd.mixed_element_types.push_back(tf);
            }
        }
    }

    // Refine "number" to "integer" when all values are whole numbers
    if (fd.is_uniform_type && fd.has_number_stats && fd.is_integer) {
        fd.uniform_type.primitive_name = "integer";
    }

    type.field_descriptors[field_name] = std::move(fd);
}
```

**Step 2: Build and run ALL tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL 389+ tests pass with zero failures. Every existing statistic test must produce identical results.

**Step 3: Commit**

```bash
git add src/analysis/statistics.cpp
git commit -m "perf: merge 6 statistics passes into single loop over objects"
```

---

## Part 5b: Context-Based Type Splitting

Design doc Section 4 (Pass 3): "Split: If objects at the same context path were clustered together but appear in fundamentally different parent contexts that change their meaning, split them."

The splitting algorithm:
1. For each registered type, check if its objects came from multiple distinct parent contexts.
2. Group objects by their source context (the parent object's context path, not the type's own context).
3. For each field, compute per-group value distributions.
4. If distributions differ significantly across groups, split into separate types.

To implement this, `ObjectObservation` needs a `source_context` field set during collection, so the Refiner can group objects by where they actually came from.

### Task 3: Add source_context to ObjectObservation

**Files:**
- Modify: `src/analysis/collection_node.h`

**Step 1: Add source_context field**

Add a `std::string source_context` field to `ObjectObservation`:

```cpp
struct ObjectObservation {
    std::set<std::string> field_names;
    std::map<std::string, nlohmann::json> field_values;
    std::string source_context;  // parent context path string (for context splitting)
};
```

**Step 2: Build to verify compilation**

Run: `cmake --build build`
Expected: Builds cleanly. The new field defaults to empty string so no existing code breaks.

**Step 3: Commit**

```bash
git add src/analysis/collection_node.h
git commit -m "feat: add source_context field to ObjectObservation"
```

---

### Task 4: Set source_context during collection

**Files:**
- Modify: `src/analysis/collection_node.h` — add `set_source_context` parameter to `observe_object`
- Modify: `src/analysis/collection_node.cpp` — store source_context on observed objects
- Modify: `src/analysis/collector.cpp` — pass parent context to observe_object

**Step 1: Modify CollectionNode::observe_object()**

In `collection_node.h`, change the signature:

```cpp
void observe_object(const nlohmann::json& obj, const std::string& source_context = "");
```

In `collection_node.cpp`, set source_context on the observation:

Find the `observe_object` implementation and after the existing observation construction, set `source_context`:

```cpp
void CollectionNode::observe_object(const nlohmann::json& obj, const std::string& source_context) {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        obs.field_names.insert(key);
        obs.field_values[key] = val;
    }
    obs.source_context = source_context;
    objects_.push_back(std::move(obs));
}
```

**Step 2: Modify Collector::walk() to pass parent context**

In `collector.cpp`, update the `walk` function signature to accept a parent context string:

```cpp
void Collector::walk(const nlohmann::json& value, CollectionNode& node, size_t depth,
                     const std::string& parent_context) {
```

In `collector.h`, update the declaration too:

```cpp
void walk(const nlohmann::json& value, CollectionNode& node, size_t depth,
          const std::string& parent_context = "");
```

Then in the `walk` body, pass `parent_context` when calling `observe_object`:

```cpp
if (value.is_object()) {
    node.observe_object(value, parent_context);
    // ... existing field child walking ...
    // When recursing into field children, the parent_context is this node's context:
    for (auto& [key, val] : value.items()) {
        present_fields.insert(key);
        auto& child = node.get_field_child(key);
        walk(val, child, depth + 1, node.context().str());
    }
    // ... absent field handling ...
    return;
}

if (value.is_array()) {
    if (!value.empty()) {
        auto& elem_node = node.get_element_child();
        for (const auto& elem : value) {
            walk(elem, elem_node, depth + 1, node.context().str());
        }
    }
    return;
}
```

And update the initial call in `collect()`:

```cpp
int Collector::collect(const std::vector<nlohmann::json>& records) {
    for (const auto& record : records) {
        walk(record, root_, 0, "");
    }
    return 0;
}
```

**Step 3: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass. The source_context is populated but not used by any existing code yet.

**Step 4: Commit**

```bash
git add src/analysis/collection_node.h src/analysis/collection_node.cpp src/analysis/collector.cpp src/analysis/collector.h
git commit -m "feat: set source_context on ObjectObservation during collection"
```

---

### Task 5: Write test for context splitting — should split

Test that objects at the same context path but from different parent contexts with divergent value distributions are split into separate types.

**Files:**
- Create: `tests/analysis/context_splitting_test.cpp`
- Modify: `tests/CMakeLists.txt`

**Step 1: Write the test**

```cpp
// tests/analysis/context_splitting_test.cpp
#include <gtest/gtest.h>
#include "analysis/refiner.h"
#include "analysis/variant_detector.h"
#include "analysis/collector.h"
#include <nlohmann/json.hpp>

using namespace autoschema;
using json = nlohmann::json;

// Scenario: two parent types ("order" and "return") each contain an "items[]"
// array with objects. The item objects have the same fields {name, qty} but:
// - In orders: qty values are large (100-500)
// - In returns: qty values are small (1-3)
// With context splitting, the items should be split into two separate types.
TEST(ContextSplittingTest, DivergentValueDistributions_ShouldSplit) {
    // Build data: orders have items with large qty, returns have items with small qty
    std::vector<json> records;

    // 5 order records, each with items having qty 100-500
    for (int i = 0; i < 5; ++i) {
        json items = json::array();
        for (int j = 0; j < 3; ++j) {
            items.push_back({{"name", "product_" + std::to_string(j)},
                             {"qty", 100 + i * 100 + j}});
        }
        records.push_back({{"type", "order"}, {"id", i}, {"items", items}});
    }

    // 5 return records, each with items having qty 1-3
    for (int i = 0; i < 5; ++i) {
        json items = json::array();
        for (int j = 0; j < 2; ++j) {
            items.push_back({{"name", "product_" + std::to_string(j)},
                             {"qty", 1 + j}});
        }
        records.push_back({{"type", "return"}, {"id", 100 + i}, {"items", items}});
    }

    // Run pipeline: Collect -> Detect -> Refine
    Collector collector;
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    const auto& reg = refiner.registry();

    // Before context splitting, the item objects at root.items[] would be a
    // single type (same field set {name, qty}). After context splitting, they
    // should be two types because value distributions differ by parent context.
    //
    // Count types at root.items[] context:
    size_t items_types = 0;
    for (size_t i = 0; i < reg.size(); ++i) {
        for (const auto& ctx : reg.at(i).contexts) {
            if (ctx.str().find("items[]") != std::string::npos) {
                items_types++;
            }
        }
    }

    // With context splitting enabled, expect 2 types at the items[] context
    EXPECT_EQ(items_types, 2u);
}

// Scenario: two parent types contain items with identical value distributions.
// Context splitting should NOT split them.
TEST(ContextSplittingTest, IdenticalDistributions_ShouldNotSplit) {
    std::vector<json> records;

    // 5 orders and 5 returns, all with items having the same qty range
    for (int i = 0; i < 5; ++i) {
        json items = json::array();
        items.push_back({{"name", "product"}, {"qty", 10 + i}});
        records.push_back({{"type", "order"}, {"id", i}, {"items", items}});
    }
    for (int i = 0; i < 5; ++i) {
        json items = json::array();
        items.push_back({{"name", "product"}, {"qty", 10 + i}});
        records.push_back({{"type", "return"}, {"id", 100 + i}, {"items", items}});
    }

    Collector collector;
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    const auto& reg = refiner.registry();

    // Count types at items[] context: should be 1 (not split)
    size_t items_types = 0;
    for (size_t i = 0; i < reg.size(); ++i) {
        for (const auto& ctx : reg.at(i).contexts) {
            if (ctx.str().find("items[]") != std::string::npos) {
                items_types++;
            }
        }
    }

    EXPECT_EQ(items_types, 1u);
}

// Scenario: objects at the same context with a discriminator should NOT be split
// (discriminator already distinguishes them correctly).
TEST(ContextSplittingTest, WithDiscriminator_ShouldNotSplit) {
    std::vector<json> records;

    // Parent records contain "entries[]" with a "kind" discriminator
    for (int i = 0; i < 5; ++i) {
        json entries = json::array();
        entries.push_back({{"kind", "credit"}, {"amount", 100 + i}});
        entries.push_back({{"kind", "debit"}, {"amount", -(50 + i)}, {"reason", "fee"}});
        records.push_back({{"account", "A"}, {"entries", entries}});
    }
    for (int i = 0; i < 5; ++i) {
        json entries = json::array();
        entries.push_back({{"kind", "credit"}, {"amount", 200 + i}});
        entries.push_back({{"kind", "debit"}, {"amount", -(10 + i)}, {"reason", "refund"}});
        records.push_back({{"account", "B"}, {"entries", entries}});
    }

    Collector collector;
    ASSERT_EQ(collector.collect(records), 0);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    ASSERT_EQ(refiner.refine(node_variants, collector.root()), 0);

    const auto& reg = refiner.registry();

    // Entries should be split by discriminator "kind" (credit/debit), NOT further split by context.
    // Count types with discriminator at entries context:
    size_t entry_types_with_disc = 0;
    for (size_t i = 0; i < reg.size(); ++i) {
        if (!reg.at(i).discriminator.has_value()) continue;
        for (const auto& ctx : reg.at(i).contexts) {
            if (ctx.str().find("entries[]") != std::string::npos) {
                entry_types_with_disc++;
            }
        }
    }

    // Should be exactly 2 (credit and debit), not 4
    EXPECT_EQ(entry_types_with_disc, 2u);
}
```

**Step 2: Add test file to tests/CMakeLists.txt**

**Step 3: Build and run the test**

Run: `cmake --build build && ctest --test-dir build -R ContextSplitting --output-on-failure`
Expected: First test FAILS (DivergentValueDistributions — context splitting not implemented yet). Second and third tests should PASS (they test non-splitting behavior which is current default).

**Step 4: Commit**

```bash
git add tests/analysis/context_splitting_test.cpp tests/CMakeLists.txt
git commit -m "test: add context splitting tests (first test expected to fail until implementation)"
```

---

### Task 6: Implement split_by_context() in Refiner

**Files:**
- Modify: `src/analysis/refiner.h` — add `split_by_context()` private method
- Modify: `src/analysis/refiner.cpp` — implement the split logic

**Step 1: Add split_by_context declaration to refiner.h**

Add to the private section of the `Refiner` class:

```cpp
void split_by_context();
```

**Step 2: Implement split_by_context in refiner.cpp**

Add the implementation. The algorithm:
1. For each registered type, group its objects by `source_context`.
2. Skip if only one source context group (nothing to split).
3. Skip if the type has a discriminator (already distinguished).
4. For each numeric field, compute per-group mean. If the max ratio between any two group means exceeds a threshold (e.g., 5x), the groups are divergent.
5. For each low-cardinality string field, compute per-group value sets. If the Jaccard similarity between any two groups' value sets is below 0.3, the groups are divergent.
6. If divergent, split the type into one type per source context group.

Add at the end of refiner.cpp, before the closing namespace brace:

```cpp
void Refiner::split_by_context() {
    // Collect types to split. We'll build new types and remove the originals.
    struct SplitCandidate {
        size_t original_index;
        std::map<std::string, std::vector<ObjectObservation>> groups;
    };
    std::vector<SplitCandidate> to_split;

    for (size_t i = 0; i < registry_.size(); ++i) {
        const auto& rt = registry_.at(i);

        // Skip types with a discriminator
        if (rt.discriminator.has_value()) continue;

        // Group objects by source_context
        std::map<std::string, std::vector<ObjectObservation>> groups;
        for (const auto& obs : rt.objects) {
            groups[obs.source_context].push_back(obs);
        }

        // Skip if all from one context (or no context info)
        if (groups.size() <= 1) continue;

        // Check for divergent value distributions across groups.
        // For numeric fields: compare per-group means. If max/min ratio > 5, divergent.
        // For string fields: compare per-group value sets. If Jaccard < 0.3, divergent.
        bool divergent = false;

        for (const auto& field_name : rt.field_union) {
            if (divergent) break;

            // Collect per-group numeric means
            std::vector<double> group_means;
            bool has_numbers = false;
            for (const auto& [ctx, obs_vec] : groups) {
                double sum = 0.0;
                size_t count = 0;
                for (const auto& obs : obs_vec) {
                    auto vit = obs.field_values.find(field_name);
                    if (vit == obs.field_values.end()) continue;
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
                // Use absolute values to handle negative means
                double abs_min = std::abs(gmin);
                double abs_max = std::abs(gmax);
                if (abs_min > 0.0 && abs_max / abs_min > 5.0) {
                    divergent = true;
                    break;
                }
                if (abs_max > 0.0 && abs_min / abs_max < 0.2) {
                    divergent = true;
                    break;
                }
            }

            // Collect per-group string value sets
            std::vector<std::set<std::string>> group_value_sets;
            bool has_strings = false;
            for (const auto& [ctx, obs_vec] : groups) {
                std::set<std::string> values;
                for (const auto& obs : obs_vec) {
                    auto vit = obs.field_values.find(field_name);
                    if (vit == obs.field_values.end()) continue;
                    if (vit->second.is_string()) {
                        values.insert(vit->second.get_ref<const std::string&>());
                        has_strings = true;
                    }
                }
                if (!values.empty()) {
                    group_value_sets.push_back(std::move(values));
                }
            }

            // Only check low-cardinality fields (total unique <= 50)
            if (has_strings && group_value_sets.size() >= 2) {
                std::set<std::string> all_values;
                for (const auto& vs : group_value_sets) {
                    all_values.insert(vs.begin(), vs.end());
                }
                if (all_values.size() <= 50) {
                    // Check pairwise Jaccard of value sets
                    for (size_t a = 0; a < group_value_sets.size() && !divergent; ++a) {
                        for (size_t b = a + 1; b < group_value_sets.size() && !divergent; ++b) {
                            size_t intersection = 0;
                            for (const auto& v : group_value_sets[a]) {
                                if (group_value_sets[b].count(v)) intersection++;
                            }
                            size_t union_size = group_value_sets[a].size() + group_value_sets[b].size() - intersection;
                            double jaccard = union_size > 0 ? static_cast<double>(intersection) / static_cast<double>(union_size) : 1.0;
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

    // Build new registry with split types replacing originals
    // Collect indices to remove (in reverse order for safe removal)
    std::set<size_t> split_indices;
    for (const auto& sc : to_split) {
        split_indices.insert(sc.original_index);
    }

    // Build new types list: keep non-split types, add split parts
    std::vector<RegisteredType> new_types;
    for (size_t i = 0; i < registry_.size(); ++i) {
        if (split_indices.count(i)) continue;
        new_types.push_back(std::move(registry_.types_mut()[i]));
    }

    // Add split types
    for (const auto& sc : to_split) {
        const auto& orig = registry_.at(sc.original_index);
        for (const auto& [ctx, obs_vec] : sc.groups) {
            RegisteredType new_rt;
            new_rt.objects = obs_vec;
            new_rt.count = obs_vec.size();
            new_rt.discriminator = orig.discriminator;
            new_rt.confidence = orig.confidence;

            // Compute field union from this group's objects
            for (const auto& obs : obs_vec) {
                new_rt.field_union.insert(obs.field_names.begin(), obs.field_names.end());
            }

            // Context: derive from the source_context of the objects.
            // The original type's contexts should be preserved, but each split
            // gets only the contexts relevant to its source_context.
            for (const auto& orig_ctx : orig.contexts) {
                new_rt.contexts.push_back(orig_ctx);
            }

            new_types.push_back(std::move(new_rt));
        }
    }

    // Rebuild registry with re-indexed types
    TypeRegistry new_registry;
    for (auto& rt : new_types) {
        rt.field_type_refs.clear();
        rt.array_element_type_refs.clear();
        new_registry.add_type(std::move(rt));
    }
    registry_ = std::move(new_registry);
}
```

**Step 3: Call split_by_context() in Refiner::refine()**

In `refiner.cpp`, in the `refine()` method, add the call after building the registry but before detecting structural refs. Insert right before the line `// Build context-path to type-index mapping for structural relationships`:

```cpp
    // Context-based type splitting (design doc Section 4, "Split" case)
    split_by_context();
```

**Step 4: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass including the new ContextSplittingTest cases.

**Step 5: Commit**

```bash
git add src/analysis/refiner.h src/analysis/refiner.cpp
git commit -m "feat: implement context-based type splitting in Refiner"
```

---

### Task 7: Run full test suite and fix any regressions

**Files:**
- Possibly modify: any file with failing tests

**Step 1: Build and run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (388+ existing + 4 new = 392+).

If any E2E golden file tests fail because context splitting creates additional types for data that was previously a single type, update the golden files. This is expected — the new behavior is more correct.

**Step 2: Commit any fixes**

```bash
git add -A
git commit -m "fix: update golden files and tests for context splitting behavior"
```

(Only if needed.)

---

## Completion Checklist

- [ ] `compute_field_stats()` uses a single loop over `type.objects` (no separate passes for string/number/boolean/array)
- [ ] All 388+ existing tests pass with identical output after the single-pass refactor
- [ ] `ObjectObservation` has `source_context` field, set during collection
- [ ] `Refiner::split_by_context()` splits types when objects from different parent contexts have divergent value distributions
- [ ] Context splitting does NOT split when distributions are similar
- [ ] Context splitting does NOT split when a discriminator is present
- [ ] New tests: `StatisticsSinglePassTest::AllFieldTypes_IdenticalOutput`, `ContextSplittingTest::DivergentValueDistributions_ShouldSplit`, `ContextSplittingTest::IdenticalDistributions_ShouldNotSplit`, `ContextSplittingTest::WithDiscriminator_ShouldNotSplit`
- [ ] All tests pass (full suite)
