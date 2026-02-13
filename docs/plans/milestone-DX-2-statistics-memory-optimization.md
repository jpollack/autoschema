# DX-2: Statistics Memory Optimization Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Eliminate double string storage in `statistics.cpp` by replacing `all_strings` vector + `unique_strings` set with a single `std::map<std::string, size_t>` counting map, and change `CardinalityClassifier::classify()` to accept raw counts instead of a `std::set`.

**Architecture:** The string collection inner loop replaces two containers (vector push + set insert) with one map insertion (`string_counts[s]++`). Post-loop code extracts unique keys for format detection, iterates the map directly for value distribution, and passes `string_counts.size()` to the simplified cardinality classifier. Net memory reduction: eliminates the `all_strings` vector (which duplicated every string value) and the `unique_strings` set (whose data is now in the map).

**Tech Stack:** C++20, no new dependencies. Only standard library containers.

---

### Task 1: Change CardinalityClassifier::classify() to accept size_t counts

**Files:**
- Modify: `src/analysis/cardinality_classifier.h`
- Modify: `src/analysis/cardinality_classifier.cpp`
- Modify: `tests/analysis/cardinality_classifier_test.cpp`

**Step 1: Write the failing test**

In `tests/analysis/cardinality_classifier_test.cpp`, add a test that calls the new signature:

```cpp
TEST(CardinalityClassifierTest, CountBasedClassify) {
    // Same as Categorical test but using count-based API
    EXPECT_EQ(CardinalityClassifier::classify(3, 100), Cardinality::categorical);
    EXPECT_EQ(CardinalityClassifier::classify(0, 0), Cardinality::empty);
    EXPECT_EQ(CardinalityClassifier::classify(1, 50), Cardinality::constant);
    EXPECT_EQ(CardinalityClassifier::classify(5, 5), Cardinality::unique);
    EXPECT_EQ(CardinalityClassifier::classify(30, 50), Cardinality::freeform);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R CardinalityClassifierTest.CountBasedClassify --output-on-failure`
Expected: FAIL — no overload of `classify` accepting `size_t, size_t`.

**Step 3: Write the implementation**

In `src/analysis/cardinality_classifier.h`, change the `classify` signature from:

```cpp
    static Cardinality classify(const std::set<std::string>& values,
                                 size_t total_count,
                                 size_t max_cardinality = 50,
                                 double categorical_ratio = 0.05);
```

To:

```cpp
    static Cardinality classify(size_t unique_count,
                                 size_t total_count,
                                 size_t max_cardinality = 50,
                                 double categorical_ratio = 0.05);
```

Remove `#include <set>` and `#include <string>` from the header (only `<cstddef>` is needed now).

In `src/analysis/cardinality_classifier.cpp`, change the implementation from:

```cpp
Cardinality CardinalityClassifier::classify(const std::set<std::string>& values,
                                             size_t total_count,
                                             size_t max_cardinality,
                                             double categorical_ratio) {
    size_t cardinality = values.size();
```

To:

```cpp
Cardinality CardinalityClassifier::classify(size_t unique_count,
                                             size_t total_count,
                                             size_t max_cardinality,
                                             double categorical_ratio) {
    size_t cardinality = unique_count;
```

No other changes needed in the function body — the rest already uses `cardinality` (a local variable) and `total_count`, never `values` directly.

**Step 4: Update existing cardinality tests**

The existing tests pass `std::set<std::string>` objects to `classify`. Update every call site from `classify(values, N)` to `classify(values.size(), N)` and similarly for the overloads. The `values` variables remain as local set constructions — just call `.size()` on them. Specifically, change every `CardinalityClassifier::classify(values, ...)` to `CardinalityClassifier::classify(values.size(), ...)`.

The full updated test file should be:

```cpp
// tests/analysis/cardinality_classifier_test.cpp
#include <gtest/gtest.h>
#include "analysis/cardinality_classifier.h"
#include <set>
#include <string>

using autoschema::CardinalityClassifier;
using autoschema::Cardinality;

TEST(CardinalityClassifierTest, EmptyValues) {
    EXPECT_EQ(CardinalityClassifier::classify(0, 0), Cardinality::empty);
}

TEST(CardinalityClassifierTest, ConstantField) {
    EXPECT_EQ(CardinalityClassifier::classify(1, 100), Cardinality::constant);
}

TEST(CardinalityClassifierTest, UniqueIdentifier) {
    EXPECT_EQ(CardinalityClassifier::classify(5, 5), Cardinality::unique);
}

TEST(CardinalityClassifierTest, Categorical) {
    EXPECT_EQ(CardinalityClassifier::classify(3, 100), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, Freeform) {
    EXPECT_EQ(CardinalityClassifier::classify(30, 50), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, HighCardinalityButLowRatio) {
    EXPECT_EQ(CardinalityClassifier::classify(40, 1000), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, OverFiftyUniqueValues) {
    EXPECT_EQ(CardinalityClassifier::classify(51, 5000), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesSmallDataset) {
    EXPECT_EQ(CardinalityClassifier::classify(2, 4), Cardinality::freeform);
}

TEST(CardinalityClassifierTest, TwoValuesMediumDataset) {
    EXPECT_EQ(CardinalityClassifier::classify(2, 100), Cardinality::categorical);
}

TEST(CardinalityClassifierTest, CustomThreshold) {
    // Default threshold (50): 6 unique, ratio 6/200=0.03 < 0.05, cardinality 6 <= 50 → categorical
    EXPECT_EQ(CardinalityClassifier::classify(6, 200),
              Cardinality::categorical);
    // Custom threshold (5): 6 unique > 5 → freeform
    EXPECT_EQ(CardinalityClassifier::classify(6, 200, 5),
              Cardinality::freeform);
}

TEST(CardinalityClassifierTest, CountBasedClassify) {
    // Verify same behavior using count-based API directly
    EXPECT_EQ(CardinalityClassifier::classify(3, 100), Cardinality::categorical);
    EXPECT_EQ(CardinalityClassifier::classify(0, 0), Cardinality::empty);
    EXPECT_EQ(CardinalityClassifier::classify(1, 50), Cardinality::constant);
    EXPECT_EQ(CardinalityClassifier::classify(5, 5), Cardinality::unique);
    EXPECT_EQ(CardinalityClassifier::classify(30, 50), Cardinality::freeform);
}
```

**Step 5: Build and run all cardinality tests**

Run: `cmake --build build && ctest --test-dir build -R CardinalityClassifierTest --output-on-failure`
Expected: All 11 tests pass.

**Step 6: Commit**

```bash
git add src/analysis/cardinality_classifier.h src/analysis/cardinality_classifier.cpp tests/analysis/cardinality_classifier_test.cpp
git commit -m "refactor(cardinality): accept size_t counts instead of set"
```

---

### Task 2: Replace double string storage with counting map in statistics.cpp

**Files:**
- Modify: `src/analysis/statistics.cpp`

**Step 1: Replace accumulators in statistics.cpp**

In `src/analysis/statistics.cpp`, make these changes:

1. Remove `#include <set>` (no longer needed for unique_strings; `unique_nums` still uses `std::set<double>` but that comes from `<set>` which is already included — actually we still need it for `unique_nums`). Keep `#include <set>`.

2. Replace the string accumulator declarations (lines 40-41):

From:
```cpp
    std::set<std::string> unique_strings;
    std::vector<std::string> all_strings;
```

To:
```cpp
    std::map<std::string, size_t> string_counts;
```

3. In the inner loop string branch (lines 76-78), replace:

From:
```cpp
            const std::string& s = val.get_ref<const std::string&>();
            all_strings.push_back(s);
            unique_strings.insert(s);
```

To:
```cpp
            const std::string& s = val.get_ref<const std::string&>();
            string_counts[s]++;
```

4. In the post-loop string stats section (starting at line 183), replace:

From:
```cpp
        fd.unique_values = unique_strings.size();
```

To:
```cpp
        fd.unique_values = string_counts.size();
```

5. Replace the format detection call (line 189):

From:
```cpp
        fd.format = StringFormatDetector::detect(all_strings);
```

To:
```cpp
        // Build unique keys vector for format detection — if all unique values
        // match a format, all duplicates trivially match too.
        std::vector<std::string> unique_strings_vec;
        unique_strings_vec.reserve(string_counts.size());
        for (const auto& [s, _] : string_counts) {
            unique_strings_vec.push_back(s);
        }
        fd.format = StringFormatDetector::detect(unique_strings_vec);
```

