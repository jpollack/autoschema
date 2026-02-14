# PO-6: Parallel Statistics & Output Optimization — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Parallelize the statistics computation across types using `std::async` and add a `--max-string-length` CLI flag to cap stored string values, reducing memory and serialization costs for text-heavy files.

**Architecture:** Two independent changes to the existing 4-pass pipeline. (1) `StatisticsComputer::compute` dispatches per-type work via `std::async` when there are enough types. Each type's statistics are fully independent (read-only access to object_ptrs and const StringInternTable; writes only to that type's own field_descriptors). (2) `--max-string-length N` truncates string ExtractedValues during collection — both in the simdjson walk path and the nlohmann fallback path.

**Tech Stack:** C++20, `<future>` / `<thread>` for parallelism. No new dependencies.

**Deferred from master plan:** Columnar field-value storage (6a) and streaming output (6d) — profiling shows they are not cost-effective for the current performance profile.

---

## Task 1: Add `--max-string-length` to AnalysisConfig and CLI

**Files:**
- Modify: `src/config.h`
- Modify: `src/main.cpp`

**Step 1: Write the failing test**

No unit test for config struct changes — the smoke test in Task 2 validates the flag is accepted.

**Step 2: Add `max_string_length` field to AnalysisConfig**

In `src/config.h`, add to the `AnalysisConfig` struct after `max_string_values`:

```cpp
size_t max_string_length = 0;  // 0 = unlimited
```

**Step 3: Add CLI option in main.cpp**

In `src/main.cpp`, add after the `--max-string-values` option (around line 62):

```cpp
app.add_option("--max-string-length", config.max_string_length,
               "Max string value length to store (0 = unlimited, truncates longer strings)")
    ->default_val(0);
```

**Step 4: Build to verify compilation**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Build succeeds.

**Step 5: Commit**

```bash
git add src/config.h src/main.cpp
git commit -m "feat(PO-6): add --max-string-length CLI flag and config field"
```

---

## Task 2: Smoke test for `--max-string-length` flag

**Files:**
- Modify: `tests/CMakeLists.txt`

**Step 1: Add smoke test**

In `tests/CMakeLists.txt`, add after the `smoke_max_string_values` block (after line 186):

```cmake
# Smoke test: --max-string-length is accepted
add_test(NAME smoke_max_string_length
    COMMAND $<TARGET_FILE:autoschema> --max-string-length 100
        "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_max_string_length PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)
```

**Step 2: Build and verify test is discovered**

Run: `cmake --build build && ctest --test-dir build -R smoke_max_string_length --output-on-failure`
Expected: 1 test passes.

**Step 3: Commit**

```bash
git add tests/CMakeLists.txt
git commit -m "test(PO-6): add smoke test for --max-string-length flag"
```

---

## Task 3: Implement string truncation in simdjson path

**Files:**
- Modify: `src/parser/simdjson_parser.cpp`
- Modify: `src/parser/simdjson_parser.h`

**Step 1: Write the failing test**

Create `tests/parser/max_string_length_test.cpp`:

```cpp
// tests/parser/max_string_length_test.cpp
#include <gtest/gtest.h>
#include "parser/simdjson_parser.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"
#include "analysis/extracted_value.h"
#include "analysis/collection_node.h"

using namespace autoschema;

TEST(MaxStringLengthTest, SimdjsonTruncatesLongStrings) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);

    std::string content = R"({"name": "abcdefghijklmnopqrstuvwxyz"})";
    SimdjsonParseResult result;
    std::string error;

    int rc = simdjson_parse_and_collect(content, collector, intern, result, error, 10);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(result.record_count, 1u);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    ASSERT_NE(name_id, UINT32_MAX);

    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_NE(vit, obs.field_values.end());
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abcdefghij");
    EXPECT_EQ(ev_get_string(vit->second).size(), 10u);
}

TEST(MaxStringLengthTest, SimdjsonNoTruncationWhenZero) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);

    std::string content = R"({"name": "abcdefghijklmnopqrstuvwxyz"})";
    SimdjsonParseResult result;
    std::string error;

    int rc = simdjson_parse_and_collect(content, collector, intern, result, error, 0);
    EXPECT_EQ(rc, 0);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abcdefghijklmnopqrstuvwxyz");
}

TEST(MaxStringLengthTest, SimdjsonShortStringsUnchanged) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);

    std::string content = R"({"name": "abc"})";
    SimdjsonParseResult result;
    std::string error;

    int rc = simdjson_parse_and_collect(content, collector, intern, result, error, 10);
    EXPECT_EQ(rc, 0);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abc");
}
```

