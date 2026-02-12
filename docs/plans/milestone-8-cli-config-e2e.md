# Milestone 8: CLI, Configuration & End-to-End Testing Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Rewrite main.cpp to use CLI11 for a complete command-line interface with configurable thresholds, stdin support, compact output mode, and add golden-file end-to-end tests.

**Architecture:** CLI11 parses command-line options into a config struct. The config feeds into the existing 4-pass pipeline (VariantDetector receives jaccard_threshold, StatisticsComputer receives sample_count, CardinalityClassifier receives cardinality_threshold, Serializer receives compact flag). E2E tests run the binary on fixture files and compare output against golden `.expected.json` files.

**Tech Stack:** C++20, CLI11 v2.4.1, GoogleTest, nlohmann/json

---

### Task 1: Create the AnalysisConfig struct

**Files:**
- Create: `src/config.h`
- Test: `tests/config_test.cpp`

**Step 1: Write the failing test**

```cpp
// tests/config_test.cpp
#include <gtest/gtest.h>
#include "config.h"

TEST(ConfigTest, DefaultValues) {
    autoschema::AnalysisConfig config;
    EXPECT_DOUBLE_EQ(config.jaccard_threshold, 0.8);
    EXPECT_EQ(config.cardinality_threshold, 50);
    EXPECT_EQ(config.sample_count, 10);
    EXPECT_FALSE(config.compact);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R ConfigTest`
Expected: FAIL — `config.h` does not exist.

**Step 3: Write minimal implementation**

```cpp
// src/config.h
#pragma once

#include <cstddef>

namespace autoschema {

struct AnalysisConfig {
    double jaccard_threshold = 0.8;
    size_t cardinality_threshold = 50;
    size_t sample_count = 10;
    bool compact = false;
};

} // namespace autoschema
```

**Step 4: Register the test file in CMakeLists.txt**

Add `config_test.cpp` to the test executable in `tests/CMakeLists.txt`.

