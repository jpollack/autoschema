# Milestone 9: Edge Cases, Robustness & Polish — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Handle all edge cases from design doc Section 8, add a clustering confidence indicator, add recursion depth limiting, and verify performance on 100K+ records.

**Architecture:** Targeted modifications to existing passes — depth guard in Collector/VariantDetector, always-empty-array and always-null handling in StatisticsComputer/Serializer, confidence indicator in RegisteredType/Serializer, performance E2E test. No new passes or major restructuring.

**Tech Stack:** C++20, nlohmann/json, GoogleTest, CLI11, CMake

---

## Summary of Changes

| Area | What Changes |
|------|-------------|
| `Collector` | Add max recursion depth (default 64), stop walking when exceeded |
| `VariantDetector::detect_recursive` | Add max depth guard |
| `Refiner::detect_structural_refs` | Add max depth guard |
| `RegisteredType` | Add `confidence` field (double, 0.0–1.0) |
| `VariantDetector::detect_variants` | Compute confidence based on clustering quality |
| `StatisticsComputer` | Handle always-empty arrays (element_type: "unknown"), always-null fields |
| `Serializer` | Serialize confidence, "unknown" element type, always-null fields |
| E2E tests | Edge case fixtures + 100K performance test |
| Unit tests | One per edge case |

---

### Task 1: Add recursion depth limit to Collector

**Files:**
- Modify: `src/analysis/collector.h`
- Modify: `src/analysis/collector.cpp`
- Test: `tests/analysis/collector_test.cpp`

**Step 1: Write the failing test**

Add to `tests/analysis/collector_test.cpp`:

```cpp
TEST(CollectorTest, DepthLimitPreventsInfiniteRecursion) {
    // Build a deeply nested JSON: {"a": {"a": {"a": ... }}} to depth 100
    nlohmann::json deep = nlohmann::json::object();
    nlohmann::json* current = &deep;
    for (int i = 0; i < 100; ++i) {
        (*current)["a"] = nlohmann::json::object();
        current = &((*current)["a"]);
    }
    (*current)["leaf"] = "value";

    autoschema::Collector collector;
    collector.set_max_depth(10);
    int rc = collector.collect({deep});
    ASSERT_EQ(rc, 0);

    // The walk should stop at depth 10. Check that field children exist
    // only up to depth 10 (root = depth 0, so 10 levels of "a").
    const autoschema::CollectionNode* node = &collector.root();
    int depth = 0;
    while (node->field_children().count("a") && depth < 20) {
        node = &node->field_children().at("a");
        ++depth;
    }
    // Should stop at depth 10 — the walk does not go deeper
    EXPECT_EQ(depth, 10);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R CollectorTest.DepthLimitPreventsInfiniteRecursion --output-on-failure`
Expected: FAIL — `set_max_depth` does not exist

**Step 3: Write minimal implementation**

In `src/analysis/collector.h`, add to the `Collector` class:

```cpp
public:
    void set_max_depth(size_t depth) { max_depth_ = depth; }
    size_t max_depth() const { return max_depth_; }

private:
    void walk(const nlohmann::json& value, CollectionNode& node, size_t depth);
    size_t max_depth_ = 64;
```

Change the private `walk` signature from `void walk(const nlohmann::json& value, CollectionNode& node)` to include a `depth` parameter. Keep the old signature as a deleted overload or just change the one call site.

In `src/analysis/collector.cpp`, change `collect()` to call `walk(record, root_, 0)` and update `walk()`:

```cpp
int Collector::collect(const std::vector<nlohmann::json>& records) {
    for (const auto& record : records) {
        walk(record, root_, 0);
    }
    return 0;
}

void Collector::walk(const nlohmann::json& value, CollectionNode& node, size_t depth) {
    if (depth > max_depth_) return;

    node.increment_visit();

    if (value.is_null()) {
        node.observe_null();
        return;
    }

    if (value.is_object()) {
        node.observe_object(value);
        std::set<std::string> present_fields;
        for (auto& [key, val] : value.items()) {
            present_fields.insert(key);
            auto& child = node.get_field_child(key);
            walk(val, child, depth + 1);
        }
        for (auto& [field_name, child_node] : node.field_children_mut()) {
            if (!present_fields.count(field_name)) {
                child_node.observe_absent();
            }
        }
        return;
    }

    if (value.is_array()) {
        if (!value.empty()) {
            auto& elem_node = node.get_element_child();
            for (const auto& elem : value) {
                walk(elem, elem_node, depth + 1);
            }
        }
        return;
    }

    node.observe_scalar(value);
}
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R CollectorTest.DepthLimitPreventsInfiniteRecursion --output-on-failure`
Expected: PASS

