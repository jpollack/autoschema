# PO-1: Profiling Infrastructure & Quick Wins — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Establish benchmark infrastructure and apply 8 low-risk optimizations for an immediate ~20% speedup on providers.json (~25s → ~20s).

**Architecture:** Same four-pass pipeline. Changes are localized container swaps, algorithm tweaks, and a new `--timing` CLI flag. No behavioral changes — all existing tests must pass with identical output.

**Tech Stack:** C++20, nlohmann/json v3.11.3, GoogleTest v1.14.0, CLI11 v2.4.1, CMake FetchContent.

---

## Task 1: Add `--timing` flag — write failing tests

**Files:**
- Modify: `tests/progress_test.cpp`

**Step 1: Write failing tests for `--timing` functionality**

Add these tests to `tests/progress_test.cpp`:

```cpp
TEST(ProgressTest, TimingMode_DumpJsonProducesValidJson) {
    autoschema::Progress progress;
    progress.set_timing(true);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        progress.end_phase("100 records");
        progress.dump_timing();
    });

    // Find the JSON line (starts with '{')
    std::string json_line;
    std::istringstream iss(output);
    std::string line;
    while (std::getline(iss, line)) {
        size_t start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line[start] == '{') {
            json_line = line;
            break;
        }
    }
    ASSERT_FALSE(json_line.empty()) << "dump_timing should produce a JSON line, got:\n" << output;

    auto j = nlohmann::json::parse(json_line, nullptr, false);
    ASSERT_FALSE(j.is_discarded()) << "Timing JSON should be valid, got: " << json_line;

    ASSERT_TRUE(j.contains("phases"));
    ASSERT_TRUE(j["phases"].contains("parse"));
    EXPECT_TRUE(j["phases"]["parse"].contains("wall"));
    EXPECT_TRUE(j["phases"]["parse"].contains("cpu"));
    EXPECT_GT(j["phases"]["parse"]["wall"].get<double>(), 0.0);
    EXPECT_GE(j["phases"]["parse"]["cpu"].get<double>(), 0.0);

    ASSERT_TRUE(j.contains("total"));
    EXPECT_TRUE(j["total"].contains("wall"));
    EXPECT_TRUE(j["total"].contains("cpu"));
    EXPECT_GT(j["total"]["wall"].get<double>(), 0.0);
}

TEST(ProgressTest, TimingMode_ImpliesNotQuiet) {
    autoschema::Progress progress;
    progress.set_quiet(true);
    progress.set_timing(true);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        progress.end_phase("100 records");
    });

    // Timing mode overrides quiet: phase output should still appear
    EXPECT_NE(output.find("parse"), std::string::npos)
        << "Timing mode should override quiet for phase output";
}

TEST(ProgressTest, TimingMode_NoJsonWhenNotEnabled) {
    autoschema::Progress progress;
    progress.set_timing(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("test");
        progress.end_phase();
        progress.dump_timing();
    });

    // Should not contain JSON timing output
    EXPECT_EQ(output.find("\"phases\""), std::string::npos)
        << "Without --timing, dump_timing should produce no JSON";
}
```

You'll also need to add `#include <sstream>` at the top of the test file if not present.

**Step 2: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build -R ProgressTest --output-on-failure`
Expected: FAIL — `set_timing`, `dump_timing` not defined.

---

## Task 2: Implement `--timing` in Progress class

**Files:**
- Modify: `src/progress.h`

**Step 1: Implement the timing infrastructure**

Replace the entire Progress class in `src/progress.h` with:

```cpp
// src/progress.h
#pragma once

#include <cstdio>
#include <string>
#include <chrono>
#include <vector>
#include <time.h>

namespace autoschema {

class Progress {
public:
    Progress() : constructed_(std::chrono::steady_clock::now()) {
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_constructed_);
    }

    void set_quiet(bool q) { quiet_ = q; }
    void set_timing(bool t) { timing_ = t; }