**Step 5: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R ConfigTest`
Expected: PASS

**Step 6: Commit**

```bash
git add src/config.h tests/config_test.cpp tests/CMakeLists.txt
git commit -m "feat: add AnalysisConfig struct with default thresholds"
```

---

### Task 2: Make CardinalityClassifier accept a configurable threshold

**Files:**
- Modify: `src/analysis/cardinality_classifier.h`
- Modify: `src/analysis/cardinality_classifier.cpp`
- Test: `tests/analysis/cardinality_classifier_test.cpp` (add new test)

**Step 1: Write the failing test**

Add to `tests/analysis/cardinality_classifier_test.cpp`:

```cpp
TEST(CardinalityClassifierTest, CustomThreshold) {
    // With threshold=5, 6 unique values out of 200 should be freeform (not categorical)
    std::set<std::string> values;
    for (int i = 0; i < 6; ++i) {
        values.insert("val" + std::to_string(i));
    }
    // Default threshold (50): 6 unique, ratio 6/200=0.03 < 0.05, cardinality 6 <= 50 → categorical
    EXPECT_EQ(autoschema::CardinalityClassifier::classify(values, 200),
              autoschema::Cardinality::categorical);
    // Custom threshold (5): 6 unique > 5 → freeform
    EXPECT_EQ(autoschema::CardinalityClassifier::classify(values, 200, 5),
              autoschema::Cardinality::freeform);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R CardinalityClassifierTest`
Expected: FAIL — `classify` doesn't accept a third argument.

**Step 3: Modify the classify method to accept an optional threshold**

In `src/analysis/cardinality_classifier.h`, change the signature:

```cpp
    static Cardinality classify(const std::set<std::string>& values,
                                 size_t total_count,
                                 size_t max_cardinality = 50);
```

In `src/analysis/cardinality_classifier.cpp`, update the function:

```cpp
Cardinality CardinalityClassifier::classify(const std::set<std::string>& values,
                                             size_t total_count,
                                             size_t max_cardinality) {
    size_t cardinality = values.size();

    if (cardinality == 0) return Cardinality::empty;
    if (cardinality == 1) return Cardinality::constant;
    if (total_count > 0 && cardinality == total_count) return Cardinality::unique;

    if (total_count > 0) {
        double ratio = static_cast<double>(cardinality) / static_cast<double>(total_count);
        if (cardinality <= max_cardinality && ratio < 0.05) {
            return Cardinality::categorical;
        }
    }

    return Cardinality::freeform;
}
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R CardinalityClassifierTest`
Expected: PASS (all existing tests still pass too, since default is 50).

**Step 5: Commit**

```bash
git add src/analysis/cardinality_classifier.h src/analysis/cardinality_classifier.cpp tests/analysis/cardinality_classifier_test.cpp
git commit -m "feat: make CardinalityClassifier threshold configurable"
```

---

### Task 3: Thread AnalysisConfig through StatisticsComputer

**Files:**
- Modify: `src/analysis/statistics.h`
- Modify: `src/analysis/statistics.cpp`
- Test: `tests/analysis/statistics_test.cpp` (add new test)

**Step 1: Write the failing test**

Add to `tests/analysis/statistics_test.cpp`:

```cpp
TEST(StatisticsComputerTest, CardinalityThresholdConfig) {
    // Build a type with a string field that has 6 unique values out of 200 observations
    autoschema::RegisteredType type;
    type.index = 0;
    type.field_union = {"status"};
    for (int i = 0; i < 200; ++i) {
        autoschema::ObjectObservation obs;
        obs.field_names = {"status"};
        std::string val = "val" + std::to_string(i % 6);
        obs.field_values["status"] = val;
        type.objects.push_back(std::move(obs));
    }
    type.count = 200;

    autoschema::TypeRegistry reg;
    reg.add_type(std::move(type));

    // With default threshold (50): 6 unique, ratio 0.03 → categorical → value_distribution present
    autoschema::StatisticsComputer sc_default;
    sc_default.compute(reg);
    EXPECT_FALSE(reg.at(0).field_descriptors.at("status").value_distribution.empty());

    // Reset by recomputing with threshold=5: 6 unique > 5 → freeform → no value_distribution
    autoschema::TypeRegistry reg2;
    type = reg.at(0); // copy back
    type.field_descriptors.clear();
    reg2.add_type(std::move(type));

    autoschema::StatisticsComputer sc_custom;
    sc_custom.set_cardinality_threshold(5);
    sc_custom.compute(reg2);
    EXPECT_TRUE(reg2.at(0).field_descriptors.at("status").value_distribution.empty());
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: FAIL — `set_cardinality_threshold` doesn't exist.

**Step 3: Add cardinality_threshold to StatisticsComputer**

In `src/analysis/statistics.h`, add:

```cpp
    void set_cardinality_threshold(size_t n) { cardinality_threshold_ = n; }
    size_t cardinality_threshold() const { return cardinality_threshold_; }
```

And add the member:

```cpp
    size_t cardinality_threshold_ = 50;
```

In `src/analysis/statistics.cpp`, in `compute_field_stats`, change the cardinality classification call from:

```cpp
        Cardinality card = CardinalityClassifier::classify(unique_strings, string_count);
```

to:

```cpp
        Cardinality card = CardinalityClassifier::classify(unique_strings, string_count, cardinality_threshold_);
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R StatisticsComputerTest`
Expected: PASS

**Step 5: Commit**

```bash
git add src/analysis/statistics.h src/analysis/statistics.cpp tests/analysis/statistics_test.cpp
git commit -m "feat: thread cardinality_threshold through StatisticsComputer"
```

---

### Task 4: Rewrite main.cpp with CLI11

**Files:**
- Modify: `src/main.cpp`
- Modify: `tests/CMakeLists.txt` (update smoke tests)

**Step 1: Write the new main.cpp**

```cpp
// src/main.cpp
#include <cstdio>
#include <string>
#include <CLI/CLI.hpp>
#include "config.h"
#include "parser/input_reader.h"
#include "parser/json_parser.h"
#include "analysis/collector.h"
#include "analysis/variant_detector.h"
#include "analysis/refiner.h"
#include "analysis/statistics.h"
#include "output/serializer.h"

int main(int argc, char* argv[]) {
    CLI::App app{"autoschema — analyze JSON/NDJSON data structure"};
    app.set_version_flag("--version", "autoschema version 0.1.0");

    std::string file_path;
    app.add_option("file", file_path, "Input JSON/NDJSON file (reads stdin if omitted)");

    autoschema::AnalysisConfig config;
    app.add_option("--jaccard-threshold", config.jaccard_threshold,
                   "Jaccard similarity threshold for clustering (0.0-1.0)")
        ->default_val(0.8)
        ->check(CLI::Range(0.0, 1.0));
    app.add_option("--cardinality-threshold", config.cardinality_threshold,
                   "Max unique values for categorical classification")
        ->default_val(50);
    app.add_option("--sample-count", config.sample_count,
                   "Max sample values to include in output")
        ->default_val(10);
    app.add_flag("--compact", config.compact, "Compact JSON output (no indentation)");

    CLI11_PARSE(app, argc, argv);

    // Read input
    std::string content, error;
    int rc;
    if (file_path.empty()) {
        rc = autoschema::read_stdin(content, error);
    } else {
        rc = autoschema::read_file(file_path, content, error);
    }
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

    // Parse
    autoschema::ParseResult result;
    rc = autoschema::parse_json(content, result, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }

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
    autoschema::VariantDetector vd(config.jaccard_threshold);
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
    sc.set_sample_count(config.sample_count);
    sc.set_cardinality_threshold(config.cardinality_threshold);
    rc = sc.compute(reg);
    if (rc != 0) {
        std::fprintf(stderr, "Error: statistics computation failed\n");
        return 1;
    }

    // Serialize and output
    autoschema::Serializer serializer;
    nlohmann::json output = serializer.serialize(
        reg, result.records.size(), result.format);

    int indent = config.compact ? -1 : 2;
    std::printf("%s\n", output.dump(indent).c_str());

    return 0;
}
```

**Step 2: Update smoke tests in tests/CMakeLists.txt**

The existing smoke tests should still pass. The `--version` flag now needs to be explicit. Update the first smoke test:

Replace:
```cmake
add_test(NAME smoke_test COMMAND $<TARGET_FILE:autoschema>)
set_tests_properties(smoke_test PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)
```

With:
```cmake
add_test(NAME smoke_version COMMAND $<TARGET_FILE:autoschema> --version)
set_tests_properties(smoke_version PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)
```

**Step 3: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass.

**Step 4: Commit**

```bash
git add src/main.cpp tests/CMakeLists.txt
git commit -m "feat: rewrite main.cpp with CLI11 for full CLI interface"
```

---

### Task 5: Add CLI smoke tests for new options

**Files:**
- Modify: `tests/CMakeLists.txt`

**Step 1: Add smoke tests for CLI options**

Add to `tests/CMakeLists.txt`:

```cmake
# Smoke test: --help shows usage
add_test(NAME smoke_help COMMAND $<TARGET_FILE:autoschema> --help)
set_tests_properties(smoke_help PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema"
)

# Smoke test: --compact produces valid JSON without newlines in values
add_test(NAME smoke_compact
    COMMAND $<TARGET_FILE:autoschema> --compact "${CMAKE_SOURCE_DIR}/test_data/single_object.json")
set_tests_properties(smoke_compact PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\":1"
)

# Smoke test: invalid file path returns error
add_test(NAME smoke_bad_file COMMAND $<TARGET_FILE:autoschema> nonexistent_file.json)
set_tests_properties(smoke_bad_file PROPERTIES
    WILL_FAIL true
)

# Smoke test: --jaccard-threshold is accepted
add_test(NAME smoke_jaccard_threshold
    COMMAND $<TARGET_FILE:autoschema> --jaccard-threshold 0.5
        "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_jaccard_threshold PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)

# Smoke test: --sample-count is accepted
add_test(NAME smoke_sample_count
    COMMAND $<TARGET_FILE:autoschema> --sample-count 3
        "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_sample_count PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)

# Smoke test: --cardinality-threshold is accepted
add_test(NAME smoke_cardinality_threshold
    COMMAND $<TARGET_FILE:autoschema> --cardinality-threshold 10
        "${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson")
set_tests_properties(smoke_cardinality_threshold PROPERTIES
    PASS_REGULAR_EXPRESSION "\"total_records\": 4"
)
```

**Step 2: Build and run the new smoke tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R smoke_`
Expected: All smoke tests pass.

**Step 3: Commit**

```bash
git add tests/CMakeLists.txt
git commit -m "test: add CLI smoke tests for all options"
```

---

### Task 6: Create E2E test infrastructure and golden file for design_doc_example

**Files:**
- Create: `tests/e2e/e2e_test.cpp`
- Create: `test_data/expected/design_doc_example.expected.json`
- Modify: `tests/CMakeLists.txt`

**Step 1: Generate the golden file**

Run the binary on `test_data/design_doc_example.ndjson` and save the output:

```bash
./build/autoschema test_data/design_doc_example.ndjson > test_data/expected/design_doc_example.expected.json
```

**Step 2: Write the E2E test framework**

```cpp
// tests/e2e/e2e_test.cpp
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <array>
#include <string>

using json = nlohmann::json;

#ifndef TEST_DATA_DIR
#define TEST_DATA_DIR "test_data"
#endif

#ifndef AUTOSCHEMA_BIN
#define AUTOSCHEMA_BIN "./build/autoschema"
#endif

namespace {

// Run autoschema on a file and capture stdout.
// Returns 0 on success, -1 on failure. Output in out_stdout, errors in out_stderr.
int run_autoschema(const std::string& args, std::string& out_stdout) {
    std::string cmd = std::string(AUTOSCHEMA_BIN) + " " + args + " 2>/dev/null";
    std::array<char, 4096> buffer;
    std::string result;

    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return -1;

    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }

    int status = pclose(pipe);
    out_stdout = result;
    return WEXITSTATUS(status);
}

// Read a file into a string.
std::string read_file(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Compare two JSON values, ignoring key order (nlohmann::json handles this).
void expect_json_eq(const json& actual, const json& expected, const std::string& context = "") {
    EXPECT_EQ(actual, expected) << "JSON mismatch" << (context.empty() ? "" : " at " + context);
}

} // namespace

// --- Golden-file E2E tests ---

TEST(E2ETest, DesignDocExample) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/design_doc_example.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, NestedOrders) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/nested_orders.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/nested_orders.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, MixedTypesNested) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/mixed_types_nested.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/mixed_types_nested.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, SingleObject) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/single_object.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/single_object.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, SimpleArrayJson) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/simple_array.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/simple_array.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

