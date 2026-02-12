# Milestone 2: JSON Parsing & Input Detection — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Read a file (or stdin), detect whether the input is NDJSON, a JSON array, or a single JSON object, parse it into a `std::vector<nlohmann::json>` of records, and handle lenient parsing fallback (comments, trailing commas).

**Architecture:** Three components — input reader (file/stdin I/O + BOM stripping), format detector (lightweight format sniffing via first-character + two-line NDJSON heuristic), and JSON parser (strict-then-lenient parsing into records). `parse_json()` is the main entry point: it strips BOM, detects format, parses strictly, and falls back to lenient mode on failure.

**Tech Stack:** C++20, nlohmann/json v3.11.3, GoogleTest v1.14.0, CMake 3.20+

---

### Task 1: Create test data fixtures

**Files:**
- Create: `test_data/simple.ndjson`
- Create: `test_data/simple_array.json`
- Create: `test_data/single_object.json`
- Create: `test_data/with_comments.jsonc`
- Create: `test_data/empty.json`
- Create: `test_data/design_doc_example.ndjson`
- Create: `test_data/with_bom.json` (via bash for binary BOM bytes)

**Step 1: Create all text-based fixtures**

`test_data/simple.ndjson`:
```
{"name":"Alice","age":30,"active":true}
{"name":"Bob","age":25,"active":false,"email":"bob@example.com"}
{"name":"Charlie","age":35,"active":true}
{"name":"Diana","age":28,"active":true,"email":"diana@example.com"}
{"name":"Eve","age":22,"active":false}
```

`test_data/simple_array.json`:
```json
[
  {"name":"Alice","age":30,"active":true},
  {"name":"Bob","age":25,"active":false,"email":"bob@example.com"},
  {"name":"Charlie","age":35,"active":true},
  {"name":"Diana","age":28,"active":true,"email":"diana@example.com"},
  {"name":"Eve","age":22,"active":false}
]
```

`test_data/single_object.json`:
```json
{"name":"Alice","age":30,"active":true}
```

`test_data/with_comments.jsonc`:
```
// This is a comment
{
  "name": "Alice", // inline comment
  "age": 30,
  /* multi-line
     comment */
  "active": true,
}
```

`test_data/empty.json`: empty file (0 bytes)

`test_data/design_doc_example.ndjson`:
```
{"type":"user","id":"u-001","name":"Alice","email":"alice@example.com","age":30}
{"type":"user","id":"u-002","name":"Bob","email":"bob@example.com","age":25,"phone":"+1-555-0102"}
{"type":"org","id":"o-001","name":"Acme Corp","tax_id":"12-3456789","employee_count":500}
{"type":"org","id":"o-002","name":"Widgets Inc","tax_id":"98-7654321","employee_count":50}
```

**Step 2: Create BOM-prefixed fixture via bash**

```bash
printf '\xEF\xBB\xBF{"name":"Alice","age":30}\n' > test_data/with_bom.json
```

**Step 3: Commit**

```bash
git add test_data/
git commit -m "feat: add test data fixtures for Milestone 2 parser tests"
```

---

### Task 2: Define core types and update build system

**Files:**
- Create: `src/parser/parse_result.h`
- Create: `src/parser/input_reader.h` (empty stubs)
- Create: `src/parser/input_reader.cpp` (empty stubs)
- Create: `src/parser/format_detector.h` (empty stubs)
- Create: `src/parser/format_detector.cpp` (empty stubs)
- Create: `src/parser/json_parser.h` (empty stubs)
- Create: `src/parser/json_parser.cpp` (empty stubs)
- Modify: `CMakeLists.txt` (add library target)
- Modify: `tests/CMakeLists.txt` (add test files, link library, define TEST_DATA_DIR)
- Create: `tests/parser/parse_result_test.cpp`

**Step 1: Write the core types header**

`src/parser/parse_result.h`:
```cpp
#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace autoschema {

enum class InputFormat {
    ndjson,
    json_array,
    single_object,
    empty
};

struct ParseResult {
    std::vector<nlohmann::json> records;
    InputFormat format = InputFormat::empty;
    std::vector<std::string> warnings;
};

} // namespace autoschema
```

**Step 2: Write stub headers and empty source files**

`src/parser/input_reader.h`:
```cpp
#pragma once

#include <string>

namespace autoschema {

// Read entire file into out_content. Returns 0 on success.
int read_file(const std::string& path, std::string& out_content, std::string& out_error);

// Read all of stdin into out_content. Returns 0 on success.
int read_stdin(std::string& out_content, std::string& out_error);

// Strip UTF-8 BOM if present. Returns true if BOM was found and stripped.
bool strip_bom(std::string& content);

} // namespace autoschema
```

