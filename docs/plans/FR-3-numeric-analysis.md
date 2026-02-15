# FR-3: Numeric Analysis Enhancements Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan.

**Goal:** Elevate numeric field analysis from basic min/max/mean/stddev to include semantic range detection (percentage, epoch, port), numeric format annotation in JSON Schema output, and approximate percentile statistics.

**Architecture:** Three independent features added to the statistics pipeline (Pass 4). Range semantics detection runs post-loop on computed min/max/is_integer plus field-name hinting via the intern table. Percentiles use reservoir sampling (fixed 1000-element buffer per field) during the single-pass accumulation loop. All new fields are additive — no existing output changes. A new `NumericFormatDetector` class encapsulates range/epoch/port detection logic, keeping `statistics.cpp` focused on accumulation. The intern table is passed to `compute()` so field names are available for cross-referencing.

**Tech Stack:** C++20, nlohmann/json v3.11.3, GoogleTest v1.14.0

**Performance budget:** <20ms added to providers.json benchmark (per milestone 3 spec).

---

## Task 1: NumericFormatDetector — Tests

Write tests for the new numeric format detector before implementing it.

**Files:**
- Create: `tests/analysis/numeric_format_detector_test.cpp`
- Modify: `tests/CMakeLists.txt` (add new test file to build)

**Step 1: Write the test file**

```cpp
// tests/analysis/numeric_format_detector_test.cpp
#include <gtest/gtest.h>
#include "analysis/numeric_format_detector.h"

using namespace autoschema;

// --- Percentage fraction: all values in [0.0, 1.0], not all integers ---

TEST(NumericFormatDetectorTest, PercentageFraction_AllInRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 1.0, false, 100, "rate"),
              "percentage_fraction");
}

TEST(NumericFormatDetectorTest, PercentageFraction_PartialRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.15, 0.85, false, 50, "score"),
              "percentage_fraction");
}

TEST(NumericFormatDetectorTest, PercentageFraction_NotWhenInteger) {
    // All integers 0 and 1 — this is binary, not percentage
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 1.0, true, 100, "flag"), "");
}

TEST(NumericFormatDetectorTest, PercentageFraction_NotWhenOutOfRange) {
    EXPECT_EQ(NumericFormatDetector::detect(-0.1, 1.0, false, 100, "rate"), "");
}

TEST(NumericFormatDetectorTest, PercentageFraction_NotWhenMaxExceeds1) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 1.5, false, 100, "rate"), "");
}

// --- Percentage whole: all values in [0, 100], integers ---

TEST(NumericFormatDetectorTest, PercentageWhole_AllInRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 100.0, true, 200, "pct"),
              "percentage_whole");
}

TEST(NumericFormatDetectorTest, PercentageWhole_PartialRange) {
    EXPECT_EQ(NumericFormatDetector::detect(5.0, 95.0, true, 50, "completion"),
              "percentage_whole");
}

TEST(NumericFormatDetectorTest, PercentageWhole_NotWhenFloat) {
    // Non-integer values in [0, 100] — could be scores, not percentages
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 100.0, false, 100, "val"), "");
}

TEST(NumericFormatDetectorTest, PercentageWhole_NotWhenMaxExceeds100) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 150.0, true, 100, "pct"), "");
}

TEST(NumericFormatDetectorTest, PercentageWhole_NameHintBoosts) {
    // With name hint "percent" — should detect even with slightly ambiguous range
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 100.0, true, 5, "percent"),
              "percentage_whole");
}

// --- Epoch seconds: integer values in [1e9, 2e9] ---

TEST(NumericFormatDetectorTest, EpochSeconds_TypicalRange) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1710000000.0, true, 1000, "ts"),
              "epoch_seconds");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NameHint_CreatedAt) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1700100000.0, true, 50, "created_at"),
              "epoch_seconds");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NameHint_Timestamp) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1700100000.0, true, 50, "timestamp"),
              "epoch_seconds");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NotWhenFloat) {
    // Epoch seconds should be integers
    EXPECT_EQ(NumericFormatDetector::detect(1700000000.0, 1710000000.0, false, 100, "val"), "");
}

TEST(NumericFormatDetectorTest, EpochSeconds_NotWhenOutOfRange) {
    EXPECT_EQ(NumericFormatDetector::detect(100.0, 200.0, true, 100, "ts"), "");
}

// --- Epoch milliseconds: integer values in [1e12, 2e12] ---

TEST(NumericFormatDetectorTest, EpochMillis_TypicalRange) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000000.0, 1710000000000.0, true, 500, "ts_ms"),
              "epoch_millis");
}

TEST(NumericFormatDetectorTest, EpochMillis_NameHint) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000000.0, 1700100000000.0, true, 50, "updated_at"),
              "epoch_millis");
}

TEST(NumericFormatDetectorTest, EpochMillis_NotWhenFloat) {
    EXPECT_EQ(NumericFormatDetector::detect(1700000000000.0, 1710000000000.0, false, 100, "val"), "");
}

// --- Port number: integer values in [0, 65535] ---

TEST(NumericFormatDetectorTest, Port_TypicalRange) {
    EXPECT_EQ(NumericFormatDetector::detect(80.0, 8080.0, true, 100, "port"),
              "port");
}

TEST(NumericFormatDetectorTest, Port_FullRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 65535.0, true, 1000, "src_port"),
              "port");
}

TEST(NumericFormatDetectorTest, Port_NotWithoutNameHint) {
    // [0, 65535] integer range without port-like name — too ambiguous
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 65535.0, true, 1000, "count"), "");
}

TEST(NumericFormatDetectorTest, Port_NotWhenFloat) {
    EXPECT_EQ(NumericFormatDetector::detect(80.0, 8080.0, false, 100, "port"), "");
}

TEST(NumericFormatDetectorTest, Port_NotWhenOutOfRange) {
    EXPECT_EQ(NumericFormatDetector::detect(0.0, 70000.0, true, 100, "port"), "");
}

// --- Priority: epoch > percentage > port (most specific first) ---

TEST(NumericFormatDetectorTest, Priority_EpochOverPercentage) {
    // Value in [0, 1] but also matches epoch — shouldn't happen in practice
    // but epoch range [1e9, 2e9] is disjoint from [0, 1] so no conflict
}

TEST(NumericFormatDetectorTest, NoFormat_GenericIntegers) {
    EXPECT_EQ(NumericFormatDetector::detect(1.0, 500.0, true, 200, "count"), "");
}

TEST(NumericFormatDetectorTest, NoFormat_GenericFloats) {
    EXPECT_EQ(NumericFormatDetector::detect(-100.5, 100.5, false, 200, "value"), "");
}

TEST(NumericFormatDetectorTest, NoFormat_NegativeRange) {
    EXPECT_EQ(NumericFormatDetector::detect(-50.0, 50.0, true, 200, "offset"), "");
}
```