**Step 2: Add test file to CMakeLists.txt**

In `tests/CMakeLists.txt`, add after `parser/simdjson_equivalence_test.cpp`:

```
parser/max_string_length_test.cpp
```

**Step 3: Update simdjson_parse_and_collect signature**

In `src/parser/simdjson_parser.h`, add `max_string_length` parameter with default 0:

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

**Step 4: Thread max_string_length through the simdjson walk**

In `src/parser/simdjson_parser.cpp`:

1. Add `max_string_length` parameter to `observe_object_simdjson`, `walk_simdjson_element`, and all three parse functions (`parse_ndjson_simdjson`, `parse_json_array_simdjson`, `parse_single_simdjson`).

2. In `observe_object_simdjson`, for the STRING case, apply truncation:

```cpp
case simdjson::dom::element_type::STRING: {
    std::string_view sv = val.get_string().value();
    if (max_string_length > 0 && sv.size() > max_string_length) {
        obs.field_values.emplace_back(id, ExtractedValue{std::string(sv.substr(0, max_string_length))});
    } else {
        obs.field_values.emplace_back(id, ExtractedValue{std::string(sv)});
    }
    break;
}
```

3. In `simdjson_parse_and_collect`, pass `max_string_length` through to each parse function.

4. In `nlohmann_fallback_parse_and_collect`, pass `max_string_length` through. This requires updating the nlohmann fallback path as well — see Task 4.

**Step 5: Build and run tests**

Run: `cmake --build build && ctest --test-dir build -R MaxStringLength --output-on-failure`
Expected: 3 tests pass.

**Step 6: Commit**

```bash
git add src/parser/simdjson_parser.h src/parser/simdjson_parser.cpp tests/parser/max_string_length_test.cpp tests/CMakeLists.txt
git commit -m "feat(PO-6): implement --max-string-length truncation in simdjson path"
```

---

## Task 4: Implement string truncation in nlohmann fallback path

**Files:**
- Modify: `src/analysis/collection_node.h`
- Modify: `src/analysis/collection_node.cpp`
- Modify: `src/parser/simdjson_parser.cpp` (nlohmann_fallback_parse_and_collect)
- Modify: `src/analysis/collector.h`
- Modify: `src/analysis/collector.cpp`

**Step 1: Write the failing test**

Add to `tests/parser/max_string_length_test.cpp`:

```cpp
TEST(MaxStringLengthTest, NlohmannFallbackTruncatesLongStrings) {
    StringInternTable intern;
    Collector collector(intern);
    collector.set_max_depth(64);
    collector.set_max_string_length(10);

    // JSONC triggers nlohmann fallback
    std::string content = "// comment\n{\"name\": \"abcdefghijklmnopqrstuvwxyz\"}";
    SimdjsonParseResult result;
    std::string error;

    int rc = simdjson_parse_and_collect(content, collector, intern, result, error, 10);
    EXPECT_EQ(rc, 0);
    EXPECT_EQ(result.record_count, 1u);

    const auto& obs = collector.root().objects()[0];
    uint32_t name_id = intern.find("name");
    auto vit = ev_find(obs.field_values, name_id);
    ASSERT_TRUE(ev_is_string(vit->second));
    EXPECT_EQ(ev_get_string(vit->second), "abcdefghij");
}
```

**Step 2: Add max_string_length to Collector**

In `src/analysis/collector.h`, add:

