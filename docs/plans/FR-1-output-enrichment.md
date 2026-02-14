# FR-1: Output Enrichment Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Add 7 high-value output improvements: string cardinality labels, null_count/null_rate, numeric cardinality, type signatures, root absolute counts, --output flag, and standard deviation.

**Architecture:** All new fields are additive — no existing fields change. New fields added to `FieldDescriptor` (field_descriptor.h) and `RegisteredType` (type_registry.h), computed in `statistics.cpp`, serialized in both `serializer.cpp` and `json_schema_serializer.cpp`. Standard deviation uses Welford's online algorithm for numerical stability.

**Tech Stack:** C++20, nlohmann/json, GoogleTest, CLI11.

---

## Task 1: Standard Deviation (Welford's Algorithm)

The highest-value numeric improvement. Enables z-score outlier detection in Milestone 7.

**Files:**
- Modify: `src/analysis/field_descriptor.h:46` (add `stddev` field)
- Modify: `src/analysis/statistics.cpp:66-71` (add Welford accumulators), `src/analysis/statistics.cpp:232-240` (compute stddev post-loop)
- Modify: `src/output/serializer.cpp:153-165` (emit stddev in number stats)
- Modify: `src/output/json_schema_serializer.cpp:69-80` (emit stddev in extensions)
- Test: `tests/analysis/statistics_test.cpp`

**Step 1: Write failing tests for stddev**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, Stddev_BasicComputation) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 1}}),
        make_obs({{"val", 2}}),
        make_obs({{"val", 3}}),
        make_obs({{"val", 4}}),
        make_obs({{"val", 5}})
    };
    set_ptrs(rt, owned);
    rt.count = 5;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_TRUE(fd.has_number_stats);
    // Population stddev of {1,2,3,4,5} = sqrt(2) ≈ 1.41421356
    EXPECT_NEAR(fd.stddev, std::sqrt(2.0), 1e-9);
}

TEST(StatisticsComputerTest, Stddev_WelfordStability) {
    // Large offset dataset — naive (sum-of-squares) algorithm fails here
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 1000001}}),
        make_obs({{"val", 1000002}}),
        make_obs({{"val", 1000003}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    // Population stddev of {1000001,1000002,1000003} = sqrt(2/3) ≈ 0.81650
    double expected = std::sqrt(2.0 / 3.0);
    EXPECT_NEAR(fd.stddev, expected, 1e-6);
}

TEST(StatisticsComputerTest, Stddev_SingleValue) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 42}})
    };
    set_ptrs(rt, owned);
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_DOUBLE_EQ(fd.stddev, 0.0);
}
```

**Step 2: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: FAIL — `FieldDescriptor` has no `stddev` member.

**Step 3: Add `stddev` to FieldDescriptor**

In `src/analysis/field_descriptor.h`, add after `num_unique_values` (line 50):

```cpp
    double stddev = 0.0;
```

**Step 4: Implement Welford's algorithm in statistics.cpp**

In `src/analysis/statistics.cpp`, add Welford accumulators alongside existing number accumulators (after line 71):

```cpp
    // Welford's online algorithm accumulators
    double welford_mean = 0.0;
    double welford_m2 = 0.0;
    size_t welford_n = 0;
```

In the number branch of the main loop (after `unique_nums.insert(v);`, around line 106), add:

```cpp
            welford_n++;
            double delta = v - welford_mean;
            welford_mean += delta / static_cast<double>(welford_n);
            double delta2 = v - welford_mean;
            welford_m2 += delta * delta2;
```

In the number stats post-loop section (after `fd.num_unique_values = unique_nums.size();`, around line 239), add:

```cpp
        fd.stddev = (welford_n > 1)
            ? std::sqrt(welford_m2 / static_cast<double>(welford_n))
            : 0.0;
```

**Step 5: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: PASS — all stddev tests pass.

**Step 6: Add stddev to autoschema serializer**

In `src/output/serializer.cpp`, in the number stats block (after the `mean` line, around line 162), add:

```cpp
        field["stddev"] = fd.stddev;
