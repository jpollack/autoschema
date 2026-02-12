# Array Element Type References Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** When an array contains objects of a known registered type, emit a type-index reference (`"element_type": 2`) in native output or `"items": {"$ref": "#/$defs/items"}` in JSON Schema output, instead of the generic `"element_type": "object"`.

**Architecture:** Four surgical changes to the existing four-pass pipeline. The Refiner (Pass 3) populates a new `array_element_type_refs` map on `RegisteredType`. The StatisticsComputer (Pass 4) consults it when computing array element types. Both serializers already handle non-primitive `TypeRef` correctly — they just never receive one for array elements today.

**Tech Stack:** C++20, nlohmann/json, GoogleTest, CMake.

---

## Task 1: Add `array_element_type_refs` field to `RegisteredType`

**Files:**
- Modify: `src/analysis/type_registry.h:27` (after `field_type_refs`)

**Step 1: Add the field**

In `src/analysis/type_registry.h`, after line 27 (`std::map<std::string, size_t> field_type_refs;`), add:

```cpp
    // Array-element-to-child-type mappings: for each array field whose elements
    // are registered types, the indices of those types. Uses vector<size_t>
    // because arrays may contain multiple registered types (polymorphic).
    std::map<std::string, std::vector<size_t>> array_element_type_refs;
```

**Step 2: Verify compilation**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Build succeeds (no code uses the new field yet).

**Step 3: Commit**

```bash
git add src/analysis/type_registry.h
git commit -m "feat: add array_element_type_refs to RegisteredType"
```

---

## Task 2: Write failing test for Refiner array element type refs

**Files:**
- Modify: `tests/analysis/refiner_test.cpp` (add test after `StructuralRelationship_ArrayOfObjects`)

**Step 1: Write the failing test**

Add this test at the end of `tests/analysis/refiner_test.cpp`:

```cpp
TEST(RefinerTest, StructuralRelationship_ArrayElementTypeRefs) {
    // Root objects have an "items" array of objects.
    // After refining, root type should have array_element_type_refs["items"] populated.
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}]})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}]})")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int result = refiner.refine(node_variants, collector.root());
    EXPECT_EQ(result, 0);

    // Should have 2 types: root order type and item type
    ASSERT_EQ(refiner.registry().size(), 2u);

    // Find root and item types
    size_t root_idx = SIZE_MAX;
    size_t item_idx = SIZE_MAX;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") root_idx = i;
            if (ctx.str() == "root.items[]") item_idx = i;
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);
    ASSERT_NE(item_idx, SIZE_MAX);

    // Root type should have array_element_type_refs["items"] = {item_idx}
    auto ref_it = refiner.registry().at(root_idx).array_element_type_refs.find("items");
    ASSERT_NE(ref_it, refiner.registry().at(root_idx).array_element_type_refs.end());
    ASSERT_EQ(ref_it->second.size(), 1u);
    EXPECT_EQ(ref_it->second[0], item_idx);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="RefinerTest.StructuralRelationship_ArrayElementTypeRefs" 2>&1`
Expected: FAIL — `array_element_type_refs` is empty, `ref_it == end()`.

---

## Task 3: Implement Refiner element-child type detection

**Files:**
- Modify: `src/analysis/refiner.cpp:125-135` (inside `detect_structural_refs`)

**Step 1: Add element-child handling**

In `src/analysis/refiner.cpp`, inside the `detect_structural_refs` method, inside the `for (const auto& [field_name, child] : node.field_children())` loop (line 125), after the existing direct-object-field block (line 134: closing `}`), add:

```cpp
                // Array-of-objects: if this field child has an element_child
                // with registered types, record array element type refs
                if (child.has_element_child()) {
                    const auto& elem = child.element_child();
                    auto elem_it = context_to_types.find(elem.context().str());
                    if (elem_it != context_to_types.end() && !elem_it->second.empty()) {
                        rt.array_element_type_refs[field_name] = elem_it->second;
                    }
                }
```