```cpp
void set_max_string_length(size_t n) { max_string_length_ = n; }
size_t max_string_length() const { return max_string_length_; }
```

And add to private section:

```cpp
size_t max_string_length_ = 0;
```

**Step 3: Thread max_string_length into CollectionNode::observe_object**

In `src/analysis/collection_node.h`, update `observe_object` signature:

```cpp
void observe_object(const nlohmann::json& obj, StringInternTable& intern,
                    const std::string& source_context = "",
                    size_t max_string_length = 0);
```

In `src/analysis/collection_node.cpp`, update `observe_object` to truncate strings:

```cpp
if (val.is_string()) {
    std::string s = val.get<std::string>();
    if (max_string_length > 0 && s.size() > max_string_length) {
        s.resize(max_string_length);
    }
    obs.field_values.emplace_back(id, ExtractedValue{std::move(s)});
}
```

**Step 4: Pass max_string_length from Collector::walk to observe_object**

In `src/analysis/collector.cpp`, update the `walk` method's object branch:

```cpp
node.observe_object(value, intern_table_, parent_context, max_string_length_);
```

**Step 5: Set max_string_length on collector from nlohmann fallback**

In `src/parser/simdjson_parser.cpp`, update `nlohmann_fallback_parse_and_collect` signature to accept `max_string_length` and set it on the collector:

```cpp
static int nlohmann_fallback_parse_and_collect(std::string& content,
                                                Collector& collector,
                                                StringInternTable& /*intern*/,
                                                SimdjsonParseResult& out_result,
                                                std::string& out_error,
                                                size_t max_string_length) {
    collector.set_max_string_length(max_string_length);
    // ... rest unchanged
```

**Step 6: Pass max_string_length from main.cpp**

In `src/main.cpp`, update the `simdjson_parse_and_collect` call:

```cpp
rc = autoschema::simdjson_parse_and_collect(content, collector, intern_table, parse_result, error,
                                             config.max_string_length);
```

**Step 7: Build and run tests**

Run: `cmake --build build && ctest --test-dir build -R MaxStringLength --output-on-failure`
Expected: 4 tests pass.

**Step 8: Run full test suite**

Run: `ctest --test-dir build --output-on-failure`
Expected: All tests pass (existing tests use default max_string_length=0, so behavior unchanged).

**Step 9: Commit**

```bash
git add src/analysis/collector.h src/analysis/collector.cpp src/analysis/collection_node.h src/analysis/collection_node.cpp src/parser/simdjson_parser.h src/parser/simdjson_parser.cpp src/main.cpp tests/parser/max_string_length_test.cpp
git commit -m "feat(PO-6): implement --max-string-length in nlohmann fallback path"
```

---

## Task 5: Parallel per-type statistics — failing test

**Files:**
- Create: `tests/analysis/parallel_statistics_test.cpp`
- Modify: `tests/CMakeLists.txt`

**Step 1: Write the failing test**

Create `tests/analysis/parallel_statistics_test.cpp`:

```cpp
// tests/analysis/parallel_statistics_test.cpp
#include <gtest/gtest.h>
#include "analysis/statistics.h"
#include "analysis/type_registry.h"
#include "analysis/collection_node.h"
#include "analysis/string_intern.h"
#include "test_helpers.h"
#include <nlohmann/json.hpp>

using namespace autoschema;
using json = nlohmann::json;

static StringInternTable g_intern;

static ObjectObservation make_obs_local(const json& obj) {
    return test::make_obs(obj, g_intern);
}

static void set_ptrs(RegisteredType& rt, const std::vector<ObjectObservation>& owned) {
    rt.object_ptrs.clear();
    for (const auto& o : owned) {
        rt.object_ptrs.push_back(&o);
    }
}

// Build a registry with multiple types, compute stats in parallel,
// then verify results match sequential computation.
TEST(ParallelStatisticsTest, ParallelMatchesSequential) {
    // Build 4 types with different field shapes
    std::vector<std::vector<ObjectObservation>> all_owned(4);

    // Type 0: users with name, age
    for (int i = 0; i < 20; ++i) {
        all_owned[0].push_back(make_obs_local({{"name", "user" + std::to_string(i)}, {"age", 20 + i}}));
    }
    // Type 1: products with title, price
    for (int i = 0; i < 15; ++i) {
        all_owned[1].push_back(make_obs_local({{"title", "prod" + std::to_string(i)}, {"price", 9.99 + i}}));
    }
    // Type 2: events with type, timestamp
    for (int i = 0; i < 25; ++i) {
        all_owned[2].push_back(make_obs_local({{"type", "click"}, {"timestamp", "2024-01-01"}}));
    }
    // Type 3: mixed with flag, value, label
    for (int i = 0; i < 10; ++i) {
        all_owned[3].push_back(make_obs_local({{"flag", i % 2 == 0}, {"value", static_cast<double>(i)}, {"label", "l" + std::to_string(i)}}));
    }

    // Build sequential registry
    TypeRegistry seq_reg;
    for (size_t t = 0; t < 4; ++t) {
        RegisteredType rt;
        // Collect field union from observations
        std::set<uint32_t> field_set;
        for (const auto& obs : all_owned[t]) {
            for (uint32_t id : obs.field_ids) field_set.insert(id);
        }
        rt.field_union.assign(field_set.begin(), field_set.end());
        rt.count = all_owned[t].size();
        set_ptrs(rt, all_owned[t]);
        seq_reg.add_type(std::move(rt));
    }

    // Build parallel registry (copy)
    TypeRegistry par_reg;
    for (size_t t = 0; t < 4; ++t) {
        RegisteredType rt;
        std::set<uint32_t> field_set;
        for (const auto& obs : all_owned[t]) {
            for (uint32_t id : obs.field_ids) field_set.insert(id);
        }
        rt.field_union.assign(field_set.begin(), field_set.end());
        rt.count = all_owned[t].size();
        set_ptrs(rt, all_owned[t]);
        par_reg.add_type(std::move(rt));
    }

    // Compute sequential (force sequential by using compute with parallel_threshold high)
    StatisticsComputer seq_sc;
    seq_sc.set_parallel_threshold(1000);  // effectively disable parallel
    EXPECT_EQ(seq_sc.compute(seq_reg), 0);

    // Compute parallel (force parallel by using low threshold)
    StatisticsComputer par_sc;
    par_sc.set_parallel_threshold(2);  // 4 types > 2, so parallel
    EXPECT_EQ(par_sc.compute(par_reg), 0);

    // Compare results: every type's field_descriptors should match
    ASSERT_EQ(seq_reg.size(), par_reg.size());
    for (size_t i = 0; i < seq_reg.size(); ++i) {
        const auto& seq_type = seq_reg.at(i);
        const auto& par_type = par_reg.at(i);
        ASSERT_EQ(seq_type.field_descriptors.size(), par_type.field_descriptors.size())
            << "Type " << i << " field_descriptors size mismatch";
        for (const auto& [fid, seq_fd] : seq_type.field_descriptors) {
            auto par_it = par_type.field_descriptors.find(fid);
            ASSERT_NE(par_it, par_type.field_descriptors.end())
                << "Type " << i << " missing field " << fid << " in parallel result";
            const auto& par_fd = par_it->second;
            EXPECT_DOUBLE_EQ(seq_fd.presence, par_fd.presence)
                << "Type " << i << " field " << fid << " presence mismatch";
            EXPECT_EQ(seq_fd.count, par_fd.count)
                << "Type " << i << " field " << fid << " count mismatch";
            EXPECT_EQ(seq_fd.is_uniform_type, par_fd.is_uniform_type)
                << "Type " << i << " field " << fid << " uniform_type mismatch";
            if (seq_fd.has_number_stats) {
                EXPECT_DOUBLE_EQ(seq_fd.num_min, par_fd.num_min);
                EXPECT_DOUBLE_EQ(seq_fd.num_max, par_fd.num_max);
                EXPECT_DOUBLE_EQ(seq_fd.num_mean, par_fd.num_mean);
            }
            if (seq_fd.has_string_stats) {
                EXPECT_EQ(seq_fd.unique_values, par_fd.unique_values);
                EXPECT_EQ(seq_fd.min_length, par_fd.min_length);
                EXPECT_EQ(seq_fd.max_length, par_fd.max_length);
            }
            if (seq_fd.has_boolean_stats) {
                EXPECT_DOUBLE_EQ(seq_fd.true_rate, par_fd.true_rate);
            }
        }
    }
}

TEST(ParallelStatisticsTest, SequentialFallbackForFewTypes) {
    // With only 1 type, should use sequential path (no crash, correct results)
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 5; ++i) {
        owned.push_back(make_obs_local({{"x", i * 1.0}}));
    }

    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = test::intern_fields({"x"}, g_intern);
    rt.count = 5;
    set_ptrs(rt, owned);
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    sc.set_parallel_threshold(2);  // 1 type < 2, so sequential
    EXPECT_EQ(sc.compute(reg), 0);

    uint32_t x_id = g_intern.find("x");
    const auto& fd = reg.at(0).field_descriptors.at(x_id);
    EXPECT_DOUBLE_EQ(fd.presence, 1.0);
    EXPECT_TRUE(fd.has_number_stats);
    EXPECT_DOUBLE_EQ(fd.num_min, 0.0);
    EXPECT_DOUBLE_EQ(fd.num_max, 4.0);
}
```

