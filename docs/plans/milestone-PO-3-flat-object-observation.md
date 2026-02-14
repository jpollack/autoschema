# PO-3: Flat ObjectObservation & Typed Value Extraction — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace `ObjectObservation.field_values` (`std::unordered_map<uint32_t, nlohmann::json>`) with a flat `std::vector<std::pair<uint32_t, ExtractedValue>>`, eliminating 1.3M tree-node allocations and JSON deep copies per run on providers.json.

**Architecture:** Define an `ExtractedValue` variant type that captures only the scalar/array metadata downstream consumers need. Replace the unordered_map with a sorted vector of `(field_id, ExtractedValue)` pairs. Update all 5 consumer sites (statistics, discriminator, value_refinement, refiner, and one test) to use the new lookup pattern and `ev_*` accessor functions. The `observe_object` producer site extracts typed values during collection instead of copying full JSON nodes.

**Tech Stack:** C++20 (`std::variant`, `std::monostate`), nlohmann/json (still used for parsing input, not for storage), GoogleTest.

---

## Task 1: Create the ExtractedValue header

**Files:**
- Create: `src/analysis/extracted_value.h`

**Step 1: Write the failing test**

Create `tests/analysis/extracted_value_test.cpp`:

```cpp
// tests/analysis/extracted_value_test.cpp
#include <gtest/gtest.h>
#include "analysis/extracted_value.h"

using namespace autoschema;

TEST(ExtractedValueTest, NullValue) {
    ExtractedValue v{std::monostate{}};
    EXPECT_TRUE(ev_is_null(v));
    EXPECT_FALSE(ev_is_string(v));
    EXPECT_FALSE(ev_is_number(v));
    EXPECT_FALSE(ev_is_boolean(v));
    EXPECT_FALSE(ev_is_array(v));
    EXPECT_FALSE(ev_is_object(v));
}

TEST(ExtractedValueTest, StringValue) {
    ExtractedValue v{std::string("hello")};
    EXPECT_TRUE(ev_is_string(v));
    EXPECT_EQ(ev_get_string(v), "hello");
    EXPECT_FALSE(ev_is_null(v));
    EXPECT_FALSE(ev_is_number(v));
}

TEST(ExtractedValueTest, NumberValue) {
    ExtractedValue v{3.14};
    EXPECT_TRUE(ev_is_number(v));
    EXPECT_DOUBLE_EQ(ev_get_number(v), 3.14);
    EXPECT_FALSE(ev_is_string(v));
}

TEST(ExtractedValueTest, BooleanValue) {
    ExtractedValue v{true};
    EXPECT_TRUE(ev_is_boolean(v));
    EXPECT_TRUE(ev_get_boolean(v));
}

TEST(ExtractedValueTest, ArrayInfoValue) {
    ArrayInfo info;
    info.length = 5;
    info.type_counts = {3, 1, 0, 0, 0, 1};
    ExtractedValue v{info};
    EXPECT_TRUE(ev_is_array(v));
    EXPECT_EQ(ev_get_array(v).length, 5u);
    EXPECT_EQ(ev_get_array(v).type_counts[0], 3u);  // strings
    EXPECT_EQ(ev_get_array(v).type_counts[5], 1u);  // objects
}

TEST(ExtractedValueTest, ObjectTag) {
    ExtractedValue v{ObjectTag{}};
    EXPECT_TRUE(ev_is_object(v));
    EXPECT_FALSE(ev_is_string(v));
    EXPECT_FALSE(ev_is_null(v));
}

TEST(ExtractedValueTest, SortedVectorLookup) {
    // Simulate the sorted vector<pair<uint32_t, ExtractedValue>> lookup pattern
    std::vector<std::pair<uint32_t, ExtractedValue>> values;
    values.emplace_back(2, ExtractedValue{std::string("two")});
    values.emplace_back(5, ExtractedValue{10.0});
    values.emplace_back(8, ExtractedValue{std::monostate{}});

    // Lookup field_id=5
    auto it = ev_find(values, 5);
    ASSERT_NE(it, values.end());
    EXPECT_TRUE(ev_is_number(it->second));
    EXPECT_DOUBLE_EQ(ev_get_number(it->second), 10.0);

    // Lookup missing field_id=3
    auto it2 = ev_find(values, 3);
    EXPECT_EQ(it2, values.end());
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R ExtractedValueTest --output-on-failure`
Expected: FAIL — file `extracted_value.h` does not exist.