`src/parser/input_reader.cpp`:
```cpp
#include "parser/input_reader.h"

namespace autoschema {
} // namespace autoschema
```

`src/parser/format_detector.h`:
```cpp
#pragma once

#include "parser/parse_result.h"
#include <string>

namespace autoschema {

// Detect input format by peeking at content.
InputFormat detect_format(const std::string& content);

} // namespace autoschema
```

`src/parser/format_detector.cpp`:
```cpp
#include "parser/format_detector.h"

namespace autoschema {
} // namespace autoschema
```

`src/parser/json_parser.h`:
```cpp
#pragma once

#include "parser/parse_result.h"
#include <string>

namespace autoschema {

// Parse JSON input into records. Tries strict first, lenient fallback on failure.
// Returns 0 on success, non-zero on failure.
int parse_json(const std::string& content, ParseResult& out_result, std::string& out_error);

// Strip // and /* */ comments from input. Preserves strings.
std::string strip_comments(const std::string& input);

// Remove trailing commas before } and ].
std::string remove_trailing_commas(const std::string& input);

} // namespace autoschema
```

`src/parser/json_parser.cpp`:
```cpp
#include "parser/json_parser.h"

namespace autoschema {
} // namespace autoschema
```

**Step 3: Update root CMakeLists.txt — add library target**

Add after the FetchContent_MakeAvailable line, before the main executable:

```cmake
# Parser library (shared between executable and tests)
add_library(autoschema_lib STATIC
    src/parser/input_reader.cpp
    src/parser/format_detector.cpp
    src/parser/json_parser.cpp
)
target_include_directories(autoschema_lib PUBLIC src)
target_link_libraries(autoschema_lib PUBLIC nlohmann_json::nlohmann_json)
```

Update the main executable:
```cmake
add_executable(autoschema src/main.cpp)
target_include_directories(autoschema PRIVATE include src)
target_link_libraries(autoschema PRIVATE autoschema_lib CLI11::CLI11)
```

**Step 4: Update tests/CMakeLists.txt**

```cmake
add_executable(autoschema_tests
    foundation_test.cpp
    parser/parse_result_test.cpp
)

target_link_libraries(autoschema_tests PRIVATE
    autoschema_lib
    GTest::gtest_main
)

target_compile_definitions(autoschema_tests PRIVATE
    TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/test_data"
)

include(GoogleTest)
gtest_discover_tests(autoschema_tests)

# Smoke test: run the binary and verify it prints the version string
add_test(NAME smoke_test COMMAND $<TARGET_FILE:autoschema>)
set_tests_properties(smoke_test PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)
```

**Step 5: Write a trivial test that core types compile**

`tests/parser/parse_result_test.cpp`:
```cpp
#include <gtest/gtest.h>
#include "parser/parse_result.h"

TEST(ParseResultTest, DefaultConstruction) {
    autoschema::ParseResult result;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_TRUE(result.records.empty());
    EXPECT_TRUE(result.warnings.empty());
}
```

**Step 6: Build and verify**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build
ctest --test-dir build --output-on-failure
```

Expected: all tests pass (foundation_test, parse_result_test, smoke_test).

**Step 7: Commit**

```bash
git add src/parser/ tests/parser/ CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add parser scaffolding with core types and build system"
```

---

### Task 3: Input reader — read_file and strip_bom

**Files:**
- Modify: `src/parser/input_reader.cpp`
- Create: `tests/parser/input_reader_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the failing tests**

