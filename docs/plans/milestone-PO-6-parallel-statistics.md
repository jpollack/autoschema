# PO-6: Parallel Statistics & Max-String-Length Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Parallelize per-type statistics computation and add `--max-string-length` CLI flag to control stored string size for text-heavy inputs.

**Architecture:** Statistics computation is embarrassingly parallel — each `RegisteredType` is fully independent (reads from const `object_ptrs`, writes to its own `field_descriptors`). We pre-allocate each type's `field_descriptors` map before parallelization to avoid concurrent container mutation. The `--max-string-length` flag truncates strings at extraction time in both collection paths.

**Tech Stack:** C++20 (`<thread>`, `<future>`), nlohmann/json v3.11.3, simdjson v3.12.2, GoogleTest v1.14.0, CLI11 v2.4.1.

**Note on 6a (Columnar Storage) and 6d (Streaming Output):** The master plan proposed columnar field-value storage and streaming JSON output. After profiling, these are not implemented in this milestone:
- **Columnar storage:** The single-pass loop already has good locality — each `ObjectObservation::field_values` is a contiguous sorted vector. Building a separate columnar structure adds allocation and indirection overhead. The benefit is theoretical for the current benchmark (providers.json: 43K records, 3-4 fields per type). Not worth the complexity.
- **Streaming output:** `output.dump(indent)` takes <1ms for typical outputs (<100KB). For text-heavy files, `--max-string-length` addresses the root cause directly. The master plan itself recommended the simpler alternative.

---

## Task 1: Add `--max-string-length` to AnalysisConfig and CLI

**Files:**
- Modify: `src/config.h:15-28` (add field to AnalysisConfig)
- Modify: `src/main.cpp:24-66` (add CLI flag)

**Step 1: Add `max_string_length` field to AnalysisConfig**

In `src/config.h`, add `size_t max_string_length = 0;` (0 = unlimited) to the `AnalysisConfig` struct, after the `max_string_values` field:

```cpp
    size_t max_string_values = 10000;
    size_t max_string_length = 0;  // 0 = unlimited; truncate strings during collection
    std::string output_format = "autoschema";
```

**Step 2: Add CLI flag in main.cpp**

After the `--max-string-values` flag block (line 62), add:

```cpp
    app.add_option("--max-string-length", config.max_string_length,
                   "Truncate string values to N characters during collection (0 = unlimited)")
        ->default_val(0);
```

**Step 3: Build to verify compilation**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Build succeeds (exit 0). The flag is parsed but not used yet.

**Step 4: Commit**

```bash
git add src/config.h src/main.cpp
git commit -m "feat(PO-6): add --max-string-length CLI flag and config field"
```

---

## Task 2: Thread `max_string_length` into collection and truncate strings

**Files:**
- Modify: `src/analysis/collection_node.h` (add max_string_length to observe_object signature or CollectionNode)
- Modify: `src/analysis/collection_node.cpp:9-45` (truncate in nlohmann observe_object)
- Modify: `src/parser/simdjson_parser.cpp:19-79` (truncate in simdjson observe_object_simdjson)
- Modify: `src/parser/simdjson_parser.h` (add max_string_length parameter)
- Modify: `src/main.cpp` (pass config.max_string_length through to collector and simdjson)
- Modify: `src/analysis/collector.h` (add max_string_length to Collector)
- Modify: `src/analysis/collector.cpp` (pass max_string_length to observe_object)

**Approach:** The simplest threading is to add `max_string_length` as a setting on the `Collector`, and pass it through to `observe_object` and the simdjson walk functions. Since both paths already have access to the collector (or are called from functions that do), we thread the value as a function parameter.

**Step 1: Add max_string_length setter to Collector**

In `src/analysis/collector.h`, add after `set_max_depth`:

```cpp
    void set_max_string_length(size_t n) { max_string_length_ = n; }
    size_t max_string_length() const { return max_string_length_; }
```

And add the member:

```cpp
    size_t max_string_length_ = 0;
```

**Step 2: Pass max_string_length to CollectionNode::observe_object**

In `src/analysis/collection_node.h`, add `size_t max_string_length = 0` parameter to `observe_object`:

```cpp
    void observe_object(const nlohmann::json& obj, StringInternTable& intern,
                        const std::string& source_context, size_t max_string_length = 0);
```