The full loop body after modification should be:

```cpp
            for (const auto& [field_name, child] : node.field_children()) {
                // Direct object field
                auto child_it = context_to_types.find(child.context().str());
                if (child_it != context_to_types.end() && !child_it->second.empty()) {
                    // If exactly one type at this child context, it's a direct ref
                    if (child_it->second.size() == 1) {
                        rt.field_type_refs[field_name] = child_it->second[0];
                    }
                    // Multiple types = polymorphic field, skip for now
                }

                // Array-of-objects: if this field child has an element_child
                // with registered types, record array element type refs
                if (child.has_element_child()) {
                    const auto& elem = child.element_child();
                    auto elem_it = context_to_types.find(elem.context().str());
                    if (elem_it != context_to_types.end() && !elem_it->second.empty()) {
                        rt.array_element_type_refs[field_name] = elem_it->second;
                    }
                }
            }
```

**Step 2: Run the failing test to verify it passes**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="RefinerTest.StructuralRelationship_ArrayElementTypeRefs" 2>&1`
Expected: PASS

**Step 3: Run all refiner tests to check for regressions**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="Refiner*" 2>&1`
Expected: All refiner tests PASS.

**Step 4: Commit**

```bash
git add src/analysis/refiner.cpp tests/analysis/refiner_test.cpp
git commit -m "feat: detect array element type refs in Refiner"
```

---

## Task 4: Write failing test for Statistics array element type resolution

**Files:**
- Modify: `tests/analysis/statistics_test.cpp` (add test)

**Step 1: Find statistics_test.cpp location**

The test file should be at `tests/analysis/statistics_test.cpp`.

**Step 2: Write the failing test**

Add at the end of `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, ArrayElementTypeRef_UniformObjectArray) {
    // A type with an "items" array field containing objects.
    // array_element_type_refs maps "items" -> {1}.
    // After statistics, the FieldDescriptor should have
    // uniform_element_type.is_primitive == false, type_index == 1.
    TypeRegistry registry;

    // Type 0: root with "items" array
    RegisteredType root_type;
    root_type.contexts.push_back(ContextPath());
    root_type.count = 2;
    root_type.field_union = {"items"};
    root_type.array_element_type_refs["items"] = {1};

    ObjectObservation obs1;
    obs1.field_names = {"items"};
    obs1.field_values["items"] = json::parse(R"([{"sku":"A"},{"sku":"B"}])");
    root_type.objects.push_back(obs1);

    ObjectObservation obs2;
    obs2.field_names = {"items"};
    obs2.field_values["items"] = json::parse(R"([{"sku":"C"}])");
    root_type.objects.push_back(obs2);

    registry.add_type(std::move(root_type));

    // Type 1: item type (just needs to exist for the ref)
    RegisteredType item_type;
    item_type.contexts.push_back(ContextPath().child_field("items").child_element());
    item_type.count = 3;
    item_type.field_union = {"sku"};
    registry.add_type(std::move(item_type));

    StatisticsComputer stats;
    stats.compute(registry);

    const auto& fd = registry.at(0).field_descriptors.at("items");
    EXPECT_TRUE(fd.has_array_stats);
    EXPECT_TRUE(fd.has_uniform_element_type);
    EXPECT_FALSE(fd.uniform_element_type.is_primitive);
    EXPECT_EQ(fd.uniform_element_type.type_index, 1u);
}
```