`tests/parser/input_reader_test.cpp`:
```cpp
#include <gtest/gtest.h>
#include "parser/input_reader.h"

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

TEST(InputReaderTest, ReadFileSuccess) {
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/single_object.json", content, error);
    ASSERT_EQ(rc, 0) << error;
    EXPECT_FALSE(content.empty());
    EXPECT_NE(content.find("Alice"), std::string::npos);
}

TEST(InputReaderTest, ReadFileMissing) {
    std::string content, error;
    int rc = autoschema::read_file("/nonexistent/path/file.json", content, error);
    EXPECT_NE(rc, 0);
    EXPECT_FALSE(error.empty());
}

TEST(InputReaderTest, ReadEmptyFile) {
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/empty.json", content, error);
    ASSERT_EQ(rc, 0) << error;
    EXPECT_TRUE(content.empty());
}

TEST(InputReaderTest, StripBomPresent) {
    std::string content = "\xEF\xBB\xBF{\"key\":\"value\"}";
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_TRUE(had_bom);
    EXPECT_EQ(content, "{\"key\":\"value\"}");
}

TEST(InputReaderTest, StripBomAbsent) {
    std::string content = "{\"key\":\"value\"}";
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_FALSE(had_bom);
    EXPECT_EQ(content, "{\"key\":\"value\"}");
}

TEST(InputReaderTest, StripBomEmptyString) {
    std::string content;
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_FALSE(had_bom);
    EXPECT_TRUE(content.empty());
}

TEST(InputReaderTest, ReadBomFile) {
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/with_bom.json", content, error);
    ASSERT_EQ(rc, 0) << error;
    // File has BOM prefix
    EXPECT_EQ(static_cast<unsigned char>(content[0]), 0xEF);
    bool had_bom = autoschema::strip_bom(content);
    EXPECT_TRUE(had_bom);
    EXPECT_NE(content.find("Alice"), std::string::npos);
}
```

Add `parser/input_reader_test.cpp` to `tests/CMakeLists.txt` source list.

**Step 2: Build and verify tests fail**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: link errors or test failures (functions not implemented).

**Step 3: Implement input_reader.cpp**

`src/parser/input_reader.cpp`:
```cpp
#include "parser/input_reader.h"
#include <fstream>
#include <sstream>
#include <iostream>

namespace autoschema {

int read_file(const std::string& path, std::string& out_content, std::string& out_error) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        out_error = "Cannot open file: " + path;
        return 1;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    if (file.bad()) {
        out_error = "Error reading file: " + path;
        return 1;
    }
    out_content = ss.str();
    return 0;
}

int read_stdin(std::string& out_content, std::string& out_error) {
    std::ostringstream ss;
    ss << std::cin.rdbuf();
    if (std::cin.bad()) {
        out_error = "Error reading from stdin";
        return 1;
    }
    out_content = ss.str();
    return 0;
}

bool strip_bom(std::string& content) {
    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB &&
        static_cast<unsigned char>(content[2]) == 0xBF) {
        content.erase(0, 3);
        return true;
    }
    return false;
}

} // namespace autoschema
```

**Step 4: Build and verify tests pass**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: all InputReaderTest tests PASS.

**Step 5: Commit**

```bash
git add src/parser/input_reader.cpp tests/parser/input_reader_test.cpp tests/CMakeLists.txt
git commit -m "feat: implement input reader with file reading and BOM stripping"
```

---

### Task 4: Format detector

**Files:**
- Modify: `src/parser/format_detector.cpp`
- Create: `tests/parser/format_detector_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the failing tests**

`tests/parser/format_detector_test.cpp`:
```cpp
#include <gtest/gtest.h>
#include "parser/format_detector.h"

using autoschema::InputFormat;
using autoschema::detect_format;

TEST(FormatDetectorTest, EmptyInput) {
    EXPECT_EQ(detect_format(""), InputFormat::empty);
}

TEST(FormatDetectorTest, WhitespaceOnly) {
    EXPECT_EQ(detect_format("  \n\t\n  "), InputFormat::empty);
}

TEST(FormatDetectorTest, JsonArray) {
    EXPECT_EQ(detect_format("[{\"a\":1},{\"b\":2}]"), InputFormat::json_array);
}

TEST(FormatDetectorTest, JsonArrayWithLeadingWhitespace) {
    EXPECT_EQ(detect_format("  \n  [{\"a\":1}]"), InputFormat::json_array);
}

TEST(FormatDetectorTest, Ndjson) {
    EXPECT_EQ(detect_format("{\"a\":1}\n{\"b\":2}\n"), InputFormat::ndjson);
}

TEST(FormatDetectorTest, NdjsonWithBlankLines) {
    EXPECT_EQ(detect_format("{\"a\":1}\n\n{\"b\":2}\n"), InputFormat::ndjson);
}

TEST(FormatDetectorTest, NdjsonMixedValues) {
    EXPECT_EQ(detect_format("123\n456\n"), InputFormat::ndjson);
}

TEST(FormatDetectorTest, SingleObject) {
    EXPECT_EQ(detect_format("{\"a\":1}"), InputFormat::single_object);
}

TEST(FormatDetectorTest, SingleObjectWithTrailingNewline) {
    EXPECT_EQ(detect_format("{\"a\":1}\n"), InputFormat::single_object);
}