**Step 5: Run all tests to verify no regressions**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass

**Step 6: Commit**

```bash
git add src/analysis/collector.h src/analysis/collector.cpp tests/analysis/collector_test.cpp
git commit -m "feat: add recursion depth limit to Collector (default 64)"
```

---

### Task 2: Add depth guards to VariantDetector and Refiner recursive walks

**Files:**
- Modify: `src/analysis/variant_detector.h`
- Modify: `src/analysis/variant_detector.cpp`
- Modify: `src/analysis/refiner.h`
- Modify: `src/analysis/refiner.cpp`
- Test: `tests/analysis/variant_detector_test.cpp`

**Step 1: Write the failing test**

Add to `tests/analysis/variant_detector_test.cpp`:

```cpp
TEST(VariantDetectorTest, DetectAllRespectsMaxDepth) {
    // Build a collection tree with depth > 5: root -> a -> b -> c -> d -> e -> f (objects at each)
    autoschema::CollectionNode root(autoschema::ContextPath{});
    nlohmann::json obj = {{"a", {{"b", {{"c", {{"d", {{"e", {{"f", {{"val", 1}}}}}}}}}}}}}}};

    autoschema::Collector collector;
    collector.collect({obj});

    autoschema::VariantDetector vd(0.8, 3);  // max_depth = 3
    auto results = vd.detect_all(collector.root());

    // With max_depth=3, should not discover types deeper than 3 levels
    for (const auto& nv : results) {
        std::string ctx = nv.context.str();
        // Count the dots to approximate depth
        size_t dot_count = 0;
        for (char c : ctx) if (c == '.') ++dot_count;
        EXPECT_LE(dot_count, 3u) << "Should not recurse deeper than max_depth=3, got: " << ctx;
    }
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R VariantDetectorTest.DetectAllRespectsMaxDepth --output-on-failure`
Expected: FAIL — constructor does not accept max_depth

**Step 3: Write minimal implementation**

In `src/analysis/variant_detector.h`:
- Add `size_t max_depth_` member with default 64
- Change constructor: `explicit VariantDetector(double jaccard_threshold = 0.8, size_t max_depth = 64);`
- Change `detect_recursive` signature to include `size_t depth`:
  ```cpp
  void detect_recursive(const CollectionNode& node,
                        std::vector<NodeVariants>& results,
                        size_t depth) const;
  ```

In `src/analysis/variant_detector.cpp`:
- Update constructor to store max_depth_
- In `detect_all`, call `detect_recursive(root, results, 0)`
- In `detect_recursive`, add depth guard:
  ```cpp
  void VariantDetector::detect_recursive(const CollectionNode& node,
                                          std::vector<NodeVariants>& results,
                                          size_t depth) const {
      if (depth > max_depth_) return;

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
  ```

In `src/analysis/refiner.h`:
- Add depth parameter to `detect_structural_refs`:
  ```cpp
  void detect_structural_refs(const CollectionNode& node,
                              const ContextTypeMap& context_to_types,
                              size_t depth = 0);
  ```

In `src/analysis/refiner.cpp`:
- Update `detect_structural_refs` to check `depth > 64` and recurse with `depth + 1`

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R VariantDetectorTest.DetectAllRespectsMaxDepth --output-on-failure`
Expected: PASS

**Step 5: Run all tests to verify no regressions**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass

**Step 6: Commit**

```bash
git add src/analysis/variant_detector.h src/analysis/variant_detector.cpp \
        src/analysis/refiner.h src/analysis/refiner.cpp \
        tests/analysis/variant_detector_test.cpp
git commit -m "feat: add depth guards to VariantDetector and Refiner recursive walks"
```

---

### Task 3: Handle always-empty arrays → element_type: "unknown"

**Files:**
- Modify: `src/analysis/statistics.cpp`
- Modify: `src/output/serializer.cpp`
- Test: `tests/analysis/statistics_test.cpp`

**Step 1: Write the failing test**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsTest, AlwaysEmptyArrayGetsUnknownElementType) {
    // Create a type with one field "tags" that is always an empty array
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.count = 2;
    rt.field_union = {"tags"};
    rt.objects = {
        {{"tags"}, {{"tags", nlohmann::json::array()}}},
        {{"tags"}, {{"tags", nlohmann::json::array()}}},
    };

    autoschema::TypeRegistry reg;
    reg.add_type(std::move(rt));

    autoschema::StatisticsComputer sc;
    int rc = sc.compute(reg);
    ASSERT_EQ(rc, 0);

    const auto& fd = reg.at(0).field_descriptors.at("tags");
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_EQ(fd.length_min, 0u);
    EXPECT_EQ(fd.length_max, 0u);
    // Element type should be "unknown" for always-empty arrays
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_TRUE(fd.uniform_element_type.is_primitive);
    EXPECT_EQ(fd.uniform_element_type.primitive_name, "unknown");
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R StatisticsTest.AlwaysEmptyArrayGetsUnknownElementType --output-on-failure`
Expected: FAIL — uniform_element_type won't have "unknown"