TEST(E2ETest, WithComments) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/with_comments.jsonc", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output is not valid JSON";

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/with_comments.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded()) << "Expected file is not valid JSON";

    expect_json_eq(actual, expected);
}

// --- CLI option E2E tests ---

TEST(E2ETest, CompactOutput) {
    std::string output;
    int rc = run_autoschema("--compact " + std::string(TEST_DATA_DIR) + "/single_object.json", output);
    ASSERT_EQ(rc, 0);

    // Compact output should have no newlines within the JSON (it's all on one line)
    // The output has a trailing newline from printf, but the JSON itself is one line
    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Compact output is not valid JSON";

    // Verify it's actually compact: no indentation
    std::string trimmed = output;
    while (!trimmed.empty() && (trimmed.back() == '\n' || trimmed.back() == '\r')) {
        trimmed.pop_back();
    }
    EXPECT_EQ(trimmed.find('\n'), std::string::npos) << "Compact output should be a single line";
}

TEST(E2ETest, SampleCountOption) {
    std::string output;
    int rc = run_autoschema("--sample-count 1 " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    // Check that sample_values arrays have at most 1 element
    for (const auto& type : actual["types"]) {
        for (const auto& [fname, fdesc] : type["fields"].items()) {
            if (fdesc.contains("sample_values")) {
                EXPECT_LE(fdesc["sample_values"].size(), 1u)
                    << "Field " << fname << " should have at most 1 sample value";
            }
        }
    }
}

TEST(E2ETest, ErrorOnBadFile) {
    std::string output;
    int rc = run_autoschema("nonexistent_file_that_does_not_exist.json", output);
    EXPECT_NE(rc, 0) << "Should exit with non-zero on bad file";
}

TEST(E2ETest, VersionFlag) {
    std::string output;
    // --version goes to stdout with CLI11
    std::string cmd = std::string(AUTOSCHEMA_BIN) + " --version 2>&1";
    std::array<char, 4096> buffer;
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    ASSERT_NE(pipe, nullptr);
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }
    pclose(pipe);
    EXPECT_NE(result.find("autoschema version"), std::string::npos);
}
```

**Step 3: Register the E2E test file and define AUTOSCHEMA_BIN**

Add to `tests/CMakeLists.txt`, in the `add_executable(autoschema_tests ...)` list:

```
    e2e/e2e_test.cpp
