# DX-4: Memory Lifecycle & Cleanup Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Reduce peak memory by clearing object data after statistics computation, remove dead code in the JSON Schema serializer, and label the slow 100K-record test so fast iteration is possible.

**Architecture:** Three independent changes: (4a) add `clear_objects()` to `TypeRegistry` and call it in `main.cpp` after Pass 4; (4b) remove unused `type_name()` method and `used_names` variable from `JsonSchemaSerializer`; (4c) label the `HundredThousandRecords` test as `slow` via CMake `TEST_INCLUDE_FILES` so `ctest -LE slow` skips it.

**Tech Stack:** C++20, GoogleTest, CMake 3.25

**Baseline:** 426 tests passing, all green.

---

### Task 1: Write failing test for `clear_objects()`

**Files:**
- Modify: `tests/analysis/type_registry_test.cpp`

**Step 1: Write the failing test**

Add this test at the end of the file (before the closing of the file):

```cpp
TEST(TypeRegistryTest, ClearObjectsEmptiesAllObjectVectors) {
    TypeRegistry reg;

    // Add two types with objects
    RegisteredType rt1;
    rt1.index = 0;
    rt1.count = 2;
    rt1.field_union = {"name", "email"};
    ObjectObservation obs1;
    obs1.field_names = {"name", "email"};
    obs1.field_values["name"] = "Alice";
    obs1.field_values["email"] = "alice@example.com";
    rt1.objects.push_back(obs1);
    rt1.objects.push_back(obs1);
    reg.add_type(std::move(rt1));

    RegisteredType rt2;
    rt2.index = 0;
    rt2.count = 1;
    rt2.field_union = {"id"};
    ObjectObservation obs2;
    obs2.field_names = {"id"};
    obs2.field_values["id"] = "123";
    rt2.objects.push_back(obs2);
    reg.add_type(std::move(rt2));

    // Verify objects exist
    EXPECT_EQ(reg.at(0).objects.size(), 2u);
    EXPECT_EQ(reg.at(1).objects.size(), 1u);

    // Clear objects
    reg.clear_objects();

    // Verify objects are cleared
    EXPECT_TRUE(reg.at(0).objects.empty());
    EXPECT_TRUE(reg.at(1).objects.empty());
    EXPECT_EQ(reg.at(0).objects.capacity(), 0u);
    EXPECT_EQ(reg.at(1).objects.capacity(), 0u);

    // Verify other fields are preserved
    EXPECT_EQ(reg.at(0).count, 2u);
    EXPECT_EQ(reg.at(0).field_union.size(), 2u);
    EXPECT_EQ(reg.at(1).count, 1u);
    EXPECT_EQ(reg.at(1).field_union.size(), 1u);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='TypeRegistryTest.ClearObjectsEmptiesAllObjectVectors'`
Expected: FAIL — `clear_objects()` is not a member of `TypeRegistry`

---

### Task 2: Implement `clear_objects()` on `TypeRegistry`

**Files:**
- Modify: `src/analysis/type_registry.h:43-59`

**Step 1: Add the `clear_objects()` method**

Add after the `at_mut()` method (after line 55, before the `private:` line):

```cpp
    // Free all ObjectObservation memory. Call after statistics (Pass 4)
    // are computed — the serializer never reads objects.
    void clear_objects() {
        for (auto& rt : types_) {
            rt.objects.clear();
            rt.objects.shrink_to_fit();
        }
    }
```

**Step 2: Run test to verify it passes**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='TypeRegistryTest.ClearObjectsEmptiesAllObjectVectors'`
Expected: PASS

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: 427 tests pass (426 existing + 1 new)

**Step 4: Commit**

```
git add src/analysis/type_registry.h tests/analysis/type_registry_test.cpp
git commit -m "feat(registry): add clear_objects() to free ObjectObservation memory after Pass 4"
```

---

### Task 3: Call `clear_objects()` in `main.cpp` after statistics

**Files:**
- Modify: `src/main.cpp:154`

**Step 1: Add the `clear_objects()` call**

After line 154 (`progress.end_phase();` for the stats phase), before the serialize phase, add:

```cpp
    // Free object data — serializers only read field_descriptors, contexts,
    // discriminator, count, confidence, field_type_refs, array_element_type_refs.
    reg.clear_objects();
```

The modified section of main.cpp (lines 143-160) should read:

```cpp
    // Pass 4: Statistics
    progress.start_phase("stats");
    autoschema::StatisticsComputer sc;
    sc.set_sample_count(config.sample_count);
    sc.set_cardinality_threshold(config.cardinality_threshold);
    sc.set_categorical_ratio(config.categorical_ratio);
    rc = sc.compute(reg);
    if (rc != 0) {
        std::fprintf(stderr, "Error: statistics computation failed\n");
        return 1;
    }
    progress.end_phase();

    // Free object data — serializers only read field_descriptors, contexts,
    // discriminator, count, confidence, field_type_refs, array_element_type_refs.
    reg.clear_objects();

    // Serialize and output
    progress.start_phase("serialize");