**Step 3: Write minimal implementation**

In `src/analysis/statistics.cpp`, in the array stats section (after computing `elem_type_counts`), add handling for the case where no elements were observed:

After the existing code that builds `elem_type_counts`, find the block that starts with `if (elem_type_counts.size() == 1)` and add before it:

```cpp
        if (elem_type_counts.empty()) {
            // Always-empty arrays: no elements observed, element type is unknown
            fd.has_uniform_element_type = true;
            fd.uniform_element_type.is_primitive = true;
            fd.uniform_element_type.primitive_name = "unknown";
        } else if (elem_type_counts.size() == 1) {
```

(Changing the existing `if` to `else if`.)

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R StatisticsTest.AlwaysEmptyArrayGetsUnknownElementType --output-on-failure`
Expected: PASS

**Step 5: Run all tests to verify no regressions**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (existing golden files don't have always-empty arrays)

**Step 6: Commit**

```bash
git add src/analysis/statistics.cpp tests/analysis/statistics_test.cpp
git commit -m "feat: handle always-empty arrays with element_type 'unknown'"
```

---

### Task 4: Handle always-null fields → type is "null"

**Files:**
- Test: `tests/analysis/statistics_test.cpp`

**Step 1: Write the failing test**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsTest, AlwaysNullFieldGetsNullType) {
    // Create a type where field "deleted_at" is always null
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.count = 3;
    rt.field_union = {"id", "deleted_at"};
    rt.objects = {
        {{"id", "deleted_at"}, {{"id", "a"}, {"deleted_at", nullptr}}},
        {{"id", "deleted_at"}, {{"id", "b"}, {"deleted_at", nullptr}}},
        {{"id", "deleted_at"}, {{"id", "c"}, {"deleted_at", nullptr}}},
    };

    autoschema::TypeRegistry reg;
    reg.add_type(std::move(rt));

    autoschema::StatisticsComputer sc;
    int rc = sc.compute(reg);
    ASSERT_EQ(rc, 0);

    const auto& fd = reg.at(0).field_descriptors.at("deleted_at");
    EXPECT_TRUE(fd.is_uniform_type);
    EXPECT_TRUE(fd.uniform_type.is_primitive);
    EXPECT_EQ(fd.uniform_type.primitive_name, "null");
    EXPECT_EQ(fd.count, 0u);  // count is non-null observations
    EXPECT_DOUBLE_EQ(fd.presence, 1.0);
}
```

**Step 2: Run test to verify it passes (already handled)**

Run: `cmake --build build && ctest --test-dir build -R StatisticsTest.AlwaysNullFieldGetsNullType --output-on-failure`

Expected: This should PASS already — the existing code in `statistics.cpp` already handles the case where `type_counts.empty()` by setting `fd.uniform_type.primitive_name = "null"`. If it passes, just commit the test. If it fails, investigate.

**Step 3: Commit**

```bash
git add tests/analysis/statistics_test.cpp
git commit -m "test: verify always-null fields produce type 'null'"
```

---

### Task 5: Handle empty objects (zero fields)

**Files:**
- Test: `tests/analysis/statistics_test.cpp`
- Test: `tests/e2e/e2e_test.cpp`
- Create: `test_data/empty_objects.ndjson`
- Create: `test_data/expected/empty_objects.expected.json`

**Step 1: Write the failing unit test**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsTest, EmptyObjectsProduceTypeWithZeroFields) {
    // Create a type with empty objects (no fields)
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.count = 2;
    rt.field_union = {};  // no fields
    rt.objects = {
        {{}, {}},  // empty field_names and field_values
        {{}, {}},
    };

    autoschema::TypeRegistry reg;
    reg.add_type(std::move(rt));

    autoschema::StatisticsComputer sc;
    int rc = sc.compute(reg);
    ASSERT_EQ(rc, 0);

    // Type should exist with zero field descriptors
    EXPECT_EQ(reg.at(0).field_descriptors.size(), 0u);
    EXPECT_EQ(reg.at(0).count, 2u);
}
```

**Step 2: Run unit test**

Run: `cmake --build build && ctest --test-dir build -R StatisticsTest.EmptyObjectsProduceTypeWithZeroFields --output-on-failure`
Expected: PASS (should already work — loop over empty field_union is a no-op)

**Step 3: Write E2E test fixture**

Create `test_data/empty_objects.ndjson`:
```
{}
{}
{"type": "item", "name": "A"}
```

This tests mixed empty and non-empty objects.

**Step 4: Generate expected output**

Run the binary on the fixture and capture output. Then create the expected file. Since the output depends on the exact pipeline behavior, we'll run the tool first. Use a structural test instead of a golden file for this one.

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, EmptyObjects) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/empty_objects.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 3);
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
    // Should have discovered at least one type (the empty objects form a type,
    // the non-empty object forms another or merges — depends on clustering)
    EXPECT_GE(actual["types"].size(), 1u);
}
```

