# RP-5: Index-Based Refinement Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Eliminate the last remaining ObjectObservation copy in the pipeline — the Refiner currently copies objects from collector nodes into RegisteredType. After this milestone, RegisteredType stores only index vectors, and statistics dereferences indices against a shared objects source. Peak memory drops from ~3x to ~1x data size.

**Architecture:** Change `RegisteredType::objects` from `vector<ObjectObservation>` to `vector<size_t>` (indices into a flat shared objects vector). Build a flat `vector<const ObjectObservation*>` per context path during Refiner::refine(). Pass this shared source to StatisticsComputer and split_by_context. No changes to the public pipeline API shape — the Refiner still takes NodeVariants + CollectionNode and produces a TypeRegistry. StatisticsComputer gains a new parameter for the objects source.

**Tech Stack:** C++20, nlohmann/json, GoogleTest, CMake

---

## Overview of Changes

### Files to Modify
- `src/analysis/type_registry.h` — Change `RegisteredType::objects` type, update `clear_objects()`
- `src/analysis/type_registry.cpp` — No changes needed (add_type is move-based)
- `src/analysis/refiner.h` — Add shared objects source as member, update split_by_context signature
- `src/analysis/refiner.cpp` — Build shared objects source, store indices instead of copies, update split_by_context
- `src/analysis/statistics.h` — Add objects source parameter to compute()
- `src/analysis/statistics.cpp` — Dereference indices in compute_field_stats()
- `src/main.cpp` — Pass objects source from refiner to statistics
- `tests/analysis/type_registry_test.cpp` — Update ClearObjects test
- `tests/analysis/statistics_test.cpp` — Update all tests to use index-based objects
- `tests/analysis/statistics_single_pass_test.cpp` — Update to use index-based objects
- `tests/analysis/statistics_integration_test.cpp` — Update to pass objects source
- `tests/analysis/refiner_test.cpp` — Tests should still pass (refiner builds indices internally)

### New Files
- None

### Design Decisions