**Step 2: Add test file to CMakeLists.txt**

In `tests/CMakeLists.txt`, add after `analysis/statistics_single_pass_test.cpp`:

```
analysis/parallel_statistics_test.cpp
```

**Step 3: Build (should fail — set_parallel_threshold doesn't exist yet)**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Compilation error — `set_parallel_threshold` is not a member of `StatisticsComputer`.

**Step 4: Commit test**

```bash
git add tests/analysis/parallel_statistics_test.cpp tests/CMakeLists.txt
git commit -m "test(PO-6): add parallel statistics test (expects set_parallel_threshold)"
```

---

## Task 6: Implement parallel per-type statistics

**Files:**
- Modify: `src/analysis/statistics.h`
- Modify: `src/analysis/statistics.cpp`

**Step 1: Add parallel_threshold to StatisticsComputer**

In `src/analysis/statistics.h`, add to the public section:

```cpp
void set_parallel_threshold(size_t n) { parallel_threshold_ = n; }
size_t parallel_threshold() const { return parallel_threshold_; }
```

And to the private section:

```cpp
size_t parallel_threshold_ = 3;  // use parallel when types.size() >= threshold
```

**Step 2: Implement parallel dispatch in compute()**

In `src/analysis/statistics.cpp`, add includes at the top:

```cpp
#include <future>
#include <thread>
```

Replace the `compute` method:

```cpp
int StatisticsComputer::compute(TypeRegistry& registry) {
    size_t n = registry.size();

    if (n < parallel_threshold_ || n <= 1) {
        // Sequential path
        for (size_t i = 0; i < n; ++i) {
            auto& type = registry.at_mut(i);
            for (uint32_t field_id : type.field_union) {
                compute_field_stats(type, field_id);
            }
        }
        return 0;
    }

    // Parallel path: one async task per type
    std::vector<std::future<void>> futures;
    futures.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        futures.push_back(std::async(std::launch::async, [this, &registry, i]() {
            auto& type = registry.at_mut(i);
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

Thread safety analysis:
- Each future accesses only `registry.at_mut(i)` — different indices, no aliasing.
- `compute_field_stats` reads `type.object_ptrs` (const pointers), `type.field_type_refs`, `type.array_element_type_refs`, `type.field_union`, `type.count` — all read-only during stats.
- `compute_field_stats` writes only to `type.field_descriptors[field_id]` — each type has its own map.
- Member variables `sample_count_`, `cardinality_threshold_`, `categorical_ratio_` are read-only.
- No shared mutable state between types.

**Step 3: Build and run tests**

Run: `cmake --build build && ctest --test-dir build -R ParallelStatistics --output-on-failure`
Expected: 2 tests pass.

**Step 4: Run full test suite**

Run: `ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 5: Commit**

```bash
git add src/analysis/statistics.h src/analysis/statistics.cpp
git commit -m "feat(PO-6): implement parallel per-type statistics with std::async"
```

---

## Task 7: E2E test for `--max-string-length` output

**Files:**
- Create: `test_data/long_strings.ndjson`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create test fixture**

Create `test_data/long_strings.ndjson`:

```
{"id": "a", "description": "AAAAAAAAAABBBBBBBBBBCCCCCCCCCCDDDDDDDDDD"}
{"id": "b", "description": "EEEEEEEEEEFFFFFFFFFFGGGGGGGGGGHHHHHHHHH"}
{"id": "c", "description": "short"}
```

**Step 2: Write E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(EndToEndTest, MaxStringLength_TruncatesOutput) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/long_strings.ndjson --max-string-length 10", output);
    EXPECT_EQ(rc, 0);

    auto result = json::parse(output);
    ASSERT_TRUE(result.contains("types"));
    ASSERT_GT(result["types"].size(), 0u);

    // Find the "description" field in the first type
    const auto& fields = result["types"][0]["fields"];
    ASSERT_TRUE(fields.contains("description"));
    const auto& desc = fields["description"];

    // Sample values should be truncated to 10 chars
    ASSERT_TRUE(desc.contains("sample_values"));
    for (const auto& sv : desc["sample_values"]) {
        EXPECT_LE(sv.get<std::string>().size(), 10u)
            << "Sample value not truncated: " << sv.get<std::string>();
    }

    // max_length should reflect truncated values
    if (desc.contains("max_length")) {
        EXPECT_LE(desc["max_length"].get<size_t>(), 10u);
    }
}