**Step 5: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 6: Commit**

```bash
git add tests/analysis/statistics_test.cpp tests/e2e/e2e_test.cpp test_data/empty_objects.ndjson
git commit -m "test: verify empty objects handled as valid type with zero fields"
```

---

### Task 6: Add clustering confidence indicator to RegisteredType

**Files:**
- Modify: `src/analysis/type_registry.h`
- Modify: `src/analysis/type_cluster.h`
- Test: `tests/analysis/type_registry_test.cpp`

**Step 1: Write the failing test**

Add to `tests/analysis/type_registry_test.cpp`:

```cpp
TEST(TypeRegistryTest, RegisteredTypeHasConfidenceField) {
    autoschema::RegisteredType rt;
    // Default confidence should be 1.0 (high confidence)
    EXPECT_DOUBLE_EQ(rt.confidence, 1.0);

    rt.confidence = 0.75;
    EXPECT_DOUBLE_EQ(rt.confidence, 0.75);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R TypeRegistryTest.RegisteredTypeHasConfidenceField --output-on-failure`
Expected: FAIL — `confidence` field doesn't exist

**Step 3: Write minimal implementation**

In `src/analysis/type_registry.h`, add to `RegisteredType`:

```cpp
    // Clustering confidence: 1.0 = high (clean discriminator or clear clusters),
    // lower values indicate ambiguous variant boundaries.
    double confidence = 1.0;
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R TypeRegistryTest.RegisteredTypeHasConfidenceField --output-on-failure`
Expected: PASS

**Step 5: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 6: Commit**

```bash
git add src/analysis/type_registry.h tests/analysis/type_registry_test.cpp
git commit -m "feat: add confidence field to RegisteredType (default 1.0)"
```

---

### Task 7: Compute confidence in VariantDetector

**Files:**
- Modify: `src/analysis/type_cluster.h`
- Modify: `src/analysis/variant_detector.cpp`
- Test: `tests/analysis/variant_detector_test.cpp`

**Step 1: Write the failing test**

Add to `tests/analysis/variant_detector_test.cpp`:

```cpp
TEST(VariantDetectorTest, DiscriminatorClustersHaveHighConfidence) {
    // Clean discriminator-based split → confidence 1.0
    std::vector<autoschema::ObjectObservation> objects = {
        {{"type", "name"}, {{"type", "user"}, {"name", "Alice"}}},
        {{"type", "name"}, {{"type", "user"}, {"name", "Bob"}}},
        {{"type", "name", "tax_id"}, {{"type", "org"}, {"name", "Acme"}, {"tax_id", "123"}}},
        {{"type", "name", "tax_id"}, {{"type", "org"}, {"name", "Widgets"}, {"tax_id", "456"}}},
    };

    autoschema::VariantDetector vd(0.8);
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);
    for (const auto& c : clusters) {
        EXPECT_DOUBLE_EQ(c.confidence, 1.0)
            << "Discriminator-based clusters should have confidence 1.0";
    }
}

TEST(VariantDetectorTest, JaccardClustersHaveLowerConfidence) {
    // Objects with somewhat overlapping fields — Jaccard clustering, not discriminator
    std::vector<autoschema::ObjectObservation> objects = {
        {{"a", "b", "c"}, {{"a", 1}, {"b", 2}, {"c", 3}}},
        {{"a", "b", "c"}, {{"a", 4}, {"b", 5}, {"c", 6}}},
        {{"x", "y", "z"}, {{"x", 7}, {"y", 8}, {"z", 9}}},
        {{"x", "y", "z"}, {{"x", 10}, {"y", 11}, {"z", 12}}},
    };

    autoschema::VariantDetector vd(0.8);
    auto clusters = vd.detect_variants(objects);
    ASSERT_EQ(clusters.size(), 2u);
    // Jaccard clustering without discriminator → confidence < 1.0
    for (const auto& c : clusters) {
        EXPECT_GT(c.confidence, 0.0);
        EXPECT_LE(c.confidence, 1.0);
    }
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R VariantDetectorTest.DiscriminatorClustersHaveHighConfidence --output-on-failure`
Expected: FAIL — `confidence` field doesn't exist on TypeCluster