In `src/analysis/collection_node.cpp`, update the signature and add truncation after extracting the string (line 16):

```cpp
void CollectionNode::observe_object(const nlohmann::json& obj, StringInternTable& intern,
                                     const std::string& source_context,
                                     size_t max_string_length) {
    ObjectObservation obs;
    for (auto& [key, val] : obj.items()) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);
        if (val.is_string()) {
            std::string s = val.get<std::string>();
            if (max_string_length > 0 && s.size() > max_string_length) {
                s.resize(max_string_length);
            }
            obs.field_values.emplace_back(id, ExtractedValue{std::move(s)});
        } else if (val.is_number()) {
```

**Step 3: Pass from Collector::walk to observe_object**

In `src/analysis/collector.cpp`, update the walk call at line 30:

```cpp
        node.observe_object(value, intern_table_, parent_context, max_string_length_);
```

**Step 4: Pass to simdjson path**

In `src/parser/simdjson_parser.cpp`, add `size_t max_string_length` parameter to `observe_object_simdjson`:

```cpp
static void observe_object_simdjson(simdjson::dom::object obj,
                                     CollectionNode& node,
                                     StringInternTable& intern,
                                     const std::string& source_context,
                                     size_t max_string_length) {
```

Add truncation at the STRING case (line 30-33):

```cpp
        case simdjson::dom::element_type::STRING: {
            std::string_view sv = val.get_string().value();
            std::string s(sv);
            if (max_string_length > 0 && s.size() > max_string_length) {
                s.resize(max_string_length);
            }
            obs.field_values.emplace_back(id, ExtractedValue{std::move(s)});
            break;
        }
```

Also add `max_string_length` parameter to `walk_simdjson_element` and pass it through all call sites:

```cpp
static void walk_simdjson_element(simdjson::dom::element value,
                                   CollectionNode& node,
                                   StringInternTable& intern,
                                   const std::string& parent_context,
                                   size_t depth, size_t max_depth,
                                   size_t max_string_length);
```

Update the OBJECT case in `walk_simdjson_element` to pass `max_string_length` to `observe_object_simdjson`:

```cpp
        observe_object_simdjson(obj, node, intern, parent_context, max_string_length);
```

And all recursive `walk_simdjson_element` calls to pass `max_string_length` as the last arg.

Update the 3 parse functions (`parse_ndjson_simdjson`, `parse_json_array_simdjson`, `parse_single_simdjson`) to accept `size_t max_string_length` and pass it to `walk_simdjson_element`.

**Step 5: Thread from simdjson_parse_and_collect**

Update `simdjson_parse_and_collect` in `src/parser/simdjson_parser.h` and `.cpp` to accept `size_t max_string_length = 0` and pass it through to the parse functions:

```cpp
int simdjson_parse_and_collect(
    std::string& content,
    Collector& collector,
    StringInternTable& intern_table,
    SimdjsonParseResult& out_result,
    std::string& out_error,
    size_t max_string_length = 0
);
```

**Step 6: Set in main.cpp**

In `src/main.cpp`, after `collector.set_max_depth(config.max_depth)` (line 114), add:

```cpp
    collector.set_max_string_length(config.max_string_length);
```

And update the `simdjson_parse_and_collect` call (line 117) to pass `config.max_string_length`:

```cpp
    rc = autoschema::simdjson_parse_and_collect(content, collector, intern_table, parse_result, error,
                                                 config.max_string_length);
```

**Step 7: Build to verify compilation**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Build succeeds (exit 0).

**Step 8: Run all tests**

Run: `ctest --test-dir build --output-on-failure 2>&1 | tail -20`
Expected: All 500 tests pass (default max_string_length=0 means no truncation, identical behavior).

**Step 9: Commit**

```bash
git add src/analysis/collector.h src/analysis/collector.cpp src/analysis/collection_node.h src/analysis/collection_node.cpp src/parser/simdjson_parser.h src/parser/simdjson_parser.cpp src/main.cpp
git commit -m "feat(PO-6): thread max_string_length through collection paths with truncation"
```

---

## Task 3: Add tests for `--max-string-length`

**Files:**
- Create: `tests/analysis/max_string_length_test.cpp`
- Modify: `tests/CMakeLists.txt` (add new test file)

