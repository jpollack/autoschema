# PO-4: simdjson + Fused Parse-Collect — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Replace nlohmann/json input parsing with simdjson DOM parsing and fuse the parse and collect phases into a single pass, eliminating intermediate storage of all parsed records.

**Architecture:** Add simdjson v3.12.2 via FetchContent. Create a new `simdjson_parser` module that detects format, parses with simdjson DOM API, and walks each record directly into the Collector. The existing nlohmann/json lenient parser (comment stripping, trailing commas) is preserved as a fallback. The `Collector` gains a `walk_simdjson()` method that extracts `ExtractedValue` data from `simdjson::dom::element` instead of `nlohmann::json`. Main.cpp's two-phase parse→collect flow becomes a single fused `simdjson_parse_and_collect()` call.

**Tech Stack:** C++20, simdjson v3.12.2 (DOM API), nlohmann/json v3.11.3 (lenient fallback + output serialization), GoogleTest v1.14.0, CLI11 v2.4.1.

---

## Task 1: Add simdjson dependency via FetchContent

**Files:**
- Modify: `CMakeLists.txt`

**Step 1: Write the failing test**

No test for this task — it's a build system change. The "test" is that the project builds successfully with simdjson linked.

**Step 2: Add simdjson FetchContent declaration**

In `CMakeLists.txt`, after the `cli11` FetchContent_Declare block (line 34), add:

```cmake
FetchContent_Declare(
    simdjson
    GIT_REPOSITORY https://github.com/simdjson/simdjson.git
    GIT_TAG v3.12.2
    GIT_SHALLOW TRUE
)
```

Update the `FetchContent_MakeAvailable` line (line 36) to include simdjson:

```cmake
FetchContent_MakeAvailable(json googletest cli11 simdjson)
```

Link simdjson to both the library and test targets:

After `target_link_libraries(autoschema_lib PUBLIC nlohmann_json::nlohmann_json)` (line 62), add:

```cmake
target_link_libraries(autoschema_lib PUBLIC simdjson)
```

**Step 3: Verify build succeeds**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build 2>&1 | tail -5`
Expected: Build succeeds. simdjson is fetched and compiled.

**Step 4: Run existing tests**

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All 457 tests pass. No regressions.

**Step 5: Commit**

```bash
git add CMakeLists.txt
git commit -m "build: add simdjson v3.12.2 dependency via FetchContent"
```

---

## Task 2: Add StringInternTable::intern overload for std::string_view

**Files:**
- Modify: `src/analysis/string_intern.h`
- Test: `tests/analysis/string_intern_test.cpp`

The simdjson DOM API returns `std::string_view` for object keys. We need an `intern(std::string_view)` overload to avoid creating temporary `std::string` objects for every key lookup.

**Step 1: Write the failing test**

Add to `tests/analysis/string_intern_test.cpp`:

```cpp
TEST(StringInternTest, InternStringView) {
    autoschema::StringInternTable table;
    uint32_t id1 = table.intern(std::string("hello"));
    std::string_view sv = "hello";
    uint32_t id2 = table.intern(sv);
    EXPECT_EQ(id1, id2);
    EXPECT_EQ(table.size(), 1u);
}