TEST(EndToEndTest, MaxStringLength_ZeroMeansUnlimited) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/long_strings.ndjson", output);
    EXPECT_EQ(rc, 0);

    auto result = json::parse(output);
    const auto& fields = result["types"][0]["fields"];
    const auto& desc = fields["description"];

    // Without truncation, max_length should be 40 (length of longest string)
    if (desc.contains("max_length")) {
        EXPECT_GE(desc["max_length"].get<size_t>(), 39u);
    }
}
```

**Step 3: Build and run the E2E tests**

Run: `cmake --build build && ctest --test-dir build -R "MaxStringLength" --output-on-failure`
Expected: All max-string-length tests pass.

**Step 4: Run full test suite**

Run: `ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 5: Commit**

```bash
git add test_data/long_strings.ndjson tests/e2e/e2e_test.cpp
git commit -m "test(PO-6): add E2E tests for --max-string-length output behavior"
```

---

## Task 8: Full verification and benchmark

**Files:**
- No code changes — verification only.

**Step 1: Run full test suite**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (500+ tests including new ones).

**Step 2: Run Release benchmark**

Run:
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
```

Record per-phase times. The stats phase should benefit from parallelism when there are multiple types. Total time should not regress.

**Step 3: Verify E2E golden files unchanged**

Run: `ctest --test-dir build -R "e2e" --output-on-failure`
Expected: All E2E tests pass including golden-file tests (existing behavior unchanged since default max_string_length=0).

**Step 4: Rebuild Debug for remaining work**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build`

No commit needed — this is verification only.

---

## Completion Checklist

- [ ] `--max-string-length N` CLI flag accepted, truncates strings during collection
- [ ] Truncation works in both simdjson and nlohmann fallback paths
- [ ] Default (0) produces identical output to pre-PO-6
- [ ] Parallel statistics produces identical results to sequential
- [ ] Sequential fallback for ≤2 types works correctly
- [ ] All existing tests pass unchanged
- [ ] New tests: 4 MaxStringLength + 2 ParallelStatistics + 1 smoke + 2 E2E = 9 new tests
- [ ] Benchmark shows no regression on providers.json
- [ ] No data races (each type's stats computed independently)