**Step 3: Write the implementation**

Create `src/analysis/extracted_value.h`:

```cpp
// src/analysis/extracted_value.h
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace autoschema {

struct ArrayInfo {
    size_t length = 0;
    std::array<size_t, 6> type_counts = {};  // string=0,number=1,boolean=2,null=3,array=4,object=5
};

// Tag type for object-valued fields (no data, just presence).
struct ObjectTag {};

// Lightweight value: only what the analysis pipeline needs.
using ExtractedValue = std::variant<
    std::monostate,    // null
    bool,              // boolean
    double,            // number
    std::string,       // string
    ArrayInfo,         // array summary
    ObjectTag          // object (presence only)
>;

// --- Type checks ---

inline bool ev_is_null(const ExtractedValue& v) {
    return std::holds_alternative<std::monostate>(v);
}
inline bool ev_is_boolean(const ExtractedValue& v) {
    return std::holds_alternative<bool>(v);
}
inline bool ev_is_number(const ExtractedValue& v) {
    return std::holds_alternative<double>(v);
}
inline bool ev_is_string(const ExtractedValue& v) {
    return std::holds_alternative<std::string>(v);
}
inline bool ev_is_array(const ExtractedValue& v) {
    return std::holds_alternative<ArrayInfo>(v);
}
inline bool ev_is_object(const ExtractedValue& v) {
    return std::holds_alternative<ObjectTag>(v);
}

// --- Accessors (undefined behaviour if wrong type) ---

inline bool ev_get_boolean(const ExtractedValue& v) {
    return std::get<bool>(v);
}
inline double ev_get_number(const ExtractedValue& v) {
    return std::get<double>(v);
}
inline const std::string& ev_get_string(const ExtractedValue& v) {
    return std::get<std::string>(v);
}
inline const ArrayInfo& ev_get_array(const ExtractedValue& v) {
    return std::get<ArrayInfo>(v);
}

// --- Sorted-vector lookup helper ---

using FieldValueVec = std::vector<std::pair<uint32_t, ExtractedValue>>;

inline FieldValueVec::const_iterator ev_find(const FieldValueVec& vec, uint32_t field_id) {
    auto it = std::lower_bound(vec.begin(), vec.end(), field_id,
        [](const std::pair<uint32_t, ExtractedValue>& p, uint32_t id) {
            return p.first < id;
        });
    if (it != vec.end() && it->first == field_id) return it;
    return vec.end();
}

} // namespace autoschema
```

Register the test file in `tests/CMakeLists.txt` (add `analysis/extracted_value_test.cpp` to the test sources list).

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R ExtractedValueTest --output-on-failure`
Expected: ALL 7 PASS

**Step 5: Commit**

```bash
git add src/analysis/extracted_value.h tests/analysis/extracted_value_test.cpp tests/CMakeLists.txt
git commit -m "feat(PO-3): add ExtractedValue type and accessor functions"
```

---

## Task 2: Replace ObjectObservation.field_values type

**Files:**
- Modify: `src/analysis/collection_node.h:20`
- Modify: `src/analysis/collection_node.cpp:12-16`
- Modify: `tests/test_helpers.h:19-23`

**Step 1: Update the ObjectObservation struct**

In `src/analysis/collection_node.h`:

1. Add `#include "analysis/extracted_value.h"` (and remove `#include <unordered_map>` if no longer needed — check if anything else uses it).
2. Change line 20 from:
   ```cpp
   std::unordered_map<uint32_t, nlohmann::json> field_values;  // keyed by interned field ID
   ```
   to:
   ```cpp
   std::vector<std::pair<uint32_t, ExtractedValue>> field_values;  // sorted by field ID
   ```

**Step 2: Update observe_object to extract typed values**

In `src/analysis/collection_node.cpp`, replace lines 12-16:

```cpp
for (auto& [key, val] : obj.items()) {
    uint32_t id = intern.intern(key);
    obs.field_ids.push_back(id);
    obs.field_values[id] = val;
}
```

with:

```cpp
for (auto& [key, val] : obj.items()) {
    uint32_t id = intern.intern(key);
    obs.field_ids.push_back(id);
    if (val.is_string()) {
        obs.field_values.emplace_back(id, ExtractedValue{val.get<std::string>()});
    } else if (val.is_number()) {
        obs.field_values.emplace_back(id, ExtractedValue{val.get<double>()});
    } else if (val.is_boolean()) {
        obs.field_values.emplace_back(id, ExtractedValue{val.get<bool>()});
    } else if (val.is_null()) {
        obs.field_values.emplace_back(id, ExtractedValue{std::monostate{}});
    } else if (val.is_array()) {
        ArrayInfo info;
        info.length = val.size();
        info.type_counts = {};
        for (const auto& elem : val) {
            if (elem.is_string()) info.type_counts[0]++;
            else if (elem.is_number()) info.type_counts[1]++;
            else if (elem.is_boolean()) info.type_counts[2]++;
            else if (elem.is_null()) info.type_counts[3]++;
            else if (elem.is_array()) info.type_counts[4]++;
            else if (elem.is_object()) info.type_counts[5]++;
        }
        obs.field_values.emplace_back(id, ExtractedValue{std::move(info)});
    } else if (val.is_object()) {
        obs.field_values.emplace_back(id, ExtractedValue{ObjectTag{}});
    }
}
```

After the loop, add sorting for `field_values` after `field_ids`:

```cpp
std::sort(obs.field_ids.begin(), obs.field_ids.end());
std::sort(obs.field_values.begin(), obs.field_values.end(),
          [](const auto& a, const auto& b) { return a.first < b.first; });
```

Add `#include "analysis/extracted_value.h"` at the top if not already included transitively.

**Step 3: Update test helper make_obs**

In `tests/test_helpers.h`, replace the inner loop body of `make_obs` (lines 19-23):

```cpp
for (auto& [key, val] : obj.items()) {
    uint32_t id = intern.intern(key);
    obs.field_ids.push_back(id);
    if (val.is_string()) {
        obs.field_values.emplace_back(id, ExtractedValue{val.get<std::string>()});
    } else if (val.is_number()) {
        obs.field_values.emplace_back(id, ExtractedValue{val.get<double>()});
    } else if (val.is_boolean()) {
        obs.field_values.emplace_back(id, ExtractedValue{val.get<bool>()});
    } else if (val.is_null()) {
        obs.field_values.emplace_back(id, ExtractedValue{std::monostate{}});
    } else if (val.is_array()) {
        ArrayInfo info;
        info.length = val.size();
        info.type_counts = {};
        for (const auto& elem : val) {
            if (elem.is_string()) info.type_counts[0]++;
            else if (elem.is_number()) info.type_counts[1]++;
            else if (elem.is_boolean()) info.type_counts[2]++;
            else if (elem.is_null()) info.type_counts[3]++;
            else if (elem.is_array()) info.type_counts[4]++;
            else if (elem.is_object()) info.type_counts[5]++;
        }
        obs.field_values.emplace_back(id, ExtractedValue{std::move(info)});
    } else if (val.is_object()) {
        obs.field_values.emplace_back(id, ExtractedValue{ObjectTag{}});
    }
}
std::sort(obs.field_ids.begin(), obs.field_ids.end());
std::sort(obs.field_values.begin(), obs.field_values.end(),
          [](const auto& a, const auto& b) { return a.first < b.first; });
```

Also add `#include "analysis/extracted_value.h"` at the top of `test_helpers.h`.

NOTE: At this point the project will NOT compile — the 5 consumer sites still expect the old API. That's expected; Tasks 3-7 fix each consumer.

**Step 4: Verify the build fails with expected errors (type mismatches in consumers)**

Run: `cmake --build build 2>&1 | head -50`
Expected: compilation errors in statistics.cpp, discriminator.cpp, value_refinement.cpp, refiner.cpp, collection_node_test.cpp — all about `field_values` no longer being an unordered_map.

(No commit yet — the build is broken. Continue to Tasks 3-7.)

---

## Task 3: Update statistics.cpp

**Files:**
- Modify: `src/analysis/statistics.cpp:63-107`

**Step 1: Update the inner loop**

In `src/analysis/statistics.cpp`, add `#include "analysis/extracted_value.h"` at the top.