```

**Step 2: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: 427 tests pass — serialization output is identical because serializers never read `objects`.

**Step 3: Commit**

```
git add src/main.cpp
git commit -m "perf: clear object data after statistics, before serialization"
```

---

### Task 4: Remove dead `type_name()` method from JSON Schema serializer

**Files:**
- Modify: `src/output/json_schema_serializer.h:26-28`
- Modify: `src/output/json_schema_serializer.cpp:36-75`

**Step 1: Remove the `type_name()` declaration from the header**

In `src/output/json_schema_serializer.h`, remove lines 26-28:

```cpp
    // Generate a name for a type to use in $defs
    std::string type_name(const RegisteredType& rt, size_t index,
                          const std::map<std::string, size_t>& name_counts) const;
```

**Step 2: Remove the `type_name()` implementation from the .cpp**

In `src/output/json_schema_serializer.cpp`, remove lines 36-75 (the entire `type_name()` method body).

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: 427 tests pass — `type_name()` was never called.

**Step 4: Commit**

```
git add src/output/json_schema_serializer.h src/output/json_schema_serializer.cpp
git commit -m "refactor(serializer): remove unused type_name() method"
```

---

### Task 5: Remove dead `used_names` variable from `serialize()`

**Files:**
- Modify: `src/output/json_schema_serializer.cpp:333`

**Step 1: Remove the `used_names` declaration**

In `src/output/json_schema_serializer.cpp`, in the `serialize()` method, remove this line (will be around line 293 after Task 4's deletion shifted line numbers):

```cpp
    std::map<std::string, size_t> used_names;
```

It's in the "Second pass: resolve collisions" section, right after the `std::map<size_t, std::string> type_names;` line.

**Step 2: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: 427 tests pass — `used_names` was declared but never read.

**Step 3: Commit**

```
git add src/output/json_schema_serializer.cpp
git commit -m "refactor(serializer): remove unused used_names variable"
```

---

### Task 6: Label slow test via CMake TEST_INCLUDE_FILES

**Files:**
- Create: `tests/label_slow_tests.cmake`
- Modify: `tests/CMakeLists.txt:49-50`

**Step 1: Create the CMake script that labels the slow test**

Create `tests/label_slow_tests.cmake`:

```cmake
# Label slow tests so they can be excluded with: ctest -LE slow
set_tests_properties(LargeInputTest.HundredThousandRecords PROPERTIES LABELS "slow")
```

**Step 2: Add `TEST_INCLUDE_FILES` to the tests directory**

In `tests/CMakeLists.txt`, after the `gtest_discover_tests(autoschema_tests)` line (line 50), add:

```cmake
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/label_slow_tests.cmake")
```

**Step 3: Build and verify labeling works**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build`
Then: `ctest --test-dir build -N -L slow`
Expected: Shows only `LargeInputTest.HundredThousandRecords`

Then: `ctest --test-dir build -N -LE slow | tail -3`
Expected: Shows total test count minus 1 (426 tests instead of 427)

**Step 4: Run all tests (including slow) to confirm nothing is broken**

Run: `ctest --test-dir build --output-on-failure`
Expected: 427 tests pass

**Step 5: Run excluding slow tests to confirm the flag works**

Run: `ctest --test-dir build --output-on-failure -LE slow`
Expected: 426 tests pass, completes faster (skips the 100K-record test)

**Step 6: Commit**

```
git add tests/label_slow_tests.cmake tests/CMakeLists.txt
git commit -m "build: label HundredThousandRecords test as slow, excludable via ctest -LE slow"
```

---

## Completion Checklist

- [ ] `TypeRegistry::clear_objects()` exists, clears and shrinks all object vectors
- [ ] Unit test verifies `clear_objects()` empties vectors and preserves other fields
- [ ] `main.cpp` calls `reg.clear_objects()` after `sc.compute(reg)` and before serialization
- [ ] `type_name()` method removed from both `.h` and `.cpp`
- [ ] `used_names` variable removed from `serialize()`
- [ ] `LargeInputTest.HundredThousandRecords` has label "slow"
- [ ] `ctest -LE slow` skips the 100K test
- [ ] All 427 tests pass (426 existing + 1 new `ClearObjectsEmptiesAllObjectVectors`)
- [ ] No `#include` changes needed (no new dependencies)
- [ ] Both serializers (autoschema format and json-schema format) produce identical output after `clear_objects()` is called