TEST(FormatDetectorTest, SingleObjectMultiline) {
    EXPECT_EQ(detect_format("{\n  \"a\": 1\n}"), InputFormat::single_object);
}

TEST(FormatDetectorTest, SingleScalar) {
    EXPECT_EQ(detect_format("\"hello\""), InputFormat::single_object);
}
```

Add `parser/format_detector_test.cpp` to `tests/CMakeLists.txt` source list.

**Step 2: Build and verify tests fail**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: test failures (detect_format is not implemented).

**Step 3: Implement format_detector.cpp**

`src/parser/format_detector.cpp`:
```cpp
#include "parser/format_detector.h"
#include <nlohmann/json.hpp>

namespace autoschema {

InputFormat detect_format(const std::string& content) {
    // Find first non-whitespace character
    size_t pos = content.find_first_not_of(" \t\n\r");
    if (pos == std::string::npos) {
        return InputFormat::empty;
    }

    // JSON array: first non-whitespace is '['
    if (content[pos] == '[') {
        return InputFormat::json_array;
    }

    // NDJSON check: extract first two non-blank lines, both must parse as JSON
    std::vector<std::string> lines;
    size_t i = pos;
    while (i < content.size() && lines.size() < 2) {
        // Find end of this line
        size_t eol = content.find('\n', i);
        size_t line_end = (eol != std::string::npos) ? eol : content.size();

        // Extract and trim the line
        std::string line = content.substr(i, line_end - i);
        // Trim trailing whitespace and CR
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        // Trim leading whitespace
        size_t first = line.find_first_not_of(" \t");
        if (first != std::string::npos) {
            line = line.substr(first);
            lines.push_back(line);
        }

        i = (eol != std::string::npos) ? eol + 1 : content.size();
    }

    if (lines.size() == 2 &&
        nlohmann::json::accept(lines[0]) && nlohmann::json::accept(lines[1])) {
        return InputFormat::ndjson;
    }

    // Default: single object/value
    return InputFormat::single_object;
}

} // namespace autoschema
```

**Step 4: Build and verify tests pass**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: all FormatDetectorTest tests PASS.

**Step 5: Commit**

```bash
git add src/parser/format_detector.cpp tests/parser/format_detector_test.cpp tests/CMakeLists.txt
git commit -m "feat: implement format detector for NDJSON, JSON array, and single object"
```

---

### Task 5: JSON parser — NDJSON parsing

**Files:**
- Modify: `src/parser/json_parser.cpp`
- Create: `tests/parser/json_parser_test.cpp`
- Modify: `tests/CMakeLists.txt` (add test file)

**Step 1: Write the failing tests**

`tests/parser/json_parser_test.cpp`:
```cpp
#include <gtest/gtest.h>
#include "parser/json_parser.h"

namespace {
const std::string kTestDataDir = TEST_DATA_DIR;
}

TEST(JsonParserTest, ParseNdjson) {
    std::string content =
        "{\"name\":\"Alice\",\"age\":30}\n"
        "{\"name\":\"Bob\",\"age\":25}\n";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 2u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[1]["name"], "Bob");
}

TEST(JsonParserTest, ParseNdjsonWithBlankLines) {
    std::string content =
        "{\"a\":1}\n"
        "\n"
        "{\"b\":2}\n"
        "\n";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 2u);
}

TEST(JsonParserTest, ParseNdjsonFromFile) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/simple.ndjson");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.records.size(), 5u);
}
```

Note: add `#include <fstream>` and `#include <sstream>` at top of test file for file reading.

Add `parser/json_parser_test.cpp` to `tests/CMakeLists.txt` source list.

**Step 2: Build and verify tests fail**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: link error or test failures (parse_json not implemented).

**Step 3: Implement NDJSON parsing in json_parser.cpp**