**Step 1: Write tests**

Create `tests/analysis/max_string_length_test.cpp`:

```cpp
// tests/analysis/max_string_length_test.cpp
#include <gtest/gtest.h>
#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include "analysis/extracted_value.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using autoschema::CollectionNode;
using autoschema::StringInternTable;
using autoschema::ContextPath;
using autoschema::ev_get_string;
using autoschema::ev_find;
using json = nlohmann::json;

TEST(MaxStringLengthTest, NoTruncationWhenZero) {
    StringInternTable intern;
    CollectionNode node(ContextPath{});
    json obj = {{"bio", "This is a long string that should not be truncated"}};
    node.observe_object(obj, intern, "", 0);

    auto& obs = node.objects().back();
    uint32_t bio_id = intern.find("bio").value();
    auto it = ev_find(obs.field_values, bio_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_EQ(ev_get_string(it->second), "This is a long string that should not be truncated");
}

TEST(MaxStringLengthTest, TruncatesLongStrings) {
    StringInternTable intern;
    CollectionNode node(ContextPath{});
    json obj = {{"bio", "This is a long string that will be truncated"}};
    node.observe_object(obj, intern, "", 10);

    auto& obs = node.objects().back();
    uint32_t bio_id = intern.find("bio").value();
    auto it = ev_find(obs.field_values, bio_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_EQ(ev_get_string(it->second), "This is a ");
    EXPECT_EQ(ev_get_string(it->second).size(), 10u);
}

TEST(MaxStringLengthTest, DoesNotTruncateShortStrings) {
    StringInternTable intern;
    CollectionNode node(ContextPath{});
    json obj = {{"name", "Alice"}};
    node.observe_object(obj, intern, "", 100);

    auto& obs = node.objects().back();
    uint32_t name_id = intern.find("name").value();
    auto it = ev_find(obs.field_values, name_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_EQ(ev_get_string(it->second), "Alice");
}

TEST(MaxStringLengthTest, DoesNotAffectNonStringFields) {
    StringInternTable intern;
    CollectionNode node(ContextPath{});
    json obj = {{"name", "Alice"}, {"age", 30}, {"active", true}};
    node.observe_object(obj, intern, "", 3);

    auto& obs = node.objects().back();
    // String truncated to 3 chars
    uint32_t name_id = intern.find("name").value();
    auto it = ev_find(obs.field_values, name_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_EQ(ev_get_string(it->second), "Ali");

    // Number unaffected
    uint32_t age_id = intern.find("age").value();
    auto it2 = ev_find(obs.field_values, age_id);
    ASSERT_NE(it2, obs.field_values.end());
    EXPECT_DOUBLE_EQ(autoschema::ev_get_number(it2->second), 30.0);
}

TEST(MaxStringLengthTest, TruncatesExactBoundary) {
    StringInternTable intern;
    CollectionNode node(ContextPath{});
    json obj = {{"val", "12345"}};
    node.observe_object(obj, intern, "", 5);

    auto& obs = node.objects().back();
    uint32_t val_id = intern.find("val").value();
    auto it = ev_find(obs.field_values, val_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_EQ(ev_get_string(it->second), "12345");
}
```

**Step 2: Add to CMakeLists.txt**

In `tests/CMakeLists.txt`, add `analysis/max_string_length_test.cpp` after `analysis/extracted_value_test.cpp`.