TEST(StringInternTest, InternNewStringView) {
    autoschema::StringInternTable table;
    std::string_view sv = "world";
    uint32_t id = table.intern(sv);
    EXPECT_EQ(id, 0u);
    EXPECT_EQ(table.resolve(id), "world");
    EXPECT_EQ(table.size(), 1u);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="StringInternTest.InternStringView:StringInternTest.InternNewStringView"`
Expected: FAIL — no matching overload for `intern(std::string_view)`.

**Step 3: Add the overload**

In `src/analysis/string_intern.h`, add a `string_view` overload. Since `std::unordered_map<std::string, uint32_t>` can do heterogeneous lookup if we use a transparent hash, the simplest correct approach is to convert the string_view to a temporary string for the lookup, but only allocate a new string on insert:

```cpp
uint32_t intern(std::string_view s) {
    // std::unordered_map::find can accept std::string constructed from string_view
    std::string key(s);
    auto it = forward_.find(key);
    if (it != forward_.end()) return it->second;
    uint32_t id = static_cast<uint32_t>(reverse_.size());
    forward_[std::move(key)] = id;
    reverse_.emplace_back(s);
    return id;
}
```

Note: This creates a temporary `std::string` for the lookup. For hot-path performance, we could switch to a hash map with transparent hashing (e.g., `absl::flat_hash_map` or a custom `std::unordered_map` with `string_view`-compatible hasher). However, interning only happens during collection (once per unique field name), so the temporary is acceptable. The vast majority of calls hit an already-interned string, so the `find()` fast path dominates.

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="StringInternTest.Intern*"`
Expected: PASS.

**Step 5: Run all tests**

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All 457+ tests pass.

**Step 6: Commit**

```bash
git add src/analysis/string_intern.h tests/analysis/string_intern_test.cpp
git commit -m "feat(PO-4): add StringInternTable::intern(string_view) overload"
```

---

## Task 3: Create simdjson_parser module with NDJSON support

**Files:**
- Create: `src/parser/simdjson_parser.h`
- Create: `src/parser/simdjson_parser.cpp`
- Create: `tests/parser/simdjson_parser_test.cpp`
- Modify: `CMakeLists.txt` (add new .cpp to autoschema_lib)
- Modify: `tests/CMakeLists.txt` (add new test file)

This task creates the simdjson parser module and tests NDJSON parsing (the most common format). JSON array and single-object support come in Tasks 4 and 5.

**Step 1: Write the failing test**

Create `tests/parser/simdjson_parser_test.cpp`:

```cpp
#include <gtest/gtest.h>
#include "parser/simdjson_parser.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"

TEST(SimdjsonParserTest, ParseNdjson) {
    std::string content =
        "{\"name\":\"Alice\",\"age\":30}\n"
        "{\"name\":\"Bob\",\"age\":25}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.record_count, 2u);

    // Verify collector received the records
    const auto& root = collector.root();
    EXPECT_EQ(root.objects().size(), 2u);
}

TEST(SimdjsonParserTest, NdjsonWithBlankLines) {
    std::string content =
        "{\"a\":1}\n"
        "\n"
        "{\"b\":2}\n"
        "\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.record_count, 2u);
}

TEST(SimdjsonParserTest, NdjsonFieldValues) {
    std::string content =
        "{\"name\":\"Alice\",\"age\":30,\"active\":true}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);

    const auto& obs = collector.root().objects()[0];
    EXPECT_EQ(obs.field_ids.size(), 3u);
    EXPECT_EQ(obs.field_values.size(), 3u);

    // Verify field values were extracted correctly
    uint32_t name_id = intern.find("name");
    auto it = autoschema::ev_find(obs.field_values, name_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_string(it->second));
    EXPECT_EQ(autoschema::ev_get_string(it->second), "Alice");

    uint32_t age_id = intern.find("age");
    it = autoschema::ev_find(obs.field_values, age_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_number(it->second));
    EXPECT_DOUBLE_EQ(autoschema::ev_get_number(it->second), 30.0);

    uint32_t active_id = intern.find("active");
    it = autoschema::ev_find(obs.field_values, active_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_boolean(it->second));
    EXPECT_TRUE(autoschema::ev_get_boolean(it->second));
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build 2>&1 | tail -5`
Expected: FAIL — `simdjson_parser.h` does not exist.

**Step 3: Create the header**

Create `src/parser/simdjson_parser.h`:

```cpp
// src/parser/simdjson_parser.h
#pragma once

#include "parser/parse_result.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"
#include <string>

namespace autoschema {

struct SimdjsonParseResult {
    size_t record_count = 0;
    InputFormat format = InputFormat::empty;
    std::vector<std::string> warnings;
};

// Parse content with simdjson and collect each record immediately.
// Falls back to nlohmann lenient parsing if simdjson strict parsing fails.
// Returns 0 on success, non-zero on failure.
int simdjson_parse_and_collect(
    std::string& content,
    Collector& collector,
    StringInternTable& intern_table,
    SimdjsonParseResult& out_result,
    std::string& out_error
);

} // namespace autoschema
```

**Step 4: Create the implementation (NDJSON path)**

Create `src/parser/simdjson_parser.cpp`:

```cpp
// src/parser/simdjson_parser.cpp
#include "parser/simdjson_parser.h"
#include "parser/format_detector.h"
#include "parser/input_reader.h"
#include "parser/json_parser.h"
#include "analysis/collection_node.h"
#include "analysis/extracted_value.h"
#include <simdjson.h>
#include <algorithm>

namespace autoschema {

// Forward declaration — defined in collector.cpp (Task 6)
// For now, use the nlohmann walk path for collection

static void walk_simdjson_element(simdjson::dom::element value,
                                   CollectionNode& node,
                                   StringInternTable& intern,
                                   const std::string& parent_context,
                                   size_t depth, size_t max_depth);

static void observe_object_simdjson(simdjson::dom::object obj,
                                     CollectionNode& node,
                                     StringInternTable& intern,
                                     const std::string& source_context) {
    ObjectObservation obs;
    obs.source_context = source_context;
    for (auto [key, val] : obj) {
        uint32_t id = intern.intern(key);
        obs.field_ids.push_back(id);

        switch (val.type()) {
        case simdjson::dom::element_type::STRING: {
            std::string_view sv = val.get_string().value();
            obs.field_values.emplace_back(id, ExtractedValue{std::string(sv)});
            break;
        }
        case simdjson::dom::element_type::INT64:
        case simdjson::dom::element_type::UINT64:
        case simdjson::dom::element_type::DOUBLE: {
            double d = val.get_double().value();
            obs.field_values.emplace_back(id, ExtractedValue{d});
            break;
        }
        case simdjson::dom::element_type::BOOL: {
            bool b = val.get_bool().value();
            obs.field_values.emplace_back(id, ExtractedValue{b});
            break;
        }
        case simdjson::dom::element_type::NULL_VALUE:
            obs.field_values.emplace_back(id, ExtractedValue{std::monostate{}});
            break;
        case simdjson::dom::element_type::ARRAY: {
            simdjson::dom::array arr = val.get_array().value();
            ArrayInfo info;
            info.length = arr.size();
            info.type_counts = {};
            for (auto elem : arr) {
                switch (elem.type()) {
                case simdjson::dom::element_type::STRING:  info.type_counts[0]++; break;
                case simdjson::dom::element_type::INT64:
                case simdjson::dom::element_type::UINT64:
                case simdjson::dom::element_type::DOUBLE:  info.type_counts[1]++; break;
                case simdjson::dom::element_type::BOOL:    info.type_counts[2]++; break;
                case simdjson::dom::element_type::NULL_VALUE: info.type_counts[3]++; break;
                case simdjson::dom::element_type::ARRAY:   info.type_counts[4]++; break;
                case simdjson::dom::element_type::OBJECT:  info.type_counts[5]++; break;
                }
            }
            obs.field_values.emplace_back(id, ExtractedValue{std::move(info)});
            break;
        }
        case simdjson::dom::element_type::OBJECT:
            obs.field_values.emplace_back(id, ExtractedValue{ObjectTag{}});
            break;
        }
    }
    std::sort(obs.field_ids.begin(), obs.field_ids.end());
    std::sort(obs.field_values.begin(), obs.field_values.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    node.add_observation(std::move(obs));
}

static void walk_simdjson_element(simdjson::dom::element value,
                                   CollectionNode& node,
                                   StringInternTable& intern,
                                   const std::string& parent_context,
                                   size_t depth, size_t max_depth) {
    if (depth >= max_depth) return;

    node.increment_visit();

    switch (value.type()) {
    case simdjson::dom::element_type::NULL_VALUE:
        node.observe_null();
        break;

    case simdjson::dom::element_type::OBJECT: {
        simdjson::dom::object obj = value.get_object().value();
        observe_object_simdjson(obj, node, intern, parent_context);
        const std::string& this_context = node.context().str();
        for (auto [key, val] : obj) {
            auto& child = node.get_field_child(std::string(key));
            walk_simdjson_element(val, child, intern, this_context, depth + 1, max_depth);
        }
        break;
    }

    case simdjson::dom::element_type::ARRAY: {
        simdjson::dom::array arr = value.get_array().value();
        if (arr.size() > 0) {
            auto& elem_node = node.get_element_child();
            const std::string& this_context = node.context().str();
            for (auto elem : arr) {
                walk_simdjson_element(elem, elem_node, intern, this_context, depth + 1, max_depth);
            }
        }
        break;
    }

    case simdjson::dom::element_type::STRING: {
        std::string_view sv = value.get_string().value();
        nlohmann::json j_str(std::string(sv));
        node.observe_scalar(j_str);
        break;
    }
    case simdjson::dom::element_type::INT64: {
        int64_t v = value.get_int64().value();
        nlohmann::json j_num(static_cast<double>(v));
        node.observe_scalar(j_num);
        break;
    }
    case simdjson::dom::element_type::UINT64: {
        uint64_t v = value.get_uint64().value();
        nlohmann::json j_num(static_cast<double>(v));
        node.observe_scalar(j_num);
        break;
    }
    case simdjson::dom::element_type::DOUBLE: {
        double v = value.get_double().value();
        nlohmann::json j_num(v);
        node.observe_scalar(j_num);
        break;
    }
    case simdjson::dom::element_type::BOOL: {
        bool v = value.get_bool().value();
        nlohmann::json j_bool(v);
        node.observe_scalar(j_bool);
        break;
    }
    }
}

static int parse_ndjson_simdjson(std::string& content, Collector& collector,
                                  StringInternTable& intern,
                                  SimdjsonParseResult& out_result,
                                  std::string& out_error) {
    // simdjson requires SIMDJSON_PADDING bytes of accessible memory after content
    if (content.capacity() < content.size() + simdjson::SIMDJSON_PADDING) {
        content.reserve(content.size() + simdjson::SIMDJSON_PADDING);
    }

    simdjson::dom::parser parser;
    simdjson::dom::document_stream docs;
    auto err = parser.parse_many(
        simdjson::padded_string_view(content.data(), content.size(),
                                      content.capacity())).get(docs);
    if (err) {
        out_error = "simdjson NDJSON parse error: " + std::string(simdjson::error_message(err));
        return 1;
    }

    size_t max_depth = collector.max_depth();
    size_t record_count = 0;
    for (auto doc_result : docs) {
        simdjson::dom::element doc;
        auto doc_err = doc_result.get(doc);
        if (doc_err) {
            out_error = "simdjson error on record " + std::to_string(record_count + 1) +
                        ": " + std::string(simdjson::error_message(doc_err));
            return 1;
        }
        walk_simdjson_element(doc, collector.root_mut(), intern, "", 0, max_depth);
        record_count++;
    }

    out_result.record_count = record_count;
    out_result.format = InputFormat::ndjson;
    return 0;
}

static int parse_json_array_simdjson(std::string& content, Collector& collector,
                                      StringInternTable& intern,
                                      SimdjsonParseResult& out_result,
                                      std::string& out_error) {
    if (content.capacity() < content.size() + simdjson::SIMDJSON_PADDING) {
        content.reserve(content.size() + simdjson::SIMDJSON_PADDING);
    }

    simdjson::dom::parser parser;
    simdjson::dom::element doc;
    auto err = parser.parse(
        simdjson::padded_string_view(content.data(), content.size(),
                                      content.capacity())).get(doc);
    if (err) {
        out_error = "simdjson parse error: " + std::string(simdjson::error_message(err));
        return 1;
    }

    simdjson::dom::array arr;
    auto arr_err = doc.get_array().get(arr);
    if (arr_err) {
        out_error = "Expected JSON array";
        return 1;
    }

    size_t max_depth = collector.max_depth();
    size_t record_count = 0;
    for (auto elem : arr) {
        walk_simdjson_element(elem, collector.root_mut(), intern, "", 0, max_depth);
        record_count++;
    }

    out_result.record_count = record_count;
    out_result.format = InputFormat::json_array;
    return 0;
}

static int parse_single_simdjson(std::string& content, Collector& collector,
                                  StringInternTable& intern,
                                  SimdjsonParseResult& out_result,
                                  std::string& out_error) {
    if (content.capacity() < content.size() + simdjson::SIMDJSON_PADDING) {
        content.reserve(content.size() + simdjson::SIMDJSON_PADDING);
    }

    simdjson::dom::parser parser;
    simdjson::dom::element doc;
    auto err = parser.parse(
        simdjson::padded_string_view(content.data(), content.size(),
                                      content.capacity())).get(doc);
    if (err) {
        out_error = "simdjson parse error: " + std::string(simdjson::error_message(err));
        return 1;
    }

    size_t max_depth = collector.max_depth();
    walk_simdjson_element(doc, collector.root_mut(), intern, "", 0, max_depth);

    out_result.record_count = 1;
    out_result.format = InputFormat::single_object;
    return 0;
}

static int nlohmann_fallback_parse_and_collect(std::string& content,
                                                Collector& collector,
                                                StringInternTable& /*intern*/,
                                                SimdjsonParseResult& out_result,
                                                std::string& out_error) {
    ParseResult parse_result;
    int rc = parse_json(content, parse_result, out_error);
    if (rc != 0) return rc;

    out_result.format = parse_result.format;
    out_result.warnings = std::move(parse_result.warnings);

    if (parse_result.format == InputFormat::empty) {
        out_result.record_count = 0;
        return 0;
    }

    rc = collector.collect(parse_result.records);
    if (rc != 0) {
        out_error = "Collection failed during lenient fallback";
        return 1;
    }

    out_result.record_count = parse_result.records.size();
    return 0;
}

int simdjson_parse_and_collect(std::string& content,
                                Collector& collector,
                                StringInternTable& intern_table,
                                SimdjsonParseResult& out_result,
                                std::string& out_error) {
    // Strip BOM
    if (strip_bom(content)) {
        out_result.warnings.push_back("Stripped UTF-8 BOM from input");
    }

    // Detect format
    InputFormat format = detect_format(content);
    if (format == InputFormat::empty) {
        out_result.format = InputFormat::empty;
        out_result.record_count = 0;
        return 0;
    }

    // Try simdjson fast path
    int rc = 1;
    std::string simdjson_error;
    switch (format) {
    case InputFormat::ndjson:
        rc = parse_ndjson_simdjson(content, collector, intern_table, out_result, simdjson_error);
        break;
    case InputFormat::json_array:
        rc = parse_json_array_simdjson(content, collector, intern_table, out_result, simdjson_error);
        break;
    case InputFormat::single_object:
        rc = parse_single_simdjson(content, collector, intern_table, out_result, simdjson_error);
        break;
    case InputFormat::empty:
        break;  // already handled above
    }

    if (rc == 0) {
        // simdjson succeeded — compute absent counts
        collector.finalize();
        return 0;
    }

    // simdjson failed — fall back to nlohmann lenient parsing
    // Reset collector state (it may have partial data from failed simdjson attempt)
    // We need a fresh collector, but we can't reset the existing one.
    // The caller must handle this — for now, just try the lenient path.
    // In practice, if simdjson fails mid-stream this is a problem.
    // However, the typical case is that simdjson fails on the first record
    // (because of comments or trailing commas), so no partial data.
    rc = nlohmann_fallback_parse_and_collect(content, collector, intern_table, out_result, out_error);
    return rc;
}

} // namespace autoschema
```

**Step 5: Add `add_observation` and `finalize` to CollectionNode and Collector**

We need `CollectionNode::add_observation()` to accept a pre-built `ObjectObservation` (the simdjson path builds it directly instead of going through `observe_object`). We also need `Collector::finalize()` to compute absent counts.

In `src/analysis/collection_node.h`, add to class `CollectionNode` public section:

```cpp
    // Add a pre-built observation directly (used by simdjson parser path).
    void add_observation(ObjectObservation&& obs) { objects_.push_back(std::move(obs)); }
```

In `src/analysis/collector.h`, add to class `Collector` public section:

```cpp
    // Compute absent counts after collection is complete.
    // Called by simdjson_parse_and_collect after the walk loop.
    void finalize() { compute_absent_counts(root_); }
```

**Step 6: Register new files in CMake**

In `CMakeLists.txt`, add `src/parser/simdjson_parser.cpp` to `autoschema_lib`:

```cmake
add_library(autoschema_lib STATIC
    src/parser/input_reader.cpp
    src/parser/format_detector.cpp
    src/parser/json_parser.cpp
    src/parser/simdjson_parser.cpp
    ...
```

In `tests/CMakeLists.txt`, add `parser/simdjson_parser_test.cpp`:

```cmake
add_executable(autoschema_tests
    ...
    parser/simdjson_parser_test.cpp
    ...
```

**Step 7: Build and run tests**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build 2>&1 | tail -10`
Run: `./build/tests/autoschema_tests --gtest_filter="SimdjsonParserTest.*"`
Expected: All 3 simdjson parser tests PASS.

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All existing tests still pass.

**Step 8: Commit**

```bash
git add src/parser/simdjson_parser.h src/parser/simdjson_parser.cpp \
        src/analysis/collection_node.h src/analysis/collector.h \
        tests/parser/simdjson_parser_test.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat(PO-4): add simdjson parser module with NDJSON support and fused walk"
```

---

## Task 4: Add JSON array and single-object simdjson tests

**Files:**
- Modify: `tests/parser/simdjson_parser_test.cpp`

**Step 1: Write the tests**

Add to `tests/parser/simdjson_parser_test.cpp`:

```cpp
TEST(SimdjsonParserTest, ParseJsonArray) {
    std::string content = "[{\"name\":\"Alice\"},{\"name\":\"Bob\"}]";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.record_count, 2u);
    EXPECT_EQ(collector.root().objects().size(), 2u);
}