`src/parser/json_parser.cpp`:
```cpp
#include "parser/json_parser.h"
#include "parser/input_reader.h"
#include "parser/format_detector.h"
#include <sstream>

namespace autoschema {

std::string strip_comments(const std::string& input) {
    // Stub — implemented in Task 7
    return input;
}

std::string remove_trailing_commas(const std::string& input) {
    // Stub — implemented in Task 7
    return input;
}

static int parse_ndjson(const std::string& content, std::vector<nlohmann::json>& records,
                        std::string& error) {
    std::istringstream stream(content);
    std::string line;
    int line_num = 0;

    while (std::getline(stream, line)) {
        ++line_num;
        // Trim whitespace
        size_t start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos) continue;
        size_t end = line.find_last_not_of(" \t\r");
        std::string trimmed = line.substr(start, end - start + 1);
        if (trimmed.empty()) continue;

        auto parsed = nlohmann::json::parse(trimmed, nullptr, false);
        if (parsed.is_discarded()) {
            error = "Invalid JSON on line " + std::to_string(line_num);
            return 1;
        }
        records.push_back(std::move(parsed));
    }
    return 0;
}

static int parse_json_array(const std::string& content, std::vector<nlohmann::json>& records,
                            std::string& error) {
    // Stub — implemented in Task 6
    error = "JSON array parsing not yet implemented";
    return 1;
}

static int parse_single(const std::string& content, std::vector<nlohmann::json>& records,
                        std::string& error) {
    // Stub — implemented in Task 6
    error = "Single object parsing not yet implemented";
    return 1;
}

static int parse_by_format(const std::string& content, InputFormat format,
                           std::vector<nlohmann::json>& records, std::string& error) {
    switch (format) {
        case InputFormat::ndjson:        return parse_ndjson(content, records, error);
        case InputFormat::json_array:    return parse_json_array(content, records, error);
        case InputFormat::single_object: return parse_single(content, records, error);
        case InputFormat::empty:         return 0;
    }
    return 1;
}

int parse_json(const std::string& raw_content, ParseResult& out, std::string& out_error) {
    std::string content = raw_content;

    // Strip BOM
    if (strip_bom(content)) {
        out.warnings.push_back("Stripped UTF-8 BOM from input");
    }

    // Detect format
    out.format = detect_format(content);
    if (out.format == InputFormat::empty) {
        return 0;
    }

    // Try strict parsing
    int rc = parse_by_format(content, out.format, out.records, out_error);
    if (rc == 0) return 0;

    // Strict failed — try lenient
    std::string after_comments = strip_comments(content);
    std::string cleaned = remove_trailing_commas(after_comments);

    if (after_comments != content) {
        out.warnings.push_back("Removed comments from input");
    }
    if (cleaned != after_comments) {
        out.warnings.push_back("Removed trailing commas from input");
    }

    // Re-detect format on cleaned content
    InputFormat cleaned_format = detect_format(cleaned);
    if (cleaned_format != InputFormat::empty) {
        out.format = cleaned_format;
    }

    out_error.clear();
    out.records.clear();
    rc = parse_by_format(cleaned, out.format, out.records, out_error);
    if (rc != 0) {
        out_error = "Failed to parse JSON: " + out_error;
    }
    return rc;
}

} // namespace autoschema
```

**Step 4: Build and verify tests pass**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: all JsonParserTest NDJSON tests PASS. Other format tests not yet written.

**Step 5: Commit**

```bash
git add src/parser/json_parser.cpp tests/parser/json_parser_test.cpp tests/CMakeLists.txt
git commit -m "feat: implement NDJSON parsing with parse_json entry point"
```

---

### Task 6: JSON parser — JSON array and single object parsing

**Files:**
- Modify: `src/parser/json_parser.cpp` (replace stubs)
- Modify: `tests/parser/json_parser_test.cpp` (add tests)

**Step 1: Write the failing tests**

Add to `tests/parser/json_parser_test.cpp`:
```cpp
TEST(JsonParserTest, ParseJsonArray) {
    std::string content = "[{\"name\":\"Alice\"},{\"name\":\"Bob\"}]";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    ASSERT_EQ(result.records.size(), 2u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[1]["name"], "Bob");
}

TEST(JsonParserTest, ParseJsonArrayFromFile) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/simple_array.json");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_EQ(result.records.size(), 5u);
}

TEST(JsonParserTest, ParseSingleObject) {
    std::string content = "{\"name\":\"Alice\",\"age\":30}";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::single_object);
    ASSERT_EQ(result.records.size(), 1u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
}

TEST(JsonParserTest, ParseSingleObjectFromFile) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/single_object.json");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::single_object);
    ASSERT_EQ(result.records.size(), 1u);
}

TEST(JsonParserTest, ParseJsonArrayOfScalars) {
    std::string content = "[1, 2, 3]";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    ASSERT_EQ(result.records.size(), 3u);
    EXPECT_EQ(result.records[0], 1);
}
```

**Step 2: Build and verify new tests fail**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: JSON array and single object tests FAIL (stubs return error).

**Step 3: Replace stubs in json_parser.cpp**

