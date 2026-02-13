# RP-2: Eliminate Redundant Copies — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Remove the unnecessary 21MB string copy in `parse_json()` and replace the slow `ostringstream`-based file reading with direct size-and-read.

**Architecture:** Two independent changes: (1) change `parse_json()` to take `std::string&` instead of `const std::string&` so it can operate on the caller's string directly instead of copying it, and (2) replace `read_file()` from `ostringstream << file.rdbuf()` to a seek-to-end + pre-allocate + `file.read()` approach that avoids the intermediate stringstream buffer.

**Tech Stack:** C++20, nlohmann/json, GoogleTest, CMake

---

## Task 1: Write test for parse_json taking mutable reference

**Files:**
- Modify: `tests/parser/json_parser_test.cpp`

**Step 1: Write the test**

Add a new test that verifies `parse_json` can modify the input string (proving it takes a mutable reference). The simplest way: pass a string with BOM, parse it, and verify the input string was modified (BOM stripped in-place).

Add this test after the existing `BomPrefixedNdjson` test:

```cpp
TEST(JsonParserTest, MutableReferenceModifiesInput) {
    std::string content = "\xEF\xBB\xBF{\"name\":\"Alice\"}";
    autoschema::ParseResult result;
    std::string error;
    int rc = autoschema::parse_json(content, result, error);

    ASSERT_EQ(rc, 0) << error;
    ASSERT_EQ(result.records.size(), 1u);
    // parse_json takes std::string& — BOM stripping modifies the input in place
    EXPECT_EQ(content.substr(0, 1), "{");
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R JsonParserTest.MutableReferenceModifiesInput --output-on-failure`

Expected: FAIL — `parse_json` currently copies the input (line 169: `std::string content = raw_content;`), so BOM stripping happens on the copy. The original string's first character is still `0xEF`.

**Step 3: Commit**

```bash
git add tests/parser/json_parser_test.cpp
git commit -m "test: add failing test for parse_json mutable reference (RP-2)"
```

---

## Task 2: Change parse_json to take std::string&

**Files:**
- Modify: `src/parser/json_parser.h`
- Modify: `src/parser/json_parser.cpp`

**Step 1: Update the header**

In `src/parser/json_parser.h`, change line 10 from:

```cpp
int parse_json(const std::string& content, ParseResult& out_result, std::string& out_error);
```

to:

```cpp
int parse_json(std::string& content, ParseResult& out_result, std::string& out_error);
```

**Step 2: Update the implementation**

In `src/parser/json_parser.cpp`, change line 168 from:

```cpp
int parse_json(const std::string& raw_content, ParseResult& out, std::string& out_error) {
    std::string content = raw_content;
```

to:

```cpp
int parse_json(std::string& content, ParseResult& out, std::string& out_error) {
```

Remove line 169 entirely (the `std::string content = raw_content;` copy). The function now operates directly on the caller's string. BOM stripping via `strip_bom(content)` modifies the caller's string in-place. Format detection and parsing all read `content` by const reference in their sub-calls, so no further changes needed.

**Step 3: Fix tests that pass string literals**

In `tests/parser/json_parser_test.cpp`, four tests pass string literals directly to `parse_json`. String literals bind to `const std::string&` (creating a temporary) but NOT to `std::string&`. Fix each one by storing the literal in a named variable first.

Test `EmptyInput` (around line 210): change from:
```cpp
    int rc = autoschema::parse_json("", result, error);
```
to:
```cpp
    std::string content;
    int rc = autoschema::parse_json(content, result, error);
```

Test `WhitespaceOnly` (around line 220): change from:
```cpp
    int rc = autoschema::parse_json("  \n\t\n  ", result, error);
```
to:
```cpp
    std::string content = "  \n\t\n  ";
    int rc = autoschema::parse_json(content, result, error);
```

Test `InvalidJson` (around line 230): change from:
```cpp
    int rc = autoschema::parse_json("{not valid json at all}", result, error);
```
to:
```cpp
    std::string content = "{not valid json at all}";
    int rc = autoschema::parse_json(content, result, error);
```

Test `EmptyArray` (around line 272): change from:
```cpp
    int rc = autoschema::parse_json("[]", result, error);
```
to:
```cpp
    std::string content = "[]";
    int rc = autoschema::parse_json(content, result, error);
```

**Step 4: Run all tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: ALL tests pass, including the new `MutableReferenceModifiesInput` test from Task 1.

**Step 5: Commit**

```bash
git add src/parser/json_parser.h src/parser/json_parser.cpp tests/parser/json_parser_test.cpp
git commit -m "perf: change parse_json to take std::string& — eliminates 21MB copy"
```

---

## Task 3: Write test for direct file read (no ostringstream)

**Files:**
- Modify: `tests/parser/input_reader_test.cpp`

**Step 1: Write the test**

Add a test that verifies `read_file` produces content whose size matches the actual file size on disk. This validates that the direct-read approach works correctly (pre-allocates to exact size, reads in one call). This test already passes with the current `ostringstream` approach — it establishes a regression guard.