```

Add after the `target_compile_definitions` line:

```cmake
target_compile_definitions(autoschema_tests PRIVATE
    AUTOSCHEMA_BIN="$<TARGET_FILE:autoschema>"
)
```

Note: There's already a `target_compile_definitions` call for `TEST_DATA_DIR`. Merge them into one call with both definitions.

**Step 4: Create the test_data/expected directory and generate all golden files**

```bash
mkdir -p test_data/expected
./build/autoschema test_data/design_doc_example.ndjson > test_data/expected/design_doc_example.expected.json
./build/autoschema test_data/nested_orders.json > test_data/expected/nested_orders.expected.json
./build/autoschema test_data/mixed_types_nested.json > test_data/expected/mixed_types_nested.expected.json
./build/autoschema test_data/single_object.json > test_data/expected/single_object.expected.json
./build/autoschema test_data/simple_array.json > test_data/expected/simple_array.expected.json
./build/autoschema test_data/with_comments.jsonc > test_data/expected/with_comments.expected.json
```

**Step 5: Build and run the E2E tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R E2ETest`
Expected: All E2E tests pass.

**Step 6: Commit**

```bash
git add tests/e2e/e2e_test.cpp tests/CMakeLists.txt test_data/expected/
git commit -m "feat: add E2E golden-file test infrastructure with 10 tests"
```