Replace `parse_json_array`:
```cpp
static int parse_json_array(const std::string& content, std::vector<nlohmann::json>& records,
                            std::string& error) {
    auto parsed = nlohmann::json::parse(content, nullptr, false);
    if (parsed.is_discarded()) {
        error = "Invalid JSON";
        return 1;
    }
    if (!parsed.is_array()) {
        error = "Expected JSON array but got " + std::string(parsed.type_name());
        return 1;
    }
    for (auto& elem : parsed) {
        records.push_back(std::move(elem));
    }
    return 0;
}
```

Replace `parse_single`:
```cpp
static int parse_single(const std::string& content, std::vector<nlohmann::json>& records,
                        std::string& error) {
    auto parsed = nlohmann::json::parse(content, nullptr, false);
    if (parsed.is_discarded()) {
        error = "Invalid JSON";
        return 1;
    }
    records.push_back(std::move(parsed));
    return 0;
}
```

**Step 4: Build and verify tests pass**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: all JsonParserTest tests PASS.

**Step 5: Commit**

```bash
git add src/parser/json_parser.cpp tests/parser/json_parser_test.cpp
git commit -m "feat: implement JSON array and single object parsing"
```

---

### Task 7: Lenient parsing — comment stripping and trailing commas

**Files:**
- Modify: `src/parser/json_parser.cpp` (replace lenient stubs)
- Modify: `tests/parser/json_parser_test.cpp` (add tests)

**Step 1: Write the failing tests**

Add to `tests/parser/json_parser_test.cpp`:
```cpp
TEST(StripCommentsTest, SingleLineComment) {
    std::string input = "{\n  \"a\": 1 // comment\n}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_EQ(result.find("//"), std::string::npos);
    EXPECT_NE(result.find("\"a\""), std::string::npos);
}

TEST(StripCommentsTest, MultiLineComment) {
    std::string input = "{\n  /* comment */\n  \"a\": 1\n}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_EQ(result.find("/*"), std::string::npos);
    EXPECT_NE(result.find("\"a\""), std::string::npos);
}

TEST(StripCommentsTest, PreservesStringContents) {
    std::string input = "{\"url\": \"http://example.com\"}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_NE(result.find("http://example.com"), std::string::npos);
}

TEST(StripCommentsTest, PreservesSlashInString) {
    std::string input = "{\"path\": \"a/b/* not a comment */c\"}";
    std::string result = autoschema::strip_comments(input);
    EXPECT_NE(result.find("a/b/* not a comment */c"), std::string::npos);
}

TEST(RemoveTrailingCommasTest, TrailingCommaInObject) {
    std::string input = "{\"a\": 1, \"b\": 2,}";
    std::string result = autoschema::remove_trailing_commas(input);
    auto parsed = nlohmann::json::parse(result, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
    EXPECT_EQ(parsed["a"], 1);
    EXPECT_EQ(parsed["b"], 2);
}

TEST(RemoveTrailingCommasTest, TrailingCommaInArray) {
    std::string input = "[1, 2, 3,]";
    std::string result = autoschema::remove_trailing_commas(input);
    auto parsed = nlohmann::json::parse(result, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
    EXPECT_EQ(parsed.size(), 3u);
}

TEST(RemoveTrailingCommasTest, PreservesCommaInString) {
    std::string input = "{\"msg\": \"hello,\"}";
    std::string result = autoschema::remove_trailing_commas(input);
    auto parsed = nlohmann::json::parse(result, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
    EXPECT_EQ(parsed["msg"], "hello,");
}

TEST(JsonParserTest, ParseWithComments) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/with_comments.jsonc");
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(result.records.size(), 1u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[0]["age"], 30);
    EXPECT_EQ(result.records[0]["active"], true);
    // Should have warnings about comments and trailing commas
    EXPECT_FALSE(result.warnings.empty());
}
```

**Step 2: Build and verify new tests fail**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: StripComments, RemoveTrailingCommas, and ParseWithComments tests FAIL.

**Step 3: Replace stubs with real implementations**