6. Replace the cardinality classification call (lines 191-192):

From:
```cpp
        Cardinality card = CardinalityClassifier::classify(
            unique_strings, string_count, cardinality_threshold_, categorical_ratio_);
```

To:
```cpp
        Cardinality card = CardinalityClassifier::classify(
            string_counts.size(), string_count, cardinality_threshold_, categorical_ratio_);
```

7. Replace the value distribution computation (lines 194-203):

From:
```cpp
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
```

To:
```cpp
        if (card == Cardinality::constant || card == Cardinality::categorical) {
            for (const auto& [val, cnt] : string_counts) {
                fd.value_distribution[val] =
                    static_cast<double>(cnt) / static_cast<double>(string_count);
            }
        }
```

8. Replace the sample values section (lines 205-209):

From:
```cpp
        size_t samples_to_take = std::min(unique_strings.size(), sample_count_);
        auto it = unique_strings.begin();
        for (size_t i = 0; i < samples_to_take; ++i, ++it) {
            fd.sample_values.push_back(*it);
        }
```

To:
```cpp
        size_t samples_to_take = std::min(string_counts.size(), sample_count_);
        fd.sample_values.reserve(samples_to_take);
        auto it = string_counts.begin();
        for (size_t i = 0; i < samples_to_take; ++i, ++it) {
            fd.sample_values.push_back(it->first);
        }
```

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All 400 tests pass with identical output. This is a refactor — no behavioral changes.

**Step 3: Commit**

```bash
git add src/analysis/statistics.cpp
git commit -m "refactor(stats): replace double string storage with counting map"
```

---

### Task 3: Add test verifying format detection with repeated values

**Files:**
- Modify: `tests/analysis/statistics_test.cpp`

**Step 1: Write the new test**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, FormatDetection_RepeatedUUIDs) {
    // Verify that format detection works correctly when the same UUID
    // appears many times — the counting map optimization passes only
    // unique values to the format detector.
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = {"id"};
    std::string uuid = "550e8400-e29b-41d4-a716-446655440000";
    for (int i = 0; i < 100; ++i) {
        rt.objects.push_back(make_obs({"id"}, {{"id", uuid}}));
    }
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at("id");
    EXPECT_EQ(fd.format, "uuid") << "Should detect UUID format even with 100 identical values";
    EXPECT_EQ(fd.unique_values, 1u);
    EXPECT_EQ(fd.count, 100u);
}
```

**Step 2: Build and run the test**

Run: `cmake --build build && ctest --test-dir build -R StatisticsComputerTest.FormatDetection_RepeatedUUIDs --output-on-failure`
Expected: PASS — format detection works correctly with the counting map optimization.

**Step 3: Commit**

```bash
git add tests/analysis/statistics_test.cpp
git commit -m "test: verify format detection with repeated values after map optimization"
```

---

### Task 4: Run full test suite and verify behavioral equivalence

**Files:** None (verification only)

**Step 1: Clean build and full test run**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (400 existing + 1 new = 401). No regressions. All E2E golden-file tests produce identical output.

**Step 2: Verify the optimization is correct by inspection**

Run: `grep -n "all_strings\|unique_strings" src/analysis/statistics.cpp`
Expected: Zero matches — both containers have been eliminated.

Run: `grep -n "string_counts" src/analysis/statistics.cpp`
Expected: Multiple matches showing the new counting map.

**Step 3: No commit needed — this is verification only.**

---

## Completion Checklist

- [ ] `src/analysis/cardinality_classifier.h` accepts `size_t unique_count` instead of `const std::set<std::string>&`
- [ ] `src/analysis/cardinality_classifier.cpp` uses `unique_count` parameter directly
- [ ] `src/analysis/statistics.cpp` has no `all_strings` vector or `unique_strings` set
- [ ] `src/analysis/statistics.cpp` uses `std::map<std::string, size_t> string_counts` as sole string accumulator
- [ ] Format detection receives only unique string keys (not all string values)
- [ ] Value distribution computed directly from `string_counts` map (no re-counting)
- [ ] Sample values use `reserve()` before the loop
- [ ] All pre-existing tests pass with identical output (behavioral equivalence)
- [ ] New test verifies format detection with 100 repeated UUIDs
- [ ] No new dependencies added