Replace lines 63-107 (the inner loop body) with:

```cpp
    for (const auto* obs_ptr : type.object_ptrs) {
        const auto& obs = *obs_ptr;
        auto vit = ev_find(obs.field_values, field_id);
        if (vit == obs.field_values.end()) continue;
        present_count++;

        const auto& val = vit->second;

        if (ev_is_null(val)) {
            null_count++;
        } else if (ev_is_string(val)) {
            string_count++;
            const std::string& s = ev_get_string(val);
            string_counts[s]++;
            if (s.size() < min_str_len) min_str_len = s.size();
            if (s.size() > max_str_len) max_str_len = s.size();
        } else if (ev_is_number(val)) {
            number_count++;
            double v = ev_get_number(val);
            if (v < nmin) nmin = v;
            if (v > nmax) nmax = v;
            nsum += v;
            unique_nums.insert(v);
            if (!std::isfinite(v) || std::floor(v) != v) all_int = false;
        } else if (ev_is_boolean(val)) {
            boolean_count++;
            if (ev_get_boolean(val)) true_count++;
        } else if (ev_is_array(val)) {
            array_count++;
            const auto& arr = ev_get_array(val);
            size_t len = arr.length;
            if (len < lmin) lmin = len;
            if (len > lmax) lmax = len;
            lsum += len;
            for (size_t k = 0; k < 6; ++k) {
                elem_type_counts[k] += arr.type_counts[k];
                total_elements += arr.type_counts[k];
            }
        } else if (ev_is_object(val)) {
            object_count++;
        }
    }
```

Key changes from original:
- `obs.field_values.find(field_id)` → `ev_find(obs.field_values, field_id)` (sorted vector lookup)
- `val.is_string()` → `ev_is_string(val)` etc.
- `val.get_ref<const std::string&>()` → `ev_get_string(val)`
- `val.get<double>()` → `ev_get_number(val)`
- `val.get<bool>()` → `ev_get_boolean(val)`
- Array element iteration loop replaced with direct `type_counts` accumulation (the array elements were pre-classified during collection)

Remove the now-unnecessary `#include <nlohmann/json.hpp>` from statistics.cpp if nothing else in the file uses it. (Check: the `using json = nlohmann::json;` alias on line 13 — remove it if unused.)

**Step 2: Verify statistics.cpp compiles**

Run: `cmake --build build 2>&1 | grep -c "error:"` — should be fewer errors than before (statistics-related ones gone).

(No commit yet — other consumers still broken.)

---

## Task 4: Update discriminator.cpp

**Files:**
- Modify: `src/analysis/discriminator.cpp:15-16, 84-90`

**Step 1: Update partition_by_field**

In `src/analysis/discriminator.cpp`, add `#include "analysis/extracted_value.h"` at the top.

Replace lines 14-22 (inner loop of `partition_by_field`):

```cpp
    for (size_t i = 0; i < objects.size(); ++i) {
        auto it = ev_find(objects[i].field_values, field_id);
        if (it == objects[i].field_values.end() || !ev_is_string(it->second)) {
            result[""].push_back(i);
        } else {
            result[ev_get_string(it->second)].push_back(i);
        }
    }
```

**Step 2: Update find_discriminator inner loop**

Replace lines 83-91:

```cpp
        for (const auto& obs : objects) {
            auto it = ev_find(obs.field_values, field_id);
            if (it == obs.field_values.end()) continue;
            if (!ev_is_string(it->second)) {
                all_strings = false;
                break;
            }
            unique_values.insert(std::string(ev_get_string(it->second)));
        }
```

Note: `unique_values` is a `std::set<std::string>`, so we need to copy the string into it. The `ev_get_string` returns a `const std::string&`, so `std::string(...)` makes the copy explicit (or just pass it directly — `set::insert` copies implicitly).

**Step 3: Verify discriminator.cpp compiles**

Run: `cmake --build build 2>&1 | grep -c "error:"`

(No commit yet.)

---

## Task 5: Update value_refinement.cpp

**Files:**
- Modify: `src/analysis/value_refinement.cpp:21-24, 36-41`

**Step 1: Update both loops**

In `src/analysis/value_refinement.cpp`, add `#include "analysis/extracted_value.h"` at the top.

Replace the first loop (lines 20-26):

