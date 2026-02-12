# Milestone 7: Output Serialization — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Serialize the analysis results (TypeRegistry with enriched FieldDescriptors) into the exact custom JSON output format specified in design doc Sections 5.1–5.6.

**Architecture:** A single `Serializer` class in `src/output/serializer.{h,cpp}` that takes a `TypeRegistry` (post-Pass 4), a total record count, and an `InputFormat`, and produces a `nlohmann::json` object matching the output spec. The serializer also wires up the full 4-pass pipeline in `main.cpp` so the binary produces real output.

**Tech Stack:** C++20, nlohmann/json for building the output JSON object, GoogleTest for testing.

---

## Task 1: Create serializer header with `serialize()` signature

**Files:**
- Create: `src/output/serializer.h`

**Step 1: Write the failing test**

Create `tests/output/serializer_test.cpp`:

```cpp
// tests/output/serializer_test.cpp
#include <gtest/gtest.h>
#include "output/serializer.h"
#include "analysis/type_registry.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>

using namespace autoschema;
using json = nlohmann::json;

TEST(SerializerTest, EmptyRegistryProducesValidStructure) {
    TypeRegistry registry;
    Serializer serializer;

    json output = serializer.serialize(registry, 0, InputFormat::ndjson);

    ASSERT_TRUE(output.contains("meta"));
    ASSERT_TRUE(output.contains("types"));
    ASSERT_TRUE(output.contains("root"));

    EXPECT_EQ(output["meta"]["total_records"], 0);
    EXPECT_EQ(output["meta"]["input_format"], "ndjson");
    EXPECT_TRUE(output["types"].is_array());
    EXPECT_EQ(output["types"].size(), 0u);
    EXPECT_EQ(output["root"]["count"], 0);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: Build failure — `output/serializer.h` does not exist.

**Step 3: Write the header and minimal implementation**

Create `src/output/serializer.h`:

```cpp
// src/output/serializer.h
#pragma once

#include "analysis/type_registry.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>

namespace autoschema {

class Serializer {
public:
    Serializer() = default;

    // Serialize analysis results to the output JSON format.
    // registry: the TypeRegistry after Pass 4 (with FieldDescriptors)
    // total_records: number of input records
    // format: detected input format
    nlohmann::json serialize(const TypeRegistry& registry,
                             size_t total_records,
                             InputFormat format) const;
};

} // namespace autoschema
```

Create `src/output/serializer.cpp`:

```cpp
// src/output/serializer.cpp
#include "output/serializer.h"

using json = nlohmann::json;

namespace autoschema {

json Serializer::serialize(const TypeRegistry& registry,
                           size_t total_records,
                           InputFormat format) const {
    json output;

    // Meta
    std::string format_str;
    switch (format) {
        case InputFormat::ndjson:        format_str = "ndjson"; break;
        case InputFormat::json_array:    format_str = "json_array"; break;
        case InputFormat::single_object: format_str = "single_object"; break;
        case InputFormat::empty:         format_str = "empty"; break;
    }
    output["meta"] = {{"total_records", total_records}, {"input_format", format_str}};

    // Types (empty for now)
    output["types"] = json::array();

    // Root (placeholder)
    output["root"] = {{"count", total_records}};

    return output;
}

} // namespace autoschema
```

Add `src/output/serializer.cpp` to `CMakeLists.txt` under `autoschema_lib` sources.
Add `tests/output/serializer_test.cpp` to `tests/CMakeLists.txt`.

**Step 4: Run test to verify it passes**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: PASS

**Step 5: Commit**

```bash
git add src/output/serializer.h src/output/serializer.cpp tests/output/serializer_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add Serializer skeleton with meta and empty structure"
```

---

## Task 2: Serialize type entries (contexts, count, discriminator, empty fields)

**Files:**
- Modify: `tests/output/serializer_test.cpp`
- Modify: `src/output/serializer.cpp`

**Step 1: Write the failing test**

Add to `tests/output/serializer_test.cpp`:

```cpp
TEST(SerializerTest, SingleTypeWithDiscriminator) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());  // "root"
    rt.count = 5;
    rt.discriminator = Discriminator{"type", "user"};
    rt.field_union = {"type", "name"};
    // No field_descriptors yet — this test verifies type-level fields only
    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 5, InputFormat::ndjson);

    ASSERT_EQ(output["types"].size(), 1u);
    const auto& t = output["types"][0];
    EXPECT_EQ(t["contexts"], json::array({"root"}));
    EXPECT_EQ(t["count"], 5);
    EXPECT_EQ(t["discriminator"]["field"], "type");
    EXPECT_EQ(t["discriminator"]["value"], "user");
    EXPECT_TRUE(t["fields"].is_object());
}

TEST(SerializerTest, TypeWithoutDiscriminator) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 3;
    // No discriminator
    rt.field_union = {"a"};
    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 3, InputFormat::json_array);

    const auto& t = output["types"][0];
    EXPECT_TRUE(t["discriminator"].is_null());
}