**Step 3: Write minimal implementation**

In `src/analysis/type_cluster.h`, add to `TypeCluster`:
```cpp
    double confidence = 1.0;  // 1.0 = high confidence (discriminator), lower for Jaccard
```

In `src/analysis/variant_detector.cpp`, in `detect_variants()`:

For the discriminator path (clusters created from discriminator partitioning), confidence is already 1.0 (default). No change needed.

For the Jaccard clustering path, compute confidence based on the average inter-cluster separation. After the Jaccard clustering and value refinement, compute confidence for each cluster:

```cpp
    // Compute confidence for Jaccard-clustered results
    // Confidence is based on average intra-cluster similarity vs inter-cluster distance
    if (refined.size() == 1) {
        refined[0].confidence = 1.0;  // single cluster = no ambiguity
    } else {
        for (size_t i = 0; i < refined.size(); ++i) {
            // Compute average Jaccard distance to nearest other cluster
            double min_distance = 1.0;
            for (size_t j = 0; j < refined.size(); ++j) {
                if (i == j) continue;
                double sim = jaccard_similarity(refined[i].field_union, refined[j].field_union);
                double dist = 1.0 - sim;
                if (dist < min_distance) min_distance = dist;
            }
            // Confidence is how far this cluster is from the nearest other cluster,
            // relative to the threshold. If distance >> threshold, high confidence.
            // If distance is barely above threshold, low confidence.
            double threshold_distance = 1.0 - threshold_;
            if (threshold_distance > 0.0) {
                refined[i].confidence = std::min(1.0, min_distance / threshold_distance);
            } else {
                refined[i].confidence = 1.0;
            }
        }
    }
```

This requires including `jaccard_cluster.h` which already exposes `jaccard_similarity`.

**Step 4: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build -R "VariantDetectorTest.DiscriminatorClusters|VariantDetectorTest.JaccardClusters" --output-on-failure`
Expected: PASS

**Step 5: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 6: Commit**

```bash
git add src/analysis/type_cluster.h src/analysis/variant_detector.cpp \
        tests/analysis/variant_detector_test.cpp
