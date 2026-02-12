# Milestone 1: Project Foundation — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** A compilable C++20 project with CMake build system, all dependencies fetched, directory structure in place, a skeleton binary that runs, tests that pass, and the project infrastructure files (`CLAUDE.md`, `docs/status.md`) established.

**Architecture:** Standard CMake project with FetchContent for dependencies. Source in `src/`, headers in `include/autoschema/`, tests in `tests/`, test data in `test_data/`.

**Tech Stack:** CMake 3.20+, C++20, nlohmann/json, Google Test, CLI11

---

### Task 1: Create the directory structure

**Files:**
- Create: `src/` (directory)
- Create: `include/autoschema/` (directory)
- Create: `tests/` (directory)
- Create: `test_data/` (directory)

**Step 1:** Create all directories.

```bash
mkdir -p src include/autoschema tests test_data
```

**Step 2:** Commit.

```bash
git add .
git commit -m "Create project directory structure"
```

---

### Task 2: Write the root CMakeLists.txt

**Files:**
- Create: `CMakeLists.txt`

**Step 1:** Write `CMakeLists.txt` with the following:

```cmake
cmake_minimum_required(VERSION 3.20)
project(autoschema VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Warnings
add_compile_options(-Wall -Wextra -Wpedantic -Werror)

# Dependencies via FetchContent
include(FetchContent)

FetchContent_Declare(
  json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG        v3.11.3
  GIT_SHALLOW    TRUE
)

FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.15.2
  GIT_SHALLOW    TRUE
)

FetchContent_Declare(
  cli11
  GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
  GIT_TAG        v2.4.2
  GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(json googletest cli11)

# Main binary
add_executable(autoschema src/main.cpp)
target_include_directories(autoschema PRIVATE include)
target_link_libraries(autoschema PRIVATE nlohmann_json::nlohmann_json CLI11::CLI11)

# Tests
enable_testing()
add_subdirectory(tests)
```

**Step 2:** Verify the file was written correctly by reading it back.

---

### Task 3: Write the tests CMakeLists.txt

**Files:**
- Create: `tests/CMakeLists.txt`

**Step 1:** Write `tests/CMakeLists.txt`:

```cmake
add_executable(autoschema_tests
  smoke_test.cpp
)

target_include_directories(autoschema_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(autoschema_tests PRIVATE
  GTest::gtest_main
  nlohmann_json::nlohmann_json
)

include(GoogleTest)
gtest_discover_tests(autoschema_tests)
```

---

### Task 4: Write the skeleton main.cpp

**Files:**
- Create: `src/main.cpp`

**Step 1:** Write a minimal main that prints version info and exits 0.

```cpp
#include <cstdio>

static const char* VERSION = "0.1.0";

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    std::printf("autoschema %s\n", VERSION);
    return 0;
}
```

---

### Task 5: Write the smoke test

**Files:**
- Create: `tests/smoke_test.cpp`

**Step 1:** Write a test file that verifies gtest works and nlohmann/json links:

```cpp
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

TEST(SmokeTest, GTestWorks) {
    EXPECT_EQ(1 + 1, 2);
}

TEST(SmokeTest, NlohmannJsonLinks) {
    nlohmann::json j;
    j["key"] = "value";
    EXPECT_EQ(j["key"], "value");
}

TEST(SmokeTest, NlohmannJsonNoThrowParse) {
    // Verify the no-throw parse API works as expected
    auto good = nlohmann::json::parse("{\"a\": 1}", nullptr, false);
    EXPECT_FALSE(good.is_discarded());
    EXPECT_EQ(good["a"], 1);

    auto bad = nlohmann::json::parse("not json", nullptr, false);
    EXPECT_TRUE(bad.is_discarded());
}
```

---

### Task 6: Build and verify everything works

**Step 1:** Configure and build:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Expected: build succeeds with no errors.

**Step 2:** Run the binary:

```bash
./build/autoschema
```

Expected output: `autoschema 0.1.0`

**Step 3:** Run the tests:

```bash
cd build && ctest --output-on-failure
```

Expected: all 3 tests pass.

**Step 4:** Commit.

```bash
git add CMakeLists.txt src/main.cpp tests/CMakeLists.txt tests/smoke_test.cpp
git commit -m "Add build system, dependencies, skeleton binary and smoke tests"
```

---

### Task 7: Create the design doc example test data