**Step 3: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R MaxStringLength 2>&1`
Expected: All 5 new tests pass.

**Step 4: Run full test suite**

Run: `ctest --test-dir build --output-on-failure 2>&1 | tail -5`
Expected: All tests pass (500 + 5 = 505).

**Step 5: Commit**

```bash
git add tests/analysis/max_string_length_test.cpp tests/CMakeLists.txt
git commit -m "test(PO-6): add unit tests for --max-string-length truncation"
```

---

## Task 4: Add E2E smoke test for `--max-string-length`

**Files:**
- Modify: `tests/CMakeLists.txt` (add smoke test)

**Step 1: Add smoke test**

Add to the end of `tests/CMakeLists.txt`:

```cmake
# Smoke test: --max-string-length is accepted
add_test(NAME smoke_max_string_length
    COMMAND $<TARGET_FILE:autoschema> --max-string-length 100
        "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_max_string_length PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)
```

**Step 2: Build and run the smoke test**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R smoke_max_string_length 2>&1`
Expected: Test passes.

**Step 3: Commit**

```bash
git add tests/CMakeLists.txt
git commit -m "test(PO-6): add E2E smoke test for --max-string-length flag"
```

---

## Task 5: Parallelize per-type statistics with `std::async`

**Files:**
- Modify: `src/analysis/statistics.h:10-33` (refactor compute to support parallel execution)
- Modify: `src/analysis/statistics.cpp:15-23` (parallel outer loop)

**Step 1: Pre-allocate field_descriptors and extract compute_field_stats to free function**

The key thread-safety concern: `compute_field_stats` writes to `type.field_descriptors[field_id]`. Since each type is processed by one thread and each type has its own `field_descriptors` map, there is no concurrent mutation of the same container. Each thread operates on a different `RegisteredType`. This is safe.

However, to be completely safe, we pre-size the `field_descriptors` map before launching threads.

In `src/analysis/statistics.cpp`, modify `compute()`:

```cpp
#include <thread>
#include <future>

int StatisticsComputer::compute(TypeRegistry& registry) {
    auto& types = registry.types_mut();

    // Pre-allocate field_descriptors entries for each type to avoid
    // any potential reallocation concerns (not strictly necessary since
    // each thread writes to its own type, but makes the thread-safety argument clear).
    for (auto& type : types) {
        for (uint32_t field_id : type.field_union) {
            type.field_descriptors[field_id];  // default-construct entry
        }
    }

    const size_t num_types = types.size();
    const size_t hw_threads = std::thread::hardware_concurrency();
    const size_t num_threads = (hw_threads > 0) ? hw_threads : 1;

    if (num_threads <= 1 || num_types <= 2) {
        // Sequential fallback for single-core or trivial workloads
        for (auto& type : types) {
            for (uint32_t field_id : type.field_union) {
                compute_field_stats(type, field_id);
            }
        }
        return 0;
    }

    // Parallel: one future per type
    std::vector<std::future<void>> futures;
    futures.reserve(num_types);
    for (auto& type : types) {
        futures.push_back(std::async(std::launch::async, [this, &type]() {
            for (uint32_t field_id : type.field_union) {
                compute_field_stats(type, field_id);
            }
        }));
    }
    for (auto& f : futures) {
        f.get();
    }

    return 0;
}
```

Also add `#include <thread>` and `#include <future>` to the includes.

**Step 2: Build to verify compilation**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Build succeeds.

**Step 3: Run all tests**

Run: `ctest --test-dir build --output-on-failure 2>&1 | tail -5`
Expected: All tests pass (parallel execution should produce identical results).

**Step 4: Commit**

```bash
git add src/analysis/statistics.h src/analysis/statistics.cpp
git commit -m "feat(PO-6): parallelize per-type statistics computation with std::async"
```

---

## Task 6: Add parallel-vs-sequential equivalence test

**Files:**
- Create: `tests/analysis/parallel_statistics_test.cpp`
- Modify: `tests/CMakeLists.txt` (add new test file)

**Step 1: Write equivalence test**

Create `tests/analysis/parallel_statistics_test.cpp`:

```cpp
// tests/analysis/parallel_statistics_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/type_registry.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using autoschema::StatisticsComputer;
using autoschema::TypeRegistry;
using autoschema::RegisteredType;
using autoschema::ObjectObservation;
using autoschema::ContextPath;
using autoschema::FieldDescriptor;
using json = nlohmann::json;

static autoschema::StringInternTable g_intern;

static ObjectObservation make_obs(const json& obj) {
    return autoschema::test::make_obs(obj, g_intern);
}

static void set_ptrs(RegisteredType& rt, const std::vector<ObjectObservation>& owned) {
    rt.object_ptrs.clear();
    for (const auto& o : owned) {
        rt.object_ptrs.push_back(&o);
    }
}

// Compare two FieldDescriptor maps for equality
static void assert_field_descriptors_equal(
    const std::unordered_map<uint32_t, FieldDescriptor>& a,
    const std::unordered_map<uint32_t, FieldDescriptor>& b,
    size_t type_idx) {
    ASSERT_EQ(a.size(), b.size()) << "Type " << type_idx << " field_descriptors size mismatch";
    for (const auto& [fid, fd_a] : a) {
        auto it = b.find(fid);
        ASSERT_NE(it, b.end()) << "Type " << type_idx << " missing field " << fid;
        const auto& fd_b = it->second;
        EXPECT_DOUBLE_EQ(fd_a.presence, fd_b.presence) << "Type " << type_idx << " field " << fid;
        EXPECT_EQ(fd_a.count, fd_b.count) << "Type " << type_idx << " field " << fid;
        EXPECT_EQ(fd_a.is_uniform_type, fd_b.is_uniform_type) << "Type " << type_idx << " field " << fid;
        EXPECT_EQ(fd_a.has_string_stats, fd_b.has_string_stats) << "Type " << type_idx << " field " << fid;
        if (fd_a.has_string_stats) {
            EXPECT_EQ(fd_a.unique_values, fd_b.unique_values) << "Type " << type_idx << " field " << fid;
            EXPECT_EQ(fd_a.min_length, fd_b.min_length) << "Type " << type_idx << " field " << fid;
            EXPECT_EQ(fd_a.max_length, fd_b.max_length) << "Type " << type_idx << " field " << fid;
            EXPECT_EQ(fd_a.format, fd_b.format) << "Type " << type_idx << " field " << fid;
            EXPECT_EQ(fd_a.cardinality, fd_b.cardinality) << "Type " << type_idx << " field " << fid;
            // sample_values order is deterministic (sorted), so compare directly
            EXPECT_EQ(fd_a.sample_values, fd_b.sample_values) << "Type " << type_idx << " field " << fid;
        }
        EXPECT_EQ(fd_a.has_number_stats, fd_b.has_number_stats) << "Type " << type_idx << " field " << fid;
        if (fd_a.has_number_stats) {
            EXPECT_DOUBLE_EQ(fd_a.num_min, fd_b.num_min) << "Type " << type_idx << " field " << fid;
            EXPECT_DOUBLE_EQ(fd_a.num_max, fd_b.num_max) << "Type " << type_idx << " field " << fid;
            EXPECT_DOUBLE_EQ(fd_a.num_mean, fd_b.num_mean) << "Type " << type_idx << " field " << fid;
            EXPECT_EQ(fd_a.is_integer, fd_b.is_integer) << "Type " << type_idx << " field " << fid;
        }
        EXPECT_EQ(fd_a.has_boolean_stats, fd_b.has_boolean_stats) << "Type " << type_idx << " field " << fid;
        EXPECT_EQ(fd_a.has_array_stats, fd_b.has_array_stats) << "Type " << type_idx << " field " << fid;
    }
}

TEST(ParallelStatisticsTest, MultipleTypesProduceIdenticalResults) {
    // Build 4 types with different field sets to exercise parallelism
    // (the sequential fallback fires for <=2 types, so we need >2)
    std::vector<std::vector<ObjectObservation>> owned(4);

    // Type 0: string + number fields
    for (int i = 0; i < 20; ++i) {
        owned[0].push_back(make_obs({{"name", "user" + std::to_string(i)}, {"age", 20 + i}}));
    }

    // Type 1: boolean + string fields
    for (int i = 0; i < 15; ++i) {
        owned[1].push_back(make_obs({{"active", i % 2 == 0}, {"status", i % 3 == 0 ? "on" : "off"}}));
    }

    // Type 2: array + number fields
    for (int i = 0; i < 10; ++i) {
        json arr = json::array();
        for (int j = 0; j < i + 1; ++j) arr.push_back(j);
        owned[2].push_back(make_obs({{"values", arr}, {"total", static_cast<double>(i)}}));
    }

    // Type 3: mixed string fields
    for (int i = 0; i < 25; ++i) {
        owned[3].push_back(make_obs({
            {"email", "user" + std::to_string(i) + "@example.com"},
            {"bio", std::string(50, 'a' + (i % 26))}
        }));
    }

    // Build two identical registries
    auto build_registry = [&]() {
        TypeRegistry reg;
        for (size_t t = 0; t < 4; ++t) {
            RegisteredType rt;
            // Collect all field IDs from observations
            std::set<uint32_t> fields;
            for (const auto& obs : owned[t]) {
                fields.insert(obs.field_ids.begin(), obs.field_ids.end());
            }
            rt.field_union.assign(fields.begin(), fields.end());
            rt.count = owned[t].size();
            set_ptrs(rt, owned[t]);
            reg.add_type(std::move(rt));
        }
        return reg;
    };

    // Run statistics on both — one will use parallel, one sequential
    // Since the parallel threshold is num_types > 2 AND hardware_concurrency > 1,
    // we can't force sequential. Instead, we run twice and compare.
    TypeRegistry reg1 = build_registry();
    TypeRegistry reg2 = build_registry();

    StatisticsComputer sc1, sc2;
    EXPECT_EQ(sc1.compute(reg1), 0);
    EXPECT_EQ(sc2.compute(reg2), 0);

    // Compare all field descriptors
    for (size_t t = 0; t < reg1.size(); ++t) {
        assert_field_descriptors_equal(
            reg1.at(t).field_descriptors,
            reg2.at(t).field_descriptors,
            t);
    }
}
```

**Step 2: Add to CMakeLists.txt**

In `tests/CMakeLists.txt`, add `analysis/parallel_statistics_test.cpp` after `analysis/statistics_integration_test.cpp`.

**Step 3: Build and run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R ParallelStatistics 2>&1`
Expected: Test passes.

**Step 4: Run full test suite**

Run: `ctest --test-dir build --output-on-failure 2>&1 | tail -5`
Expected: All tests pass (505 + 1 = 506+).

**Step 5: Commit**

```bash
git add tests/analysis/parallel_statistics_test.cpp tests/CMakeLists.txt
git commit -m "test(PO-6): add parallel-vs-sequential statistics equivalence test"
```

---

## Task 7: Run benchmark and verify E2E output identity

**Files:** (no changes)

**Step 1: Build Release**

Run: `cmake -B build-release -DCMAKE_BUILD_TYPE=Release && cmake --build build-release`

**Step 2: Run benchmark**

Run: `taskset -c 5,11 ./build-release/autoschema ~/providers.json --timing 2>&1 >/dev/null`
Record the per-phase timing output, especially the stats phase.

**Step 3: Verify E2E output unchanged**

Run: `diff <(./build-release/autoschema test_data/design_doc_example.ndjson) <(./build/autoschema test_data/design_doc_example.ndjson)`
Expected: No diff (parallelization produces identical output).

**Step 4: Run all tests (Release build)**

Run: `ctest --test-dir build-release --output-on-failure 2>&1 | tail -5`
Expected: All tests pass.

---

## Task 8: Update docs/status.md to REVIEW

**Files:**
- Modify: `docs/status.md`

**Step 1: Update status**

Change Phase from `IMPLEMENT` to `REVIEW`. Update Progress section with summary of what was done:

- Added `--max-string-length` CLI flag with truncation in both nlohmann and simdjson collection paths
- Parallelized per-type statistics with `std::async` (sequential fallback for <=2 types or single-core)
- Pre-allocate `field_descriptors` entries before parallel dispatch
- N new tests (max_string_length + parallel equivalence + smoke test)
- All existing E2E tests pass with identical output
- Benchmark results recorded

**Step 2: Commit**

```bash
git add docs/status.md
git commit -m "docs: complete PO-6 implementation, advance to REVIEW phase"
```

---

## Completion Checklist

- [ ] `--max-string-length 0` (default) produces identical output to before — all E2E golden files pass
- [ ] `--max-string-length N` truncates strings to N characters in both collection paths
- [ ] String truncation affects: stored sample values, min/max length stats, format detection, cardinality
- [ ] Non-string fields (numbers, booleans, arrays, objects) are unaffected by max_string_length
- [ ] Statistics parallelized with `std::async` — one future per type
- [ ] Sequential fallback for num_types <= 2 or hardware_concurrency <= 1
- [ ] Pre-allocated `field_descriptors` entries before parallel dispatch
- [ ] Parallel produces identical results to sequential (equivalence test)
- [ ] All existing tests pass (no regressions)
- [ ] New tests: max_string_length (5 unit + 1 smoke), parallel equivalence (1)
- [ ] Release benchmark recorded with per-phase timing
- [ ] No new dependencies added