**Step 2: Add test file to CMakeLists.txt**

In `tests/CMakeLists.txt`, add `analysis/numeric_format_detector_test.cpp` to the test sources list in the same section as the other analysis tests.

**Step 3: Verify tests fail to compile (header not found)**

Run: `cmake --build build 2>&1 | head -5`
Expected: compilation error — `analysis/numeric_format_detector.h` not found.

---

## Task 2: NumericFormatDetector — Implementation

Implement the detector to make all tests from Task 1 pass.

**Files:**
- Create: `src/analysis/numeric_format_detector.h`
- Create: `src/analysis/numeric_format_detector.cpp`

**Step 1: Write the header**

```cpp
// src/analysis/numeric_format_detector.h
#pragma once

#include <string>
#include <string_view>

namespace autoschema {

// Detects semantic numeric formats from computed statistics and field name.
// Returns format string or empty string if no format detected.
// Priority: epoch_seconds > epoch_millis > percentage_fraction > percentage_whole > port
class NumericFormatDetector {
public:
    // Detect numeric format from field statistics.
    // field_name: resolved field name for cross-referencing heuristics.
    // count: number of observations (used for confidence gating).
    static std::string detect(double min, double max, bool is_integer,
                              size_t count, std::string_view field_name);

private:
    static bool has_epoch_name_hint(std::string_view name);
    static bool has_port_name_hint(std::string_view name);
    static bool has_percentage_name_hint(std::string_view name);
};

} // namespace autoschema
```

**Step 2: Write the implementation**

