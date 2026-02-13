# autoschema: Developer Experience & Performance Master Plan

**Goal:** Add runtime progress feedback (stderr), reduce peak memory usage, eliminate remaining `std::regex` usage, and clean up dead code — making the tool faster, more memory-efficient, and more pleasant to use on large datasets.

**Architecture:** Same four-pass pipeline (Collect, Cluster, Refine, Profile). Changes are surgical — each milestone modifies 2-5 files with clear before/after behavior. No new dependencies.

**Language:** C++20

**Tech Stack:** Same as previous (nlohmann/json, GoogleTest, CLI11, CMake FetchContent).

**Reference Documents:**
- Design document: `docs/plans/2026-02-11-autoschema-design.md`
- Previous quality plan: `docs/plans/2026-02-12-quality-performance-plan.md`
- Status: `docs/status.md`

---

## Milestones Overview

| # | Milestone | Summary | Depends On |
|---|-----------|---------|------------|
| 1 | Progress Indicator | stderr phase reporting with --quiet flag, elapsed times | — |
| 2 | Statistics Memory Optimization | Eliminate double string storage, add reserve() calls | — |
| 3 | Hand-Roll Remaining Format Matchers | Replace last 3 std::regex uses (time, uri, duration) | — |
| 4 | Memory Lifecycle & Cleanup | Clear objects after stats, remove dead serializer code, label slow test | 2 |

---

## Milestone 1: Progress Indicator

**Goal:** Print phase-by-phase progress to stderr so users can see what's happening during analysis. Add `--quiet`/`-q` to suppress it. Show record counts and elapsed wall-clock time per phase.

### Deliverables

- **`src/progress.h`**: A `Progress` class that writes to stderr. Two methods: `start_phase(name)` records the phase name and start time, `end_phase(detail)` prints the phase line with elapsed time and optional detail string. A `set_quiet(bool)` method suppresses output. All output uses `fprintf(stderr, ...)`.

```cpp
// src/progress.h
#pragma once

#include <cstdio>
#include <string>
#include <chrono>

namespace autoschema {

class Progress {
public:
    void set_quiet(bool q) { quiet_ = q; }

    void start_phase(const std::string& name) {
        current_phase_ = name;
        phase_start_ = std::chrono::steady_clock::now();
    }

    void end_phase(const std::string& detail = "") {
        if (quiet_) return;
        auto elapsed = std::chrono::steady_clock::now() - phase_start_;
        double secs = std::chrono::duration<double>(elapsed).count();
        if (detail.empty()) {
            std::fprintf(stderr, "[%-10s] done (%.2fs)\n", current_phase_.c_str(), secs);
        } else {
            std::fprintf(stderr, "[%-10s] %s (%.2fs)\n", current_phase_.c_str(), detail.c_str(), secs);
        }
    }

private:
    bool quiet_ = false;
    std::string current_phase_;
    std::chrono::steady_clock::time_point phase_start_;
};

} // namespace autoschema
```

- **`src/main.cpp`**: Add `--quiet`/`-q` flag. Create a `Progress` instance. Call `start_phase()`/`end_phase()` around each pipeline phase. Include record count in the parse phase detail, type count in the refine phase detail.

- **`src/config.h`**: Add `bool quiet = false` to `AnalysisConfig`.

### Key Behavior

```
$ autoschema large_file.ndjson > /dev/null
[parse     ] 100,000 records (0.82s)
[collect   ] done (1.24s)
[cluster   ] done (0.31s)
[refine    ] 4 types (0.08s)
[stats     ] done (2.41s)
[serialize ] done (0.02s)

$ autoschema -q large_file.ndjson > /dev/null
(no stderr output)
```

### Testing

- Smoke test: `autoschema -q file.json` produces no stderr output (test via redirect)
- Smoke test: `autoschema --quiet file.json` same behavior
- Unit test: `Progress` class with `set_quiet(true)` produces no output
- Unit test: `Progress` class with `set_quiet(false)` writes to stderr (verify via captured output)
- Existing tests: all 392 tests pass unchanged (progress goes to stderr, tests capture stdout)