---

### Task 7: Create rich test fixture — API response with envelope and mixed record types

**Files:**
- Create: `test_data/api_envelope.json`
- Create: `test_data/expected/api_envelope.expected.json`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create the fixture file**

```json
{
  "status": "ok",
  "page": 1,
  "results": [
    {"id": "a1b2c3d4-e5f6-7890-abcd-ef1234567890", "type": "article", "title": "Hello World", "published": "2024-01-15T10:30:00Z", "views": 1500, "featured": true},
    {"id": "b2c3d4e5-f6a7-8901-bcde-f12345678901", "type": "article", "title": "Second Post", "published": "2024-02-20T14:00:00Z", "views": 800, "featured": false},
    {"id": "c3d4e5f6-a7b8-9012-cdef-123456789012", "type": "video", "title": "Demo Video", "published": "2024-03-01T09:00:00Z", "duration": 360, "views": 25000, "featured": true},
    {"id": "d4e5f6a7-b8c9-0123-defa-234567890123", "type": "video", "title": "Tutorial", "published": "2024-03-15T11:00:00Z", "duration": 720, "views": 12000, "featured": false},
    {"id": "e5f6a7b8-c9d0-1234-efab-345678901234", "type": "article", "title": "Third Post", "published": "2024-04-01T08:00:00Z", "views": 350, "featured": false}
  ]
}
```

**Step 2: Generate the expected output**

```bash
./build/autoschema test_data/api_envelope.json > test_data/expected/api_envelope.expected.json
```

**Step 3: Add E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, ApiEnvelope) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/api_envelope.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/api_envelope.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Structural assertions: single_object input, nested results array
    EXPECT_EQ(actual["meta"]["input_format"], "single_object");
    EXPECT_EQ(actual["meta"]["total_records"], 1);
}
```

**Step 4: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R E2ETest`
Expected: All pass.

**Step 5: Commit**