```cpp
// src/analysis/numeric_format_detector.cpp
#include "analysis/numeric_format_detector.h"
#include <algorithm>
#include <cstring>

namespace autoschema {

namespace {

// Case-insensitive substring search
bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.size() > haystack.size()) return false;
    for (size_t i = 0; i <= haystack.size() - needle.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            char h = haystack[i + j];
            char n = needle[j];
            if (h >= 'A' && h <= 'Z') h += 32;
            if (n >= 'A' && n <= 'Z') n += 32;
            if (h != n) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
}

// Check if name ends with a suffix (case-insensitive)
bool ends_with_ci(std::string_view name, std::string_view suffix) {
    if (suffix.size() > name.size()) return false;
    for (size_t i = 0; i < suffix.size(); ++i) {
        char a = name[name.size() - suffix.size() + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return false;
    }
    return true;
}

} // anonymous namespace

bool NumericFormatDetector::has_epoch_name_hint(std::string_view name) {
    return contains_ci(name, "time") ||
           contains_ci(name, "timestamp") ||
           ends_with_ci(name, "_at") ||
           ends_with_ci(name, "_date") ||
           contains_ci(name, "created") ||
           contains_ci(name, "updated") ||
           contains_ci(name, "epoch") ||
           ends_with_ci(name, "_ts");
}

bool NumericFormatDetector::has_port_name_hint(std::string_view name) {
    return contains_ci(name, "port");
}

bool NumericFormatDetector::has_percentage_name_hint(std::string_view name) {
    return contains_ci(name, "percent") ||
           contains_ci(name, "pct") ||
           contains_ci(name, "ratio") ||
           contains_ci(name, "rate") ||
           contains_ci(name, "completion") ||
           contains_ci(name, "progress") ||
           contains_ci(name, "coverage");
}

std::string NumericFormatDetector::detect(double min, double max, bool is_integer,
                                           size_t count, std::string_view field_name) {
    // Need at least 2 observations for meaningful detection
    if (count < 2) return "";

    // --- Epoch seconds: integers in [1e9, 2e9] ---
    if (is_integer && min >= 1e9 && max <= 2e9) {
        return "epoch_seconds";
    }

    // --- Epoch milliseconds: integers in [1e12, 2e12] ---
    if (is_integer && min >= 1e12 && max <= 2e12) {
        return "epoch_millis";
    }

    // --- Percentage fraction: non-integers in [0.0, 1.0] ---
    if (!is_integer && min >= 0.0 && max <= 1.0) {
        return "percentage_fraction";
    }

    // --- Percentage whole: integers in [0, 100] with name hint ---
    if (is_integer && min >= 0.0 && max <= 100.0 && has_percentage_name_hint(field_name)) {
        return "percentage_whole";
    }

    // --- Port number: integers in [0, 65535] with name hint ---
    if (is_integer && min >= 0.0 && max <= 65535.0 && has_port_name_hint(field_name)) {
        return "port";
    }

    return "";
}

} // namespace autoschema
```

**Step 3: Run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R NumericFormatDetector`
Expected: All NumericFormatDetector tests pass.

**Step 4: Commit**

```bash
git add src/analysis/numeric_format_detector.h src/analysis/numeric_format_detector.cpp \
        tests/analysis/numeric_format_detector_test.cpp tests/CMakeLists.txt
git commit -m "feat: add NumericFormatDetector for epoch/percentage/port detection"
```

---

## Task 3: Wire NumericFormatDetector into Statistics Pipeline

Connect the detector to `StatisticsComputer` so detected numeric formats appear on `FieldDescriptor`.

**Files:**
- Modify: `src/analysis/field_descriptor.h` (add `num_format` field)
- Modify: `src/analysis/statistics.h` (add intern table parameter to `compute()`)
- Modify: `src/analysis/statistics.cpp` (call detector after number stats, pass field name)
- Modify: `src/main.cpp` (pass intern table to `compute()`)
- Modify: `tests/analysis/statistics_test.cpp` (add integration tests)

**Step 1: Add `num_format` to FieldDescriptor**

In `src/analysis/field_descriptor.h`, after line 54 (`std::string num_cardinality;`), add:

```cpp
    std::string num_format;          // "epoch_seconds", "epoch_millis", "percentage_fraction", "percentage_whole", "port", or empty
```

**Step 2: Add intern table parameter to StatisticsComputer**

In `src/analysis/statistics.h`, change the `compute()` signature:

```cpp
    int compute(TypeRegistry& registry, const StringInternTable& intern);
```

And the private method:

```cpp
    void compute_field_stats(RegisteredType& type, uint32_t field_id,
                             const StringInternTable& intern);
```

**Step 3: Wire detector in statistics.cpp**

In `src/analysis/statistics.cpp`:
- Add `#include "analysis/numeric_format_detector.h"` at the top.
- Update `compute()` to pass `intern` through to `compute_field_stats()`.
- After the numeric cardinality classification block (after line 268), add:

```cpp
        // Numeric format detection
        std::string field_name = intern.resolve(field_id);
        fd.num_format = NumericFormatDetector::detect(
            fd.num_min, fd.num_max, fd.is_integer,
            number_count, field_name);
```

**Step 4: Update main.cpp call site**

In `src/main.cpp`, change `sc.compute(reg)` to `sc.compute(reg, intern_table)`.

**Step 5: Write integration tests**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
// --- FR-3: Numeric format detection integration tests ---

TEST(StatisticsComputerTest, NumFormat_EpochSeconds) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"created_at"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 10; ++i) {
        owned.push_back(make_obs({{"created_at", 1700000000 + i * 1000}}));
    }
    set_ptrs(rt, owned);
    rt.count = 10;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("created_at"));
    EXPECT_EQ(fd.num_format, "epoch_seconds");
}

TEST(StatisticsComputerTest, NumFormat_PercentageFraction) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"rate"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 20; ++i) {
        owned.push_back(make_obs({{"rate", i * 0.05}}));
    }
    set_ptrs(rt, owned);
    rt.count = 20;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("rate"));
    EXPECT_EQ(fd.num_format, "percentage_fraction");
}

TEST(StatisticsComputerTest, NumFormat_Port) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"port"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"port", 80}}),
        make_obs({{"port", 443}}),
        make_obs({{"port", 8080}}),
        make_obs({{"port", 3000}})
    };
    set_ptrs(rt, owned);
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("port"));
    EXPECT_EQ(fd.num_format, "port");
}

TEST(StatisticsComputerTest, NumFormat_NoDetection_GenericIntegers) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"count"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 50; ++i) {
        owned.push_back(make_obs({{"count", i * 10}}));
    }
    set_ptrs(rt, owned);
    rt.count = 50;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("count"));
    EXPECT_TRUE(fd.num_format.empty());
}
```

**Step 6: Fix existing tests that call `compute()` without intern table**

All existing calls to `sc.compute(reg)` in `statistics_test.cpp` must be updated to `sc.compute(reg, g_intern)`. The `g_intern` is already declared at test file scope. Use find-and-replace: `sc.compute(reg)` → `sc.compute(reg, g_intern)`.

**Step 7: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (existing + new).

**Step 8: Commit**

```bash
git add -A
git commit -m "feat: wire NumericFormatDetector into statistics pipeline"
```

---

## Task 4: Serialize Numeric Format in Both Output Formats

Add `num_format` to autoschema output and `format` annotation to JSON Schema output.

**Files:**
- Modify: `src/output/serializer.cpp` (emit `num_format` field)
- Modify: `src/output/json_schema_serializer.cpp` (emit `format` for epoch types)
- Add tests to: `tests/output/serializer_test.cpp` or `tests/e2e/` (E2E test)

**Step 1: Add num_format to autoschema serializer**

In `src/output/serializer.cpp`, after the `num_cardinality` emission (around line 185), add:

```cpp
        if (!fd.num_format.empty()) {
            field["num_format"] = fd.num_format;
        }
```

**Step 2: Add format to JSON Schema serializer for epoch types**

In `src/output/json_schema_serializer.cpp`, in the `integer` and `number` branches of `primitive_to_schema()`:

For the `integer` branch (after `schema["maximum"]`):
```cpp
            if (fd.num_format == "epoch_seconds" || fd.num_format == "epoch_millis") {
                schema["format"] = "date-time";
                schema["x-autoschema-encoding"] = fd.num_format;
            }
```

For the `number` branch (after `schema["maximum"]`):
```cpp
            if (fd.num_format == "epoch_seconds" || fd.num_format == "epoch_millis") {
                schema["format"] = "date-time";
                schema["x-autoschema-encoding"] = fd.num_format;
            }