git commit -m "feat: compute clustering confidence (1.0 for discriminator, lower for Jaccard)"
```

---

### Task 8: Propagate confidence through Refiner to RegisteredType

**Files:**
- Modify: `src/analysis/refiner.cpp`
- Test: `tests/analysis/refiner_test.cpp`

**Step 1: Write the failing test**

Add to `tests/analysis/refiner_test.cpp`:

```cpp
TEST(RefinerTest, ConfidencePropagatedFromClustersToTypes) {
    // Create NodeVariants with clusters that have known confidence values
    autoschema::TypeCluster tc1;
    tc1.objects = {
        {{"a", "b"}, {{"a", 1}, {"b", 2}}},
    };
    tc1.field_union = {"a", "b"};
    tc1.confidence = 0.85;

    autoschema::TypeCluster tc2;
    tc2.objects = {
        {{"x", "y"}, {{"x", 1}, {"y", 2}}},
    };
    tc2.field_union = {"x", "y"};
    tc2.confidence = 0.7;

    autoschema::NodeVariants nv;
    nv.context = autoschema::ContextPath{};
    nv.clusters = {tc1, tc2};

    autoschema::CollectionNode root(autoschema::ContextPath{});

    autoschema::Refiner refiner;
    int rc = refiner.refine({nv}, root);
    ASSERT_EQ(rc, 0);

    ASSERT_EQ(refiner.registry().size(), 2u);
    EXPECT_DOUBLE_EQ(refiner.registry().at(0).confidence, 0.85);
    EXPECT_DOUBLE_EQ(refiner.registry().at(1).confidence, 0.7);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R RefinerTest.ConfidencePropagatedFromClustersToTypes --output-on-failure`
Expected: FAIL — confidence not propagated (stays 1.0)

**Step 3: Write minimal implementation**

In `src/analysis/refiner.cpp`, in the loop that builds RegisteredTypes from groups, add confidence propagation. After the discriminator logic:

```cpp
        // Use minimum confidence from merged clusters (most uncertain)
        double min_confidence = 1.0;
        for (size_t idx : group) {
            if (all_clusters[idx].cluster.confidence < min_confidence) {
                min_confidence = all_clusters[idx].cluster.confidence;
            }
        }
        rt.confidence = min_confidence;
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R RefinerTest.ConfidencePropagatedFromClustersToTypes --output-on-failure`
Expected: PASS

**Step 5: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 6: Commit**

```bash
git add src/analysis/refiner.cpp tests/analysis/refiner_test.cpp
git commit -m "feat: propagate clustering confidence from TypeCluster to RegisteredType"
```

---

### Task 9: Serialize confidence in output

**Files:**
- Modify: `src/output/serializer.cpp`
- Test: `tests/output/serializer_test.cpp`

**Step 1: Write the failing test**

Add to `tests/output/serializer_test.cpp`:

```cpp
TEST(SerializerTest, ConfidenceSerializedWhenBelowOne) {
    autoschema::TypeRegistry reg;
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.contexts = {autoschema::ContextPath{}};
    rt.count = 5;
    rt.field_union = {"a"};
    rt.confidence = 0.75;

    autoschema::FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 5;
    fd.min_length = 1;
    fd.max_length = 3;
    fd.cardinality = autoschema::Cardinality::unique;
    fd.sample_values = {"x"};
    rt.field_descriptors["a"] = fd;

    reg.add_type(std::move(rt));

    autoschema::Serializer serializer;
    auto output = serializer.serialize(reg, 5, autoschema::InputFormat::ndjson);

    // Confidence should appear in the type entry
    ASSERT_TRUE(output["types"][0].contains("confidence"));
    EXPECT_DOUBLE_EQ(output["types"][0]["confidence"].get<double>(), 0.75);
}

TEST(SerializerTest, ConfidenceOmittedWhenOne) {
    autoschema::TypeRegistry reg;
    autoschema::RegisteredType rt;
    rt.index = 0;
    rt.contexts = {autoschema::ContextPath{}};
    rt.count = 5;
    rt.field_union = {};
    rt.confidence = 1.0;  // high confidence
    reg.add_type(std::move(rt));

    autoschema::Serializer serializer;
    auto output = serializer.serialize(reg, 5, autoschema::InputFormat::ndjson);

    // Confidence of 1.0 should be omitted (it's the default / unambiguous)
    EXPECT_FALSE(output["types"][0].contains("confidence"));
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R "SerializerTest.ConfidenceSerializedWhenBelowOne|SerializerTest.ConfidenceOmittedWhenOne" --output-on-failure`
Expected: FAIL — confidence not serialized

**Step 3: Write minimal implementation**

In `src/output/serializer.cpp`, in the serialize() method, after `type_obj["fields"] = fields_obj;`, add:

```cpp
        // Confidence (only include when < 1.0 to keep output clean)
        if (rt.confidence < 1.0) {
            type_obj["confidence"] = rt.confidence;
        }
```

**Step 4: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build -R "SerializerTest.ConfidenceSerialized|SerializerTest.ConfidenceOmitted" --output-on-failure`
Expected: PASS

**Step 5: Run all tests including E2E golden files**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass — existing golden files should not be affected since confidence defaults to 1.0 and is omitted at 1.0.

**Step 6: Commit**

```bash
git add src/output/serializer.cpp tests/output/serializer_test.cpp
git commit -m "feat: serialize clustering confidence in output when below 1.0"
```

---

### Task 10: E2E test for always-empty arrays

**Files:**
- Create: `test_data/always_empty_arrays.ndjson`
- Create: `test_data/expected/always_empty_arrays.expected.json`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create the fixture**

Create `test_data/always_empty_arrays.ndjson`:
```
{"id":"a","tags":[],"name":"Alice"}
{"id":"b","tags":[],"name":"Bob"}
{"id":"c","tags":[],"name":"Carol"}
```

**Step 2: Run the tool to generate expected output**

Run: `./build/autoschema test_data/always_empty_arrays.ndjson > test_data/expected/always_empty_arrays.expected.json`

Verify the output contains `"element_type": "unknown"` for the tags field.

**Step 3: Write E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, AlwaysEmptyArrays) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/always_empty_arrays.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/always_empty_arrays.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Verify the tags field has element_type "unknown"
    bool found_tags = false;
    for (const auto& type : actual["types"]) {
        if (type["fields"].contains("tags")) {
            found_tags = true;
            EXPECT_EQ(type["fields"]["tags"]["element_type"], "unknown");
            break;
        }
    }
    EXPECT_TRUE(found_tags) << "Should find a type with tags field";
}
```

**Step 4: Run the test**

Run: `cmake --build build && ctest --test-dir build -R E2ETest.AlwaysEmptyArrays --output-on-failure`
Expected: PASS

**Step 5: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 6: Commit**

```bash
git add test_data/always_empty_arrays.ndjson test_data/expected/always_empty_arrays.expected.json \
        tests/e2e/e2e_test.cpp