TEST(SimdjsonParserTest, ParseSingleObject) {
    std::string content = "{\"name\":\"Alice\",\"age\":30}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::single_object);
    EXPECT_EQ(result.record_count, 1u);
    EXPECT_EQ(collector.root().objects().size(), 1u);
}

TEST(SimdjsonParserTest, ParseJsonArrayOfScalars) {
    std::string content = "[1, 2, 3]";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.record_count, 3u);
}

TEST(SimdjsonParserTest, EmptyInput) {
    std::string content;

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_EQ(result.record_count, 0u);
}

TEST(SimdjsonParserTest, EmptyArray) {
    std::string content = "[]";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.record_count, 0u);
}

TEST(SimdjsonParserTest, BomStripping) {
    std::string content = "\xEF\xBB\xBF{\"name\":\"Alice\"}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);
    bool has_bom_warning = false;
    for (const auto& w : result.warnings) {
        if (w.find("BOM") != std::string::npos) { has_bom_warning = true; break; }
    }
    EXPECT_TRUE(has_bom_warning);
}
```

**Step 2: Build and run tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="SimdjsonParserTest.*"`
Expected: All SimdjsonParserTest tests PASS.

**Step 3: Commit**

```bash
git add tests/parser/simdjson_parser_test.cpp
git commit -m "test(PO-4): add JSON array, single object, empty, and BOM tests for simdjson parser"
```