Replace `strip_comments` in `src/parser/json_parser.cpp`:
```cpp
std::string strip_comments(const std::string& input) {
    std::string result;
    result.reserve(input.size());
    bool in_string = false;
    size_t i = 0;

    while (i < input.size()) {
        if (in_string) {
            if (input[i] == '\\' && i + 1 < input.size()) {
                result += input[i];
                result += input[i + 1];
                i += 2;
                continue;
            }
            if (input[i] == '"') {
                in_string = false;
            }
            result += input[i];
            ++i;
            continue;
        }

        if (input[i] == '"') {
            in_string = true;
            result += input[i];
            ++i;
            continue;
        }

        // Single-line comment
        if (i + 1 < input.size() && input[i] == '/' && input[i + 1] == '/') {
            while (i < input.size() && input[i] != '\n') ++i;
            continue;
        }

        // Multi-line comment
        if (i + 1 < input.size() && input[i] == '/' && input[i + 1] == '*') {
            i += 2;
            while (i + 1 < input.size() && !(input[i] == '*' && input[i + 1] == '/')) ++i;
            if (i + 1 < input.size()) i += 2;
            continue;
        }

        result += input[i];
        ++i;
    }

    return result;
}
```

Replace `remove_trailing_commas` in `src/parser/json_parser.cpp`:
```cpp
std::string remove_trailing_commas(const std::string& input) {
    std::string result;
    result.reserve(input.size());
    bool in_string = false;

    for (size_t i = 0; i < input.size(); ++i) {
        if (in_string) {
            if (input[i] == '\\' && i + 1 < input.size()) {
                result += input[i];
                result += input[i + 1];
                ++i;
                continue;
            }
            if (input[i] == '"') {
                in_string = false;
            }
            result += input[i];
            continue;
        }

        if (input[i] == '"') {
            in_string = true;
            result += input[i];
            continue;
        }

        if (input[i] == ',') {
            // Look ahead past whitespace for } or ]
            size_t j = i + 1;
            while (j < input.size() && (input[j] == ' ' || input[j] == '\t' ||
                                         input[j] == '\n' || input[j] == '\r')) ++j;
            if (j < input.size() && (input[j] == '}' || input[j] == ']')) {
                continue; // skip trailing comma
            }
        }

        result += input[i];
    }

    return result;
}
```

**Step 4: Build and verify tests pass**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: all StripComments, RemoveTrailingCommas, and ParseWithComments tests PASS.

**Step 5: Commit**

```bash
git add src/parser/json_parser.cpp tests/parser/json_parser_test.cpp
git commit -m "feat: implement lenient parsing with comment stripping and trailing comma removal"
```

---

### Task 8: Edge cases — empty, whitespace, invalid JSON, BOM

**Files:**
- Modify: `tests/parser/json_parser_test.cpp` (add edge case tests)

**Step 1: Write the tests**

Add to `tests/parser/json_parser_test.cpp`:
```cpp
TEST(JsonParserTest, EmptyInput) {
    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json("", result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_TRUE(result.records.empty());
}

TEST(JsonParserTest, WhitespaceOnly) {
    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json("  \n\t\n  ", result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::empty);
    EXPECT_TRUE(result.records.empty());
}

TEST(JsonParserTest, InvalidJson) {
    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json("{not valid json at all}", result, error);

    EXPECT_NE(rc, 0);
    EXPECT_FALSE(error.empty());
}

TEST(JsonParserTest, BomStripping) {
    std::string content = "\xEF\xBB\xBF{\"name\":\"Alice\"}";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(result.records.size(), 1u);
    EXPECT_EQ(result.records[0]["name"], "Alice");
    // Should have a BOM warning
    bool has_bom_warning = false;
    for (const auto& w : result.warnings) {
        if (w.find("BOM") != std::string::npos) {
            has_bom_warning = true;
            break;
        }
    }
    EXPECT_TRUE(has_bom_warning);
}

TEST(JsonParserTest, BomPrefixedNdjson) {
    std::string content = "\xEF\xBB\xBF{\"a\":1}\n{\"b\":2}\n";

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    EXPECT_EQ(result.records.size(), 2u);
}

TEST(JsonParserTest, EmptyArray) {
    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json("[]", result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::json_array);
    EXPECT_TRUE(result.records.empty());
}
```

**Step 2: Build and verify tests pass**

All edge cases should already work with the existing implementation. If any fail, fix the issue.

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: all tests PASS.

**Step 3: Commit**

```bash
git add tests/parser/json_parser_test.cpp
git commit -m "test: add edge case tests for empty, whitespace, invalid JSON, and BOM"
```

---

### Task 9: Design doc example integration test and wire into main.cpp

**Files:**
- Modify: `tests/parser/json_parser_test.cpp` (add integration test)
- Modify: `src/main.cpp` (accept file argument, run parser)

**Step 1: Write the design doc example test**