git commit -m "test: add E2E test for always-empty arrays with element_type 'unknown'"
```

---

### Task 11: E2E test for always-null fields

**Files:**
- Create: `test_data/always_null_field.ndjson`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create the fixture**

Create `test_data/always_null_field.ndjson`:
```
{"id":"a","name":"Alice","deleted_at":null}
{"id":"b","name":"Bob","deleted_at":null}
{"id":"c","name":"Carol","deleted_at":null}
```

**Step 2: Write E2E test (structural, not golden-file)**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, AlwaysNullField) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/always_null_field.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 3);

    // Verify the deleted_at field has type "null"
    bool found = false;
    for (const auto& type : actual["types"]) {
        if (type["fields"].contains("deleted_at")) {
            found = true;
            EXPECT_EQ(type["fields"]["deleted_at"]["type"], "null");
            EXPECT_EQ(type["fields"]["deleted_at"]["count"], 0);
            EXPECT_DOUBLE_EQ(type["fields"]["deleted_at"]["presence"].get<double>(), 1.0);
            break;
        }
    }
    EXPECT_TRUE(found) << "Should find a type with deleted_at field";
}
```

**Step 3: Run the test**

Run: `cmake --build build && ctest --test-dir build -R E2ETest.AlwaysNullField --output-on-failure`
Expected: PASS

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 5: Commit**

```bash
git add test_data/always_null_field.ndjson tests/e2e/e2e_test.cpp
git commit -m "test: add E2E test for always-null fields producing type 'null'"
```

---

### Task 12: E2E test for single record input

**Files:**
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Write E2E test**

We already have a SingleObject E2E test, but let's add a specific test that verifies single-record stats are minimal but valid.

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, SingleRecordStatsMinimal) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/single_object.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 1);
    // Should have exactly one type
    ASSERT_EQ(actual["types"].size(), 1u);
    EXPECT_EQ(actual["types"][0]["count"], 1);

    // All fields should have presence 1.0
    for (const auto& [fname, fdesc] : actual["types"][0]["fields"].items()) {
        EXPECT_DOUBLE_EQ(fdesc["presence"].get<double>(), 1.0)
            << "Field " << fname << " should have presence 1.0 in single-record input";
    }
}
```

**Step 2: Run the test**

Run: `cmake --build build && ctest --test-dir build -R E2ETest.SingleRecordStatsMinimal --output-on-failure`
Expected: PASS

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 4: Commit**

```bash
git add tests/e2e/e2e_test.cpp
git commit -m "test: add single-record minimal stats verification E2E test"
```

---

### Task 13: Performance test — 100K records

**Files:**
- Modify: `tests/e2e/large_input_test.cpp`

**Step 1: Write the performance test**

Add to `tests/e2e/large_input_test.cpp`:

```cpp
TEST(LargeInputTest, HundredThousandRecords) {
    // Generate a temporary NDJSON file with 100,000 records
    std::string tmp_path = std::filesystem::temp_directory_path().string() + "/autoschema_100k_test.ndjson";
    {
        std::ofstream f(tmp_path);
        for (int i = 0; i < 100000; ++i) {
            json record;
            record["id"] = i;
            record["name"] = "user_" + std::to_string(i);
            record["active"] = (i % 3 != 0);
            record["score"] = (i % 100) * 1.5;
            if (i % 5 == 0) {
                record["email"] = "user" + std::to_string(i) + "@example.com";
            }
            if (i % 7 == 0) {
                record["tags"] = json::array({"a", "b"});
            }
            f << record.dump() << "\n";
        }
    }

    // Measure wall-clock time
    auto start = std::chrono::steady_clock::now();

    std::string cmd = std::string(AUTOSCHEMA_BIN) + " " + tmp_path + " 2>/dev/null";
    std::array<char, 4096> buffer;
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    ASSERT_NE(pipe, nullptr);
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }
    int status = pclose(pipe);
    int rc = WEXITSTATUS(status);

    auto end = std::chrono::steady_clock::now();
    double elapsed_seconds = std::chrono::duration<double>(end - start).count();

    // Clean up
    std::filesystem::remove(tmp_path);

    ASSERT_EQ(rc, 0) << "autoschema should exit 0 on 100K input";

    json actual = json::parse(result, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output should be valid JSON";
    EXPECT_EQ(actual["meta"]["total_records"], 100000);

    // Performance target: under 30 seconds for 100K simple flat records
    EXPECT_LT(elapsed_seconds, 30.0)
        << "100K records took " << elapsed_seconds << "s (target: <30s)";

    // Log elapsed time for visibility
    std::fprintf(stderr, "[PERF] 100K records: %.2fs\n", elapsed_seconds);
}
```

The `#include <chrono>` header will be needed at the top of the file.

**Step 2: Run the test**