```bash
git add test_data/api_envelope.json test_data/expected/api_envelope.expected.json tests/e2e/e2e_test.cpp
git commit -m "test: add API envelope E2E fixture with mixed record types"
```

---

### Task 8: Create rich test fixture — NDJSON log data with variable fields

**Files:**
- Create: `test_data/log_data.ndjson`
- Create: `test_data/expected/log_data.expected.json`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create the fixture file**

```
{"timestamp":"2024-01-15T10:30:00Z","level":"info","message":"Server started","host":"192.168.1.1","port":8080}
{"timestamp":"2024-01-15T10:30:01Z","level":"info","message":"Listening on port 8080","host":"192.168.1.1","port":8080}
{"timestamp":"2024-01-15T10:31:00Z","level":"warn","message":"High memory usage","host":"192.168.1.1","memory_pct":85.5}
{"timestamp":"2024-01-15T10:32:00Z","level":"error","message":"Connection refused","host":"192.168.1.2","target":"192.168.1.3","error_code":111}
{"timestamp":"2024-01-15T10:32:01Z","level":"error","message":"Retry failed","host":"192.168.1.2","target":"192.168.1.3","error_code":111,"retries":3}
{"timestamp":"2024-01-15T10:33:00Z","level":"info","message":"Health check OK","host":"192.168.1.1"}
{"timestamp":"2024-01-15T10:34:00Z","level":"debug","message":"Cache hit ratio","host":"192.168.1.1","ratio":0.95}
{"timestamp":"2024-01-15T10:35:00Z","level":"info","message":"Request completed","host":"192.168.1.1","duration_ms":250,"status_code":200}
{"timestamp":"2024-01-15T10:35:01Z","level":"info","message":"Request completed","host":"192.168.1.1","duration_ms":180,"status_code":200}
{"timestamp":"2024-01-15T10:36:00Z","level":"warn","message":"Slow query","host":"192.168.1.2","duration_ms":5200,"query":"SELECT * FROM users"}
```

**Step 2: Generate expected output**

```bash
./build/autoschema test_data/log_data.ndjson > test_data/expected/log_data.expected.json
```

**Step 3: Add E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, LogData) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/log_data.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/log_data.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Structural assertions
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
    EXPECT_EQ(actual["meta"]["total_records"], 10);
}
```

**Step 4: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R E2ETest`
Expected: All pass.

**Step 5: Commit**

```bash
git add test_data/log_data.ndjson test_data/expected/log_data.expected.json tests/e2e/e2e_test.cpp
git commit -m "test: add NDJSON log data E2E fixture with variable fields"
```

---

### Task 9: Create rich test fixture — data with all detectable string formats

**Files:**
- Create: `test_data/string_formats.ndjson`
- Create: `test_data/expected/string_formats.expected.json`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create the fixture file**

Each record has fields with a specific detected format. We need enough records of a single type to avoid over-splitting:

```
{"uuid_field":"550e8400-e29b-41d4-a716-446655440000","email_field":"alice@example.com","ipv4_field":"192.168.1.1","datetime_field":"2024-01-15T10:30:00Z","date_field":"2024-01-15","uri_field":"https://example.com/page1"}
{"uuid_field":"6ba7b810-9dad-11d1-80b4-00c04fd430c8","email_field":"bob@test.org","ipv4_field":"10.0.0.1","datetime_field":"2024-02-20T14:00:00Z","date_field":"2024-02-20","uri_field":"https://example.com/page2"}
{"uuid_field":"f47ac10b-58cc-4372-a567-0e02b2c3d479","email_field":"carol@domain.net","ipv4_field":"172.16.0.1","datetime_field":"2024-03-01T09:00:00Z","date_field":"2024-03-01","uri_field":"ftp://files.example.com/data"}
{"uuid_field":"7c9e6679-7425-40de-944b-e07fc1f90ae7","email_field":"dave@company.io","ipv4_field":"255.255.255.0","datetime_field":"2024-04-01T08:00:00+05:30","date_field":"2024-04-01","uri_field":"http://api.example.com/v2/users"}
```

**Step 2: Generate expected output**

```bash
./build/autoschema test_data/string_formats.ndjson > test_data/expected/string_formats.expected.json
```