```cpp
        for (size_t idx : cluster.object_indices) {
            auto it = ev_find(objects[idx].field_values, field_id);
            if (it == objects[idx].field_values.end()) continue;
            if (!ev_is_string(it->second)) continue;
            unique_values.insert(std::string(ev_get_string(it->second)));
            if (unique_values.size() > dc.max_cardinality) break;
        }
```

Replace the second loop (lines 35-42):

```cpp
        for (size_t idx : cluster.object_indices) {
            auto it = ev_find(objects[idx].field_values, field_id);
            if (it == objects[idx].field_values.end() || !ev_is_string(it->second)) {
                partitions[""].push_back(idx);
            } else {
                partitions[std::string(ev_get_string(it->second))].push_back(idx);
            }
        }
```

**Step 2: Verify value_refinement.cpp compiles**

Run: `cmake --build build 2>&1 | grep -c "error:"`

(No commit yet.)

---

## Task 6: Update refiner.cpp split_by_context

**Files:**
- Modify: `src/analysis/refiner.cpp:238-244, 272-277`

**Step 1: Update numeric means check**

In `src/analysis/refiner.cpp`, add `#include "analysis/extracted_value.h"` at the top.

Replace lines 237-244:

```cpp
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = ev_find(obs_ptr->field_values, field_id);
                    if (vit == obs_ptr->field_values.end()) continue;
                    if (ev_is_number(vit->second)) {
                        sum += ev_get_number(vit->second);
                        count++;
                        has_numbers = true;
                    }
                }
```

**Step 2: Update string Jaccard check**

Replace lines 271-277:

```cpp
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = ev_find(obs_ptr->field_values, field_id);
                    if (vit == obs_ptr->field_values.end()) continue;
                    if (ev_is_string(vit->second)) {
                        values.insert(std::string(ev_get_string(vit->second)));
                        has_strings = true;
                    }
                }
```

Note: `values` is `std::set<std::string>` — it needs the string copy. The original used `get_ref<const std::string&>()` which was also copied into the set by `insert`.

**Step 3: Verify refiner.cpp compiles**

Run: `cmake --build build 2>&1 | grep -c "error:"`

(No commit yet.)

---

## Task 7: Update collection_node_test.cpp and fix remaining compilation

**Files:**
- Modify: `tests/analysis/collection_node_test.cpp:35-36`

**Step 1: Update the test assertions**

In `tests/analysis/collection_node_test.cpp`, replace lines 35-36:

```cpp
    EXPECT_EQ(node.objects()[0].field_values.at(intern.find("name")), "Alice");
    EXPECT_EQ(node.objects()[0].field_values.at(intern.find("age")), 30);
```

with:

```cpp
    {
        auto it = autoschema::ev_find(node.objects()[0].field_values, intern.find("name"));
        ASSERT_NE(it, node.objects()[0].field_values.end());
        ASSERT_TRUE(autoschema::ev_is_string(it->second));
        EXPECT_EQ(autoschema::ev_get_string(it->second), "Alice");
    }
    {
        auto it = autoschema::ev_find(node.objects()[0].field_values, intern.find("age"));
        ASSERT_NE(it, node.objects()[0].field_values.end());
        ASSERT_TRUE(autoschema::ev_is_number(it->second));
        EXPECT_DOUBLE_EQ(autoschema::ev_get_number(it->second), 30.0);
    }
```

Add `#include "analysis/extracted_value.h"` at the top of the test file.

**Step 2: Build everything and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests PASS (450+ tests including the 7 new ExtractedValue tests).

**Step 3: Commit the entire change**

```bash
git add -A
git commit -m "feat(PO-3): replace field_values map with sorted vector<pair<uint32_t, ExtractedValue>>

Replace std::unordered_map<uint32_t, nlohmann::json> field_values with
std::vector<std::pair<uint32_t, ExtractedValue>> sorted by field ID.

ExtractedValue is a variant of monostate|bool|double|string|ArrayInfo|ObjectTag.
Typed values are extracted during collection, eliminating JSON deep copies.
Lookup uses sorted-vector binary search via ev_find().

All 5 consumer sites updated: statistics.cpp, discriminator.cpp,
value_refinement.cpp, refiner.cpp, collection_node_test.cpp.
Array element type counting now uses pre-computed ArrayInfo.type_counts
instead of re-iterating array elements during statistics."
```