1. **Shared objects source:** A `vector<const ObjectObservation*>` per context path (stored in a `map<string, vector<const ObjectObservation*>>`). This is built once during `Refiner::refine()` from the collector tree. Each IndexCluster's `object_indices` index into the corresponding context's vector (which is the same as the CollectionNode's `objects()` vector). When building RegisteredType, we store global indices that reference a single flat vector of all ObjectObservation pointers.

   Actually, simpler approach: The `ContextualCluster` already holds `objects_ptr` (a pointer to the context's objects vector). Each IndexCluster's indices index into *that* vector. When we build RegisteredType, instead of copying objects, we store pairs of (objects_ptr, index) or more simply, we store `const ObjectObservation*` pointers directly. But pointers are 8 bytes each vs indices at 8 bytes... Let's think about this more carefully.

   **Simplest correct approach:** Store `vector<const ObjectObservation*>` in RegisteredType instead of `vector<ObjectObservation>`. Each pointer points into the collector's node. This avoids needing a separate flat vector and a separate indirection table. The pointers are valid as long as the collector exists, which it does through Pass 4 (it's destroyed after refine in main.cpp — but we need it alive through stats now).

   Wait — looking at main.cpp lines 160-164, the collector is move-destroyed *after* refine but *before* stats. This is the RP-1 eager memory freeing. If we store pointers into collector data, we can't destroy the collector until after stats.

   **Revised approach:** Keep the collector alive through Pass 4. Move the eager destruction of collector to after `sc.compute()` instead of after `refiner.refine()`. This is the correct trade-off: we eliminate the O(N) copy of all ObjectObservation during refine, at the cost of keeping collector alive slightly longer (through stats). The net memory is still lower because we're not duplicating the data.

2. **RegisteredType::objects as `vector<const ObjectObservation*>`:** This is the simplest change. Each pointer is 8 bytes vs the full ObjectObservation (set<string> + map<string, json>). The statistics loop changes from `for (const auto& obs : type.objects)` to `for (const auto* obs_ptr : type.object_ptrs)` with `const auto& obs = *obs_ptr`.

3. **split_by_context:** Currently groups by `obs.source_context` and creates new types with copied objects. With pointers, it groups by `obs_ptr->source_context` and creates new types with pointer subsets.

4. **Statistics tests:** The ~30 statistics tests directly set `rt.objects = {...}`. With the new design, tests need to create ObjectObservation objects in a stable location (e.g., a vector), then set `rt.object_ptrs` to point into that vector. This is the bulk of the test changes.

   To minimize test disruption: Add a helper function `set_objects_from_owned(RegisteredType& rt, vector<ObjectObservation>& owned)` that populates `rt.object_ptrs` from an owned vector. Tests create their ObjectObservations in a local vector, then call this helper.

---

## Tasks

### Task 1: Change RegisteredType::objects to object_ptrs

**Files:**
- Modify: `src/analysis/type_registry.h`

**Step 1: Write the failing test**

No new test needed — the existing `ClearObjectsEmptiesAllObjectVectors` test in `tests/analysis/type_registry_test.cpp` will fail to compile after the type change, confirming the change took effect.

**Step 2: Modify RegisteredType in type_registry.h**

Change `RegisteredType::objects` from:
```cpp
std::vector<ObjectObservation> objects;          // member objects (for stats in Pass 4)
```

To:
```cpp
std::vector<const ObjectObservation*> object_ptrs;  // pointers into collector's data (for stats in Pass 4)
```

Update `clear_objects()` from:
```cpp
void clear_objects() {
    for (auto& rt : types_) {
        rt.objects.clear();
        rt.objects.shrink_to_fit();
    }
}
```

To:
```cpp
void clear_objects() {
    for (auto& rt : types_) {
        rt.object_ptrs.clear();
        rt.object_ptrs.shrink_to_fit();
    }
}
```

**Step 3: Verify the build fails**

Run: `cmake --build build 2>&1 | head -30`
Expected: Compilation errors in refiner.cpp, statistics.cpp, and tests that reference `.objects`

This confirms the type change propagates. Do NOT commit yet — the build is intentionally broken. The following tasks fix each consumer.

---

### Task 2: Update Refiner to store pointers instead of copies

**Files:**
- Modify: `src/analysis/refiner.cpp`

**Step 1: Update refine() to store pointers**

In `Refiner::refine()`, change the object resolution loop (lines 113-119) from:
```cpp
// Resolve indices to actual ObjectObservation objects
for (size_t idx : group) {
    const auto& cc = all_clusters[idx];
    if (cc.objects_ptr) {
        for (size_t oi : cc.cluster.object_indices) {
            rt.objects.push_back((*cc.objects_ptr)[oi]);
        }
    }
    rt.field_union.insert(cc.cluster.field_union.begin(),
                          cc.cluster.field_union.end());
}

rt.count = rt.objects.size();
```

To:
```cpp
// Store pointers to ObjectObservation objects (no copy)
for (size_t idx : group) {
    const auto& cc = all_clusters[idx];
    if (cc.objects_ptr) {
        for (size_t oi : cc.cluster.object_indices) {
            rt.object_ptrs.push_back(&(*cc.objects_ptr)[oi]);
        }
    }
    rt.field_union.insert(cc.cluster.field_union.begin(),
                          cc.cluster.field_union.end());
}

rt.count = rt.object_ptrs.size();
```

**Step 2: Update split_by_context()**

The `split_by_context()` method currently:
1. Groups `rt.objects` by `obs.source_context` (lines 224-227)
2. Creates new RegisteredType with `new_rt.objects = obs_vec` (line 353)
3. Iterates `obs_vec` to build field_union (lines 358-360)

Change the groups map type from `map<string, vector<ObjectObservation>>` to `map<string, vector<const ObjectObservation*>>`.

Replace the full `split_by_context()` method with:

```cpp
void Refiner::split_by_context() {
    struct SplitCandidate {
        size_t original_index;
        std::map<std::string, std::vector<const ObjectObservation*>> groups;
    };
    std::vector<SplitCandidate> to_split;

    for (size_t i = 0; i < registry_.size(); ++i) {
        const auto& rt = registry_.at(i);

        // Skip types with a discriminator (already distinguished)
        if (rt.discriminator.has_value()) continue;

        // Group object pointers by source_context
        std::map<std::string, std::vector<const ObjectObservation*>> groups;
        for (const auto* obs_ptr : rt.object_ptrs) {
            groups[obs_ptr->source_context].push_back(obs_ptr);
        }

        // Skip if all from one context (or no context info)
        if (groups.size() <= 1) continue;

        // Skip if any group has fewer than 3 objects (distributions not meaningful)
        {
            bool too_small = false;
            for (const auto& [ctx, obs_vec] : groups) {
                if (obs_vec.size() < 3) { too_small = true; break; }
            }
            if (too_small) continue;
        }

        // Check for divergent value distributions across groups
        bool divergent = false;

        for (const auto& field_name : rt.field_union) {
            if (divergent) break;

            // Collect per-group numeric means
            std::vector<double> group_means;
            bool has_numbers = false;
            for (const auto& [ctx, obs_vec] : groups) {
                double sum = 0.0;
                size_t count = 0;
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = obs_ptr->field_values.find(field_name);
                    if (vit == obs_ptr->field_values.end()) continue;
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
                // Mixed-sign means indicate divergent distributions
                if (gmin < 0.0 && gmax > 0.0) {
                    divergent = true;
                    break;
                }
                double abs_min = std::abs(gmin);
                double abs_max = std::abs(gmax);
                // Divergent if the ratio of absolute means exceeds 5x
                if (abs_min > 0.0 && abs_max / abs_min > 5.0) {
                    divergent = true;
                    break;
                }
            }

            // Collect per-group string value sets for low-cardinality fields
            std::vector<std::set<std::string>> group_value_sets;
            bool has_strings = false;
            for (const auto& [ctx, obs_vec] : groups) {
                std::set<std::string> values;
                for (const auto* obs_ptr : obs_vec) {
                    auto vit = obs_ptr->field_values.find(field_name);
                    if (vit == obs_ptr->field_values.end()) continue;
                    if (vit->second.is_string()) {
                        values.insert(vit->second.get_ref<const std::string&>());
                        has_strings = true;
                    }
                }
                if (!values.empty()) {
                    group_value_sets.push_back(std::move(values));
                }
            }

            if (has_strings && group_value_sets.size() >= 2) {
                std::set<std::string> all_values;
                for (const auto& vs : group_value_sets) {
                    all_values.insert(vs.begin(), vs.end());
                }
                // Only check low-cardinality fields
                if (all_values.size() <= 50) {
                    for (size_t a = 0; a < group_value_sets.size() && !divergent; ++a) {
                        for (size_t b = a + 1; b < group_value_sets.size() && !divergent; ++b) {
                            size_t intersection = 0;
                            for (const auto& v : group_value_sets[a]) {
                                if (group_value_sets[b].count(v)) intersection++;
                            }
                            size_t union_size = group_value_sets[a].size() +
                                                group_value_sets[b].size() - intersection;
                            double jaccard = union_size > 0
                                ? static_cast<double>(intersection) / static_cast<double>(union_size)
                                : 1.0;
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

    // Build new types list: keep non-split types, add split parts
    std::set<size_t> split_indices;
    for (const auto& sc : to_split) {
        split_indices.insert(sc.original_index);
    }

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
            new_rt.object_ptrs = obs_vec;
            new_rt.count = obs_vec.size();
            new_rt.confidence = orig.confidence;

            // Compute field union from this group's objects
            for (const auto* obs_ptr : obs_vec) {
                new_rt.field_union.insert(obs_ptr->field_names.begin(), obs_ptr->field_names.end());
            }

            // Assign only contexts relevant to this group's source_context.
            for (const auto& orig_ctx : orig.contexts) {
                const auto& cstr = orig_ctx.str();
                if (ctx.empty() || cstr.find(ctx) == 0) {
                    new_rt.contexts.push_back(orig_ctx);
                }
            }
            // Fallback: if no context matched, keep all original contexts
            if (new_rt.contexts.empty()) {
                for (const auto& orig_ctx : orig.contexts) {
                    new_rt.contexts.push_back(orig_ctx);
                }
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

**Step 3: Verify refiner.cpp compiles**

Run: `cmake --build build 2>&1 | grep "refiner.cpp"`
Expected: refiner.cpp compiles without errors (statistics.cpp and tests will still fail)

---

### Task 3: Update StatisticsComputer to dereference pointers

**Files:**
- Modify: `src/analysis/statistics.h`
- Modify: `src/analysis/statistics.cpp`

**Step 1: Update compute_field_stats() to use object_ptrs**

In `statistics.cpp`, change the loop (line 62) from:
```cpp
for (const auto& obs : type.objects) {
```

To:
```cpp
for (const auto* obs_ptr : type.object_ptrs) {
    const auto& obs = *obs_ptr;
```

The closing brace stays the same (the rest of the loop body uses `obs` unchanged).

No signature changes needed for `compute()` or `compute_field_stats()` — they already take `RegisteredType&` which now has `object_ptrs` instead of `objects`.

**Step 2: Verify statistics.cpp compiles**

Run: `cmake --build build 2>&1 | grep -E "(statistics|refiner)\.cpp"`
Expected: Both compile without errors. Tests will still fail to compile.

---

### Task 4: Update main.cpp — keep collector alive through Pass 4

**Files:**
- Modify: `src/main.cpp`

**Step 1: Move collector destruction after statistics**

Currently (lines 159-164):
```cpp
// Free Pass 2 output and collector — no longer needed after refinement
node_variants.clear();
node_variants.shrink_to_fit();
{
    autoschema::Collector tmp = std::move(collector);
}
```

Change to: only free `node_variants` after refine, keep collector alive through stats. Move collector destruction to after `sc.compute()`:

After line 158 (after refine's end_phase):
```cpp
// Free Pass 2 output — no longer needed after refinement
node_variants.clear();
node_variants.shrink_to_fit();
```

Remove the collector move-destroy block entirely from after refine.

After line 177 (after stats end_phase), add:
```cpp
// Free collector and object data — statistics are computed, pointers no longer needed
reg.clear_objects();
{
    autoschema::Collector tmp = std::move(collector);
}
```

And remove the old `reg.clear_objects()` call from line 181 (it's now combined with the collector destruction).

The full sequence becomes:
```
refine → free node_variants → stats → clear_objects + destroy collector → serialize
```

**Step 2: Verify main.cpp compiles**

Run: `cmake --build build 2>&1 | grep "main.cpp"`
Expected: Compiles without errors

---

### Task 5: Update type_registry_test.cpp

**Files:**
- Modify: `tests/analysis/type_registry_test.cpp`

**Step 1: Update ClearObjectsEmptiesAllObjectVectors test**

The test currently creates ObjectObservation objects and pushes them into `rt.objects`. Change to use `object_ptrs`.

Replace the `ClearObjectsEmptiesAllObjectVectors` test with:

```cpp
TEST(TypeRegistryTest, ClearObjectsEmptiesAllObjectVectors) {
    TypeRegistry reg;

    // Stable storage for ObjectObservation objects
    std::vector<ObjectObservation> owned1(2);
    owned1[0].field_names = {"name", "email"};
    owned1[0].field_values["name"] = "Alice";
    owned1[0].field_values["email"] = "alice@example.com";
    owned1[1] = owned1[0];

    std::vector<ObjectObservation> owned2(1);
    owned2[0].field_names = {"id"};
    owned2[0].field_values["id"] = "123";

    // Add two types with object pointers
    RegisteredType rt1;
    rt1.index = 0;
    rt1.count = 2;
    rt1.field_union = {"name", "email"};
    rt1.object_ptrs = {&owned1[0], &owned1[1]};
    reg.add_type(std::move(rt1));

    RegisteredType rt2;
    rt2.index = 0;
    rt2.count = 1;
    rt2.field_union = {"id"};
    rt2.object_ptrs = {&owned2[0]};
    reg.add_type(std::move(rt2));

    // Verify object_ptrs exist
    EXPECT_EQ(reg.at(0).object_ptrs.size(), 2u);
    EXPECT_EQ(reg.at(1).object_ptrs.size(), 1u);

    // Clear objects
    reg.clear_objects();

    // Verify object_ptrs are cleared
    EXPECT_TRUE(reg.at(0).object_ptrs.empty());
    EXPECT_TRUE(reg.at(1).object_ptrs.empty());
    EXPECT_EQ(reg.at(0).object_ptrs.capacity(), 0u);
    EXPECT_EQ(reg.at(1).object_ptrs.capacity(), 0u);

    // Verify other fields are preserved
    EXPECT_EQ(reg.at(0).count, 2u);
    EXPECT_EQ(reg.at(0).field_union.size(), 2u);
    EXPECT_EQ(reg.at(1).count, 1u);
    EXPECT_EQ(reg.at(1).field_union.size(), 1u);
}
```

**Step 2: Verify type_registry_test compiles and passes**

Run: `cmake --build build && ctest --test-dir build -R TypeRegistryTest --output-on-failure`
Expected: All TypeRegistryTest tests pass

---

### Task 6: Update statistics_test.cpp — add helper, convert all tests

**Files:**
- Modify: `tests/analysis/statistics_test.cpp`

**Step 1: Add test helper and convert all test setup**

Every test in statistics_test.cpp that sets `rt.objects = {...}` needs to change. The pattern is:

Before:
```cpp
rt.objects = {
    make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
    make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}})
};
rt.count = 2;
```

After:
```cpp
std::vector<ObjectObservation> owned = {
    make_obs({"name", "age"}, {{"name", "Alice"}, {"age", 30}}),
    make_obs({"name", "age"}, {{"name", "Bob"}, {"age", 25}})
};
for (const auto& o : owned) rt.object_ptrs.push_back(&o);
rt.count = 2;
```

Add a helper at the top of the file (after `make_obs`):

```cpp
// Populate object_ptrs from a stable owned vector.
static void set_ptrs(RegisteredType& rt, const std::vector<ObjectObservation>& owned) {
    rt.object_ptrs.clear();
    for (const auto& o : owned) {
        rt.object_ptrs.push_back(&o);
    }
}
```

Then for each test, change `rt.objects = {...}` to create a local `owned` vector and call `set_ptrs(rt, owned)`. The `owned` vector must remain alive for the duration of the test (local variable in the test function is fine).

For tests that use `rt.objects.push_back(...)` in a loop, change to:
```cpp
owned.push_back(make_obs(...));
```
Then after the loop: `set_ptrs(rt, owned);`

This is a mechanical transformation applied to every test in the file. There are approximately 25+ tests to update. All test assertions remain identical — only the setup changes.

**Step 2: Verify statistics tests compile and pass**

Run: `cmake --build build && ctest --test-dir build -R StatisticsComputerTest --output-on-failure`
Expected: All StatisticsComputerTest tests pass

---

### Task 7: Update statistics_single_pass_test.cpp

**Files:**
- Modify: `tests/analysis/statistics_single_pass_test.cpp`

**Step 1: Convert to use object_ptrs**

Same pattern as Task 6. The test uses `rt.objects.push_back(make_obs(...))` three times. Change to:

```cpp
std::vector<ObjectObservation> owned;
owned.push_back(make_obs(...));
owned.push_back(make_obs(...));
owned.push_back(make_obs(...));
for (const auto& o : owned) rt.object_ptrs.push_back(&o);
```

Add the same `set_ptrs` helper (or just inline the pointer setup since there's only one test).

**Step 2: Verify the test passes**

Run: `cmake --build build && ctest --test-dir build -R StatisticsSinglePassTest --output-on-failure`
Expected: PASS

---

### Task 8: Update statistics_integration_test.cpp

**Files:**
- Modify: `tests/analysis/statistics_integration_test.cpp`

**Step 1: Check if this test needs changes**

This test uses the full pipeline (Collector → VariantDetector → Refiner → StatisticsComputer). Since the Refiner now populates `object_ptrs` instead of `objects`, and StatisticsComputer reads `object_ptrs`, this should work as long as the collector remains alive through the stats computation.

Read the test to confirm: the collector is a local variable in each test function, and `sc.compute(reg)` is called while the collector is still in scope. This should work without changes.

If the test already compiles and passes, no changes needed. If it fails, investigate.

**Step 2: Verify**

Run: `cmake --build build && ctest --test-dir build -R StatisticsIntegrationTest --output-on-failure`
Expected: PASS

---

### Task 9: Full build and test verification

**Step 1: Build everything**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build`
Expected: Clean build, zero errors, zero warnings related to our changes