Add to `tests/parser/json_parser_test.cpp`:
```cpp
TEST(JsonParserTest, DesignDocExample) {
    std::string file_content;
    {
        std::ifstream f(kTestDataDir + "/design_doc_example.ndjson");
        ASSERT_TRUE(f.is_open()) << "Cannot open design_doc_example.ndjson";
        std::ostringstream ss;
        ss << f.rdbuf();
        file_content = ss.str();
    }

    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(file_content, result, error);

    ASSERT_EQ(rc, 0) << error;
    EXPECT_EQ(result.format, autoschema::InputFormat::ndjson);
    ASSERT_EQ(result.records.size(), 4u);

    // First two are users
    EXPECT_EQ(result.records[0]["type"], "user");
    EXPECT_EQ(result.records[1]["type"], "user");
    // Last two are orgs
    EXPECT_EQ(result.records[2]["type"], "org");
    EXPECT_EQ(result.records[3]["type"], "org");

    // Verify specific fields
    EXPECT_EQ(result.records[0]["name"], "Alice");
    EXPECT_EQ(result.records[0]["email"], "alice@example.com");
    EXPECT_EQ(result.records[0]["age"], 30);
    EXPECT_EQ(result.records[2]["name"], "Acme Corp");
    EXPECT_EQ(result.records[2]["employee_count"], 500);
}
```

**Step 2: Build and verify test passes**

```bash
cmake --build build && ctest --test-dir build --output-on-failure
```

Expected: DesignDocExample test PASSES.

**Step 3: Update main.cpp to accept file argument and run parser**

`src/main.cpp`:
```cpp
#include <cstdio>
#include <string>
#include "parser/input_reader.h"
#include "parser/json_parser.h"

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

    std::printf("Parsed %zu records (format: %s)\n",
                result.records.size(),
                result.format == autoschema::InputFormat::ndjson ? "ndjson" :
                result.format == autoschema::InputFormat::json_array ? "json_array" :
                result.format == autoschema::InputFormat::single_object ? "single_object" :
                "empty");

    return 0;
}
```

**Step 4: Update smoke test to match new output**

In `tests/CMakeLists.txt`, update the smoke test (since the binary now requires a file argument, and prints version to stderr when no args given):

```cmake
add_test(NAME smoke_test COMMAND $<TARGET_FILE:autoschema>)
set_tests_properties(smoke_test PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)

# Parser smoke test: run binary on a test file
add_test(NAME smoke_parse_ndjson COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/simple.ndjson")
set_tests_properties(smoke_parse_ndjson PROPERTIES
    PASS_REGULAR_EXPRESSION "Parsed 5 records \\(format: ndjson\\)"
)

add_test(NAME smoke_parse_array COMMAND $<TARGET_FILE:autoschema> "${CMAKE_SOURCE_DIR}/test_data/simple_array.json")
set_tests_properties(smoke_parse_array PROPERTIES
    PASS_REGULAR_EXPRESSION "Parsed 5 records \\(format: json_array\\)"
)
```

**Step 5: Build and verify everything passes**

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build
ctest --test-dir build --output-on-failure
```

Expected: all tests PASS, including smoke tests.

**Step 6: Commit**

```bash
git add src/main.cpp tests/parser/json_parser_test.cpp tests/CMakeLists.txt
git commit -m "feat: wire parser into main.cpp with file argument and add integration tests"
```

---

## Completion Checklist

- [ ] `read_file` reads file contents into string, returns error for missing files
- [ ] `read_stdin` reads all of stdin into string
- [ ] `strip_bom` removes UTF-8 BOM (EF BB BF) when present
- [ ] `detect_format` correctly identifies: empty, json_array, ndjson, single_object
- [ ] NDJSON parsing: splits by line, parses each, skips blank lines
- [ ] JSON array parsing: parses as array, extracts elements into records vector
- [ ] Single object parsing: parses as JSON, wraps in 1-element vector
- [ ] Lenient fallback: strips `//` and `/* */` comments, removes trailing commas
- [ ] Comments inside strings are preserved (not stripped)
- [ ] Commas inside strings are preserved (not removed)
- [ ] Empty input returns 0 records with format=empty
- [ ] Whitespace-only input returns 0 records with format=empty
- [ ] Invalid JSON produces meaningful error message and non-zero return
- [ ] BOM-prefixed input is handled with a warning
- [ ] Design doc 4-record example parses to exactly 4 records as NDJSON
- [ ] Binary runs with file argument and prints record count
- [ ] All unit tests pass
- [ ] All smoke tests pass