---

## Task 8: Remove unnecessary nlohmann/json includes

**Files:**
- Modify: `src/analysis/statistics.cpp` (remove `#include <nlohmann/json.hpp>` and `using json`)
- Modify: `src/analysis/discriminator.cpp` (check if json include is still needed)
- Modify: `src/analysis/value_refinement.cpp` (check if json include is still needed)
- Possibly modify: `src/analysis/collection_node.h` (nlohmann/json still needed for `observe_object` parameter type)
- Possibly modify: `tests/test_helpers.h` (nlohmann/json still needed for `make_obs` parameter type)

**Step 1: Audit each file**

For each file that was modified:
- Check if anything still references `nlohmann::json` or `json` types.
- `collection_node.h`: still needs `<nlohmann/json.hpp>` because `observe_object` takes `const nlohmann::json&`.
- `collection_node.cpp`: still needs json header for `obj.items()`, `val.is_string()`, etc. during extraction.
- `statistics.cpp`: no longer uses any json types — remove the include and the `using json` alias.
- `discriminator.cpp`: does not directly use json types anymore (uses ExtractedValue). But check: the header `discriminator.h` may pull it in. Remove the direct include if safe.
- `value_refinement.cpp`: same as discriminator.
- `refiner.cpp`: check if anything else uses json. The `refiner.h` may include it transitively.

**Step 2: Remove the includes, build, verify**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL PASS

**Step 3: Commit**

```bash
git add -A
git commit -m "refactor(PO-3): remove unnecessary nlohmann/json includes from consumer files"
```

---

## Task 9: Verify E2E output is byte-for-byte identical

**Step 1: Run all E2E tests**

Run: `ctest --test-dir build -R "E2E" --output-on-failure`
Expected: All 20 E2E tests PASS (including 12 golden-file byte-for-byte comparisons).

**Step 2: Run benchmark**

Run: `cmake -B build_release -DCMAKE_BUILD_TYPE=Release && cmake --build build_release && taskset -c 5,11 ./build_release/autoschema ~/providers.json --timing 2>&1 >/dev/null`

Record timing. Expect collect phase to decrease significantly (fewer allocations, no JSON deep copies). Total should be noticeably faster than PO-2 baseline (~6.4s).

**Step 3: Commit (if not already committed)**

No new code changes in this task — this is verification only. If all passes, move to status update.

---

## Task 10: Update status.md

**Step 1: Update Phase to REVIEW**

In `docs/status.md`:
- Set Phase to `REVIEW`
- Under Progress, write a summary: "All tasks complete. ExtractedValue type added, field_values replaced, all 5 consumers updated, E2E output identical, benchmark results: [recorded times]."

**Step 2: Commit**

```bash
git add docs/status.md
git commit -m "docs: complete PO-3 implementation, advance to REVIEW phase"
```

---

## Completion Checklist

- [ ] `ExtractedValue` type defined in `src/analysis/extracted_value.h` with null, bool, double, string, ArrayInfo, ObjectTag variants
- [ ] `ev_is_*()` and `ev_get_*()` helper functions provided
- [ ] `ev_find()` sorted-vector lookup helper provided
- [ ] `ObjectObservation.field_values` changed from `unordered_map<uint32_t, json>` to `vector<pair<uint32_t, ExtractedValue>>`
- [ ] `observe_object` extracts typed values during collection
- [ ] `test_helpers.h::make_obs` updated to match
- [ ] `statistics.cpp` inner loop updated to use `ev_*` functions; array stats use `ArrayInfo.type_counts` directly
- [ ] `discriminator.cpp` both functions updated to use `ev_find` + `ev_is_string` + `ev_get_string`
- [ ] `value_refinement.cpp` both loops updated
- [ ] `refiner.cpp::split_by_context` both checks updated
- [ ] `collection_node_test.cpp` assertions updated
- [ ] 7 new `ExtractedValueTest` tests passing
- [ ] All 450+ existing tests passing
- [ ] All 20 E2E tests passing (12 golden-file byte-for-byte identical)
- [ ] Unnecessary `nlohmann/json` includes removed from consumer files
- [ ] Benchmark run on Release build with CPU isolation