**Step 3: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="StatisticsComputerTest.ArrayElementTypeRef_UniformObjectArray" 2>&1`
Expected: FAIL — `uniform_element_type.is_primitive` is `true` (still set to "object" string).

---

## Task 5: Implement Statistics array element type resolution

**Files:**
- Modify: `src/analysis/statistics.cpp:265-280` (array element type section)

**Step 1: Modify the uniform element type case**

In `src/analysis/statistics.cpp`, replace lines 265-268:

```cpp
        } else if (elem_type_counts.size() == 1) {
            fd.has_uniform_element_type = true;
            fd.uniform_element_type.is_primitive = true;
            fd.uniform_element_type.primitive_name = elem_type_counts.begin()->first;
```

With:

```cpp
        } else if (elem_type_counts.size() == 1) {
            fd.has_uniform_element_type = true;
            const std::string& elem_type_name = elem_type_counts.begin()->first;
            if (elem_type_name == "object") {
                auto ref_it = type.array_element_type_refs.find(field_name);
                if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() == 1) {
                    fd.uniform_element_type.is_primitive = false;
                    fd.uniform_element_type.type_index = ref_it->second[0];
                } else if (ref_it != type.array_element_type_refs.end() && ref_it->second.size() > 1) {
                    // Polymorphic: multiple registered types in this array
                    fd.has_uniform_element_type = false;
                    for (size_t tidx : ref_it->second) {
                        TypeFrequency tf;
                        tf.type_ref.is_primitive = false;
                        tf.type_ref.type_index = tidx;
                        // Frequency not computable from elem_type_counts alone;
                        // set equal distribution as approximation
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
```

**Step 2: Modify the mixed element types case**

Replace lines 269-280 (the `else if (elem_type_counts.size() > 1)` block):

```cpp
        } else if (elem_type_counts.size() > 1) {
            fd.has_uniform_element_type = false;
            for (const auto& [tname, tcount] : elem_type_counts) {
                if (tname == "object") {
                    auto ref_it = type.array_element_type_refs.find(field_name);
                    if (ref_it != type.array_element_type_refs.end()) {
                        for (size_t tidx : ref_it->second) {
                            TypeFrequency tf;
                            tf.type_ref.is_primitive = false;
                            tf.type_ref.type_index = tidx;
                            tf.frequency = total_elements > 0
                                ? static_cast<double>(tcount) / static_cast<double>(total_elements)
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
                    ? static_cast<double>(tcount) / static_cast<double>(total_elements)
                    : 0.0;
                fd.mixed_element_types.push_back(tf);
            }
        }
```

**Step 3: Run the failing test to verify it passes**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="StatisticsComputerTest.ArrayElementTypeRef_UniformObjectArray" 2>&1`
Expected: PASS

**Step 4: Run all statistics tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="Statistics*" 2>&1`
Expected: All PASS.

**Step 5: Commit**

```bash
git add src/analysis/statistics.cpp tests/analysis/statistics_test.cpp
git commit -m "feat: resolve array element type refs in StatisticsComputer"
```

---

## Task 6: Write failing test for native serializer array element type ref

**Files:**
- Modify: `tests/output/serializer_test.cpp` (add test)

**Step 1: Write the failing test**

Add at the end of `tests/output/serializer_test.cpp`:

```cpp
TEST(SerializerTest, ArrayFieldWithObjectElementTypeRef) {
    TypeRegistry registry;

    // Type 0: parent with "items" array pointing to type 1
    RegisteredType parent;
    parent.contexts.push_back(ContextPath());
    parent.count = 2;
    parent.field_union = {"items"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "array";
    fd.has_array_stats = true;
    fd.length_min = 1;
    fd.length_max = 3;
    fd.length_mean = 2.0;
    fd.has_uniform_element_type = true;
    fd.uniform_element_type.is_primitive = false;
    fd.uniform_element_type.type_index = 1;
    parent.field_descriptors["items"] = fd;
    registry.add_type(std::move(parent));

    // Type 1: item
    RegisteredType child;
    child.contexts.push_back(ContextPath().child_field("items").child_element());
    child.count = 5;
    child.field_union = {"sku"};
    registry.add_type(std::move(child));

    Serializer serializer;
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["items"];
    // element_type should be integer type ref, not "object" string
    EXPECT_EQ(field["element_type"], 1);
    EXPECT_FALSE(field.contains("element_types"));
}
```

**Step 2: Run test to verify it passes (serializer already handles this)**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="SerializerTest.ArrayFieldWithObjectElementTypeRef" 2>&1`
Expected: PASS — the native serializer already uses `serialize_type_ref` which checks `is_primitive`.

> **Note:** This test should already pass because `serialize_type_ref` (line 103-108 of serializer.cpp) already handles `is_primitive == false` by returning `json(ref.type_index)`. The test confirms the end-to-end behavior.

**Step 3: Commit**

```bash
git add tests/output/serializer_test.cpp
git commit -m "test: add serializer test for array element type refs"
```

---

## Task 7: Write failing test for JSON Schema serializer array element $ref

**Files:**
- Modify: `tests/output/json_schema_serializer_test.cpp` (add test)

**Step 1: Write the failing test**

Add at the end of `tests/output/json_schema_serializer_test.cpp`:

```cpp
TEST(JsonSchemaSerializerTest, ArrayWithObjectElementRef) {
    TypeRegistry reg;

    // Type 0: root with "items" array containing objects of type 1
    RegisteredType rt_root = make_simple_type("root", {"name", "items"}, 5);
    FieldDescriptor fd_name;
    fd_name.presence = 1.0;
    fd_name.count = 5;
    fd_name.is_uniform_type = true;
    fd_name.uniform_type.is_primitive = true;
    fd_name.uniform_type.primitive_name = "string";
    rt_root.field_descriptors["name"] = fd_name;

    FieldDescriptor fd_items;
    fd_items.presence = 1.0;
    fd_items.count = 5;
    fd_items.is_uniform_type = true;
    fd_items.uniform_type.is_primitive = true;
    fd_items.uniform_type.primitive_name = "array";
    fd_items.has_array_stats = true;
    fd_items.length_min = 1;
    fd_items.length_max = 5;
    fd_items.has_uniform_element_type = true;
    fd_items.uniform_element_type.is_primitive = false;
    fd_items.uniform_element_type.type_index = 1;
    rt_root.field_descriptors["items"] = fd_items;

    reg.add_type(std::move(rt_root));

    // Type 1: item
    RegisteredType rt_item = make_simple_type("root.items[]", {"sku", "qty"}, 10);
    FieldDescriptor fd_sku;
    fd_sku.presence = 1.0;
    fd_sku.count = 10;
    fd_sku.is_uniform_type = true;
    fd_sku.uniform_type.is_primitive = true;
    fd_sku.uniform_type.primitive_name = "string";
    rt_item.field_descriptors["sku"] = fd_sku;
    FieldDescriptor fd_qty;
    fd_qty.presence = 1.0;
    fd_qty.count = 10;
    fd_qty.is_uniform_type = true;
    fd_qty.uniform_type.is_primitive = true;
    fd_qty.uniform_type.primitive_name = "integer";
    fd_qty.has_number_stats = true;
    fd_qty.is_integer = true;
    fd_qty.num_min = 1;
    fd_qty.num_max = 10;
    rt_item.field_descriptors["qty"] = fd_qty;

    reg.add_type(std::move(rt_item));

    JsonSchemaSerializer js;
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // The items field should have items: { $ref: "#/$defs/items" }
    auto& prop = output["$defs"]["root"]["properties"]["items"];
    EXPECT_EQ(prop["type"], "array");
    ASSERT_TRUE(prop.contains("items"));
    EXPECT_EQ(prop["items"]["$ref"], "#/$defs/items");
}

TEST(JsonSchemaSerializerTest, ArrayWithMixedElementRefs) {
    TypeRegistry reg;

    // Type 0: root with "data" array containing mixed object types
    RegisteredType rt_root = make_simple_type("root", {"data"}, 5);
    FieldDescriptor fd_data;
    fd_data.presence = 1.0;
    fd_data.count = 5;
    fd_data.is_uniform_type = true;
    fd_data.uniform_type.is_primitive = true;
    fd_data.uniform_type.primitive_name = "array";
    fd_data.has_array_stats = true;
    fd_data.length_min = 1;
    fd_data.length_max = 3;
    fd_data.has_uniform_element_type = false;

    TypeFrequency tf1;
    tf1.type_ref.is_primitive = false;
    tf1.type_ref.type_index = 1;
    tf1.frequency = 0.6;
    fd_data.mixed_element_types.push_back(tf1);

    TypeFrequency tf2;
    tf2.type_ref.is_primitive = true;
    tf2.type_ref.primitive_name = "string";
    tf2.frequency = 0.4;
    fd_data.mixed_element_types.push_back(tf2);

    rt_root.field_descriptors["data"] = fd_data;
    reg.add_type(std::move(rt_root));

    // Type 1: item
    RegisteredType rt_item = make_simple_type("root.data[]", {"id"}, 3);
    FieldDescriptor fd_id;
    fd_id.presence = 1.0;
    fd_id.count = 3;
    fd_id.is_uniform_type = true;
    fd_id.uniform_type.is_primitive = true;
    fd_id.uniform_type.primitive_name = "string";
    rt_item.field_descriptors["id"] = fd_id;
    reg.add_type(std::move(rt_item));

    JsonSchemaSerializer js;
    json output = js.serialize(reg, 5, InputFormat::ndjson);

    // The data field should have items: { anyOf: [{$ref: "#/$defs/data"}, {type: "string"}] }
    auto& prop = output["$defs"]["root"]["properties"]["data"];
    EXPECT_EQ(prop["type"], "array");
    ASSERT_TRUE(prop["items"].contains("anyOf"));
    EXPECT_EQ(prop["items"]["anyOf"].size(), 2u);
    EXPECT_EQ(prop["items"]["anyOf"][0]["$ref"], "#/$defs/data");
    EXPECT_EQ(prop["items"]["anyOf"][1]["type"], "string");
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="JsonSchemaSerializerTest.ArrayWithObjectElementRef" 2>&1`
Expected: FAIL — `primitive_to_schema` currently always emits `"type": "object"` for the items field instead of `$ref`.

---

## Task 8: Implement JSON Schema serializer array element $ref support

**Files:**
- Modify: `src/output/json_schema_serializer.h:39-40` (add `type_names` parameter to `primitive_to_schema`)
- Modify: `src/output/json_schema_serializer.cpp:77-149` (update `primitive_to_schema` signature and array handling)
- Modify: `src/output/json_schema_serializer.cpp:164` (update call site)

**Step 1: Update the `primitive_to_schema` signature in the header**

In `src/output/json_schema_serializer.h`, change line 39-40 from:

```cpp
    nlohmann::json primitive_to_schema(const std::string& type_name,
                                       const FieldDescriptor& fd) const;
```

To:

```cpp
    nlohmann::json primitive_to_schema(const std::string& type_name,
                                       const FieldDescriptor& fd,
                                       const std::map<size_t, std::string>& type_names) const;
```

**Step 2: Update the implementation**

In `src/output/json_schema_serializer.cpp`, change the function signature at line 77:

```cpp
json JsonSchemaSerializer::primitive_to_schema(const std::string& type_name_str,
                                               const FieldDescriptor& fd,
                                               const std::map<size_t, std::string>& type_names) const {
```

Then replace the array handling section (lines 124-146) with:

```cpp
    } else if (type_name_str == "array") {
        schema["type"] = "array";
        if (fd.has_array_stats) {
            schema["minItems"] = fd.length_min;
            schema["maxItems"] = fd.length_max;

            if (fd.has_uniform_element_type) {
                if (!fd.uniform_element_type.is_primitive) {
                    // Array of registered object type → $ref
                    auto it = type_names.find(fd.uniform_element_type.type_index);
                    if (it != type_names.end()) {
                        schema["items"] = {{"$ref", "#/$defs/" + it->second}};
                    }
                } else if (fd.uniform_element_type.primitive_name != "unknown") {
                    json items;
                    items["type"] = fd.uniform_element_type.primitive_name;
                    schema["items"] = items;
                }
            } else if (!fd.mixed_element_types.empty()) {
                json any_of = json::array();
                for (const auto& tf : fd.mixed_element_types) {
                    json item;
                    if (!tf.type_ref.is_primitive) {
                        auto it = type_names.find(tf.type_ref.type_index);
                        if (it != type_names.end()) {
                            item["$ref"] = "#/$defs/" + it->second;
                        }
                    } else {
                        item["type"] = tf.type_ref.primitive_name;
                    }
                    any_of.push_back(item);
                }
                schema["items"] = {{"anyOf", any_of}};
            }
        }
    }
```

**Step 3: Update the call site in `field_to_schema`**

In `src/output/json_schema_serializer.cpp`, line 164, change:

```cpp
        return primitive_to_schema(fd.uniform_type.primitive_name, fd);
```

To:

```cpp
        return primitive_to_schema(fd.uniform_type.primitive_name, fd, type_names);
```

Also line 194, change:

```cpp
        json schema = primitive_to_schema(tf.type_ref.primitive_name, fd);
```

To:

```cpp
        json schema = primitive_to_schema(tf.type_ref.primitive_name, fd, type_names);
```

**Step 4: Run the failing tests to verify they pass**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="JsonSchemaSerializerTest.ArrayWith*" 2>&1`
Expected: Both PASS.

**Step 5: Run all JSON Schema serializer tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="JsonSchemaSerializer*" 2>&1`
Expected: All PASS.

**Step 6: Commit**

```bash
git add src/output/json_schema_serializer.h src/output/json_schema_serializer.cpp tests/output/json_schema_serializer_test.cpp
git commit -m "feat: emit $ref for array element types in JSON Schema serializer"
```

---

## Task 9: Update E2E golden file for nested_orders

**Files:**
- Modify: `test_data/expected/nested_orders.expected.json` (update `element_type` values)

**Step 1: Run the binary to see actual output**

Run: `./build/autoschema test_data/nested_orders.json 2>/dev/null`

Observe the output. The `element_type` fields for "orders" and "items" should now be integer type indices instead of `"object"`.

**Step 2: Update the expected file**

In `test_data/expected/nested_orders.expected.json`:

- Line 32: `"element_type": "object"` for the "orders" field → change to the actual type index for `root.orders[]` (should be `1`)
- Line 62: `"element_type": "object"` for the "items" field → change to the actual type index for `root.orders[].items[]` (should be `2`)

The expected type layout:
- Type 0: root (context "root") — has "orders" array
- Type 1: order (context "root.orders[]") — has "items" array and "shipping" field
- Type 2: item (context "root.orders[].items[]")
- Type 3: shipping (context "root.orders[].shipping")

So the changes are:
- `"element_type": "object"` → `"element_type": 1` (for orders field in type 0)
- `"element_type": "object"` → `"element_type": 2` (for items field in type 1)

**Step 3: Run the E2E test to verify**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="E2EGolden/GoldenFileTest.MatchesExpectedOutput/NestedOrders" 2>&1`
Expected: PASS

**Step 4: Check all other golden file tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="E2EGolden*" 2>&1`

Any other golden files that contain `"element_type": "object"` will also need updating. Check the output and fix any that fail.

**Step 5: Commit**

```bash
git add test_data/expected/
git commit -m "fix: update E2E golden files for array element type refs"
```

---

## Task 10: Integration test — full pipeline with nested arrays

**Files:**
- Modify: `tests/analysis/refiner_integration_test.cpp` (add test)

**Step 1: Write integration test**

Add at the end of `tests/analysis/refiner_integration_test.cpp`:

```cpp
TEST(RefinerIntegrationTest, ArrayElementTypeRefsPopulated) {
    // Same nested orders data as the E2E test, but verifying the full
    // pipeline produces array_element_type_refs correctly.
    std::vector<json> records = {
        json::parse(R"({
            "customer": "Alice",
            "orders": [
                {"id": 1, "items": [{"product": "Widget", "qty": 2}]},
                {"id": 2, "items": [{"product": "Gadget", "qty": 1}]}
            ]
        })"),
        json::parse(R"({
            "customer": "Bob",
            "orders": [
                {"id": 3, "items": [{"product": "Gizmo", "qty": 3}]}
            ]
        })")
    };

    Collector collector;
    collector.collect(records);

    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    Refiner refiner;
    int rc = refiner.refine(node_variants, collector.root());
    ASSERT_EQ(rc, 0);

    // Find root type and order type
    size_t root_idx = SIZE_MAX;
    size_t order_idx = SIZE_MAX;
    size_t item_idx = SIZE_MAX;
    for (size_t i = 0; i < refiner.registry().size(); ++i) {
        for (const auto& ctx : refiner.registry().at(i).contexts) {
            if (ctx.str() == "root") root_idx = i;
            if (ctx.str() == "root.orders[]") order_idx = i;
            if (ctx.str() == "root.orders[].items[]") item_idx = i;
        }
    }
    ASSERT_NE(root_idx, SIZE_MAX);
    ASSERT_NE(order_idx, SIZE_MAX);
    ASSERT_NE(item_idx, SIZE_MAX);

    // Root type: array_element_type_refs["orders"] = {order_idx}
    auto root_ref = refiner.registry().at(root_idx).array_element_type_refs.find("orders");
    ASSERT_NE(root_ref, refiner.registry().at(root_idx).array_element_type_refs.end());
    ASSERT_EQ(root_ref->second.size(), 1u);
    EXPECT_EQ(root_ref->second[0], order_idx);

    // Order type: array_element_type_refs["items"] = {item_idx}
    auto order_ref = refiner.registry().at(order_idx).array_element_type_refs.find("items");
    ASSERT_NE(order_ref, refiner.registry().at(order_idx).array_element_type_refs.end());
    ASSERT_EQ(order_ref->second.size(), 1u);
    EXPECT_EQ(order_ref->second[0], item_idx);
}
```

**Step 2: Run test**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="RefinerIntegrationTest.ArrayElementTypeRefsPopulated" 2>&1`
Expected: PASS

**Step 3: Run ALL tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure 2>&1`
Expected: All tests PASS.

**Step 4: Commit**

```bash
git add tests/analysis/refiner_integration_test.cpp
git commit -m "test: add integration test for array element type refs pipeline"
```

---

## Completion Checklist

- [ ] `RegisteredType` has `array_element_type_refs` field
- [ ] `Refiner::detect_structural_refs` populates `array_element_type_refs` from element children
- [ ] `StatisticsComputer::compute_field_stats` resolves element_type "object" to type index when ref exists
- [ ] `StatisticsComputer` handles polymorphic case (multiple types in array)
- [ ] Native serializer emits integer type index for `element_type` (already works via `serialize_type_ref`)
- [ ] JSON Schema serializer emits `$ref` for array items when element type is registered
- [ ] JSON Schema serializer emits `anyOf` with `$ref` for mixed element types
- [ ] Refiner unit test: `StructuralRelationship_ArrayElementTypeRefs` passes
- [ ] Statistics unit test: `ArrayElementTypeRef_UniformObjectArray` passes
- [ ] Native serializer test: `ArrayFieldWithObjectElementTypeRef` passes
- [ ] JSON Schema tests: `ArrayWithObjectElementRef` and `ArrayWithMixedElementRefs` pass
- [ ] Integration test: `ArrayElementTypeRefsPopulated` passes
- [ ] E2E golden file: `nested_orders.expected.json` updated and passes
- [ ] All other E2E golden files checked and updated if needed
- [ ] All 300+ tests pass
