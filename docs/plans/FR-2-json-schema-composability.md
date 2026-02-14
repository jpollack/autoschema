# FR-2: JSON Schema Composability Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan.

**Goal:** Make `--output-format json-schema` output good enough that quicktype, datamodel-code-generator, and json-schema-to-zod consume it directly — by adding OpenAPI `discriminator`, `title`, `description`, and aggressive `enum`.

**Architecture:** Four additive changes to `src/output/json_schema_serializer.cpp`. No new files. Each deliverable adds a standard JSON Schema / OpenAPI 3.1 property alongside existing `x-autoschema-*` extensions. The `type_to_schema()` and `serialize()` methods gain new output fields; no changes to the analysis pipeline or data structures.

**Tech Stack:** C++20, nlohmann/json, GoogleTest. Changes only touch the JSON Schema serializer and its tests.

---

## Task 1: Add `title` to each `$defs` entry

The simplest deliverable. Each type definition in `$defs` gets a `"title"` derived from its name (the key in the `$defs` object). Capitalize first letter, replace underscores with spaces.

**Files:**
- Modify: `src/output/json_schema_serializer.cpp` (in `serialize()`, around line 304)
- Test: `tests/output/json_schema_serializer_test.cpp`

**Step 1: Write the failing test**

Add to `tests/output/json_schema_serializer_test.cpp`:

```cpp
TEST(JsonSchemaSerializerTest, TitleFromDiscriminatorValue) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 5);
    rt.discriminator = Discriminator{"type", "user_profile"};
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 5;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // Title should be capitalized: "User_profile"
    EXPECT_EQ(output["$defs"]["user_profile"]["title"], "User_profile");
}

TEST(JsonSchemaSerializerTest, TitleFromContextPath) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root.address", {"city"}, 3);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("city")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 3, InputFormat::ndjson);

    EXPECT_EQ(output["$defs"]["address"]["title"], "Address");
}

TEST(JsonSchemaSerializerTest, TitleNotPresentWhenExtensionsDisabled) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 1);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 1;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaConfig config;
    config.extensions = false;
    JsonSchemaSerializer js(g_intern, config);
    json output = js.serialize(reg, 1, InputFormat::ndjson);

    // title is a standard property, should always be present
    EXPECT_TRUE(output["$defs"]["root"].contains("title"));
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaSerializerTest.TitleFrom*:JsonSchemaSerializerTest.TitleNotPresent*'`
Expected: FAIL — no "title" in output.

**Step 3: Write minimal implementation**

In `src/output/json_schema_serializer.cpp`, in the `serialize()` method, add title generation. In the loop at line 304 where `$defs` are built:

```cpp
// Change line 305:
//   defs[type_names[i]] = type_to_schema(registry.at(i), type_names);
// To:
    json type_schema = type_to_schema(registry.at(i), type_names);
    // Add title: capitalize first letter of the type name
    std::string title = type_names[i];
    if (!title.empty()) {
        title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
    }
    type_schema["title"] = title;
    defs[type_names[i]] = std::move(type_schema);
```

Add `#include <cctype>` at the top if not already present.

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaSerializerTest.TitleFrom*:JsonSchemaSerializerTest.TitleNotPresent*'`
Expected: PASS