```

**Step 7: Add stddev to JSON Schema serializer extensions**

In `src/output/json_schema_serializer.cpp`, the `x-autoschema` extension on each field isn't currently per-field — stddev goes into the standard output only, not into JSON Schema property schemas. No change needed here for now. (JSON Schema doesn't have a stddev keyword; it'll be in autoschema format and in x-autoschema extensions when Milestone 2 adds per-field extensions.)

**Step 8: Commit**

```bash
git add src/analysis/field_descriptor.h src/analysis/statistics.cpp src/output/serializer.cpp tests/analysis/statistics_test.cpp
git commit -m "feat: add standard deviation to number stats via Welford's algorithm"
```

---

## Task 2: Null Count and Null Rate

Expose explicit `null_count` and `null_rate` when a field has null values.

**Files:**
- Modify: `src/analysis/field_descriptor.h` (add `null_count`, `null_rate`)
- Modify: `src/analysis/statistics.cpp:127-132` (store null_count/rate after main loop)
- Modify: `src/output/serializer.cpp:113` (emit when > 0)
- Test: `tests/analysis/statistics_test.cpp`

**Step 1: Write failing tests**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, NullCount_FieldWithNulls) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"name"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}}),
        make_obs({{"name", nullptr}}),
        make_obs({{"name", "Carol"}}),
        make_obs({{"name", nullptr}})
    };
    set_ptrs(rt, owned);
    rt.count = 4;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("name"));
    EXPECT_EQ(fd.null_count, 2u);
    EXPECT_DOUBLE_EQ(fd.null_rate, 0.5);
}

TEST(StatisticsComputerTest, NullCount_NoNulls) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"age"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"age", 30}}),
        make_obs({{"age", 25}})
    };
    set_ptrs(rt, owned);
    rt.count = 2;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("age"));
    EXPECT_EQ(fd.null_count, 0u);
    EXPECT_DOUBLE_EQ(fd.null_rate, 0.0);
}

TEST(StatisticsComputerTest, NullCount_AllNull) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"x"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"x", nullptr}}),
        make_obs({{"x", nullptr}}),
        make_obs({{"x", nullptr}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("x"));
    EXPECT_EQ(fd.null_count, 3u);
    EXPECT_DOUBLE_EQ(fd.null_rate, 1.0);
}
```

**Step 2: Run tests to verify failure**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: FAIL — no `null_count` or `null_rate` members.

**Step 3: Add fields to FieldDescriptor**

In `src/analysis/field_descriptor.h`, add after `count` (line 29):

```cpp
    size_t null_count = 0;           // number of null observations
    double null_rate = 0.0;          // null_count / present_count (0.0 if no nulls)
```

**Step 4: Store null_count/rate in statistics.cpp**

In `src/analysis/statistics.cpp`, after computing `fd.count` (around line 132), add:

```cpp
    fd.null_count = null_count;
    fd.null_rate = present_count > 0
        ? static_cast<double>(null_count) / static_cast<double>(present_count)
        : 0.0;
```

**Step 5: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: PASS.

**Step 6: Add null_count/rate to autoschema serializer**

In `src/output/serializer.cpp`, in `serialize_field()`, after `field["count"]` (line 116), add:

```cpp
    if (fd.null_count > 0) {
        field["null_count"] = fd.null_count;
        field["null_rate"] = fd.null_rate;
    }
```

**Step 7: Commit**

```bash
git add src/analysis/field_descriptor.h src/analysis/statistics.cpp src/output/serializer.cpp tests/analysis/statistics_test.cpp
git commit -m "feat: add null_count and null_rate to field descriptors"
```

---

## Task 3: String Cardinality Label Serialization

The cardinality enum is already computed and stored on `FieldDescriptor.cardinality`. It just needs to be serialized.

**Files:**
- Modify: `src/output/serializer.cpp:133-151` (add cardinality to string stats output)
- Test: `tests/output/serializer_test.cpp`

**Step 1: Write failing test**

Add to `tests/output/serializer_test.cpp` (or `tests/analysis/statistics_test.cpp` — whichever has better infrastructure for checking serialized output). Since we're testing serializer behavior, use the serializer test:

First, read `tests/output/serializer_test.cpp` to understand the test pattern, then add a test that verifies the cardinality label appears in serialized output.

Alternatively, verify via the existing statistics tests that `fd.cardinality` is correct (already covered), then add a serializer test:

```cpp
TEST(SerializerTest, StringCardinalityLabel_Constant) {
    // Build a type with a constant string field, serialize, check for "cardinality" key
    // (Implementation depends on existing serializer test infrastructure)
}
```

**Better approach:** Since golden-file tests will validate serializer output, add the serialization logic and rely on golden-file update (Task 8) to validate. But we can add a targeted unit test.

In practice, the simplest approach: add the serialization line, then verify with an E2E check.

**Step 2: Add cardinality label to autoschema serializer**

In `src/output/serializer.cpp`, in the string stats block (after `if (fd.has_string_stats) {`, around line 133), add at the top:

```cpp
        // Cardinality label
        switch (fd.cardinality) {
            case autoschema::Cardinality::constant:    field["cardinality"] = "constant"; break;
            case autoschema::Cardinality::categorical: field["cardinality"] = "categorical"; break;
            case autoschema::Cardinality::unique:      field["cardinality"] = "unique"; break;
            case autoschema::Cardinality::freeform:    field["cardinality"] = "freeform"; break;
            case autoschema::Cardinality::empty:       break;  // omit if empty
        }
```

**Step 3: Write E2E verification test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(EndToEndTest, StringCardinalityLabels) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    // The "type" field in both variants is constant (always "user" or "org")
    bool found_constant = false;
    for (const auto& type : actual["types"]) {
        if (type["fields"].contains("type")) {
            const auto& f = type["fields"]["type"];
            if (f.contains("cardinality")) {
                EXPECT_EQ(f["cardinality"], "constant");
                found_constant = true;
            }
        }
    }
    EXPECT_TRUE(found_constant) << "Should find a constant cardinality label";
}
```

**Step 4: Run tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R EndToEndTest`
Expected: PASS (golden-file tests will fail — that's expected, fixed in Task 8).

**Step 5: Commit**

```bash
git add src/output/serializer.cpp tests/e2e/e2e_test.cpp
git commit -m "feat: serialize string cardinality label in output"
```

---

## Task 4: Numeric Cardinality Classification

Mirror the string cardinality classifier for number fields: `constant`, `binary`, `categorical`, `continuous`.

**Files:**
- Modify: `src/analysis/field_descriptor.h` (add `num_cardinality` string field)
- Modify: `src/analysis/statistics.cpp:232-240` (classify after computing number stats)
- Modify: `src/output/serializer.cpp:153-165` (emit num_cardinality)
- Test: `tests/analysis/statistics_test.cpp`

**Step 1: Write failing tests**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, NumCardinality_Constant) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"val"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"val", 42}}),
        make_obs({{"val", 42}}),
        make_obs({{"val", 42}})
    };
    set_ptrs(rt, owned);
    rt.count = 3;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("val"));
    EXPECT_EQ(fd.num_cardinality, "constant");
}

TEST(StatisticsComputerTest, NumCardinality_Binary) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"flag"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 50; ++i) {
        owned.push_back(make_obs({{"flag", i % 2}}));
    }
    set_ptrs(rt, owned);
    rt.count = 50;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("flag"));
    EXPECT_EQ(fd.num_cardinality, "binary");
}

TEST(StatisticsComputerTest, NumCardinality_Categorical) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"rating"}, g_intern);
    std::vector<ObjectObservation> owned;
    // 5 distinct values across 200 records: ratio = 0.025 < 0.05 threshold
    for (int i = 0; i < 200; ++i) {
        owned.push_back(make_obs({{"rating", (i % 5) + 1}}));
    }
    set_ptrs(rt, owned);
    rt.count = 200;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("rating"));
    EXPECT_EQ(fd.num_cardinality, "categorical");
}