TEST(SerializerTest, TypeWithMultipleContexts) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());  // "root"
    rt.contexts.push_back(ContextPath().child_field("orders").child_element());  // "root.orders[]"
    rt.count = 10;
    rt.field_union = {"id"};
    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 10, InputFormat::ndjson);

    EXPECT_EQ(output["types"][0]["contexts"], json::array({"root", "root.orders[]"}));
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: FAIL — types array is empty, no type serialization yet.

**Step 3: Implement type serialization**

Update `src/output/serializer.cpp` — replace the types-array loop:

```cpp
json Serializer::serialize(const TypeRegistry& registry,
                           size_t total_records,
                           InputFormat format) const {
    json output;

    // Meta
    std::string format_str;
    switch (format) {
        case InputFormat::ndjson:        format_str = "ndjson"; break;
        case InputFormat::json_array:    format_str = "json_array"; break;
        case InputFormat::single_object: format_str = "single_object"; break;
        case InputFormat::empty:         format_str = "empty"; break;
    }
    output["meta"] = {{"total_records", total_records}, {"input_format", format_str}};

    // Types
    json types_array = json::array();
    for (size_t i = 0; i < registry.size(); ++i) {
        const auto& rt = registry.at(i);
        json type_obj;

        // Contexts
        json ctx_arr = json::array();
        for (const auto& ctx : rt.contexts) {
            ctx_arr.push_back(ctx.str());
        }
        type_obj["contexts"] = ctx_arr;

        // Count
        type_obj["count"] = rt.count;

        // Discriminator
        if (rt.discriminator.has_value()) {
            type_obj["discriminator"] = {
                {"field", rt.discriminator->field},
                {"value", rt.discriminator->value}
            };
        } else {
            type_obj["discriminator"] = nullptr;
        }

        // Fields (empty for now — populated in Task 3)
        type_obj["fields"] = json::object();

        types_array.push_back(std::move(type_obj));
    }
    output["types"] = types_array;

    // Root (placeholder — populated in Task 5)
    output["root"] = {{"count", total_records}};

    return output;
}
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: PASS

**Step 5: Commit**

```bash
git add src/output/serializer.cpp tests/output/serializer_test.cpp
git commit -m "feat: serialize type entries with contexts, count, and discriminator"
```

---

## Task 3: Serialize field descriptors — type information (uniform and mixed)

**Files:**
- Modify: `tests/output/serializer_test.cpp`
- Modify: `src/output/serializer.cpp`
- Modify: `src/output/serializer.h`

**Step 1: Write the failing test**

Add to `tests/output/serializer_test.cpp`:

```cpp
TEST(SerializerTest, FieldWithUniformPrimitiveType) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 3;
    rt.field_union = {"name"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 3;
    fd.min_length = 3;
    fd.max_length = 5;
    fd.sample_values = {"Alice", "Bob", "Carol"};
    rt.field_descriptors["name"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 3, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["name"];
    EXPECT_DOUBLE_EQ(field["presence"].get<double>(), 1.0);
    EXPECT_EQ(field["type"], "string");
    EXPECT_FALSE(field.contains("types"));  // singular, not plural
}

TEST(SerializerTest, FieldWithUniformObjectType) {
    TypeRegistry registry;

    // Type 0: parent
    RegisteredType parent;
    parent.contexts.push_back(ContextPath());
    parent.count = 2;
    parent.field_union = {"address"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = false;
    fd.uniform_type.type_index = 1;
    parent.field_descriptors["address"] = fd;
    registry.add_type(std::move(parent));

    // Type 1: address
    RegisteredType child;
    child.contexts.push_back(ContextPath().child_field("address"));
    child.count = 2;
    child.field_union = {"street"};
    registry.add_type(std::move(child));

    Serializer serializer;
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["address"];
    EXPECT_EQ(field["type"], 1);  // integer reference to type index
}

TEST(SerializerTest, FieldWithMixedTypes) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 4;
    rt.field_union = {"value"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = false;

    TypeFrequency tf_str;
    tf_str.type_ref.is_primitive = true;
    tf_str.type_ref.primitive_name = "string";
    tf_str.frequency = 0.75;
    fd.mixed_types.push_back(tf_str);

    TypeFrequency tf_null;
    tf_null.type_ref.is_primitive = true;
    tf_null.type_ref.primitive_name = "null";
    tf_null.frequency = 0.25;
    fd.mixed_types.push_back(tf_null);

    fd.has_string_stats = true;
    fd.unique_values = 2;
    fd.min_length = 1;
    fd.max_length = 5;
    fd.sample_values = {"a", "hello"};
    rt.field_descriptors["value"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 4, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["value"];
    EXPECT_FALSE(field.contains("type"));  // plural, not singular
    ASSERT_TRUE(field.contains("types"));
    ASSERT_EQ(field["types"].size(), 2u);
    EXPECT_EQ(field["types"][0]["type"], "string");
    EXPECT_DOUBLE_EQ(field["types"][0]["frequency"].get<double>(), 0.75);
    EXPECT_EQ(field["types"][1]["type"], "null");
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: FAIL — fields object is empty.

**Step 3: Implement field descriptor serialization**

Add a private helper `serialize_type_ref` and `serialize_field` to the `Serializer` class.

Update `src/output/serializer.h`:

```cpp
// src/output/serializer.h
#pragma once

#include "analysis/type_registry.h"
#include "parser/parse_result.h"
#include <nlohmann/json.hpp>

namespace autoschema {

class Serializer {
public:
    Serializer() = default;

    nlohmann::json serialize(const TypeRegistry& registry,
                             size_t total_records,
                             InputFormat format) const;

private:
    nlohmann::json serialize_field(const FieldDescriptor& fd) const;
    static nlohmann::json serialize_type_ref(const TypeRef& ref);
};

} // namespace autoschema
```

Update the fields section inside the type loop in `src/output/serializer.cpp`:

Replace `type_obj["fields"] = json::object();` with:

```cpp
        // Fields
        json fields_obj = json::object();
        for (const auto& [field_name, fd] : rt.field_descriptors) {
            fields_obj[field_name] = serialize_field(fd);
        }
        type_obj["fields"] = fields_obj;
```

Add the helper methods at the bottom of `src/output/serializer.cpp`:

```cpp
json Serializer::serialize_type_ref(const TypeRef& ref) {
    if (ref.is_primitive) {
        return json(ref.primitive_name);
    }
    return json(ref.type_index);
}

json Serializer::serialize_field(const FieldDescriptor& fd) const {
    json field;
    field["presence"] = fd.presence;

    // Type information: singular vs plural
    if (fd.is_uniform_type) {
        field["type"] = serialize_type_ref(fd.uniform_type);
    } else {
        json types_arr = json::array();
        for (const auto& tf : fd.mixed_types) {
            types_arr.push_back({
                {"type", serialize_type_ref(tf.type_ref)},
                {"frequency", tf.frequency}
            });
        }
        field["types"] = types_arr;
    }

    // String stats
    if (fd.has_string_stats) {
        field["unique_values"] = fd.unique_values;
        if (!fd.format.empty()) {
            field["format"] = fd.format;
        }
        if (fd.cardinality == Cardinality::constant ||
            fd.cardinality == Cardinality::categorical) {
            json dist = json::object();
            for (const auto& [val, freq] : fd.value_distribution) {
                dist[val] = freq;
            }
            field["value_distribution"] = dist;
        }
        if (!fd.sample_values.empty()) {
            field["sample_values"] = fd.sample_values;
        }
    }

    // Number stats
    if (fd.has_number_stats) {
        field["min"] = fd.num_min;
        field["max"] = fd.num_max;
        field["mean"] = fd.num_mean;
        field["is_integer"] = fd.is_integer;
        field["unique_values"] = fd.num_unique_values;
    }

    // Boolean stats
    if (fd.has_boolean_stats) {
        field["true_rate"] = fd.true_rate;
    }

    // Array stats
    if (fd.has_array_stats) {
        field["length"] = {
            {"min", fd.length_min},
            {"max", fd.length_max},
            {"mean", fd.length_mean}
        };

        if (fd.has_uniform_element_type) {
            field["element_type"] = serialize_type_ref(fd.uniform_element_type);
        } else {
            json elem_types = json::array();
            for (const auto& tf : fd.mixed_element_types) {
                elem_types.push_back({
                    {"type", serialize_type_ref(tf.type_ref)},
                    {"frequency", tf.frequency}
                });
            }
            field["element_types"] = elem_types;
        }
    }

    return field;
}
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: PASS

**Step 5: Commit**

```bash
git add src/output/serializer.h src/output/serializer.cpp tests/output/serializer_test.cpp
git commit -m "feat: serialize field descriptors with type info, stats, and array elements"
```

---

## Task 4: Serialize string stats (min_length, max_length, format, value_distribution, sample_values)

**Files:**
- Modify: `tests/output/serializer_test.cpp`

**Step 1: Write the failing test**

Add to `tests/output/serializer_test.cpp`:

```cpp
TEST(SerializerTest, StringFieldWithAllStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 10;
    rt.field_union = {"status"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 10;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 3;
    fd.min_length = 4;
    fd.max_length = 8;
    fd.format = "";  // no format
    fd.cardinality = Cardinality::categorical;
    fd.value_distribution = {{"active", 0.5}, {"inactive", 0.3}, {"pending", 0.2}};
    fd.sample_values = {"active", "inactive", "pending"};
    rt.field_descriptors["status"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 10, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["status"];
    EXPECT_EQ(field["unique_values"], 3);
    EXPECT_FALSE(field.contains("format"));  // empty format should be omitted
    EXPECT_TRUE(field.contains("value_distribution"));
    EXPECT_DOUBLE_EQ(field["value_distribution"]["active"].get<double>(), 0.5);
    EXPECT_EQ(field["sample_values"].size(), 3u);
}

TEST(SerializerTest, StringFieldWithFormat) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 2;
    rt.field_union = {"email"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 2;
    fd.min_length = 15;
    fd.max_length = 19;
    fd.format = "email";
    fd.cardinality = Cardinality::unique;  // not categorical, so no distribution
    fd.sample_values = {"alice@example.com", "bob@example.com"};
    rt.field_descriptors["email"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["email"];
    EXPECT_EQ(field["format"], "email");
    EXPECT_FALSE(field.contains("value_distribution"));  // unique, not categorical
    EXPECT_EQ(field["sample_values"].size(), 2u);
}

TEST(SerializerTest, HighCardinalityStringOmitsDistribution) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 100;
    rt.field_union = {"id"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 100;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "string";
    fd.has_string_stats = true;
    fd.unique_values = 100;
    fd.min_length = 5;
    fd.max_length = 5;
    fd.cardinality = Cardinality::freeform;
    // No value_distribution for freeform
    fd.sample_values = {"id001"};
    rt.field_descriptors["id"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 100, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["id"];
    EXPECT_FALSE(field.contains("value_distribution"));
    EXPECT_EQ(field["unique_values"], 100);
}
```

**Step 2: Run tests to verify they pass**

These tests should already pass from the Task 3 implementation. If they do, this task validates the string stats serialization is correct.

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: PASS (all tests including the new ones)

**Step 3: Commit**

```bash
git add tests/output/serializer_test.cpp
git commit -m "test: add string stats serialization tests (format, distribution, samples)"
```

---

## Task 5: Serialize the root descriptor (single type vs multiple types)

**Files:**
- Modify: `tests/output/serializer_test.cpp`
- Modify: `src/output/serializer.cpp`

**Step 1: Write the failing test**

Add to `tests/output/serializer_test.cpp`:

```cpp
TEST(SerializerTest, SingleTypeRoot) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());  // "root"
    rt.count = 10;
    rt.field_union = {"id"};
    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 10, InputFormat::ndjson);

    // Single type at root -> singular "type" key
    EXPECT_EQ(output["root"]["type"], 0);
    EXPECT_EQ(output["root"]["count"], 10);
    EXPECT_FALSE(output["root"].contains("types"));
}

TEST(SerializerTest, MultipleTypeRoot) {
    TypeRegistry registry;

    RegisteredType rt0;
    rt0.contexts.push_back(ContextPath());  // "root"
    rt0.count = 3;
    rt0.field_union = {"name", "email"};
    rt0.discriminator = Discriminator{"type", "user"};
    registry.add_type(std::move(rt0));

    RegisteredType rt1;
    rt1.contexts.push_back(ContextPath());  // "root"
    rt1.count = 1;
    rt1.field_union = {"name", "tax_id"};
    rt1.discriminator = Discriminator{"type", "org"};
    registry.add_type(std::move(rt1));

    Serializer serializer;
    json output = serializer.serialize(registry, 4, InputFormat::ndjson);

    // Multiple types at root -> plural "types" key
    EXPECT_FALSE(output["root"].contains("type"));
    ASSERT_TRUE(output["root"].contains("types"));
    EXPECT_EQ(output["root"]["count"], 4);
    ASSERT_EQ(output["root"]["types"].size(), 2u);

    EXPECT_EQ(output["root"]["types"][0]["type"], 0);
    EXPECT_DOUBLE_EQ(output["root"]["types"][0]["frequency"].get<double>(), 0.75);
    EXPECT_EQ(output["root"]["types"][1]["type"], 1);
    EXPECT_DOUBLE_EQ(output["root"]["types"][1]["frequency"].get<double>(), 0.25);
}

TEST(SerializerTest, NestedTypeNotAtRoot) {
    TypeRegistry registry;

    // Type 0: root type
    RegisteredType root_type;
    root_type.contexts.push_back(ContextPath());  // "root"
    root_type.count = 5;
    root_type.field_union = {"items"};
    registry.add_type(std::move(root_type));

    // Type 1: nested type (not at root)
    RegisteredType nested_type;
    nested_type.contexts.push_back(ContextPath().child_field("items").child_element());
    nested_type.count = 10;
    nested_type.field_union = {"sku"};
    registry.add_type(std::move(nested_type));

    Serializer serializer;
    json output = serializer.serialize(registry, 5, InputFormat::ndjson);

    // Only type 0 is at root -> singular
    EXPECT_EQ(output["root"]["type"], 0);
    EXPECT_EQ(output["root"]["count"], 5);

    // Both types in the types array
    EXPECT_EQ(output["types"].size(), 2u);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: FAIL — root doesn't have `type` key, only `count`.

**Step 3: Implement root descriptor**

Replace the root section at the bottom of `Serializer::serialize()` in `src/output/serializer.cpp`:

```cpp
    // Root descriptor
    json root_obj;
    root_obj["count"] = total_records;

    // Find all types that have "root" in their contexts
    std::vector<size_t> root_type_indices;
    for (size_t i = 0; i < registry.size(); ++i) {
        for (const auto& ctx : registry.at(i).contexts) {
            if (ctx.str() == "root") {
                root_type_indices.push_back(i);
                break;
            }
        }
    }

    if (root_type_indices.size() == 1) {
        root_obj["type"] = root_type_indices[0];
    } else if (root_type_indices.size() > 1) {
        json types_arr = json::array();
        size_t total_root_objects = 0;
        for (size_t idx : root_type_indices) {
            total_root_objects += registry.at(idx).count;
        }
        for (size_t idx : root_type_indices) {
            double freq = total_root_objects > 0
                ? static_cast<double>(registry.at(idx).count) /
                  static_cast<double>(total_root_objects)
                : 0.0;
            types_arr.push_back({{"type", idx}, {"frequency", freq}});
        }
        root_obj["types"] = types_arr;
    }

    output["root"] = root_obj;
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: PASS

**Step 5: Commit**

```bash
git add src/output/serializer.cpp tests/output/serializer_test.cpp
git commit -m "feat: serialize root descriptor with single/multiple type support"
```

---

## Task 6: Serialize number, boolean, and array stats

**Files:**
- Modify: `tests/output/serializer_test.cpp`

**Step 1: Write the failing test**

Add to `tests/output/serializer_test.cpp`:

```cpp
TEST(SerializerTest, NumberFieldStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 3;
    rt.field_union = {"age"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 3;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "integer";
    fd.has_number_stats = true;
    fd.num_min = 20;
    fd.num_max = 40;
    fd.num_mean = 30;
    fd.is_integer = true;
    fd.num_unique_values = 3;
    rt.field_descriptors["age"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 3, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["age"];
    EXPECT_EQ(field["type"], "integer");
    EXPECT_EQ(field["min"], 20);
    EXPECT_EQ(field["max"], 40);
    EXPECT_EQ(field["mean"], 30);
    EXPECT_EQ(field["is_integer"], true);
    EXPECT_EQ(field["unique_values"], 3);
}

TEST(SerializerTest, BooleanFieldStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 4;
    rt.field_union = {"active"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 4;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "boolean";
    fd.has_boolean_stats = true;
    fd.true_rate = 0.75;
    rt.field_descriptors["active"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 4, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["active"];
    EXPECT_EQ(field["type"], "boolean");
    EXPECT_DOUBLE_EQ(field["true_rate"].get<double>(), 0.75);
    EXPECT_FALSE(field.contains("min"));  // no number stats
}

TEST(SerializerTest, ArrayFieldStats) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 2;
    rt.field_union = {"tags"};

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
    fd.uniform_element_type.is_primitive = true;
    fd.uniform_element_type.primitive_name = "string";
    rt.field_descriptors["tags"] = fd;

    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["tags"];
    EXPECT_EQ(field["type"], "array");
    EXPECT_EQ(field["length"]["min"], 1);
    EXPECT_EQ(field["length"]["max"], 3);
    EXPECT_DOUBLE_EQ(field["length"]["mean"].get<double>(), 2.0);
    EXPECT_EQ(field["element_type"], "string");
    EXPECT_FALSE(field.contains("element_types"));
}

TEST(SerializerTest, ArrayFieldWithMixedElementTypes) {
    TypeRegistry registry;
    RegisteredType rt;
    rt.contexts.push_back(ContextPath());
    rt.count = 2;
    rt.field_union = {"data"};

    FieldDescriptor fd;
    fd.presence = 1.0;
    fd.count = 2;
    fd.is_uniform_type = true;
    fd.uniform_type.is_primitive = true;
    fd.uniform_type.primitive_name = "array";
    fd.has_array_stats = true;
    fd.length_min = 2;
    fd.length_max = 2;
    fd.length_mean = 2.0;
    fd.has_uniform_element_type = false;

    TypeFrequency tf_str;
    tf_str.type_ref.is_primitive = true;
    tf_str.type_ref.primitive_name = "string";
    tf_str.frequency = 0.5;
    fd.mixed_element_types.push_back(tf_str);

    TypeFrequency tf_num;
    tf_num.type_ref.is_primitive = true;
    tf_num.type_ref.primitive_name = "number";
    tf_num.frequency = 0.5;
    fd.mixed_element_types.push_back(tf_num);

    rt.field_descriptors["data"] = fd;
    registry.add_type(std::move(rt));

    Serializer serializer;
    json output = serializer.serialize(registry, 2, InputFormat::ndjson);

    const auto& field = output["types"][0]["fields"]["data"];
    EXPECT_FALSE(field.contains("element_type"));
    ASSERT_TRUE(field.contains("element_types"));
    EXPECT_EQ(field["element_types"].size(), 2u);
    EXPECT_EQ(field["element_types"][0]["type"], "string");
}
```

**Step 2: Run tests to verify they pass**

These tests should already pass from the Task 3 implementation. This validates number/boolean/array stats.

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerTest`
Expected: PASS

**Step 3: Commit**

```bash
git add tests/output/serializer_test.cpp
git commit -m "test: add number, boolean, and array stats serialization tests"
```

---

## Task 7: Integration test — full pipeline with design doc example

**Files:**
- Create: `tests/output/serializer_integration_test.cpp`

**Step 1: Write the failing test**

Create `tests/output/serializer_integration_test.cpp`:

```cpp
// tests/output/serializer_integration_test.cpp
#include <gtest/gtest.h>
#include "output/serializer.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "parser/json_parser.h"
#include "parser/input_reader.h"
#include <nlohmann/json.hpp>
#include <string>

using namespace autoschema;
using json = nlohmann::json;

// Helper: run the full pipeline on input and return the serialized output JSON.
static json run_pipeline(const std::vector<json>& records, InputFormat format) {
    // Pass 1: Collect
    Collector collector;
    collector.collect(records);

    // Pass 2: Variant detection
    VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refinement
    Refiner refiner;
    refiner.refine(node_variants, collector.root());

    // Pass 4: Statistics
    TypeRegistry& reg = refiner.registry_mut();
    StatisticsComputer sc;
    sc.compute(reg);

    // Serialize
    Serializer serializer;
    return serializer.serialize(reg, records.size(), format);
}

TEST(SerializerIntegrationTest, DesignDocExample) {
    // Read the design doc example
    std::string content, error;
    ASSERT_EQ(read_file(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
                         content, error), 0) << error;

    ParseResult result;
    ASSERT_EQ(parse_json(content, result, error), 0) << error;
    ASSERT_EQ(result.records.size(), 4u);

    json output = run_pipeline(result.records, result.format);

    // Verify top-level structure
    ASSERT_TRUE(output.contains("meta"));
    ASSERT_TRUE(output.contains("types"));
    ASSERT_TRUE(output.contains("root"));

    // Meta
    EXPECT_EQ(output["meta"]["total_records"], 4);
    EXPECT_EQ(output["meta"]["input_format"], "ndjson");

    // Types: should have 2 (user and org)
    ASSERT_EQ(output["types"].size(), 2u);

    // Find user and org types
    json user_type, org_type;
    for (const auto& t : output["types"]) {
        if (t["discriminator"].is_object() &&
            t["discriminator"]["value"] == "user") {
            user_type = t;
        }
        if (t["discriminator"].is_object() &&
            t["discriminator"]["value"] == "org") {
            org_type = t;
        }
    }
    ASSERT_FALSE(user_type.is_null());
    ASSERT_FALSE(org_type.is_null());

    // User type
    EXPECT_EQ(user_type["count"], 2);
    EXPECT_EQ(user_type["contexts"], json::array({"root"}));
    EXPECT_EQ(user_type["discriminator"]["field"], "type");

    // User fields
    const auto& uf = user_type["fields"];
    EXPECT_TRUE(uf.contains("type"));
    EXPECT_TRUE(uf.contains("id"));
    EXPECT_TRUE(uf.contains("name"));
    EXPECT_TRUE(uf.contains("email"));
    EXPECT_TRUE(uf.contains("age"));
    EXPECT_TRUE(uf.contains("phone"));

    // email should have format "email"
    EXPECT_EQ(uf["email"]["format"], "email");
    EXPECT_DOUBLE_EQ(uf["email"]["presence"].get<double>(), 1.0);

    // age: integer, min=25, max=30, mean=27.5
    EXPECT_EQ(uf["age"]["type"], "integer");
    EXPECT_TRUE(uf["age"]["is_integer"].get<bool>());
    EXPECT_EQ(uf["age"]["min"], 25);
    EXPECT_EQ(uf["age"]["max"], 30);
    EXPECT_DOUBLE_EQ(uf["age"]["mean"].get<double>(), 27.5);
    EXPECT_EQ(uf["age"]["unique_values"], 2);

    // phone: presence 0.5
    EXPECT_DOUBLE_EQ(uf["phone"]["presence"].get<double>(), 0.5);

    // type field: constant "user", value_distribution {"user": 1.0}
    EXPECT_EQ(uf["type"]["unique_values"], 1);
    EXPECT_TRUE(uf["type"].contains("value_distribution"));
    EXPECT_DOUBLE_EQ(uf["type"]["value_distribution"]["user"].get<double>(), 1.0);

    // Org type
    EXPECT_EQ(org_type["count"], 2);
    const auto& of = org_type["fields"];
    EXPECT_TRUE(of.contains("employee_count"));
    EXPECT_EQ(of["employee_count"]["type"], "integer");
    EXPECT_EQ(of["employee_count"]["min"], 50);
    EXPECT_EQ(of["employee_count"]["max"], 500);
    EXPECT_DOUBLE_EQ(of["employee_count"]["mean"].get<double>(), 275.0);

    // Root: multiple types
    ASSERT_TRUE(output["root"].contains("types"));
    EXPECT_EQ(output["root"]["count"], 4);
    ASSERT_EQ(output["root"]["types"].size(), 2u);

    // Verify output is valid JSON (round-trip)
    std::string serialized = output.dump(2);
    json reparsed = json::parse(serialized, nullptr, false);
    EXPECT_FALSE(reparsed.is_discarded());
}

TEST(SerializerIntegrationTest, SingleTypeSingleRecord) {
    std::vector<json> records = {
        json::parse(R"({"name":"Alice","age":30})")
    };

    json output = run_pipeline(records, InputFormat::single_object);

    EXPECT_EQ(output["meta"]["total_records"], 1);
    EXPECT_EQ(output["meta"]["input_format"], "single_object");
    ASSERT_EQ(output["types"].size(), 1u);
    EXPECT_EQ(output["root"]["type"], 0);
    EXPECT_EQ(output["root"]["count"], 1);
}

TEST(SerializerIntegrationTest, EmptyInput) {
    std::vector<json> records;

    json output = run_pipeline(records, InputFormat::empty);

    EXPECT_EQ(output["meta"]["total_records"], 0);
    EXPECT_EQ(output["types"].size(), 0u);
    EXPECT_EQ(output["root"]["count"], 0);
}

TEST(SerializerIntegrationTest, NestedObjectsWithArrays) {
    std::vector<json> records = {
        json::parse(R"({"name":"Order1","items":[{"sku":"A","qty":1},{"sku":"B","qty":2}]})"),
        json::parse(R"({"name":"Order2","items":[{"sku":"C","qty":3}]})")
    };

    json output = run_pipeline(records, InputFormat::json_array);

    EXPECT_EQ(output["meta"]["total_records"], 2);
    EXPECT_GE(output["types"].size(), 2u);  // at least order + item types

    // Find root type (order)
    size_t root_type_idx = output["root"]["type"].get<size_t>();
    const auto& root_type = output["types"][root_type_idx];
    EXPECT_TRUE(root_type["fields"].contains("items"));
    EXPECT_TRUE(root_type["fields"].contains("name"));

    // items field should have array stats
    const auto& items_field = root_type["fields"]["items"];
    EXPECT_TRUE(items_field.contains("length"));
    EXPECT_EQ(items_field["length"]["min"], 1);
    EXPECT_EQ(items_field["length"]["max"], 2);
}

TEST(SerializerIntegrationTest, RoundTripValidity) {
    // Any output we produce should be valid JSON that re-parses
    std::vector<json> records = {
        json::parse(R"({"id":"abc","score":95,"active":true,"tags":["x","y"]})"),
        json::parse(R"({"id":"def","score":80,"active":false,"tags":["z"]})")
    };

    json output = run_pipeline(records, InputFormat::ndjson);

    // Serialize to string
    std::string compact = output.dump();
    std::string pretty = output.dump(2);

    // Both should reparse
    EXPECT_FALSE(json::parse(compact, nullptr, false).is_discarded());
    EXPECT_FALSE(json::parse(pretty, nullptr, false).is_discarded());
}
```

Add `tests/output/serializer_integration_test.cpp` to `tests/CMakeLists.txt`.

**Step 2: Run test to verify it fails**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure -R SerializerIntegrationTest`
Expected: Likely fails because integration test file isn't in CMakeLists yet, or some stat mismatch.

**Step 3: Fix any issues and verify**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R SerializerIntegrationTest`
Expected: PASS

**Step 4: Commit**

```bash
git add tests/output/serializer_integration_test.cpp tests/CMakeLists.txt
git commit -m "test: add serializer integration tests with design doc example and edge cases"
```

---

## Task 8: Wire up the full pipeline in main.cpp

**Files:**
- Modify: `src/main.cpp`
- Modify: `tests/CMakeLists.txt` (smoke tests)

**Step 1: Write the failing test**

Update the smoke test in `tests/CMakeLists.txt` to verify the binary now produces JSON output:

We'll add a new smoke test that runs the binary on the design doc example and checks for JSON output. Keep the existing smoke tests too (update them since the output will change).

```cmake
# Smoke test: run binary on design doc example and verify JSON output
add_test(NAME smoke_design_doc_output
    COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_design_doc_output PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)
```

**Step 2: Run test to verify it fails**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure -R smoke_design_doc_output`
Expected: FAIL — binary still prints "Parsed 4 records" instead of JSON.

**Step 3: Wire up the pipeline in main.cpp**

Replace `src/main.cpp`:

```cpp
#include <cstdio>
#include <string>
#include "parser/input_reader.h"
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "output/serializer.h"

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::fprintf(stderr, "autoschema version 0.1.0\n");
        std::fprintf(stderr, "Usage: autoschema <file>\n");
        return 0;
    }

    std::string path = argv[1];
    std::string content, error;

    int rc = autoschema::read_file(path, content, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

    autoschema::ParseResult result;
    rc = autoschema::parse_json(content, result, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

    // Print warnings to stderr
    for (const auto& w : result.warnings) {
        std::fprintf(stderr, "Warning: %s\n", w.c_str());
    }

    // Pass 1: Collect
    autoschema::Collector collector;
    rc = collector.collect(result.records);
    if (rc != 0) {
        std::fprintf(stderr, "Error: data collection failed\n");
        return 1;
    }

    // Pass 2: Variant detection
    autoschema::VariantDetector vd;
    auto node_variants = vd.detect_all(collector.root());

    // Pass 3: Refinement
    autoschema::Refiner refiner;
    rc = refiner.refine(node_variants, collector.root());
    if (rc != 0) {
        std::fprintf(stderr, "Error: type refinement failed\n");
        return 1;
    }

    // Pass 4: Statistics
    autoschema::TypeRegistry& reg = refiner.registry_mut();
    autoschema::StatisticsComputer sc;
    rc = sc.compute(reg);
    if (rc != 0) {
        std::fprintf(stderr, "Error: statistics computation failed\n");
        return 1;
    }

    // Serialize and output
    autoschema::Serializer serializer;
    nlohmann::json output = serializer.serialize(
        reg, result.records.size(), result.format);

    std::printf("%s\n", output.dump(2).c_str());

    return 0;
}
```

Update the existing smoke tests in `tests/CMakeLists.txt`. The old smoke tests expected "Parsed N records" — they need to match the new JSON output instead:

Replace the parser smoke tests:

```cmake
# Smoke test: run the binary with no args and verify it prints the version string
add_test(NAME smoke_test COMMAND $<TARGET_FILE:autoschema>)
set_tests_properties(smoke_test PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)

# Smoke test: run binary on NDJSON file and verify JSON output
add_test(NAME smoke_parse_ndjson
    COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/simple.ndjson")
set_tests_properties(smoke_parse_ndjson PROPERTIES
    PASS_REGULAR_EXPRESSION "\"input_format\": \"ndjson\""
)

# Smoke test: run binary on JSON array file and verify JSON output
add_test(NAME smoke_parse_array
    COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/simple_array.json")
set_tests_properties(smoke_parse_array PROPERTIES
    PASS_REGULAR_EXPRESSION "\"input_format\": \"json_array\""
)

# Smoke test: run binary on design doc example and verify JSON output
add_test(NAME smoke_design_doc_output
    COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_design_doc_output PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)
```

**Step 4: Run tests to verify they pass**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL PASS (all existing tests + new smoke tests)

**Step 5: Commit**

```bash
git add src/main.cpp tests/CMakeLists.txt
git commit -m "feat: wire full 4-pass pipeline in main.cpp, produce JSON output"
```

---

## Task 9: Verify all existing tests still pass

**Files:** (no changes — verification only)

**Step 1: Build and run the full test suite**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure`
Expected: ALL tests pass (234+ existing tests + new serializer tests).

**Step 2: Run the binary on the design doc example and inspect output**

Run: `./build/autoschema test_data/design_doc_example.ndjson`
Expected: JSON output matching the design doc Section 5.6 format.

**Step 3: Commit (only if any fixes were needed)**

If all tests pass, no commit needed. If fixes were needed, commit them:

```bash
git add -A
git commit -m "fix: address test failures found during full-suite verification"
```

---

## Completion Checklist

- [ ] `src/output/serializer.h` exists with `Serializer` class
- [ ] `src/output/serializer.cpp` exists with full serialization logic
- [ ] `tests/output/serializer_test.cpp` has unit tests for:
  - Empty registry produces valid structure
  - Type with discriminator serializes correctly
  - Type without discriminator produces `null`
  - Type with multiple contexts
  - Field with uniform primitive type (singular `type` key)
  - Field with uniform object type (integer reference)
  - Field with mixed types (plural `types` key)
  - String field with format, distribution, and samples
  - Number field with min/max/mean/is_integer/unique_values
  - Boolean field with true_rate
  - Array field with length stats and element_type
  - Array field with mixed element_types
  - Root with single type (singular `type` key)
  - Root with multiple types (plural `types` key with frequencies)
  - Nested types not at root handled correctly
- [ ] `tests/output/serializer_integration_test.cpp` has integration tests for:
  - Design doc example produces correct output
  - Single type single record
  - Empty input
  - Nested objects with arrays
  - Round-trip validity (output is parseable JSON)
- [ ] `src/main.cpp` runs full 4-pass pipeline and outputs JSON to stdout
- [ ] All existing tests (234+) still pass
- [ ] `./build/autoschema test_data/design_doc_example.ndjson` produces valid JSON output matching design doc Section 5.6
- [ ] Smoke tests updated to verify JSON output