```

**Step 3: Write E2E test**

Add to the E2E test file (use the `TEST(EndToEndTest, ...)` pattern):

```cpp
TEST(EndToEndTest, NumericFormatDetection) {
    // Create temp file with epoch timestamps
    auto tmp = create_temp_file(R"([
        {"created_at": 1700000000, "rate": 0.5, "port": 8080, "count": 42},
        {"created_at": 1700001000, "rate": 0.75, "port": 443, "count": 100},
        {"created_at": 1700002000, "rate": 0.25, "port": 80, "count": 200}
    ])");

    auto result = run_autoschema(tmp);
    ASSERT_EQ(result.exit_code, 0);

    auto j = nlohmann::json::parse(result.stdout_str);
    const auto& fields = j["types"][0]["fields"];

    // created_at should be epoch_seconds
    EXPECT_EQ(fields["created_at"]["num_format"], "epoch_seconds");

    // rate should be percentage_fraction
    EXPECT_EQ(fields["rate"]["num_format"], "percentage_fraction");

    // port should be detected as port
    EXPECT_EQ(fields["port"]["num_format"], "port");

    // count should have no format
    EXPECT_FALSE(fields["count"].contains("num_format"));
}
```

**Step 4: Run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 5: Commit**

```bash
git add -A
git commit -m "feat: serialize numeric format in autoschema and JSON Schema output"
```

---

## Task 5: Reservoir Sampling for Percentiles

Add approximate percentile statistics (p50, p95, p99) using reservoir sampling with fixed 1000-element buffer.

**Files:**
- Modify: `src/analysis/field_descriptor.h` (add percentile fields)
- Modify: `src/analysis/statistics.cpp` (add reservoir sampling in accumulation loop, percentile computation post-loop)
- Modify: `src/output/serializer.cpp` (emit percentiles)
- Add tests to: `tests/analysis/statistics_test.cpp`

**Step 1: Add percentile fields to FieldDescriptor**

In `src/analysis/field_descriptor.h`, after the `num_format` line, add:

```cpp
    double p50 = 0.0;               // 50th percentile (median), approximate
    double p95 = 0.0;               // 95th percentile, approximate
    double p99 = 0.0;               // 99th percentile, approximate
    bool has_percentiles = false;    // true when enough observations for percentiles
```

**Step 2: Add reservoir sampling to statistics.cpp**

In the accumulators section (around line 76), add:

```cpp
    // Reservoir sampling for percentiles (size 1000)
    static constexpr size_t RESERVOIR_SIZE = 1000;
    std::vector<double> reservoir;
    reservoir.reserve(RESERVOIR_SIZE);
    size_t reservoir_count = 0; // total numbers seen (for sampling)
```

In the number observation block (after `welford_m2 += delta * delta2;`, around line 116), add reservoir sampling:

```cpp
            // Reservoir sampling
            reservoir_count++;
            if (reservoir.size() < RESERVOIR_SIZE) {
                reservoir.push_back(v);
            } else {
                // Vitter's algorithm R: replace with probability RESERVOIR_SIZE/reservoir_count
                // Use a simple modular hash for deterministic, fast sampling
                size_t j = reservoir_count % (reservoir_count); // placeholder — see implementation note
                // Use proper random replacement:
                // For deterministic results, use a simple LCG seeded with reservoir_count
                size_t idx = (reservoir_count * 2654435761ULL) % reservoir_count;
                if (idx < RESERVOIR_SIZE) {
                    reservoir[idx] = v;
                }
            }
```

Actually, for simplicity and determinism (important for tests), use a simple approach: keep all values if <= 1000, otherwise use modular reservoir sampling with a multiplicative hash.

**Cleaner reservoir implementation:**

```cpp
            // Reservoir sampling (Algorithm R)
            if (reservoir.size() < RESERVOIR_SIZE) {
                reservoir.push_back(v);
            } else {
                // Replace element at pseudo-random index with decreasing probability
                // Using multiplicative hash for deterministic, well-distributed selection
                size_t hash = static_cast<size_t>(reservoir_count) * 2654435761ULL;
                size_t j = hash % reservoir_count;
                if (j < RESERVOIR_SIZE) {
                    reservoir[j % RESERVOIR_SIZE] = v;
                }
            }
            reservoir_count++;
```

In the post-loop section (after numeric format detection), add:

```cpp
        // Percentile computation from reservoir
        if (!reservoir.empty()) {
            std::sort(reservoir.begin(), reservoir.end());
            size_t n = reservoir.size();
            fd.has_percentiles = true;
            fd.p50 = reservoir[n / 2];
            fd.p95 = reservoir[std::min(n - 1, static_cast<size_t>(n * 0.95))];
            fd.p99 = reservoir[std::min(n - 1, static_cast<size_t>(n * 0.99))];
        }
```

**Step 3: Serialize percentiles**

In `src/output/serializer.cpp`, after `num_format` emission, add:

```cpp
        if (fd.has_percentiles) {
            if (fd.is_integer) {
                field["p50"] = static_cast<int64_t>(fd.p50);
                field["p95"] = static_cast<int64_t>(fd.p95);
                field["p99"] = static_cast<int64_t>(fd.p99);
            } else {
                field["p50"] = fd.p50;
                field["p95"] = fd.p95;
                field["p99"] = fd.p99;
            }
        }