TEST(StatisticsComputerTest, NumCardinality_Continuous) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"score"}, g_intern);
    std::vector<ObjectObservation> owned;
    for (int i = 0; i < 100; ++i) {
        owned.push_back(make_obs({{"score", i * 1.1}}));
    }
    set_ptrs(rt, owned);
    rt.count = 100;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& fd = reg.at(0).field_descriptors.at(g_intern.find("score"));
    EXPECT_EQ(fd.num_cardinality, "continuous");
}
```

**Step 2: Run tests to verify failure**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: FAIL — no `num_cardinality` member.

**Step 3: Add `num_cardinality` to FieldDescriptor**

In `src/analysis/field_descriptor.h`, add after `stddev` (from Task 1):

```cpp
    std::string num_cardinality;         // "constant", "binary", "categorical", "continuous"
```

**Step 4: Compute numeric cardinality in statistics.cpp**

In `src/analysis/statistics.cpp`, after `fd.num_unique_values = unique_nums.size();` (around line 239), add:

```cpp
        // Numeric cardinality classification
        if (unique_nums.size() == 1) {
            fd.num_cardinality = "constant";
        } else if (unique_nums.size() == 2) {
            fd.num_cardinality = "binary";
        } else if (unique_nums.size() <= cardinality_threshold_ &&
                   static_cast<double>(unique_nums.size()) / static_cast<double>(number_count) <= categorical_ratio_) {
            fd.num_cardinality = "categorical";
        } else {
            fd.num_cardinality = "continuous";
        }
```

**Step 5: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: PASS.

**Step 6: Add num_cardinality to serializer**

In `src/output/serializer.cpp`, in number stats block, after `field["unique_values"]` (around line 164), add:

```cpp
        if (!fd.num_cardinality.empty()) {
            field["num_cardinality"] = fd.num_cardinality;
        }
```

**Step 7: Commit**

```bash
git add src/analysis/field_descriptor.h src/analysis/statistics.cpp src/output/serializer.cpp tests/analysis/statistics_test.cpp
git commit -m "feat: add numeric cardinality classification (constant/binary/categorical/continuous)"
```

---

## Task 5: Type Signature Strings

Add a `"signature"` field to each type that compactly describes it, e.g., `"{id, name, email, age, type}"`.

**Files:**
- Modify: `src/analysis/type_registry.h:16` (add `signature` to `RegisteredType`)
- Modify: `src/analysis/statistics.cpp` (generate signature after computing all field stats for a type)
- Modify: `src/output/serializer.cpp:29-64` (emit signature per type)
- Test: `tests/analysis/statistics_test.cpp`

**Step 1: Write failing tests**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, TypeSignature_SmallType) {
    TypeRegistry reg;
    RegisteredType rt;
    rt.field_union = autoschema::test::intern_fields({"age", "email", "name"}, g_intern);
    std::vector<ObjectObservation> owned = {
        make_obs({{"name", "Alice"}, {"email", "a@b.com"}, {"age", 30}})
    };
    set_ptrs(rt, owned);
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    // Signature should list fields sorted alphabetically (field_union is sorted by interned ID,
    // but signature should use resolved names sorted alphabetically)
    EXPECT_FALSE(reg.at(0).signature.empty());
    // All 3 fields fit, so no truncation
    EXPECT_EQ(reg.at(0).signature.find("..."), std::string::npos);
}

TEST(StatisticsComputerTest, TypeSignature_Truncated) {
    TypeRegistry reg;
    RegisteredType rt;
    // Create a type with 12 fields — signature should show top N by presence + "+K"
    std::vector<std::string> field_names;
    for (int i = 0; i < 12; ++i) {
        field_names.push_back("field_" + std::to_string(i));
    }
    rt.field_union = autoschema::test::intern_fields(field_names, g_intern);
    json obj;
    for (const auto& f : field_names) {
        obj[f] = "val";
    }
    std::vector<ObjectObservation> owned = { make_obs(obj) };
    set_ptrs(rt, owned);
    rt.count = 1;
    reg.add_type(std::move(rt));

    StatisticsComputer sc;
    EXPECT_EQ(sc.compute(reg), 0);

    const auto& sig = reg.at(0).signature;
    EXPECT_FALSE(sig.empty());
    // Should contain a truncation indicator since 12 > the display limit
    // The exact format depends on implementation, but should start with "{" and end with "}"
    EXPECT_EQ(sig.front(), '{');
    EXPECT_EQ(sig.back(), '}');
}
```