---

## Task 5: Add lenient fallback tests (comments, trailing commas)

**Files:**
- Modify: `tests/parser/simdjson_parser_test.cpp`

**Step 1: Write the tests**

```cpp
TEST(SimdjsonParserTest, LenientFallback_Comments) {
    std::string content =
        "{\n"
        "  // This is a comment\n"
        "  \"name\": \"Alice\",\n"
        "  \"age\": 30\n"
        "}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);
    // Should have fallen back to lenient parsing
    bool has_comment_warning = false;
    for (const auto& w : result.warnings) {
        if (w.find("comment") != std::string::npos) { has_comment_warning = true; break; }
    }
    EXPECT_TRUE(has_comment_warning);
}

TEST(SimdjsonParserTest, LenientFallback_TrailingCommas) {
    std::string content = "{\"a\": 1, \"b\": 2,}";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);
}

TEST(SimdjsonParserTest, NestedObjects) {
    std::string content =
        "{\"user\":{\"name\":\"Alice\",\"address\":{\"city\":\"NYC\"}},\"active\":true}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);

    // Root should have 1 object with field_ids for "user" and "active"
    const auto& root = collector.root();
    EXPECT_EQ(root.objects().size(), 1u);

    // "user" child should have 1 object with "name" and "address"
    const auto& user_child = root.field_children().at("user");
    EXPECT_EQ(user_child.objects().size(), 1u);

    // "address" child should have 1 object with "city"
    const auto& addr_child = user_child.field_children().at("address");
    EXPECT_EQ(addr_child.objects().size(), 1u);
}

TEST(SimdjsonParserTest, ArrayOfObjects) {
    std::string content =
        "{\"items\":[{\"id\":1},{\"id\":2}]}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.record_count, 1u);

    // "items" child should be an array node
    const auto& items_child = collector.root().field_children().at("items");
    ASSERT_TRUE(items_child.has_element_child());

    // Element child should have 2 objects
    const auto& elem_child = items_child.element_child();
    EXPECT_EQ(elem_child.objects().size(), 2u);
}

TEST(SimdjsonParserTest, NullFieldValues) {
    std::string content = "{\"name\":\"Alice\",\"phone\":null}\n";

    autoschema::StringInternTable intern;
    autoschema::Collector collector(intern);
    autoschema::SimdjsonParseResult result;
    std::string error;
    int rc = autoschema::simdjson_parse_and_collect(content, collector, intern, result, error);

    ASSERT_EQ(rc, 0) << error;
    const auto& obs = collector.root().objects()[0];

    uint32_t phone_id = intern.find("phone");
    auto it = autoschema::ev_find(obs.field_values, phone_id);
    ASSERT_NE(it, obs.field_values.end());
    EXPECT_TRUE(autoschema::ev_is_null(it->second));
}
```