```

**Step 4: Write percentile tests**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
// --- FR-3: Percentile tests ---

TEST(StatisticsComputerTest, Percentiles_SortedInput) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 1; i <= 100; ++i) {
        owned.push_back(make_obs({{"val", i}}));
    }
    set_ptrs(rt, owned);
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_TRUE(fd.has_percentiles);
    // With 100 sorted values, p50 = value at index 50
    EXPECT_NEAR(fd.p50, 50.0, 2.0);  // approximate
    EXPECT_NEAR(fd.p95, 95.0, 3.0);
    EXPECT_NEAR(fd.p99, 99.0, 2.0);
}

TEST(StatisticsComputerTest, Percentiles_SmallDataset) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 10}}),
        make_obs({{"val", 20}}),
        make_obs({{"val", 30}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_TRUE(fd.has_percentiles);
    // With 3 values [10, 20, 30]: p50=20, p95=30, p99=30
    EXPECT_DOUBLE_EQ(fd.p50, 20.0);
    EXPECT_DOUBLE_EQ(fd.p99, 30.0);
}

TEST(StatisticsComputerTest, Percentiles_FloatValues) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"score"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 1000; ++i) {
        owned.push_back(make_obs({{"score", i * 0.1}}));
    }
    set_ptrs(rt, owned);
    rt.count = 1000;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg, g_intern), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("score"));
    EXPECT_TRUE(fd.has_percentiles);
    EXPECT_NEAR(fd.p50, 50.0, 1.0);
    EXPECT_NEAR(fd.p95, 95.0, 1.0);
    EXPECT_NEAR(fd.p99, 99.0, 1.0);
}
```

**Step 5: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 6: Commit**

```bash
git add -A
git commit -m "feat: add approximate percentile statistics via reservoir sampling"
```

---

## Task 6: Update Golden Files

Regenerate all 12 golden expected files. New fields added: `num_format` (on numeric fields with detected format), `p50`/`p95`/`p99` (on all numeric fields), and `has_percentiles` is internal only.

**Files:**
- Modify: All 12 files in `test_data/expected/`

**Step 1: Regenerate golden files**

For each input file, run autoschema and capture output:

```bash
for f in test_data/*.json test_data/*.ndjson; do
    base=$(basename "$f" | sed 's/\.[^.]*$//')
    expected="test_data/expected/${base}.expected.json"
    if [ -f "$expected" ]; then
        ./build/autoschema "$f" > "$expected"
    fi
done
```

**Step 2: Diff golden files to verify only new fields differ**

```bash
git diff test_data/expected/ | head -100
```

Verify: only new fields (`num_format`, `p50`, `p95`, `p99`) appear in the diff. No existing values changed.

**Step 3: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass including golden-file tests.

**Step 4: Commit**

```bash
git add test_data/expected/
git commit -m "test: regenerate golden files with numeric format and percentile fields"
```

---

## Task 7: Performance Verification

Verify no performance regression against the <2s budget and <20ms added budget for numeric analysis.

**Files:** None modified.

**Step 1: Build Release**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
```

**Step 2: Run benchmark**

```bash
taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
```

Run 3 times. Record the stats phase time specifically — the delta should be <20ms compared to the baseline.

**Step 3: Compare with master baseline**

```bash
git stash
git checkout master
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
git checkout -
git stash pop
```

Expected: FR-3 branch within 20ms of master for the stats phase, total under 2s.

**Step 4: Commit performance results in history entry (no code changes)**

No commit needed — results recorded in orchestration state.

---

## Summary

| Task | Deliverable | New Tests | Files Modified |
|------|------------|-----------|----------------|
| 1 | NumericFormatDetector tests | ~20 | 1 new test file, CMakeLists.txt |
| 2 | NumericFormatDetector implementation | 0 (from task 1) | 2 new source files |
| 3 | Wire into statistics pipeline | ~4 | field_descriptor.h, statistics.h/.cpp, main.cpp, statistics_test.cpp |
| 4 | Serialize in both formats | ~1 E2E | serializer.cpp, json_schema_serializer.cpp |
| 5 | Reservoir sampling percentiles | ~3 | field_descriptor.h, statistics.cpp, serializer.cpp |
| 6 | Golden file updates | 0 (existing pass) | 12 golden files |
| 7 | Performance verification | 0 | None |

**Total: ~28 new tests, 4 new files, ~8 modified files**