**Step 2: Run tests to verify failure**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: FAIL — no `signature` member on `RegisteredType`.

**Step 3: Add `signature` to RegisteredType**

In `src/analysis/type_registry.h`, add after `confidence` (line 32):

```cpp
    // Compact type description: "{field1, field2, ...+N}"
    std::string signature;
```

**Step 4: Generate signature in statistics.cpp**

In `src/analysis/statistics.cpp`, the `compute()` function iterates types, then fields. After computing all field stats for a type, generate the signature. Add a new private helper to `StatisticsComputer` or compute it inline.

After the per-field loop in `compute()`, for each type, add signature generation. This requires access to `intern_` table. Since `StatisticsComputer` doesn't hold a reference to the intern table, we need to pass it in or compute signatures in a separate loop.

**Approach:** Add a `set_intern_table()` method to `StatisticsComputer`, or compute signatures in `main.cpp` after statistics. The cleaner approach: compute signatures inside `compute()` by passing the intern table, or add a separate `compute_signatures()` method.

Actually, the simplest approach: add a `generate_signatures()` method on `StatisticsComputer` that takes the registry and intern table. Call it from `main.cpp` after `sc.compute(reg)`.

In `src/analysis/statistics.h`, add:

```cpp
    // Generate type signatures (call after compute())
    static void generate_signatures(TypeRegistry& registry, const StringInternTable& intern);
```

In `src/analysis/statistics.cpp`, add:

```cpp
void StatisticsComputer::generate_signatures(TypeRegistry& registry,
                                              const StringInternTable& intern) {
    constexpr size_t MAX_DISPLAY_FIELDS = 8;

    for (size_t i = 0; i < registry.size(); ++i) {
        auto& type = registry.at_mut(i);
        if (type.field_union.empty()) {
            type.signature = "{}";
            continue;
        }

        // Collect field names, sort by presence (descending), then alphabetically
        struct FieldEntry {
            std::string name;
            double presence;
        };
        std::vector<FieldEntry> entries;
        entries.reserve(type.field_union.size());
        for (uint32_t fid : type.field_union) {
            double pres = 0.0;
            auto it = type.field_descriptors.find(fid);
            if (it != type.field_descriptors.end()) {
                pres = it->second.presence;
            }
            entries.push_back({intern.resolve(fid), pres});
        }
        std::sort(entries.begin(), entries.end(), [](const FieldEntry& a, const FieldEntry& b) {
            if (a.presence != b.presence) return a.presence > b.presence;
            return a.name < b.name;
        });

        std::string sig = "{";
        size_t show = std::min(entries.size(), MAX_DISPLAY_FIELDS);
        for (size_t j = 0; j < show; ++j) {
            if (j > 0) sig += ", ";
            sig += entries[j].name;
        }
        if (entries.size() > MAX_DISPLAY_FIELDS) {
            sig += ", ...+" + std::to_string(entries.size() - MAX_DISPLAY_FIELDS);
        }
        sig += "}";
        type.signature = std::move(sig);
    }
}
```

In `src/main.cpp`, after `sc.compute(reg)` (around line 168), add:

```cpp
    autoschema::StatisticsComputer::generate_signatures(reg, intern_table);
```

**Step 5: Run tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: PASS.

**Step 6: Add signature to serializer**

In `src/output/serializer.cpp`, in the type serialization loop, after `type_obj["count"]` (line 39), add:

```cpp
        if (!rt.signature.empty()) {
            type_obj["signature"] = rt.signature;
        }
```

**Step 7: Commit**

```bash
git add src/analysis/type_registry.h src/analysis/statistics.h src/analysis/statistics.cpp src/output/serializer.cpp src/main.cpp tests/analysis/statistics_test.cpp
git commit -m "feat: add type signature strings to output"
```

---