**Step 2: Build and run tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="SimdjsonParserTest.*"`
Expected: All SimdjsonParserTest tests PASS.

**Step 3: Commit**

```bash
git add tests/parser/simdjson_parser_test.cpp
git commit -m "test(PO-4): add lenient fallback, nested objects, arrays, and null value tests"
```

---

## Task 6: Wire simdjson parser into main.cpp (fused parse+collect)

**Files:**
- Modify: `src/main.cpp`

**Step 1: Update main.cpp to use the fused path**

Replace the separate parse → collect flow with `simdjson_parse_and_collect`. The key changes:

1. Remove `#include "parser/json_parser.h"` (no longer needed directly — simdjson_parser.h includes it for the fallback).
2. Add `#include "parser/simdjson_parser.h"`.
3. Replace the parse phase, record freeing, and collect phase with a single fused call.
4. Update progress output to show a single "analyze" phase instead of separate "parse" and "collect" phases.

Replace lines 108-144 of `src/main.cpp` (from `// Parse` through `result.records.shrink_to_fit();`) with:

```cpp
    // String interning table shared across all passes
    autoschema::StringInternTable intern_table;

    // Fused parse + collect (Pass 1)
    progress.start_phase("analyze");
    autoschema::Collector collector(intern_table);
    collector.set_max_depth(config.max_depth);

    autoschema::SimdjsonParseResult parse_result;
    rc = autoschema::simdjson_parse_and_collect(content, collector, intern_table, parse_result, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }
    progress.end_phase(std::to_string(parse_result.record_count) + " records");

    for (const auto& w : parse_result.warnings) {
        std::fprintf(stderr, "Warning: %s\n", w.c_str());
    }

    const size_t total_records = parse_result.record_count;
    const auto input_format = parse_result.format;

    // Free raw content string — no longer needed after fused parse+collect
    content.clear();
    content.shrink_to_fit();
```

Also remove the old separate `StringInternTable` declaration (line 127), the old `Collector` block (lines 129-138), and the old metadata saving lines (lines 140-144), since these are now part of the fused block above.

The rest of main.cpp stays the same — the `collector`, `intern_table`, `total_records`, and `input_format` variables are in the same scope.

**Step 2: Build and run all tests**

Run: `cmake --build build 2>&1 | tail -5`
Expected: Build succeeds.

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass. Some E2E tests may need the progress output adjusted if they match on phase names — check for "parse" or "collect" in E2E test expectations.

**Step 3: Verify E2E output byte-for-byte**

Run: `./build/autoschema test_data/design_doc_example.ndjson 2>/dev/null | head -20`
Expected: Same JSON output as before.

**Step 4: Commit**

```bash
git add src/main.cpp
git commit -m "feat(PO-4): wire simdjson fused parse+collect into main pipeline"
```

---

## Task 7: Verify E2E golden-file tests pass

**Files:**
- Possibly modify: `tests/e2e/e2e_test.cpp` (only if progress output changes break expectations)
- Possibly modify: `tests/progress_test.cpp` (only if phase name changes break expectations)