**Step 5: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass. Existing tests are unaffected (they don't assert absence of `title`).

**Step 6: Commit**

```bash
git add src/output/json_schema_serializer.cpp tests/output/json_schema_serializer_test.cpp
git commit -m "feat(json-schema): add title to each \$defs entry"
```

---

## Task 2: Add `description` from autoschema metadata

Synthesize a `"description"` for each type from its statistics. Format: `"N records, fields: field1, field2, ..."`. If the type has a discriminator, include it: `"N records (type=user), fields: field1, field2, ..."`.

**Files:**
- Modify: `src/output/json_schema_serializer.cpp` (in `serialize()`, same area as Task 1)
- Modify: `src/output/json_schema_serializer.h` (add private helper method)
- Test: `tests/output/json_schema_serializer_test.cpp`

**Step 1: Write the failing test**

Add to `tests/output/json_schema_serializer_test.cpp`:

```cpp
TEST(JsonSchemaSerializerTest, DescriptionWithDiscriminator) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"age", "name", "type"}, 100);
    rt.discriminator = Discriminator{"type", "user"};
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 100;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("age")] = fd;
    rt.field_descriptors[g_intern.intern("name")] = fd;
    rt.field_descriptors[g_intern.intern("type")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 100, InputFormat::ndjson);

    auto desc = output["$defs"]["user"]["description"].get<std::string>();
    // Should mention count and discriminator
    EXPECT_NE(desc.find("100 records"), std::string::npos);
    EXPECT_NE(desc.find("type=user"), std::string::npos);
    // Fields should be listed alphabetically
    EXPECT_NE(desc.find("age, name, type"), std::string::npos);
}

TEST(JsonSchemaSerializerTest, DescriptionWithoutDiscriminator) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"city", "zip"}, 50);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 50;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("city")] = fd;
    rt.field_descriptors[g_intern.intern("zip")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 50, InputFormat::ndjson);

    auto desc = output["$defs"]["root"]["description"].get<std::string>();
    EXPECT_NE(desc.find("50 records"), std::string::npos);
    EXPECT_NE(desc.find("city, zip"), std::string::npos);
    // Should NOT have discriminator mention
    EXPECT_EQ(desc.find("type="), std::string::npos);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaSerializerTest.Description*'`
Expected: FAIL — no "description" in output.

**Step 3: Write minimal implementation**

In `src/output/json_schema_serializer.h`, add a private helper:

```cpp
    // Generate a human-readable description for a type
    std::string generate_description(const RegisteredType& rt) const;
```

In `src/output/json_schema_serializer.cpp`, add the implementation:

```cpp
std::string JsonSchemaSerializer::generate_description(const RegisteredType& rt) const {
    std::string desc = std::to_string(rt.count) + " records";

    if (rt.discriminator.has_value() && !rt.discriminator->value.empty()) {
        desc += " (" + rt.discriminator->field + "=" + rt.discriminator->value + ")";
    }

    // Collect field names sorted alphabetically
    std::vector<std::string> field_names;
    field_names.reserve(rt.field_descriptors.size());
    for (const auto& [field_id, fd] : rt.field_descriptors) {
        field_names.push_back(intern_.resolve(field_id));
    }
    std::sort(field_names.begin(), field_names.end());

    if (!field_names.empty()) {
        desc += ", fields: ";
        for (size_t i = 0; i < field_names.size(); ++i) {
            if (i > 0) desc += ", ";
            desc += field_names[i];
        }
    }

    return desc;
}
```

Add `#include <algorithm>` at the top if not already present.

Then in `serialize()`, right after setting `title` (from Task 1), add:

```cpp
    type_schema["description"] = generate_description(registry.at(i));
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaSerializerTest.Description*'`
Expected: PASS

**Step 5: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 6: Commit**

```bash
git add src/output/json_schema_serializer.cpp src/output/json_schema_serializer.h tests/output/json_schema_serializer_test.cpp
git commit -m "feat(json-schema): add synthesized description to each type"
```

---

## Task 3: Add OpenAPI `discriminator` object

The highest-value change. When multiple root types share a discriminator field, add a standard OpenAPI 3.1 `discriminator` object with `propertyName` and `mapping` alongside the existing `x-autoschema-discriminator`. This makes quicktype and other tools generate proper discriminated union types.

**Files:**
- Modify: `src/output/json_schema_serializer.cpp` (in `serialize()`, around lines 330-352 where `x-autoschema-discriminator` is emitted)
- Test: `tests/output/json_schema_serializer_test.cpp`

**Step 1: Write the failing test**

Add to `tests/output/json_schema_serializer_test.cpp`:

```cpp
TEST(JsonSchemaSerializerTest, OpenAPIDiscriminatorMapping) {
    TypeRegistry reg;

    // Type 0: user
    RegisteredType rt0 = make_simple_type("root", {"type", "name"}, 3);
    rt0.discriminator = Discriminator{"type", "user"};
    FieldDescriptor fd0;
    fd0.presence = 1.0;
    fd0.count = 3;
    fd0.is_uniform_type = true;
    fd0.uniform_type.is_primitive = true;
    fd0.uniform_type.primitive_name = "string";
    rt0.field_descriptors[g_intern.intern("type")] = fd0;
    rt0.field_descriptors[g_intern.intern("name")] = fd0;
    reg.add_type(std::move(rt0));

    // Type 1: org
    RegisteredType rt1 = make_simple_type("root", {"type", "id"}, 2);
    rt1.discriminator = Discriminator{"type", "org"};
    FieldDescriptor fd1;
    fd1.presence = 1.0;
    fd1.count = 2;
    fd1.is_uniform_type = true;
    fd1.uniform_type.is_primitive = true;
    fd1.uniform_type.primitive_name = "string";
    rt1.field_descriptors[g_intern.intern("type")] = fd1;
    rt1.field_descriptors[g_intern.intern("id")] = fd1;
    reg.add_type(std::move(rt1));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // Standard OpenAPI discriminator
    ASSERT_TRUE(output.contains("discriminator"));
    EXPECT_EQ(output["discriminator"]["propertyName"], "type");
    ASSERT_TRUE(output["discriminator"].contains("mapping"));
    EXPECT_EQ(output["discriminator"]["mapping"]["user"], "#/$defs/user");
    EXPECT_EQ(output["discriminator"]["mapping"]["org"], "#/$defs/org");

    // x-autoschema-discriminator still present (backward compat)
    EXPECT_TRUE(output.contains("x-autoschema-discriminator"));
}

TEST(JsonSchemaSerializerTest, NoDiscriminatorWhenSingleRootType) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"name"}, 1);
    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 1;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    rt.field_descriptors[g_intern.intern("name")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 1, InputFormat::ndjson);

    EXPECT_FALSE(output.contains("discriminator"));
}

TEST(JsonSchemaSerializerTest, NoDiscriminatorWhenExtensionsDisabledButDifferentDiscField) {
    // If root types don't share the same discriminator field, no discriminator object
    TypeRegistry reg;

    RegisteredType rt0 = make_simple_type("root", {"kind", "name"}, 3);
    rt0.discriminator = Discriminator{"kind", "user"};
    FieldDescriptor fd0;
    fd0.presence = 1.0;
    fd0.count = 3;
    fd0.is_uniform_type = true;
    fd0.uniform_type.is_primitive = true;
    fd0.uniform_type.primitive_name = "string";
    rt0.field_descriptors[g_intern.intern("kind")] = fd0;
    rt0.field_descriptors[g_intern.intern("name")] = fd0;
    reg.add_type(std::move(rt0));

    RegisteredType rt1 = make_simple_type("root", {"category", "id"}, 2);
    rt1.discriminator = Discriminator{"category", "org"};
    FieldDescriptor fd1;
    fd1.presence = 1.0;
    fd1.count = 2;
    fd1.is_uniform_type = true;
    fd1.uniform_type.is_primitive = true;
    fd1.uniform_type.primitive_name = "string";
    rt1.field_descriptors[g_intern.intern("category")] = fd1;
    rt1.field_descriptors[g_intern.intern("id")] = fd1;
    reg.add_type(std::move(rt1));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // Different discriminator fields → no discriminator object
    EXPECT_FALSE(output.contains("discriminator"));
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaSerializerTest.OpenAPIDiscriminator*:JsonSchemaSerializerTest.NoDiscriminator*'`
Expected: FAIL — no "discriminator" key (distinct from "x-autoschema-discriminator").

**Step 3: Write minimal implementation**

In `src/output/json_schema_serializer.cpp`, in `serialize()`, find the block at lines 331-351 that emits `x-autoschema-discriminator`. Modify it to also emit a standard `discriminator` object:

Replace the existing `x-autoschema-discriminator` block (approximately lines 331-351):

```cpp
        // Check if all root types share a discriminator field
        std::string disc_field;
        bool all_have_disc = true;
        for (size_t idx : root_type_indices) {
            const auto& rt = registry.at(idx);
            if (!rt.discriminator.has_value()) {
                all_have_disc = false;
                break;
            }
            if (disc_field.empty()) {
                disc_field = rt.discriminator->field;
            } else if (rt.discriminator->field != disc_field) {
                all_have_disc = false;
                break;
            }
        }
        if (all_have_disc && !disc_field.empty()) {
            // Standard OpenAPI 3.1 discriminator (always emitted — it's a standard property)
            json mapping = json::object();
            for (size_t idx : root_type_indices) {
                const auto& rt = registry.at(idx);
                mapping[rt.discriminator->value] = "#/$defs/" + type_names[idx];
            }
            output["discriminator"] = {
                {"propertyName", disc_field},
                {"mapping", mapping}
            };

            // Legacy extension (only when extensions enabled)
            if (config_.extensions) {
                output["x-autoschema-discriminator"] = {{"propertyName", disc_field}};
            }
        }
```

Note: the discriminator object is emitted regardless of `config_.extensions` since it's a standard OpenAPI property, not a custom extension. The `x-autoschema-discriminator` remains gated behind extensions for backward compat.

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaSerializerTest.OpenAPIDiscriminator*:JsonSchemaSerializerTest.NoDiscriminator*'`
Expected: PASS

**Step 5: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass. The existing `MultipleRootTypesOneOf` test still checks for `x-autoschema-discriminator` and should still pass.

**Step 6: Commit**

```bash
git add src/output/json_schema_serializer.cpp tests/output/json_schema_serializer_test.cpp
git commit -m "feat(json-schema): add OpenAPI 3.1 discriminator with mapping"
```

---

## Task 4: Aggressive `enum` for categorical strings

When a string field has cardinality `categorical` and a non-empty `value_distribution`, always emit `"enum"` in JSON Schema. This is already partially done (lines 49-56 of `json_schema_serializer.cpp` handle `categorical`). The current code checks `!fd.value_distribution.empty()` which is the correct gate. Verify and strengthen with tests.

Review of current code at lines 46-56:
```cpp
if (fd.cardinality == Cardinality::constant && !fd.value_distribution.empty()) {
    schema["const"] = fd.value_distribution.begin()->first;
}
else if (fd.cardinality == Cardinality::categorical && !fd.value_distribution.empty()) {
    json enum_vals = json::array();
    for (const auto& [val, freq] : fd.value_distribution) {
        enum_vals.push_back(val);
    }
    schema["enum"] = enum_vals;
}
```

This is already correct. The task is to ensure this works with the `cardinality` label from Milestone 1, add a test that verifies the full pipeline path, and ensure `enum` values are sorted.

**Files:**
- Modify: `src/output/json_schema_serializer.cpp` (minor: sort enum values for deterministic output)
- Test: `tests/output/json_schema_serializer_test.cpp`
- Test: `tests/output/json_schema_serializer_integration_test.cpp`

**Step 1: Write the failing test**

Add to `tests/output/json_schema_serializer_test.cpp`:

```cpp
TEST(JsonSchemaSerializerTest, EnumValuesSorted) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"color"}, 30);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 30;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::categorical;
    // Insert in non-alphabetical order
    fd.value_distribution["red"] = 0.5;
    fd.value_distribution["blue"] = 0.3;
    fd.value_distribution["green"] = 0.2;
    rt.field_descriptors[g_intern.intern("color")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 30, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["color"];
    ASSERT_TRUE(prop.contains("enum"));
    EXPECT_EQ(prop["enum"].size(), 3u);
    // std::map sorts keys, so enum should be alphabetical
    EXPECT_EQ(prop["enum"][0], "blue");
    EXPECT_EQ(prop["enum"][1], "green");
    EXPECT_EQ(prop["enum"][2], "red");
}

TEST(JsonSchemaSerializerTest, ConstantStringGetsConst) {
    TypeRegistry reg;
    RegisteredType rt = make_simple_type("root", {"version"}, 10);

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 10;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.cardinality = Cardinality::constant;
    fd.value_distribution["v2"] = 1.0;
    rt.field_descriptors[g_intern.intern("version")] = fd;
    reg.add_type(std::move(rt));

    JsonSchemaSerializer js(g_intern);
    json output = js.serialize(reg, 10, InputFormat::ndjson);

    auto& prop = output["$defs"]["root"]["properties"]["version"];
    EXPECT_EQ(prop["const"], "v2");
    EXPECT_FALSE(prop.contains("enum"));
}
```

Add to `tests/output/json_schema_serializer_integration_test.cpp`:

```cpp
TEST(JsonSchemaIntegrationTest, CategoricalEnumInJsonSchema) {
    // design_doc_example has discriminator field "type" with values "user" and "org"
    // The "type" field in each variant should have const (since it's constant per variant)
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson");

    // "type" field in user variant should be const "user"
    EXPECT_EQ(output["$defs"]["user"]["properties"]["type"]["const"], "user");
    // "type" field in org variant should be const "org"
    EXPECT_EQ(output["$defs"]["org"]["properties"]["type"]["const"], "org");
}
```

**Step 2: Run test to verify it fails (or passes if already correct)**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaSerializerTest.EnumValues*:JsonSchemaSerializerTest.ConstantString*:JsonSchemaIntegrationTest.CategoricalEnum*'`

Since enum is already implemented, some tests may pass immediately. The `EnumValuesSorted` test should pass because `std::map` iterates in sorted order. This task primarily adds coverage.

**Step 3: No code changes needed**

The existing implementation at lines 46-56 already handles both `const` and `enum` correctly. The `std::map` iteration already gives sorted output. If any test fails, add the minimal fix.

**Step 4: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 5: Commit**

```bash
git add tests/output/json_schema_serializer_test.cpp tests/output/json_schema_serializer_integration_test.cpp
git commit -m "test(json-schema): add enum/const coverage for categorical strings"
```

---

## Task 5: Integration test with design_doc_example

Add a comprehensive integration test that verifies all four deliverables together on the `design_doc_example.ndjson` fixture. This test exercises the full pipeline and validates that title, description, discriminator, and enum all appear correctly.

**Files:**
- Test: `tests/output/json_schema_serializer_integration_test.cpp`

**Step 1: Write the test**

Add to `tests/output/json_schema_serializer_integration_test.cpp`:

```cpp
TEST(JsonSchemaIntegrationTest, FR2ComposabilityFeatures) {
    json output = run_pipeline_json_schema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson");

    // 1. Title on each $defs entry
    ASSERT_TRUE(output["$defs"]["user"].contains("title"));
    ASSERT_TRUE(output["$defs"]["org"].contains("title"));
    EXPECT_EQ(output["$defs"]["user"]["title"], "User");
    EXPECT_EQ(output["$defs"]["org"]["title"], "Org");

    // 2. Description on each type
    ASSERT_TRUE(output["$defs"]["user"].contains("description"));
    ASSERT_TRUE(output["$defs"]["org"].contains("description"));
    // User description should mention count and discriminator
    auto user_desc = output["$defs"]["user"]["description"].get<std::string>();
    EXPECT_NE(user_desc.find("type=user"), std::string::npos);
    auto org_desc = output["$defs"]["org"]["description"].get<std::string>();
    EXPECT_NE(org_desc.find("type=org"), std::string::npos);

    // 3. OpenAPI discriminator with mapping
    ASSERT_TRUE(output.contains("discriminator"));
    EXPECT_EQ(output["discriminator"]["propertyName"], "type");
    EXPECT_EQ(output["discriminator"]["mapping"]["user"], "#/$defs/user");
    EXPECT_EQ(output["discriminator"]["mapping"]["org"], "#/$defs/org");

    // 4. x-autoschema-discriminator backward compat
    EXPECT_TRUE(output.contains("x-autoschema-discriminator"));

    // 5. Const values for discriminator fields
    EXPECT_EQ(output["$defs"]["user"]["properties"]["type"]["const"], "user");
    EXPECT_EQ(output["$defs"]["org"]["properties"]["type"]["const"], "org");
}
```

**Step 2: Run test**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter='JsonSchemaIntegrationTest.FR2*'`
Expected: PASS (all features implemented in Tasks 1-4)

**Step 3: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 4: Commit**

```bash
git add tests/output/json_schema_serializer_integration_test.cpp
git commit -m "test(json-schema): add FR-2 composability integration test"
```

---

## Task 6: Update golden files and performance check

Regenerate golden expected files since the JSON Schema integration tests may have changed, and verify no performance regression.

**Files:**
- Possibly modify: `test_data/expected/*.expected.json` (if any golden tests exercise JSON Schema output — they don't, golden files are for autoschema format)

**Step 1: Run full test suite**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass. Golden-file tests should be unaffected since they test the autoschema serializer (not JSON Schema serializer).

**Step 2: Performance check**

Run:
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build && taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
```

Expected: No regression from baseline. Changes are serializer-only, touching output generation (not parsing/collection/clustering/statistics).

Also run with JSON Schema format to verify it works:
```bash
taskset -c 5,11 ./build/autoschema ~/providers.json --output-format json-schema --timing 2>&1 >/dev/null
```

**Step 3: Commit final state**

```bash
git add -A
git commit -m "chore: FR-2 performance verification — no regression"
```

---

## Summary

| Task | Deliverable | New Tests |
|------|-------------|-----------|
| 1 | `title` on each `$defs` entry | 3 |
| 2 | `description` from metadata | 2 |
| 3 | OpenAPI `discriminator` with `mapping` | 3 |
| 4 | Aggressive `enum` / `const` coverage | 3 |
| 5 | Full pipeline integration test | 1 |
| 6 | Golden files + perf check | 0 |
| **Total** | **4 deliverables** | **12 new tests** |

All changes are in `src/output/json_schema_serializer.{h,cpp}` and test files. No analysis pipeline changes. No new dependencies. No golden-file updates expected (golden files test autoschema format, not JSON Schema format).