## Task 6: Absolute Count per Type at Root

Add `"count"` alongside `"frequency"` in the root's type references. Currently root only shows frequency when multiple types exist.

**Files:**
- Modify: `src/output/serializer.cpp:86-98` (add count to root type entries)
- Test: `tests/e2e/e2e_test.cpp`

**Step 1: Write failing test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(EndToEndTest, RootTypeAbsoluteCounts) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    // design_doc_example has 2 root types (org and user), each with count 2
    ASSERT_TRUE(actual["root"].contains("types"));
    for (const auto& rt : actual["root"]["types"]) {
        ASSERT_TRUE(rt.contains("count")) << "Root type reference should have 'count'";
        EXPECT_GT(rt["count"].get<size_t>(), 0u);
    }
    // Total counts should sum to total_records
    size_t sum = 0;
    for (const auto& rt : actual["root"]["types"]) {
        sum += rt["count"].get<size_t>();
    }
    EXPECT_EQ(sum, actual["meta"]["total_records"].get<size_t>());
}
```

**Step 2: Run test to verify failure**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RootTypeAbsoluteCounts`
Expected: FAIL — no `count` in root type references.

**Step 3: Add count to root type entries in serializer**

In `src/output/serializer.cpp`, in the multi-root-type branch (around line 92-96), change the push_back to include count:

```cpp
            types_arr.push_back({{"type", idx}, {"frequency", freq}, {"count", registry.at(idx).count}});
```

**Step 4: Run test to verify pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R RootTypeAbsoluteCounts`
Expected: PASS.

**Step 5: Commit**

```bash
git add src/output/serializer.cpp tests/e2e/e2e_test.cpp
git commit -m "feat: add absolute count per type in root descriptor"
```

---

## Task 7: --output FILE Flag

Write schema output to a file instead of stdout.

**Files:**
- Modify: `src/main.cpp` (add CLI11 flag, redirect output)
- Modify: `src/config.h` (add output_file field)
- Test: `tests/e2e/e2e_test.cpp`

**Step 1: Write failing test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(EndToEndTest, OutputFileFlag) {
    // Use a temp file
    std::string tmpfile = "/tmp/autoschema_test_output_" + std::to_string(getpid()) + ".json";

    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        std::string(TEST_DATA_DIR) + "/single_object.json --output " + tmpfile,
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);

    // stdout should be empty (output went to file)
    EXPECT_TRUE(stdout_output.empty()) << "stdout should be empty when --output is used, got: " << stdout_output;

    // File should contain valid JSON
    std::string file_content = read_file(tmpfile);
    json actual = json::parse(file_content, nullptr, false);
    EXPECT_FALSE(actual.is_discarded()) << "Output file should contain valid JSON";
    EXPECT_EQ(actual["meta"]["total_records"], 1);

    // Cleanup
    std::remove(tmpfile.c_str());
}
```

**Step 2: Run test to verify failure**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R OutputFileFlag`
Expected: FAIL — unknown option `--output`.

**Step 3: Add --output flag to config and main.cpp**

In `src/config.h`, add to `AnalysisConfig`:

```cpp
    std::string output_file;             // empty = stdout
```

In `src/main.cpp`, add the CLI option after the `--output-format` option (around line 69):

```cpp
    app.add_option("-o,--output", config.output_file,
                   "Write output to file instead of stdout");
```

Then change the output section at the bottom (around line 193-194) from:

```cpp
    int indent = config.compact ? -1 : 2;
    std::printf("%s\n", output.dump(indent).c_str());
```

to:

```cpp
    int indent = config.compact ? -1 : 2;
    std::string output_str = output.dump(indent) + "\n";
    if (!config.output_file.empty()) {
        FILE* f = std::fopen(config.output_file.c_str(), "w");
        if (!f) {
            std::fprintf(stderr, "Error: cannot open output file: %s\n", config.output_file.c_str());
            return 1;
        }
        std::fwrite(output_str.data(), 1, output_str.size(), f);
        std::fclose(f);
    } else {
        std::fwrite(output_str.data(), 1, output_str.size(), stdout);
    }