    void start_phase(const std::string& name) {
        current_phase_ = name;
        phase_start_ = std::chrono::steady_clock::now();
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_phase_start_);
    }

    void end_phase(const std::string& detail = "") {
        auto wall_end = std::chrono::steady_clock::now();
        struct timespec cpu_end;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_end);

        double wall_secs = std::chrono::duration<double>(wall_end - phase_start_).count();
        double cpu_secs = timespec_diff(cpu_phase_start_, cpu_end);

        if (timing_) {
            phase_timings_.push_back({current_phase_, wall_secs, cpu_secs});
        }

        if (quiet_ && !timing_) return;
        if (detail.empty()) {
            std::fprintf(stderr, "[%-10s] done (%.2fs)\n", current_phase_.c_str(), wall_secs);
        } else {
            std::fprintf(stderr, "[%-10s] %s (%.2fs)\n", current_phase_.c_str(), detail.c_str(), wall_secs);
        }
    }

    double total_elapsed() const {
        auto elapsed = std::chrono::steady_clock::now() - constructed_;
        return std::chrono::duration<double>(elapsed).count();
    }

    void print_total() {
        if (quiet_ && !timing_) return;
        std::fprintf(stderr, "[%-10s] %.2fs\n", "total", total_elapsed());
    }

    void dump_timing() {
        if (!timing_) return;

        struct timespec cpu_now;
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu_now);
        double total_wall = total_elapsed();
        double total_cpu = timespec_diff(cpu_constructed_, cpu_now);

        std::fprintf(stderr, "{\"phases\":{");
        for (size_t i = 0; i < phase_timings_.size(); ++i) {
            if (i > 0) std::fprintf(stderr, ",");
            std::fprintf(stderr, "\"%s\":{\"wall\":%.4f,\"cpu\":%.4f}",
                         phase_timings_[i].name.c_str(),
                         phase_timings_[i].wall,
                         phase_timings_[i].cpu);
        }
        std::fprintf(stderr, "},\"total\":{\"wall\":%.4f,\"cpu\":%.4f}}\n",
                     total_wall, total_cpu);
    }

private:
    static double timespec_diff(const struct timespec& start, const struct timespec& end) {
        return static_cast<double>(end.tv_sec - start.tv_sec) +
               static_cast<double>(end.tv_nsec - start.tv_nsec) / 1e9;
    }

    struct PhaseTiming {
        std::string name;
        double wall;
        double cpu;
    };

    bool quiet_ = false;
    bool timing_ = false;
    std::string current_phase_;
    std::chrono::steady_clock::time_point phase_start_;
    std::chrono::steady_clock::time_point constructed_;
    struct timespec cpu_phase_start_ = {};
    struct timespec cpu_constructed_ = {};
    std::vector<PhaseTiming> phase_timings_;
};

} // namespace autoschema
```

**Step 2: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build -R ProgressTest --output-on-failure`
Expected: ALL PASS

---

## Task 3: Wire `--timing` into main.cpp

**Files:**
- Modify: `src/main.cpp`
- Modify: `src/config.h`

**Step 1: Add timing flag to AnalysisConfig**

In `src/config.h`, add to the `AnalysisConfig` struct:

```cpp
bool timing = false;
```

**Step 2: Add CLI flag and wiring in main.cpp**

In `src/main.cpp`, after the `--quiet` flag line (`app.add_flag("-q,--quiet", config.quiet, ...);`), add:

```cpp
app.add_flag("--timing", config.timing, "Print JSON timing summary to stderr");
```

After `progress.set_quiet(config.quiet);`, add:

```cpp
progress.set_timing(config.timing);
```

After `progress.print_total();` (near the end of main), add:

```cpp
progress.dump_timing();
```

**Step 3: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL 437 tests PASS

**Step 4: Commit**

```bash
git add src/progress.h src/main.cpp src/config.h tests/progress_test.cpp
git commit -m "feat(PO-1): add --timing flag with CPU + wall time JSON output"
```

---

## Task 4: NDJSON zero-copy line splitting — write failing test

**Files:**
- Modify: `tests/parser/json_parser_test.cpp`

**Step 1: Write a test that exercises NDJSON parsing with varied whitespace**

Add to `tests/parser/json_parser_test.cpp`:

```cpp
TEST(JsonParserTest, NdjsonZeroCopy_WhitespaceHandling) {
    // Lines with leading/trailing whitespace, tabs, \r, and blank lines
    std::string content =
        "  {\"a\":1}  \n"
        "\t{\"b\":2}\t\n"
        "\n"
        "  \t  \n"
        "{\"c\":3}\r\n"
        "{\"d\":4}";  // no trailing newline

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 4u);
    EXPECT_EQ(result.records[0]["a"], 1);
    EXPECT_EQ(result.records[1]["b"], 2);
    EXPECT_EQ(result.records[2]["c"], 3);
    EXPECT_EQ(result.records[3]["d"], 4);
}
```

**Step 2: Run test to verify it passes with current implementation (baseline)**

Run: `cmake --build build && ctest --test-dir build -R "JsonParserTest.NdjsonZeroCopy" --output-on-failure`
Expected: PASS (this test validates that the current behavior is correct — we'll swap the implementation and re-verify)

---

## Task 5: Implement NDJSON zero-copy line splitting

**Files:**
- Modify: `src/parser/json_parser.cpp`

**Step 1: Replace the `parse_ndjson` function**

Replace the `parse_ndjson` function (lines 104-127) with:

```cpp
static int parse_ndjson(const std::string& content, std::vector<nlohmann::json>& records,
                        std::string& error) {
    size_t pos = 0;
    int line_num = 0;

    while (pos < content.size()) {
        ++line_num;
        size_t end = content.find('\n', pos);
        if (end == std::string::npos) end = content.size();

        // Find start of non-whitespace content
        size_t start = pos;
        while (start < end && (content[start] == ' ' || content[start] == '\t' ||
                               content[start] == '\r')) {
            ++start;
        }

        // Find end of non-whitespace content
        size_t trimmed_end = end;
        while (trimmed_end > start && (content[trimmed_end - 1] == ' ' ||
                                        content[trimmed_end - 1] == '\t' ||
                                        content[trimmed_end - 1] == '\r')) {
            --trimmed_end;
        }

        pos = end + 1;

        if (start >= trimmed_end) continue;  // blank line

        auto parsed = nlohmann::json::parse(
            content.begin() + static_cast<std::ptrdiff_t>(start),
            content.begin() + static_cast<std::ptrdiff_t>(trimmed_end),
            nullptr, false);
        if (parsed.is_discarded()) {
            error = "Invalid JSON on line " + std::to_string(line_num);
            return 1;
        }
        records.push_back(std::move(parsed));
    }
    return 0;
}
```

Also remove `#include <sstream>` from json_parser.cpp since it's no longer needed for parse_ndjson. **But wait** — check if `sstream` is used elsewhere in the file. Looking at the code: it's not used anywhere else in json_parser.cpp. Remove it.

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests PASS (437+ tests)

**Step 3: Commit**

```bash
git add src/parser/json_parser.cpp tests/parser/json_parser_test.cpp
git commit -m "perf(PO-1): zero-copy NDJSON line splitting with string_view-style scanning"
```

---

## Task 6: Container optimizations in statistics.cpp

**Files:**
- Modify: `src/analysis/statistics.cpp`

These are three pure performance changes with zero behavioral impact (1c, 1d, 1i from the master plan).

**Step 1: Apply all three container changes**

In `src/analysis/statistics.cpp`:

1. **Change `string_counts` from `std::map` to `std::unordered_map`** (line 40):
   - Change: `std::map<std::string, size_t> string_counts;`
   - To: `std::unordered_map<std::string, size_t> string_counts;`

2. **Change `unique_nums` from `std::set` to `std::unordered_set`** (line 49):
   - Change: `std::set<double> unique_nums;`
   - To: `std::unordered_set<double> unique_nums;`

3. **Change `elem_type_counts` from `std::map<std::string, size_t>` to `std::array<size_t, 6>`** (line 58):
   - Replace: `std::map<std::string, size_t> elem_type_counts;`
   - With: `std::array<size_t, 6> elem_type_counts = {};  // string=0,number=1,boolean=2,null=3,array=4,object=5`

   Then update the inner loop (lines 97-105):
   ```cpp
   for (const auto& elem : val) {
       total_elements++;
       if (elem.is_string()) elem_type_counts[0]++;
       else if (elem.is_number()) elem_type_counts[1]++;
       else if (elem.is_boolean()) elem_type_counts[2]++;
       else if (elem.is_null()) elem_type_counts[3]++;
       else if (elem.is_array()) elem_type_counts[4]++;
       else if (elem.is_object()) elem_type_counts[5]++;
   }
   ```

   And update the post-loop array element type handling (lines 238-294) to work with the array indices instead of string keys. Replace the entire array stats block starting with `if (elem_type_counts.empty())`:

   ```cpp
   // Map array index back to type name
   static const char* type_names[] = {"string", "number", "boolean", "null", "array", "object"};

   // Count how many distinct element types exist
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
       // Find the single type
       size_t type_idx = 0;
       for (size_t k = 0; k < 6; ++k) {
           if (elem_type_counts[k] > 0) { type_idx = k; break; }
       }
       const std::string elem_type_name = type_names[type_idx];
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
   } else {
       fd.has_uniform_element_type = false;
       for (size_t k = 0; k < 6; ++k) {
           if (elem_type_counts[k] == 0) continue;
           const std::string tname = type_names[k];
           if (tname == "object") {
               auto ref_it = type.array_element_type_refs.find(field_name);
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
   ```

Also add `#include <unordered_map>` and `#include <unordered_set>` and `#include <array>` to the includes at the top of statistics.cpp.

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests PASS

**Step 3: Commit**

```bash
git add src/analysis/statistics.cpp
git commit -m "perf(PO-1): use unordered containers and fixed array in statistics"
```

---

## Task 7: Remove redundant field_names.count() in statistics inner loop

**Files:**
- Modify: `src/analysis/statistics.cpp`

**Step 1: Remove the redundant check**

In `src/analysis/statistics.cpp`, in the inner loop (around line 62-68), replace:

```cpp
    for (const auto* obs_ptr : type.object_ptrs) {
        const auto& obs = *obs_ptr;
        if (obs.field_names.count(field_name) == 0) continue;
        present_count++;

        auto vit = obs.field_values.find(field_name);
        if (vit == obs.field_values.end()) continue;
```

With:

```cpp
    for (const auto* obs_ptr : type.object_ptrs) {
        const auto& obs = *obs_ptr;
        auto vit = obs.field_values.find(field_name);
        if (vit == obs.field_values.end()) {
            // Field might still be "present" via field_names (e.g., object-valued fields
            // with no value in field_values — but they ARE in field_names).
            if (obs.field_names.count(field_name)) present_count++;
            continue;
        }
        present_count++;
```

**Important note:** The original code counts a field as "present" if it's in `field_names`, even if it has no entry in `field_values`. For object-valued fields, `observe_object` inserts both into `field_names` AND `field_values` (as a json object value). So `field_names.count() > 0` implies `field_values.find() != end()` for ALL fields that were actually observed. The `field_names` set and `field_values` map are populated from the same JSON object iteration in `observe_object` — they always have the same keys.

Therefore the simpler optimization is safe:

```cpp
    for (const auto* obs_ptr : type.object_ptrs) {
        const auto& obs = *obs_ptr;
        auto vit = obs.field_values.find(field_name);
        if (vit == obs.field_values.end()) continue;
        present_count++;
```

This eliminates one O(log F) set lookup per observation per field.

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests PASS

**Step 3: Commit**

```bash
git add src/analysis/statistics.cpp
git commit -m "perf(PO-1): remove redundant field_names.count() check in statistics"
```

---

## Task 8: Absent count as difference — write failing test

**Files:**
- Modify: `tests/analysis/collector_test.cpp`

**Step 1: Write a test that verifies absent count equals (visits - present)**

Add to `tests/analysis/collector_test.cpp`:

```cpp
TEST(CollectorTest, AbsentCountAsDifference) {
    // Two records: first has fields a,b; second has only a.
    // Field 'b' should have absent_count = 1 (visited 2 times as parent, present 1 time).
    std::vector<nlohmann::json> records = {
        {{"a", 1}, {"b", 2}},
        {{"a", 3}}
    };

    autoschema::Collector collector;
    int rc = collector.collect(records);
    ASSERT_EQ(rc, 0);

    const auto& root = collector.root();
    ASSERT_TRUE(root.field_children().count("b"));
    const auto& b_node = root.field_children().at("b");

    // b was visited once (present in first record only)
    EXPECT_EQ(b_node.visit_count(), 1u);
    // The root was visited 2 times (both records), so absent = 2 - 1 = 1
    EXPECT_EQ(root.visit_count(), 2u);
    // Absent count should reflect this
    EXPECT_EQ(b_node.absent_count(), 1u);
}
```

**Step 2: Run test to verify it passes with current implementation (baseline)**

Run: `cmake --build build && ctest --test-dir build -R "CollectorTest.AbsentCountAsDifference" --output-on-failure`
Expected: PASS (this validates current behavior before we change the mechanism)

---

## Task 9: Implement absent count as difference

**Files:**
- Modify: `src/analysis/collector.cpp`

**Step 1: Remove the per-object absent-tracking loop**

In `src/analysis/collector.cpp`, in the `walk` function's object handling block, remove the absent-tracking loop (lines 38-43):

```cpp
        // Mark absent fields: any field_children that exist but weren't in this object
        for (auto& [field_name, child_node] : node.field_children_mut()) {
            if (!present_fields.count(field_name)) {
                child_node.observe_absent();
            }
        }
```

Also remove the `present_fields` set and its population. The resulting object handling block becomes:

```cpp
    if (value.is_object()) {
        node.observe_object(value, parent_context);
        const std::string& this_context = node.context().str();
        for (auto& [key, val] : value.items()) {
            auto& child = node.get_field_child(key);
            walk(val, child, depth + 1, this_context);
        }
        return;
    }
```

Also remove `#include <set>` from collector.cpp since it's no longer needed (check if `std::string` uses it — no, `std::string` comes from `<string>`).

**Step 2: Update `absent_count()` to compute on the fly**

In `src/analysis/collection_node.h`, change the `absent_count()` accessor to compute absent count as (parent visits - child visits). But the node doesn't know its parent. The simplest approach: keep `absent_count_` but populate it lazily.

Actually, looking at who consumes `absent_count()`: let me check.

The `absent_count()` value is stored on each `CollectionNode` and represents how many times the parent object was visited but this field was missing. It is currently only used in the node itself as metadata. Let me verify: grep for `absent_count` usage.

The approach from the master plan says: "compute absent count as `node.visit_count() - child.visit_count()` for each child" — this is done at the consumer side (statistics time), not in the collector. Since `absent_count()` is a public accessor, callers can compute it themselves as `parent_visit_count - child_visit_count`.

However, to avoid breaking any code that reads `absent_count()`, the simplest safe change is:
1. Remove the per-object loop in collector.cpp
2. Keep `observe_absent()` and `absent_count()` in the interface (they may be used by tests)
3. The value of `absent_count_` will now always be 0 since we never call `observe_absent()`

But this changes the public contract. Let me check if anything reads `absent_count()`:

Looking at the codebase:
- `collection_node.h` declares it
- Tests might check it
- Statistics code doesn't use it (statistics reads from `object_ptrs`, not from collection nodes)

The test we just wrote in Task 8 checks `absent_count()`. We need to keep it working. The simplest approach: the absent count is a derived quantity. We can't compute it on the node without knowing the parent. So instead of removing the functionality, let's just optimize the loop.

**Revised approach:** Rather than removing `absent_count()`, we optimize the collector to not need `present_fields` set. Instead, since `visit_count` tracks how many times each child was visited, the absent count at any point equals `(number of parent object observations so far) - child.visit_count()`. We can compute this once after collection.

But we can make this even simpler. The real win is removing the O(total_known_fields) loop per object. We keep the `absent_count_` field but compute it once after all records are collected:

In `src/analysis/collector.cpp`, add a post-collection step. Change `collect()`:

```cpp
int Collector::collect(const std::vector<nlohmann::json>& records) {
    for (const auto& record : records) {
        walk(record, root_, 0);
    }
    compute_absent_counts(root_);
    return 0;
}
```

Add a new private method `compute_absent_counts`:

```cpp
void Collector::compute_absent_counts(CollectionNode& node) {
    size_t parent_objects = node.objects().size();
    for (auto& [field_name, child] : node.field_children_mut()) {
        // absent = number of parent objects that didn't have this field
        // = parent_objects - child.visit_count() (only object visits create field children)
        child.set_absent_count(parent_objects > child.visit_count()
                               ? parent_objects - child.visit_count()
                               : 0);
        compute_absent_counts(child);
    }
    if (node.has_element_child()) {
        compute_absent_counts(node.element_child_mut());
    }
}
```

In `src/analysis/collection_node.h`, add `set_absent_count`:

```cpp
void set_absent_count(size_t count) { absent_count_ = count; }
```

And in `src/analysis/collector.h`, add the private method declaration:

```cpp
void compute_absent_counts(CollectionNode& node);
```

Now remove the per-object loop from `walk()` and the `present_fields` set.

**Step 3: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests PASS

**Step 4: Commit**

```bash
git add src/analysis/collector.cpp src/analysis/collector.h src/analysis/collection_node.h tests/analysis/collector_test.cpp
git commit -m "perf(PO-1): compute absent counts post-collection instead of per-object"
```

---

## Task 10: Discriminator unordered_map optimization

**Files:**
- Modify: `src/analysis/discriminator.cpp`

**Step 1: Change partition_by_field result type**

In `src/analysis/discriminator.cpp`, change:

```cpp
std::map<std::string, std::vector<size_t>> partition_by_field(
```
to:
```cpp
std::unordered_map<std::string, std::vector<size_t>> partition_by_field(
```

And change the return type variable:
```cpp
    std::map<std::string, std::vector<size_t>> result;
```
to:
```cpp
    std::unordered_map<std::string, std::vector<size_t>> result;
```

Also update the `measure_partition_distinctness` parameter:
```cpp
double measure_partition_distinctness(
    const std::map<std::string, std::vector<size_t>>& partitions,
```
to:
```cpp
double measure_partition_distinctness(
    const std::unordered_map<std::string, std::vector<size_t>>& partitions,
```

**Step 2: Update the header file**

In `src/analysis/discriminator.h`, update the function declarations to use `std::unordered_map`:

```cpp
#include <unordered_map>

std::unordered_map<std::string, std::vector<size_t>> partition_by_field(
    const std::vector<ObjectObservation>& objects,
    const std::string& field_name);

double measure_partition_distinctness(
    const std::unordered_map<std::string, std::vector<size_t>>& partitions,
    const std::vector<ObjectObservation>& objects);
```

**Step 3: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests PASS

**Step 4: Commit**

```bash
git add src/analysis/discriminator.cpp src/analysis/discriminator.h
git commit -m "perf(PO-1): use unordered_map in discriminator partition_by_field"
```

---

## Task 11: Create benchmark script

**Files:**
- Create: `benchmarks/run_benchmarks.sh`

**Step 1: Create the benchmarks directory and script**

Create `benchmarks/run_benchmarks.sh`:

```bash
#!/usr/bin/env bash
# Run autoschema benchmarks and report per-phase timing.
# Usage: benchmarks/run_benchmarks.sh [--compare baseline.json]
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BINARY="$PROJECT_DIR/build/autoschema"

if [ ! -x "$BINARY" ]; then
    echo "Error: $BINARY not found. Build first: cmake --build build" >&2
    exit 1
fi

COMPARE_FILE=""
if [ "${1:-}" = "--compare" ] && [ -n "${2:-}" ]; then
    COMPARE_FILE="$2"
fi

# Benchmark files — skip if not present
BENCH_FILES=(
    "$HOME/providers.json"
    "$HOME/alpaca_data.json"
    "$HOME/all_scripts_raw.json"
)

echo "# autoschema Benchmark Results"
echo ""
echo "| File | Size | Records | Read | Parse | Collect | Cluster | Refine | Stats | Serialize | **Total** |"
echo "|------|------|---------|------|-------|---------|---------|--------|-------|-----------|---------:|"

RESULTS_JSON="{"

for file in "${BENCH_FILES[@]}"; do
    if [ ! -f "$file" ]; then
        echo "# Skipping $file (not found)" >&2
        continue
    fi

    name="$(basename "$file")"
    size_mb="$(du -m "$file" | cut -f1)"

    # Run with --timing, capture stderr
    timing_output=$("$BINARY" "$file" --timing 2>&1 >/dev/null || true)

    # Extract JSON timing line (last line starting with {)
    json_line=$(echo "$timing_output" | grep '^{' | tail -1)

    if [ -z "$json_line" ]; then
        echo "| $name | ${size_mb}MB | ? | — | — | — | — | — | — | — | **?** |"
        continue
    fi

    # Extract times using python (available on most systems)
    read -r records read_t parse_t collect_t cluster_t refine_t stats_t serialize_t total_t <<< $(
        python3 -c "
import json, sys
d = json.loads('''$json_line''')
p = d['phases']
def g(name):
    return p.get(name, {}).get('wall', 0)
# Count records from stderr lines
lines = '''$timing_output'''.split('\n')
recs = '?'
for l in lines:
    if 'records' in l and 'parse' in l:
        parts = l.split()
        for p2 in parts:
            if p2.isdigit():
                recs = p2
                break
print(f'{recs} {g(\"read\"):.2f} {g(\"parse\"):.2f} {g(\"collect\"):.2f} {g(\"cluster\"):.2f} {g(\"refine\"):.2f} {g(\"stats\"):.2f} {g(\"serialize\"):.2f} {d[\"total\"][\"wall\"]:.2f}')
" 2>/dev/null || echo "? 0 0 0 0 0 0 0 0"
    )

    echo "| $name | ${size_mb}MB | $records | ${read_t}s | ${parse_t}s | ${collect_t}s | ${cluster_t}s | ${refine_t}s | ${stats_t}s | ${serialize_t}s | **${total_t}s** |"

    RESULTS_JSON="$RESULTS_JSON\"$name\":$json_line,"
done

RESULTS_JSON="${RESULTS_JSON%,}}"

# Save results
RESULTS_FILE="$PROJECT_DIR/benchmarks/latest.json"
echo "$RESULTS_JSON" > "$RESULTS_FILE"
echo ""
echo "Results saved to $RESULTS_FILE"

if [ -n "$COMPARE_FILE" ] && [ -f "$COMPARE_FILE" ]; then
    echo ""
    echo "## Comparison with baseline"
    python3 -c "
import json
baseline = json.load(open('$COMPARE_FILE'))
current = json.loads('$RESULTS_JSON')
for name in current:
    if name in baseline:
        bt = baseline[name]['total']['wall']
        ct = current[name]['total']['wall']
        delta = ct - bt
        pct = (delta / bt) * 100 if bt > 0 else 0
        sign = '+' if delta > 0 else ''
        print(f'  {name}: {bt:.2f}s -> {ct:.2f}s ({sign}{pct:.1f}%)')
" 2>/dev/null || echo "  (comparison requires python3)"
fi
```

**Step 2: Make executable and test it**

```bash
chmod +x benchmarks/run_benchmarks.sh
```

**Step 3: Commit**

```bash
git add benchmarks/run_benchmarks.sh
git commit -m "feat(PO-1): add benchmark script with --timing integration"
```

---

## Task 12: Final verification and benchmark

**Files:**
- None (verification only)

**Step 1: Run the full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests PASS (437+ tests)

**Step 2: Run benchmark (if providers.json available)**

Run: `benchmarks/run_benchmarks.sh`
Expected: Per-phase timing printed. Total should be roughly ~20-22s for providers.json (down from ~25s).

**Step 3: Record benchmark baseline**

The benchmark script saves results to `benchmarks/latest.json`. This serves as the PO-1 baseline for future milestones.

---

## Completion Checklist

- [ ] `--timing` flag produces valid JSON with per-phase wall and CPU times
- [ ] `--timing` overrides `--quiet` for progress output
- [ ] All 437+ existing tests pass with identical output
- [ ] NDJSON parsing uses zero-copy line scanning (no istringstream)
- [ ] `string_counts` uses `unordered_map` in statistics
- [ ] `unique_nums` uses `unordered_set` in statistics
- [ ] `elem_type_counts` uses `std::array<size_t, 6>` in statistics
- [ ] Redundant `field_names.count()` removed from statistics inner loop
- [ ] Absent count computed post-collection instead of per-object
- [ ] `partition_by_field` uses `unordered_map` in discriminator
- [ ] Benchmark script exists and runs successfully
- [ ] Benchmark results recorded in `benchmarks/latest.json`