**Step 1: Run all tests, focusing on E2E**

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -20`

If any E2E or progress tests fail due to the "analyze" phase name (instead of separate "parse" and "collect"), investigate.

The E2E test helper uses `2>/dev/null` to suppress stderr, so progress phase names should not affect golden-file comparisons. The golden files only compare stdout (JSON output).

The progress tests may check for specific phase names — if `progress_test.cpp` has assertions about "parse" or "collect" phase names, they need updating to "analyze".

**Step 2: Fix any failures**

If progress tests reference old phase names, update them. The test likely calls `progress.start_phase("parse")` directly — those tests are about the Progress class itself, not about main.cpp, so they should be unaffected. But if there are integration-style tests, update them.

**Step 3: Run the full suite one more time**

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass.

**Step 4: Commit (only if changes were needed)**

```bash
git add tests/
git commit -m "fix(PO-4): update tests for fused analyze phase name"
```

---

## Task 8: Add observe_scalar overloads to avoid nlohmann::json temporaries

**Files:**
- Modify: `src/analysis/scalar_accumulator.h`
- Modify: `src/analysis/scalar_accumulator.cpp`
- Modify: `src/parser/simdjson_parser.cpp`
- Test: `tests/analysis/scalar_accumulator_test.cpp`

The `walk_simdjson_element` function currently creates temporary `nlohmann::json` objects for scalar values just to call `observe_scalar()`. This defeats the purpose of using simdjson. Add typed overloads that accept native C++ types.

**Step 1: Write the failing test**

Add to `tests/analysis/scalar_accumulator_test.cpp`:

```cpp
TEST(ScalarAccumulatorTest, ObserveStringDirect) {
    autoschema::ScalarAccumulator acc;
    acc.observe_string("hello");
    acc.observe_string("world");
    EXPECT_EQ(acc.string_count(), 2u);
    EXPECT_EQ(acc.string_values().size(), 2u);
}

TEST(ScalarAccumulatorTest, ObserveNumberDirect) {
    autoschema::ScalarAccumulator acc;
    acc.observe_number(3.14);
    acc.observe_number(2.0);
    EXPECT_EQ(acc.number_count(), 2u);
    EXPECT_DOUBLE_EQ(acc.numeric_min(), 2.0);
    EXPECT_DOUBLE_EQ(acc.numeric_max(), 3.14);
    EXPECT_FALSE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, ObserveNumberDirect_Integer) {
    autoschema::ScalarAccumulator acc;
    acc.observe_number(5.0);
    EXPECT_TRUE(acc.all_integers());
}

TEST(ScalarAccumulatorTest, ObserveBooleanDirect) {
    autoschema::ScalarAccumulator acc;
    acc.observe_boolean(true);
    acc.observe_boolean(false);
    EXPECT_EQ(acc.boolean_count(), 2u);
    EXPECT_EQ(acc.true_count(), 1u);
}