```

**Step 4: Run test to verify pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R OutputFileFlag`
Expected: PASS.

**Step 5: Commit**

```bash
git add src/config.h src/main.cpp tests/e2e/e2e_test.cpp
git commit -m "feat: add --output/-o flag to write schema to file"
```

---

## Task 8: Update Golden Files

All previous tasks add new fields to the output. Golden-file tests compare exact JSON equality, so they need updating.

**Files:**
- Modify: All 12 files in `test_data/expected/*.expected.json`

**Step 1: Rebuild and verify which golden tests fail**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R E2EGolden`
Expected: Multiple golden-file tests fail due to new fields (cardinality, null_count, null_rate, num_cardinality, stddev, signature, root count).

**Step 2: Regenerate all golden files**

For each golden test case, run autoschema and capture output:

```bash
./build/autoschema test_data/design_doc_example.ndjson > test_data/expected/design_doc_example.expected.json
./build/autoschema test_data/nested_orders.json > test_data/expected/nested_orders.expected.json
./build/autoschema test_data/mixed_types_nested.json > test_data/expected/mixed_types_nested.expected.json
./build/autoschema test_data/single_object.json > test_data/expected/single_object.expected.json
./build/autoschema test_data/simple_array.json > test_data/expected/simple_array.expected.json
./build/autoschema test_data/with_comments.jsonc > test_data/expected/with_comments.expected.json
./build/autoschema test_data/api_envelope.json > test_data/expected/api_envelope.expected.json
./build/autoschema test_data/string_formats.ndjson > test_data/expected/string_formats.expected.json
./build/autoschema test_data/log_data.ndjson > test_data/expected/log_data.expected.json
./build/autoschema test_data/deep_nested.json > test_data/expected/deep_nested.expected.json
./build/autoschema test_data/empty.json > test_data/expected/empty.expected.json
./build/autoschema test_data/always_empty_arrays.ndjson > test_data/expected/always_empty_arrays.expected.json
```

**Step 3: Diff golden files to verify only new fields differ**

Run: `git diff test_data/expected/` and review. Verify:
- New fields: `cardinality`, `null_count`, `null_rate`, `num_cardinality`, `stddev`, `signature`, root `count`
- No existing fields changed (same values for presence, count, min, max, mean, etc.)

**Step 4: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests pass (509 existing + new tests from Tasks 1-7).

**Step 5: Commit**

```bash
git add test_data/expected/
git commit -m "test: update golden files for output enrichment (FR-1)"
```

---

## Task 9: Performance Verification

Verify no performance regression on providers.json.

**Step 1: Build Release and benchmark**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
```

Expected: Under 2s (baseline ~0.95s). Welford's algorithm adds 2 multiplies and 2 additions per number value — negligible. Signature generation is O(types * fields * log(fields)) — negligible.

**Step 2: Commit benchmark note (if needed)**

If performance is fine, no commit needed. If regression found, profile and optimize before proceeding.

---

## Summary: Task Order and Dependencies

| Task | Description | Depends On | Files Modified |
|------|-------------|------------|----------------|
| 1 | Standard deviation (Welford) | — | field_descriptor.h, statistics.cpp, serializer.cpp |
| 2 | Null count/rate | — | field_descriptor.h, statistics.cpp, serializer.cpp |
| 3 | String cardinality label | — | serializer.cpp |
| 4 | Numeric cardinality | Task 1 (stddev field exists) | field_descriptor.h, statistics.cpp, serializer.cpp |
| 5 | Type signatures | — | type_registry.h, statistics.h, statistics.cpp, serializer.cpp, main.cpp |
| 6 | Root absolute counts | — | serializer.cpp |
| 7 | --output flag | — | config.h, main.cpp |
| 8 | Golden file update | Tasks 1-7 | test_data/expected/*.expected.json |
| 9 | Performance verification | Task 8 | — |

Tasks 1-3 and 5-7 are independent and can be parallelized. Task 4 depends on Task 1 (shares the field_descriptor.h additions). Task 8 must follow all others. Task 9 follows Task 8.