**Files:**
- Create: `test_data/design_doc_example.ndjson`

**Step 1:** Write the 4-record example from the design document (Section 5.6):

```
{"type":"user","id":"u-001","name":"Alice","email":"alice@example.com","age":30}
{"type":"user","id":"u-002","name":"Bob","email":"bob@example.com","age":25,"phone":"+1-555-0102"}
{"type":"org","id":"o-001","name":"Acme Corp","tax_id":"12-3456789","employee_count":500}
{"type":"org","id":"o-002","name":"Widgets Inc","tax_id":"98-7654321","employee_count":50}
```

This fixture will be used throughout development as the primary integration test input.

**Step 2:** Commit.

```bash
git add test_data/design_doc_example.ndjson
git commit -m "Add design doc example as test fixture"
```

---

### Task 8: Create CLAUDE.md

**Files:**
- Create: `CLAUDE.md` (project root)

**Step 1:** Write `CLAUDE.md` with project context for Claude Code:

```markdown
# autoschema

A CLI tool that analyzes unknown JSON/NDJSON data and produces a machine-readable
description of its structure, types, value characteristics, and object variants.

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

## Run Tests

```bash
cd build && ctest --output-on-failure
```

Or run the test binary directly:

```bash
./build/tests/autoschema_tests
```

## Run

```bash
./build/autoschema [file]
```

## Code Conventions

- C++20. Use modern features when they simplify code, not for novelty.
- No exceptions. Functions return int (0 = success) or bool (true = success).
  Error details via output reference params or stderr.
- nlohmann/json: always use no-throw APIs. `json::parse(input, nullptr, false)`
  for parsing. `json::accept(input)` for validation.
- Warnings are errors (-Werror). Fix all warnings.
- Test files mirror source paths: `src/parser/foo.cpp` -> `tests/parser/foo_test.cpp`
- Test data fixtures live in `test_data/`.

## Project Structure

- `src/` — source files
- `include/autoschema/` — header files
- `tests/` — Google Test test files
- `test_data/` — JSON/NDJSON fixtures for testing
- `docs/plans/` — design document, master project plan, milestone plans
- `docs/status.md` — current development progress, bugs, decisions
- `docs/orchestration.md` — how to work through this project with Claude Code
- `research/` — background research on JSON formats and schema inference

## Key Documents

- Design: `docs/plans/2026-02-11-autoschema-design.md`
- Master plan: `docs/plans/2026-02-11-master-project-plan.md`
- Orchestration: `docs/orchestration.md`
- Status: `docs/status.md`
```

---

### Task 9: Create docs/status.md

**Files:**
- Create: `docs/status.md`

**Step 1:** Write initial status file:

```markdown
# autoschema: Development Status

## Current State

**Current milestone:** 1 (Project Foundation) — COMPLETE
**Next step:** Plan Milestone 2 (JSON Parsing & Input Detection) in a new session.

## Completed Milestones

- [x] Milestone 1: Project Foundation — build system, dependencies, skeleton, tests

## Known Bugs

None.

## Decisions

- C++20, no exceptions, return codes for errors.
- nlohmann/json for parsing and serialization (no-throw APIs only).
- Google Test for testing.
- CLI11 for argument parsing.
- CMake with FetchContent for dependency management.

## Learnings

(Updated after each milestone with things that affect future work.)
```

---

### Task 10: Add .gitignore and final commit

**Files:**
- Create: `.gitignore`

**Step 1:** Write `.gitignore` for a CMake C++ project:

```
build/
.cache/
compile_commands.json
*.o
*.a
*.so
*.dylib
.DS_Store
```

**Step 2:** Commit everything.

```bash
git add CLAUDE.md docs/status.md docs/orchestration.md .gitignore
git commit -m "Add project infrastructure: CLAUDE.md, status tracking, orchestration guide"
```

---

## Milestone 1 Completion Checklist

After all tasks are done, verify:

- [ ] `cmake -B build && cmake --build build` succeeds with no warnings
- [ ] `./build/autoschema` prints version and exits 0
- [ ] `cd build && ctest --output-on-failure` — all tests pass
- [ ] `CLAUDE.md` exists and has accurate build commands
- [ ] `docs/status.md` exists and reflects current state
- [ ] `docs/orchestration.md` exists
- [ ] `test_data/design_doc_example.ndjson` exists with the 4-record example
- [ ] All files committed to git