**Step 2: Run all tests**

Run: `ctest --test-dir build --output-on-failure`
Expected: All 437 tests pass

**Step 3: Verify E2E golden files**

The E2E tests compare output byte-for-byte with golden files. Since we changed no logic, only data representation, output must be identical.

Run: `ctest --test-dir build -R "E2E" --output-on-failure`
Expected: All E2E tests pass

**Step 4: Commit**

```bash
git add src/analysis/type_registry.h src/analysis/refiner.cpp src/analysis/statistics.cpp src/main.cpp tests/analysis/type_registry_test.cpp tests/analysis/statistics_test.cpp tests/analysis/statistics_single_pass_test.cpp tests/analysis/statistics_integration_test.cpp
git commit -m "perf: replace ObjectObservation copies with pointers in RegisteredType (RP-5)"
```

---

### Task 10: Benchmark verification

**Step 1: Run benchmark on providers.json**

Run: `./build/autoschema ~/providers.json > /dev/null`

Record stderr output (progress times). Compare with baseline (~55s total).

Expected: Total time same or faster. The refine phase should be noticeably faster (no O(N) ObjectObservation copies). The post-output hang should be minimal (pointers are trivially destructible).

**Step 2: Verify no memory issues**

If valgrind is available:
Run: `valgrind --tool=memcheck --leak-check=no ./build/autoschema test_data/simple.json > /dev/null 2>&1`
Expected: No invalid reads (all pointers valid through their use)

---

## Completion Checklist

- [ ] `RegisteredType::objects` replaced with `object_ptrs` (vector of const pointers)
- [ ] Refiner stores pointers instead of copying ObjectObservation
- [ ] split_by_context() works with pointers
- [ ] StatisticsComputer dereferences pointers
- [ ] main.cpp keeps collector alive through Pass 4
- [ ] clear_objects() clears pointer vectors
- [ ] All 437 tests pass
- [ ] All E2E golden files byte-for-byte identical
- [ ] No new compiler warnings from our changes
- [ ] Benchmark: total time ≤ baseline (~55s on providers.json)