```cpp
TEST(InputReaderTest, ReadFileExactSize) {
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/single_object.json", content, error);
    ASSERT_EQ(rc, 0) << error;
    // single_object.json is 40 bytes — verify exact content read
    EXPECT_EQ(content.size(), 40u);
}
```

Also add a test for a larger file to exercise the pre-allocate path with more data:

```cpp
TEST(InputReaderTest, ReadFileContentPreserved) {
    // Read a known file, verify content matches line-by-line
    std::string content, error;
    int rc = autoschema::read_file(kTestDataDir + "/design_doc_example.ndjson", content, error);
    ASSERT_EQ(rc, 0) << error;
    EXPECT_FALSE(content.empty());
    // Verify it starts with a JSON object
    size_t first_non_ws = content.find_first_not_of(" \t\r\n");
    ASSERT_NE(first_non_ws, std::string::npos);
    EXPECT_EQ(content[first_non_ws], '{');
    // Verify it contains expected content
    EXPECT_NE(content.find("Alice"), std::string::npos);
    EXPECT_NE(content.find("Acme Corp"), std::string::npos);
}
```

**Step 2: Run tests to verify they pass (regression guard)**

Run: `cmake --build build && ctest --test-dir build -R InputReaderTest --output-on-failure`

Expected: PASS — these tests pass with the current implementation, establishing a regression guard.

**Step 3: Commit**

```bash
git add tests/parser/input_reader_test.cpp
git commit -m "test: add regression guards for read_file content correctness (RP-2)"
```

---

## Task 4: Replace ostringstream with direct file read

**Files:**
- Modify: `src/parser/input_reader.cpp`

**Step 1: Implement direct file read**

Replace the `read_file` function body in `src/parser/input_reader.cpp`. The new approach:
1. Open with `std::ifstream` in binary mode
2. Seek to end to get file size
3. Pre-allocate `out_content` to the exact size
4. Seek back to beginning
5. Read the entire file in one `file.read()` call

Replace the entire `read_file` function (lines 8-24) with:

```cpp
int read_file(const std::string& path, std::string& out_content, std::string& out_error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        out_error = "Cannot open file: " + path;
        out_content.clear();
        return 1;
    }
    auto size = file.tellg();
    if (size < 0) {
        out_error = "Cannot determine file size: " + path;
        out_content.clear();
        return 1;
    }
    file.seekg(0, std::ios::beg);
    out_content.resize(static_cast<size_t>(size));
    if (!file.read(out_content.data(), size)) {
        // read() returns false if it couldn't read all bytes
        // But if we're at EOF that's fine — check how many bytes were read
        auto bytes_read = file.gcount();
        if (bytes_read < size) {
            out_content.resize(static_cast<size_t>(bytes_read));
        }
        if (file.bad()) {
            out_error = "Error reading file: " + path;
            out_content.clear();
            return 1;
        }
    }
    return 0;
}
```

Also remove the now-unused `#include <sstream>` since `read_stdin` still uses it — wait, `read_stdin` still uses `std::ostringstream`. Keep `<sstream>`. Actually check: `read_stdin` uses `std::ostringstream` and `std::cin.rdbuf()`, which both need `<sstream>` and `<iostream>`. So keep both includes.

**Step 2: Run all tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`

Expected: ALL tests pass, including the new `ReadFileExactSize` and `ReadFileContentPreserved` tests from Task 3, plus all existing tests.

**Step 3: Commit**

```bash
git add src/parser/input_reader.cpp
git commit -m "perf: replace ostringstream with direct file.read() in read_file"
```

---

## Task 5: Run full test suite and verify output is identical

**Files:** (none — verification only)

**Step 1: Build and run all tests**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure`

Expected: ALL tests pass (432+2 new = 434 tests).

**Step 2: Verify E2E output is identical**

Run the tool on a test fixture and verify output hasn't changed:

```bash
./build/autoschema test_data/design_doc_example.ndjson 2>/dev/null | md5sum
```

Compare with the expected golden output:

```bash
./build/autoschema test_data/design_doc_example.ndjson 2>/dev/null > /tmp/rp2_output.json
diff <(cat tests/e2e/golden/design_doc_example.json) /tmp/rp2_output.json
```

Expected: No diff. Output is byte-for-byte identical.

**Step 3: Commit (no changes needed — verification only)**

No commit needed for this task. If differences found, debug and fix in the previous tasks.

---

## Completion Checklist

- [ ] `parse_json()` takes `std::string&` instead of `const std::string&` — eliminates the 21MB string copy
- [ ] `read_file()` uses direct size+read instead of ostringstream — eliminates intermediate buffer
- [ ] All existing tests pass (432 original)
- [ ] 3 new tests added (MutableReferenceModifiesInput, ReadFileExactSize, ReadFileContentPreserved)
- [ ] Output is byte-for-byte identical for all inputs
- [ ] No new dependencies added
