# Value-Refined Cluster Confidence Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** When value-based refinement splits a Jaccard cluster into sub-clusters, preserve confidence=1.0 instead of overwriting with misleading Jaccard inter-cluster distance.

**Architecture:** Add a `confidence_is_set` flag to `TypeCluster`. Set it in `refine_by_values()` after splitting. Skip flagged clusters in the confidence computation loop in `variant_detector.cpp`.

**Tech Stack:** C++20, GoogleTest, nlohmann/json

---

## Background

In `variant_detector.cpp`, after Jaccard clustering and value refinement, there is a confidence computation loop (lines 65-79) that computes confidence as `min_distance / threshold_distance` using Jaccard distance between clusters. Value-refined sub-clusters have nearly identical field unions (they came from the same Jaccard cluster), so their inter-cluster Jaccard distance ≈ 0, producing confidence ≈ 0. But value discrimination (splitting by a `status` field) is a clean, high-confidence signal. The fix: mark value-refined sub-clusters with `confidence_is_set = true` and skip them in the confidence loop.

---

### Task 1: Write the failing test

**Files:**
- Modify: `tests/analysis/variant_detector_test.cpp`

**Step 1: Write the failing test**

Add a test that creates objects with identical field sets but disjoint `status` values (triggering value refinement, not discriminator detection). The test asserts that the resulting sub-clusters have `confidence == 1.0`.

Add this test at the end of the file, before the closing brace:

```cpp
TEST(VariantDetectorTest, ValueRefinedSubClustersHaveHighConfidence) {
    // Objects in one Jaccard cluster (identical field sets) but with a "status" field
    // that splits them via value refinement. Sub-clusters should get confidence 1.0,
    // NOT low confidence from Jaccard inter-cluster distance (which would be ~0
    // since field sets are identical).
    std::vector<ObjectObservation> objects = {
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Alice"}, {"start_date", "2024-01-01"}}),
        make_obs({"status", "name", "start_date"},
                 {{"status", "active"}, {"name", "Bob"}, {"start_date", "2024-02-01"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Charlie"}, {"end_date", "2024-03-01"}, {"reason", "resigned"}}),
        make_obs({"status", "name", "end_date", "reason"},
                 {{"status", "terminated"}, {"name", "Diana"}, {"end_date", "2024-04-01"}, {"reason", "fired"}}),
    };

    VariantDetector vd(0.8);
    auto clusters = vd.detect_variants(objects);
    // Value refinement should split into 2 sub-clusters
    ASSERT_EQ(clusters.size(), 2u);
    for (const auto& c : clusters) {
        EXPECT_DOUBLE_EQ(c.confidence, 1.0)
            << "Value-refined sub-clusters should have confidence 1.0, not low Jaccard distance";
    }
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="VariantDetectorTest.ValueRefinedSubClustersHaveHighConfidence"`
Expected: FAIL — confidence will be close to 0.0 because Jaccard distance between identical field sets ≈ 0.

---

### Task 2: Add `confidence_is_set` flag to TypeCluster

**Files:**
- Modify: `src/analysis/type_cluster.h` (line 23)

**Step 3: Add the flag**

Change line 23 from:

```cpp
    double confidence = 1.0;  // 1.0 = high confidence (discriminator), lower for Jaccard
```

to:

```cpp
    double confidence = 1.0;  // 1.0 = high confidence (discriminator), lower for Jaccard
    bool confidence_is_set = false;  // true = confidence was explicitly set (e.g., value refinement)
```

**Step 4: Run tests to verify nothing breaks**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All existing tests pass. The new test from Task 1 still fails (confidence_is_set not yet used).

---

### Task 3: Set confidence in refine_by_values after splitting

**Files:**
- Modify: `src/analysis/value_refinement.cpp` (line 56, inside the split loop)

**Step 5: Set confidence and flag on value-refined sub-clusters**

In `value_refinement.cpp`, in the loop that creates sub-clusters after a successful split (lines 52-57), add two lines after `tc.compute_field_union()`:

Change lines 51-57 from:

```cpp
            std::vector<TypeCluster> result;
            for (auto& [val, obs_list] : partitions) {
                TypeCluster tc;
                tc.objects = std::move(obs_list);
                tc.compute_field_union();
                result.push_back(std::move(tc));
            }
```

to:

```cpp
            std::vector<TypeCluster> result;
            for (auto& [val, obs_list] : partitions) {
                TypeCluster tc;
                tc.objects = std::move(obs_list);
                tc.compute_field_union();
                tc.confidence = 1.0;
                tc.confidence_is_set = true;
                result.push_back(std::move(tc));
            }
```

**Step 6: Run tests to verify**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: The new test still fails — `confidence_is_set` is set but the confidence loop in `variant_detector.cpp` still overwrites it.

---

### Task 4: Skip confidence-set clusters in variant_detector.cpp

**Files:**
- Modify: `src/analysis/variant_detector.cpp` (line 65, confidence computation loop)

**Step 7: Skip clusters with confidence_is_set in the confidence loop**

In `variant_detector.cpp`, change the confidence computation loop (lines 65-79) to skip clusters that already have confidence set:

Change lines 65-79 from:

```cpp
        for (size_t i = 0; i < refined.size(); ++i) {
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
```

to:

```cpp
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
```

**Step 8: Run tests to verify all pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests pass, including the new `ValueRefinedSubClustersHaveHighConfidence` test.

**Step 9: Commit**

```bash
git add src/analysis/type_cluster.h src/analysis/value_refinement.cpp src/analysis/variant_detector.cpp tests/analysis/variant_detector_test.cpp
git commit -m "fix: preserve confidence=1.0 for value-refined cluster sub-splits"
```

---

### Task 5: Verify E2E golden files are unaffected

**Files:**
- Read: `test_data/expected/*.expected.json`

**Step 10: Run the full E2E test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All 348+ tests pass. No golden file changes needed (confidence is omitted when 1.0, and no existing E2E test triggers the value-refinement path with sub-optimal confidence).

---

## Completion Checklist

- [ ] `TypeCluster.confidence_is_set` flag added to `src/analysis/type_cluster.h`
- [ ] `refine_by_values()` sets `confidence = 1.0` and `confidence_is_set = true` on sub-clusters
- [ ] `variant_detector.cpp` confidence loop skips clusters with `confidence_is_set == true`
- [ ] New test `ValueRefinedSubClustersHaveHighConfidence` passes
- [ ] All existing tests pass (348+)
- [ ] No E2E golden file changes needed