---

## Milestone 2: Statistics Memory Optimization

**Goal:** Eliminate the double storage of string values in `statistics.cpp` (currently stored in both `all_strings` vector and `unique_strings` set), and add `reserve()` calls to reduce allocations in hot paths.

### Current Problem

In `statistics.cpp:40-41,76-78`, every string value is copied into both `all_strings` (vector) and `unique_strings` (set). The vector exists for two purposes:
1. Format detection (line 189) — needs all values
2. Value distribution counting (lines 195-202) — counts occurrences

### Solution

Replace `all_strings` with a `std::map<std::string, size_t>` counting map that tracks both unique values and their counts. Pass the map's keys to format detection. Compute value distribution directly from the counting map.

### Deliverables

- **`src/analysis/statistics.cpp`**: Replace `std::vector<std::string> all_strings` + `std::set<std::string> unique_strings` with `std::map<std::string, size_t> string_counts`. In the inner loop, increment `string_counts[s]++` (one map insertion/lookup instead of a vector push + set insert). In the post-loop section:
  - For format detection: build a `vector<string>` of unique keys from `string_counts` (instead of all values — format detection only needs one representative per unique value, since if all unique values match a format, all duplicates do too).
  - For cardinality classification: pass `string_counts.size()` as unique count and `string_count` as total.
  - For value distribution: iterate `string_counts` directly instead of re-counting from the vector.
  - For sample values: iterate `string_counts` keys instead of `unique_strings`.
  - Add `reserve()` on `fd.sample_values` before the sample loop.

- **`src/analysis/string_format_detector.h`** and **`src/analysis/string_format_detector.cpp`**: No change needed — `detect()` already takes `const vector<string>&`, we just pass unique values instead of all values.

- **`src/analysis/cardinality_classifier.h`** and **`src/analysis/cardinality_classifier.cpp`**: Change `classify()` to accept `size_t unique_count, size_t total_count` instead of `const std::set<std::string>& unique_values, size_t total_count`. The function only uses `unique_values.size()` anyway — it never inspects the actual strings.

### Testing

- All 392 existing tests pass with identical output (behavioral equivalence)
- New unit test: verify format detection works correctly when given only unique values (one UUID repeated 100 times should still detect as UUID format)

---

## Milestone 3: Hand-Roll Remaining Format Matchers

**Goal:** Replace the last 3 `std::regex` uses in `string_format_detector.cpp` with hand-rolled character-by-character parsers for `time`, `uri`, and `duration`. After this, the project has zero `std::regex` usage.

### Current State

`string_format_detector.cpp` uses regex for 3 formats (lines 197-219):
- `time_regex()` — `^\d{2}:\d{2}:\d{2}(\.\d+)?(Z|[+-]\d{2}:\d{2})?$`
- `duration_regex()` — ISO 8601 duration (complex alternation)
- `uri_regex()` — `^[a-zA-Z][a-zA-Z0-9+\-.]*://[^\s]+$`

IPv6 (`ipv6_regex()`, line 119) also uses regex, but it's a separate case. The full 8-group IPv6 pattern is simple enough to hand-roll too.

### Deliverables

- **`src/analysis/string_format_detector.cpp`**: Replace 4 regex functions with hand-rolled matchers:
  - `is_time(s)` — `HH:MM:SS` with optional `.fractional` and optional `Z` or `+/-HH:MM` timezone. Same structure as the tail of `is_datetime()` (reuse `are_digits()` helper).
  - `is_uri(s)` — scheme (alpha followed by `[a-zA-Z0-9+.-]*`), then `://`, then one or more non-whitespace characters. Simple character scan.
  - `is_duration(s)` — starts with 'P', then optional date components (`\d+Y`, `\d+M`, `\d+D`), optional time section starting with 'T' (`\d+H`, `\d+M`, `\d+(\.\d+)?S`). Must have at least one component. State machine approach.
  - `is_ipv6(s)` — exactly 8 groups of 1-4 hex digits separated by colons. Simple loop.
  - Remove `#include <regex>` entirely.
  - Update `test_format()` dispatch to call new functions.