**Step 3: Add E2E test with format assertions**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, StringFormats) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/string_formats.ndjson", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/string_formats.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Verify format detection on known fields
    // Find the type that has our format fields
    bool found = false;
    for (const auto& type : actual["types"]) {
        if (!type["fields"].contains("uuid_field")) continue;
        found = true;
        EXPECT_EQ(type["fields"]["uuid_field"]["format"], "uuid");
        EXPECT_EQ(type["fields"]["email_field"]["format"], "email");
        EXPECT_EQ(type["fields"]["ipv4_field"]["format"], "ipv4");
        EXPECT_EQ(type["fields"]["datetime_field"]["format"], "date-time");
        EXPECT_EQ(type["fields"]["date_field"]["format"], "date");
        EXPECT_EQ(type["fields"]["uri_field"]["format"], "uri");
        break;
    }
    EXPECT_TRUE(found) << "Should find a type with format fields";
}
```

**Step 4: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R E2ETest`
Expected: All pass.

**Step 5: Commit**

```bash
git add test_data/string_formats.ndjson test_data/expected/string_formats.expected.json tests/e2e/e2e_test.cpp
git commit -m "test: add string formats E2E fixture covering uuid, email, ipv4, datetime, date, uri"
```

---

### Task 10: Create rich test fixture — deeply nested with arrays of mixed objects

**Files:**
- Create: `test_data/deep_nested.json`
- Create: `test_data/expected/deep_nested.expected.json`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Create the fixture file**

```json
[
  {
    "name": "Project Alpha",
    "teams": [
      {
        "name": "Backend",
        "members": [
          {"role": "lead", "name": "Alice", "skills": ["go", "python"]},
          {"role": "dev", "name": "Bob", "skills": ["go", "rust", "c++"]}
        ],
        "budget": {"amount": 50000, "currency": "USD"}
      },
      {
        "name": "Frontend",
        "members": [
          {"role": "lead", "name": "Carol", "skills": ["typescript", "react"]},
          {"role": "dev", "name": "Dave", "skills": ["javascript"]}
        ],
        "budget": {"amount": 40000, "currency": "USD"}
      }
    ]
  },
  {
    "name": "Project Beta",
    "teams": [
      {
        "name": "Full Stack",
        "members": [
          {"role": "lead", "name": "Eve", "skills": ["python", "react"]},
          {"role": "dev", "name": "Frank", "skills": ["go"]},
          {"role": "dev", "name": "Grace", "skills": ["typescript", "python", "go"]}
        ],
        "budget": {"amount": 75000, "currency": "EUR"}
      }
    ]
  }
]
```

**Step 2: Generate expected output**

```bash
./build/autoschema test_data/deep_nested.json > test_data/expected/deep_nested.expected.json
```

**Step 3: Add E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, DeepNested) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/deep_nested.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/deep_nested.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    // Structural assertions
    EXPECT_EQ(actual["meta"]["input_format"], "json_array");
    EXPECT_EQ(actual["meta"]["total_records"], 2);
    // Should have discovered types at multiple nesting levels
    EXPECT_GE(actual["types"].size(), 3u);
}
```

**Step 4: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R E2ETest`
Expected: All pass.

**Step 5: Commit**

```bash
git add test_data/deep_nested.json test_data/expected/deep_nested.expected.json tests/e2e/e2e_test.cpp
git commit -m "test: add deeply nested E2E fixture with teams, members, budgets"
```

---

### Task 11: Create large input test — 10,000+ record NDJSON

**Files:**
- Create: `tests/e2e/large_input_test.cpp`
- Modify: `tests/CMakeLists.txt`

This test generates data programmatically (no fixture file needed for 10K records), runs the binary, and verifies no crash and valid JSON output.

**Step 1: Write the test**