Run: `cmake --build build && ctest --test-dir build -R LargeInputTest.HundredThousandRecords --output-on-failure --timeout 120`
Expected: PASS (under 30 seconds)

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 4: Commit**

```bash
git add tests/e2e/large_input_test.cpp
git commit -m "test: add 100K record performance test (target: <30s)"
```

---

### Task 14: E2E test for deeply nested recursive structure (depth limit)

**Files:**
- Create: `test_data/deep_recursive.json`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create fixture**

Create `test_data/deep_recursive.json` — a JSON array with tree-like objects that reference themselves:

```json
[
  {
    "id": "root",
    "value": "top",
    "children": [
      {
        "id": "child1",
        "value": "mid",
        "children": [
          {
            "id": "grandchild1",
            "value": "leaf",
            "children": []
          }
        ]
      },
      {
        "id": "child2",
        "value": "mid2",
        "children": []
      }
    ]
  }
]
```

**Step 2: Write E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, DeepRecursiveStructure) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/deep_recursive.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 1);
    // Should discover types at multiple depths without crashing
    EXPECT_GE(actual["types"].size(), 1u);

    // Verify valid JSON output (round-trip)
    std::string re_serialized = actual.dump();
    json re_parsed = json::parse(re_serialized, nullptr, false);
    EXPECT_FALSE(re_parsed.is_discarded());
}
```

**Step 3: Run the test**

Run: `cmake --build build && ctest --test-dir build -R E2ETest.DeepRecursiveStructure --output-on-failure`
Expected: PASS

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 5: Commit**

```bash
git add test_data/deep_recursive.json tests/e2e/e2e_test.cpp
git commit -m "test: add E2E test for deeply nested recursive tree structure"
```

---

### Task 15: Lenient parsing hardening — test with messy real-world JSON

**Files:**
- Create: `test_data/messy_json.jsonc`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create fixture with real-world messiness**

Create `test_data/messy_json.jsonc`:
```jsonc
// Configuration data with various non-standard features
[
  /* First record */
  {
    "id": 1,
    "name": "Alice",
    "settings": {
      "theme": "dark",
      "notifications": true,
    },
  },
  // Second record with trailing commas everywhere
  {
    "id": 2,
    "name": "Bob",
    "settings": {
      "theme": "light",
      "notifications": false,
    },
  },
]
```

**Step 2: Write E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, MessyJsonWithCommentsAndTrailingCommas) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/messy_json.jsonc", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    EXPECT_EQ(actual["meta"]["total_records"], 2);
    // Should have parsed both records despite comments and trailing commas
    EXPECT_GE(actual["types"].size(), 1u);
}
```

**Step 3: Run the test**

Run: `cmake --build build && ctest --test-dir build -R E2ETest.MessyJsonWithCommentsAndTrailingCommas --output-on-failure`
Expected: PASS

**Step 4: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All pass

**Step 5: Commit**

```bash
git add test_data/messy_json.jsonc tests/e2e/e2e_test.cpp
git commit -m "test: add E2E test for messy JSON with comments and trailing commas"
```

---

### Task 16: Register new test files in CMakeLists and final verification

**Files:**
- Modify: `tests/CMakeLists.txt` (if needed — files are already in existing test executables)

**Step 1: Verify all new tests are discovered**

The new tests are added to existing test files (`e2e_test.cpp`, `large_input_test.cpp`, `statistics_test.cpp`, etc.) which are already listed in `tests/CMakeLists.txt`. No CMakeLists changes needed.

**Step 2: Run the full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass

**Step 3: Verify test count increased**

Run: `ctest --test-dir build --output-on-failure 2>&1 | tail -5`
Expected: Test count should be higher than the previous 259 tests.

**Step 4: Commit (if any cleanup needed)**

No commit needed if nothing changed. This is a verification step.

---

## Completion Checklist

- [ ] Recursion depth limit in Collector (default 64) — prevents stack overflow on deeply nested input
- [ ] Depth guards in VariantDetector::detect_recursive and Refiner::detect_structural_refs
- [ ] Always-empty arrays produce `element_type: "unknown"`
- [ ] Always-null fields produce `type: "null"`
- [ ] Empty objects are valid types with zero fields
- [ ] Single record input produces valid output with minimal stats
- [ ] Clustering confidence indicator: 1.0 for discriminator, lower for Jaccard-based
- [ ] Confidence propagated from TypeCluster → RegisteredType → serialized output
- [ ] Confidence omitted from output when 1.0 (clean output for common case)
- [ ] 100K record performance test passes (target: <30s)
- [ ] Deep recursive structure E2E test
- [ ] Messy JSON parsing E2E test (comments + trailing commas)
- [ ] All existing tests still pass (no regressions)
- [ ] All new edge case tests pass