### Testing

- All existing `string_format_detector_test.cpp` tests pass with zero behavior changes
- New edge-case tests for each hand-rolled matcher:
  - `is_time`: valid (`12:30:00`, `23:59:59.123Z`, `00:00:00+05:30`), invalid (`25:00:00`, `12:30`, `12:30:00+5:30`)
  - `is_uri`: valid (`https://example.com`, `ftp://x`, `custom+scheme://host/path?q=1`), invalid (`://no-scheme`, `http//missing-colon`, `not a uri`)
  - `is_duration`: valid (`P1Y`, `PT1H30M`, `P1Y2M3DT4H5M6.7S`, `PT0S`), invalid (`P`, `PT`, `1Y`, `PTS`, `P1X`)
  - `is_ipv6`: valid (`2001:0db8:85a3:0000:0000:8a2e:0370:7334`), invalid (`::1`, `2001:db8::1`, `not-ipv6`)

### Verification

After this milestone, `grep -r "std::regex\|#include <regex>" src/` returns zero results.

---

## Milestone 4: Memory Lifecycle & Cleanup

**Goal:** Reduce peak memory by clearing object data after statistics computation (Pass 4), remove dead code in the JSON Schema serializer, and label the slow 100K-record test so fast iteration is possible.

### Deliverables

#### 4a. Clear Objects After Statistics

- **`src/analysis/type_registry.h`**: Add `void clear_objects()` method to `TypeRegistry` that calls `objects.clear()` and `objects.shrink_to_fit()` on each `RegisteredType`.
- **`src/main.cpp`**: After `sc.compute(reg)` succeeds, call `reg.clear_objects()`. The serializer only reads `field_descriptors`, `contexts`, `discriminator`, `count`, `confidence`, `field_type_refs`, `array_element_type_refs`, and `field_union` — never `objects`.

This frees all `ObjectObservation` memory (the largest allocation in the pipeline) before serialization.

#### 4b. Remove Dead Serializer Code

- **`src/output/json_schema_serializer.cpp`**: Remove the `used_names` variable at line 333 (declared but never read). Remove the `type_name()` method (lines 36-75) — it's unused because the naming logic was reimplemented inline in `serialize()` (lines 301-329).
- **`src/output/json_schema_serializer.h`**: Remove the `type_name()` declaration.

#### 4c. Label Slow Test

- **`tests/CMakeLists.txt`**: Add a `LABELS` property to the `LargeInputTest.HundredThousandRecords` test so it can be excluded with `ctest -LE slow`:

```cmake
set_tests_properties(LargeInputTest.HundredThousandRecords PROPERTIES LABELS "slow")
```

Note: `gtest_discover_tests` auto-discovers test names, so this needs to be set via a post-discovery property override. The reliable way is to use `set_tests_properties` with the discovered test name pattern after the `gtest_discover_tests` call.

### Testing

- All 392 tests pass (clearing objects after stats must not break serialization)
- New unit test: verify `clear_objects()` empties the objects vectors
- `ctest -LE slow` skips the 100K-record test and runs in ~14 seconds instead of ~52

---

## Cross-Cutting Concerns

### Error Handling

Same as the rest of the project: no exceptions, return codes, no-throw nlohmann/json APIs.

### Testing Strategy

Each milestone includes tests written alongside implementation. Test files mirror source files. All existing 392 tests must continue passing.

### Commit Strategy

Each milestone produces one commit at minimum. TDD order within milestones: failing test first, then implementation.

---

## What This Plan Does NOT Cover

- Index-based ObjectObservation (replacing field_values copies with indices into original records) — high impact but very invasive refactor across all 4 passes. Deferred to a dedicated plan.
- Parallelization (threading statistics computation or variant detection) — requires careful design around shared state. Future plan.
- Streaming/bounded-memory mode — architectural change, future plan.
- Additional output formats (TypeScript, Zod, Avro, Protobuf) — feature work, separate plan.
- Tuple detection — design doc Section 6.6, low priority.
- JSON-in-string recursion — design doc Section 9.1, future.