```cpp
// tests/e2e/large_input_test.cpp
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <string>
#include <filesystem>

using json = nlohmann::json;

#ifndef AUTOSCHEMA_BIN
#define AUTOSCHEMA_BIN "./build/autoschema"
#endif

TEST(LargeInputTest, TenThousandRecords) {
    // Generate a temporary NDJSON file with 10,000 records
    std::string tmp_path = std::filesystem::temp_directory_path().string() + "/autoschema_large_test.ndjson";
    {
        std::ofstream f(tmp_path);
        for (int i = 0; i < 10000; ++i) {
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

    // Run autoschema on it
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

    // Clean up
    std::filesystem::remove(tmp_path);

    ASSERT_EQ(rc, 0) << "autoschema should exit 0 on large input";

    json actual = json::parse(result, nullptr, false);
    ASSERT_FALSE(actual.is_discarded()) << "Output should be valid JSON";
    EXPECT_EQ(actual["meta"]["total_records"], 10000);
    EXPECT_EQ(actual["meta"]["input_format"], "ndjson");
}
```

**Step 2: Register in CMakeLists.txt**

Add `e2e/large_input_test.cpp` to the test executable.

**Step 3: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R LargeInputTest`
Expected: PASS (completes without crash, output is valid JSON with 10000 records).

**Step 4: Commit**

```bash
git add tests/e2e/large_input_test.cpp tests/CMakeLists.txt
git commit -m "test: add 10,000-record large input stress test"
```

---

### Task 12: Create empty input E2E test

**Files:**
- Create: `test_data/expected/empty.expected.json`
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Generate the expected output for empty input**

```bash
./build/autoschema test_data/empty.json > test_data/expected/empty.expected.json
```

**Step 2: Add E2E test**

Add to `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, EmptyInput) {
    std::string output;
    int rc = run_autoschema(std::string(TEST_DATA_DIR) + "/empty.json", output);
    ASSERT_EQ(rc, 0);

    json actual = json::parse(output, nullptr, false);
    ASSERT_FALSE(actual.is_discarded());

    std::string expected_str = read_file(std::string(TEST_DATA_DIR) + "/expected/empty.expected.json");
    json expected = json::parse(expected_str, nullptr, false);
    ASSERT_FALSE(expected.is_discarded());

    expect_json_eq(actual, expected);

    EXPECT_EQ(actual["meta"]["total_records"], 0);
}
```

**Step 3: Build and run**

Run: `cmake --build build && ctest --test-dir build --output-on-failure -R E2ETest`
Expected: All pass.

**Step 4: Commit**

```bash
git add test_data/expected/empty.expected.json tests/e2e/e2e_test.cpp
git commit -m "test: add empty input E2E golden-file test"
```

---

### Task 13: Run full test suite, verify everything passes

**Step 1: Build clean and run all tests**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

Expected: All tests pass (original 257 + new config test + new cardinality test + new statistics test + new E2E tests + new smoke tests + large input test).

**Step 2: Verify binary help and version**

```bash
./build/autoschema --help
./build/autoschema --version
```

Expected: `--help` shows usage with all options. `--version` shows version string.

**Step 3: No commit needed — this is a verification step.**

---

## Completion Checklist

- [ ] `AnalysisConfig` struct with default values for all thresholds
- [ ] `CardinalityClassifier::classify` accepts configurable `max_cardinality` parameter
- [ ] `StatisticsComputer` accepts configurable `cardinality_threshold` and `sample_count`
- [ ] `main.cpp` rewritten with CLI11:
  - [ ] `--version` / `--help` flags work
  - [ ] `--jaccard-threshold <float>` option with range validation
  - [ ] `--cardinality-threshold <int>` option
  - [ ] `--sample-count <int>` option
  - [ ] `--compact` flag produces single-line JSON
  - [ ] Reads from file argument or stdin when no file given
  - [ ] Warnings to stderr, output to stdout
  - [ ] Exit code 0 on success, 1 on error
- [ ] Golden-file E2E tests for: design_doc_example, nested_orders, mixed_types_nested, single_object, simple_array, with_comments, api_envelope, log_data, string_formats, deep_nested, empty
- [ ] CLI option E2E tests: --compact, --sample-count, error on bad file, --version
- [ ] Large input test: 10,000 records processed without crash
- [ ] Smoke tests for all CLI options
- [ ] All existing 257 tests still pass
- [ ] All new tests pass