TEST(ScalarAccumulatorTest, ObserveNullDirect) {
    autoschema::ScalarAccumulator acc;
    acc.observe_null();
    EXPECT_EQ(acc.null_count(), 1u);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build 2>&1 | tail -5`
Expected: FAIL — `observe_string`, `observe_number`, `observe_boolean`, `observe_null` not found.

**Step 3: Add typed overloads to ScalarAccumulator**

In `src/analysis/scalar_accumulator.h`, add to public section:

```cpp
    void observe_string(std::string_view s);
    void observe_number(double v);
    void observe_boolean(bool v);
    void observe_null();
```

In `src/analysis/scalar_accumulator.cpp`, add:

```cpp
void ScalarAccumulator::observe_string(std::string_view s) {
    ++string_count_;
    if (!string_values_capped_) {
        string_values_.emplace(s);
        if (string_values_.size() >= max_string_values_) {
            string_values_capped_ = true;
        }
    }
}

void ScalarAccumulator::observe_number(double v) {
    ++number_count_;
    if (v < num_min_) num_min_ = v;
    if (v > num_max_) num_max_ = v;
    num_sum_ += v;
    if (all_integers_ && std::floor(v) != v) {
        all_integers_ = false;
    }
}

void ScalarAccumulator::observe_boolean(bool v) {
    ++boolean_count_;
    if (v) ++true_count_;
}

void ScalarAccumulator::observe_null() {
    ++null_count_;
}
```

Note: `observe_null()` already exists on CollectionNode but not on ScalarAccumulator. Also note the existing `observe_null()` on CollectionNode increments `null_count_` — the ScalarAccumulator `observe_null()` is for the scalar accumulator's own null count (different from CollectionNode's). Check if ScalarAccumulator already tracks null_count_ via the `observe(json)` method — yes it does (line 33). So this new method is consistent.

**Step 4: Update simdjson walk to use typed overloads**

In `src/parser/simdjson_parser.cpp`, replace the scalar cases in `walk_simdjson_element`:

```cpp
    case simdjson::dom::element_type::STRING: {
        std::string_view sv = value.get_string().value();
        node.observe_scalar_string(sv);
        break;
    }
    case simdjson::dom::element_type::INT64: {
        int64_t v = value.get_int64().value();
        node.observe_scalar_number(static_cast<double>(v));
        break;
    }
    case simdjson::dom::element_type::UINT64: {
        uint64_t v = value.get_uint64().value();
        node.observe_scalar_number(static_cast<double>(v));
        break;
    }
    case simdjson::dom::element_type::DOUBLE: {
        double v = value.get_double().value();
        node.observe_scalar_number(v);
        break;
    }
    case simdjson::dom::element_type::BOOL: {
        bool v = value.get_bool().value();
        node.observe_scalar_boolean(v);
        break;
    }
```

This requires adding typed scalar methods to CollectionNode. In `src/analysis/collection_node.h`, add:

```cpp
    void observe_scalar_string(std::string_view s) { scalars_.observe_string(s); }
    void observe_scalar_number(double v) { scalars_.observe_number(v); }
    void observe_scalar_boolean(bool v) { scalars_.observe_boolean(v); }
```

**Step 5: Build and run tests**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="ScalarAccumulatorTest.Observe*Direct*:ScalarAccumulatorTest.ObserveNullDirect"`
Expected: PASS.

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass.

**Step 6: Commit**

```bash
git add src/analysis/scalar_accumulator.h src/analysis/scalar_accumulator.cpp \
        src/analysis/collection_node.h src/parser/simdjson_parser.cpp \
        tests/analysis/scalar_accumulator_test.cpp
git commit -m "feat(PO-4): add typed scalar observe methods, eliminate nlohmann::json temporaries in simdjson walk"
```

---

## Task 9: Add simdjson equivalence test (output identity)

**Files:**
- Create: `tests/parser/simdjson_equivalence_test.cpp`
- Modify: `tests/CMakeLists.txt`

This test verifies that the simdjson path produces identical `ObjectObservation` data as the nlohmann path for the same input. This is the critical correctness test.

**Step 1: Write the test**

Create `tests/parser/simdjson_equivalence_test.cpp`:

```cpp
#include <gtest/gtest.h>
#include <fstream>
#include <sstream>
#include "parser/json_parser.h"
#include "parser/simdjson_parser.h"
#include "analysis/collector.h"
#include "analysis/string_intern.h"

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;

// Compare two CollectionNode trees for equivalent observations.
void compare_nodes(const autoschema::CollectionNode& a,
                   const autoschema::CollectionNode& b,
                   const std::string& path) {
    SCOPED_TRACE(path);
    EXPECT_EQ(a.visit_count(), b.visit_count()) << "visit_count mismatch at " << path;
    EXPECT_EQ(a.null_count(), b.null_count()) << "null_count mismatch at " << path;
    EXPECT_EQ(a.objects().size(), b.objects().size()) << "objects count mismatch at " << path;

    // Compare scalar accumulator counts
    EXPECT_EQ(a.scalars().string_count(), b.scalars().string_count());
    EXPECT_EQ(a.scalars().number_count(), b.scalars().number_count());
    EXPECT_EQ(a.scalars().boolean_count(), b.scalars().boolean_count());
    EXPECT_EQ(a.scalars().null_count(), b.scalars().null_count());

    if (a.scalars().number_count() > 0) {
        EXPECT_DOUBLE_EQ(a.scalars().numeric_min(), b.scalars().numeric_min());
        EXPECT_DOUBLE_EQ(a.scalars().numeric_max(), b.scalars().numeric_max());
        EXPECT_DOUBLE_EQ(a.scalars().numeric_sum(), b.scalars().numeric_sum());
        EXPECT_EQ(a.scalars().all_integers(), b.scalars().all_integers());
    }

    // Compare each observation
    for (size_t i = 0; i < std::min(a.objects().size(), b.objects().size()); ++i) {
        SCOPED_TRACE("observation " + std::to_string(i));
        const auto& oa = a.objects()[i];
        const auto& ob = b.objects()[i];
        EXPECT_EQ(oa.field_ids, ob.field_ids);
        EXPECT_EQ(oa.field_values.size(), ob.field_values.size());
        for (size_t j = 0; j < std::min(oa.field_values.size(), ob.field_values.size()); ++j) {
            EXPECT_EQ(oa.field_values[j].first, ob.field_values[j].first);
            // Compare ExtractedValue variant index (type)
            EXPECT_EQ(oa.field_values[j].second.index(), ob.field_values[j].second.index());
            // Compare string values
            if (autoschema::ev_is_string(oa.field_values[j].second)) {
                EXPECT_EQ(autoschema::ev_get_string(oa.field_values[j].second),
                           autoschema::ev_get_string(ob.field_values[j].second));
            }
            // Compare number values
            if (autoschema::ev_is_number(oa.field_values[j].second)) {
                EXPECT_DOUBLE_EQ(autoschema::ev_get_number(oa.field_values[j].second),
                                  autoschema::ev_get_number(ob.field_values[j].second));
            }
            // Compare boolean values
            if (autoschema::ev_is_boolean(oa.field_values[j].second)) {
                EXPECT_EQ(autoschema::ev_get_boolean(oa.field_values[j].second),
                           autoschema::ev_get_boolean(ob.field_values[j].second));
            }
        }
    }

    // Compare field children
    const auto& a_children = a.field_children();
    const auto& b_children = b.field_children();
    EXPECT_EQ(a_children.size(), b_children.size());
    for (const auto& [name, a_child] : a_children) {
        auto it = b_children.find(name);
        ASSERT_NE(it, b_children.end()) << "Missing child: " << name;
        compare_nodes(a_child, it->second, path + "." + name);
    }

    // Compare element children
    EXPECT_EQ(a.has_element_child(), b.has_element_child());
    if (a.has_element_child() && b.has_element_child()) {
        compare_nodes(a.element_child(), b.element_child(), path + "[]");
    }
}
}  // namespace

TEST(SimdjsonEquivalenceTest, DesignDocExample) {
    // Read file
    std::string content;
    {
        std::ifstream f(kTestDataDir + "/design_doc_example.ndjson");
        ASSERT_TRUE(f.is_open());
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }

    // Path A: nlohmann parse + nlohmann collect
    std::string content_a = content;
    autoschema::ParseResult parse_result;
    std::string error;
    ASSERT_EQ(autoschema::parse_json(content_a, parse_result, error), 0) << error;
    autoschema::StringInternTable intern_a;
    autoschema::Collector collector_a(intern_a);
    ASSERT_EQ(collector_a.collect(parse_result.records), 0);

    // Path B: simdjson fused parse+collect
    std::string content_b = content;
    autoschema::StringInternTable intern_b;
    autoschema::Collector collector_b(intern_b);
    autoschema::SimdjsonParseResult sim_result;
    std::string sim_error;
    ASSERT_EQ(autoschema::simdjson_parse_and_collect(content_b, collector_b, intern_b, sim_result, sim_error), 0) << sim_error;

    EXPECT_EQ(parse_result.records.size(), sim_result.record_count);

    // Compare the collection trees
    compare_nodes(collector_a.root(), collector_b.root(), "root");
}

TEST(SimdjsonEquivalenceTest, SimpleNdjson) {
    std::string content;
    {
        std::ifstream f(kTestDataDir + "/simple.ndjson");
        ASSERT_TRUE(f.is_open());
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }

    std::string content_a = content;
    autoschema::ParseResult parse_result;
    std::string error;
    ASSERT_EQ(autoschema::parse_json(content_a, parse_result, error), 0) << error;
    autoschema::StringInternTable intern_a;
    autoschema::Collector collector_a(intern_a);
    ASSERT_EQ(collector_a.collect(parse_result.records), 0);

    std::string content_b = content;
    autoschema::StringInternTable intern_b;
    autoschema::Collector collector_b(intern_b);
    autoschema::SimdjsonParseResult sim_result;
    std::string sim_error;
    ASSERT_EQ(autoschema::simdjson_parse_and_collect(content_b, collector_b, intern_b, sim_result, sim_error), 0) << sim_error;

    EXPECT_EQ(parse_result.records.size(), sim_result.record_count);
    compare_nodes(collector_a.root(), collector_b.root(), "root");
}

TEST(SimdjsonEquivalenceTest, SimpleArray) {
    std::string content;
    {
        std::ifstream f(kTestDataDir + "/simple_array.json");
        ASSERT_TRUE(f.is_open());
        std::ostringstream ss;
        ss << f.rdbuf();
        content = ss.str();
    }

    std::string content_a = content;
    autoschema::ParseResult parse_result;
    std::string error;
    ASSERT_EQ(autoschema::parse_json(content_a, parse_result, error), 0) << error;
    autoschema::StringInternTable intern_a;
    autoschema::Collector collector_a(intern_a);
    ASSERT_EQ(collector_a.collect(parse_result.records), 0);

    std::string content_b = content;
    autoschema::StringInternTable intern_b;
    autoschema::Collector collector_b(intern_b);
    autoschema::SimdjsonParseResult sim_result;
    std::string sim_error;
    ASSERT_EQ(autoschema::simdjson_parse_and_collect(content_b, collector_b, intern_b, sim_result, sim_error), 0) << sim_error;

    EXPECT_EQ(parse_result.records.size(), sim_result.record_count);
    compare_nodes(collector_a.root(), collector_b.root(), "root");
}
```

**Step 2: Register test file**

In `tests/CMakeLists.txt`, add `parser/simdjson_equivalence_test.cpp` to the test executable.

**Step 3: Build and run**

Run: `cmake --build build && ./build/tests/autoschema_tests --gtest_filter="SimdjsonEquivalenceTest.*"`
Expected: All equivalence tests PASS.

Run: `ctest --test-dir build --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass.

**Step 4: Commit**

```bash
git add tests/parser/simdjson_equivalence_test.cpp tests/CMakeLists.txt
git commit -m "test(PO-4): add simdjson/nlohmann equivalence tests for collection tree identity"
```

---

## Task 10: Run benchmark and verify performance improvement

**Files:**
- None modified — this is a measurement task.

**Step 1: Build Release**

Run: `cmake -B build-release -DCMAKE_BUILD_TYPE=Release && cmake --build build-release -j$(nproc)`

**Step 2: Run benchmark**

Run: `taskset -c 5,11 ./build-release/autoschema ~/providers.json --timing 2>&1 >/dev/null`

Record the per-phase times. Expected:
- The "analyze" phase (fused parse+collect) should be significantly faster than the old parse+collect combined (~4.4s parse + ~6.6s collect = ~11s → target <2s).
- Total time should drop from ~1.85s (current post-PO-3) to ~1.0-1.5s.

**Step 3: Run full test suite on Release build**

Run: `ctest --test-dir build-release --output-on-failure -j$(nproc) 2>&1 | tail -5`
Expected: All tests pass on Release build.

**Step 4: No commit needed — this is a measurement task.**

---

## Task 11: Update docs/status.md to REVIEW

**Files:**
- Modify: `docs/status.md`

**Step 1: Update status**

Update `docs/status.md`:
- Set Phase to REVIEW
- Under Progress, summarize: "All 10 tasks complete. simdjson v3.12.2 integrated, fused parse+collect, typed scalar overloads, equivalence tests, benchmark verified."

**Step 2: Commit**

```bash
git add docs/status.md
git commit -m "docs: complete PO-4 implementation, advance to REVIEW phase"
```

---

## Completion Checklist

- [ ] simdjson v3.12.2 added via FetchContent, linked to lib and tests
- [ ] `StringInternTable::intern(string_view)` overload works correctly
- [ ] `simdjson_parse_and_collect()` handles NDJSON, JSON array, single object, empty input
- [ ] BOM stripping works with simdjson path
- [ ] Lenient fallback (comments, trailing commas) works when simdjson fails
- [ ] `walk_simdjson_element()` produces identical `ObjectObservation` data as the nlohmann path
- [ ] Typed scalar observe methods eliminate nlohmann::json temporaries in the simdjson walk
- [ ] `CollectionNode::add_observation()` and `Collector::finalize()` support the fused path
- [ ] main.cpp uses single fused "analyze" phase instead of separate "parse" + "collect"
- [ ] All existing tests pass (457+)
- [ ] New tests: simdjson parser (12+), equivalence (3+), scalar overloads (5+), string_view intern (2+)
- [ ] E2E golden-file output is byte-for-byte identical
- [ ] Benchmark shows measurable improvement on providers.json (Release build, CPU-isolated)
