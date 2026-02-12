# Milestone 1: Project Foundation — Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** A compilable C++20 project with CMake build system, all dependencies fetched via FetchContent (nlohmann/json, GoogleTest, CLI11), a skeleton binary that prints a version string, and a passing test suite (one unit test + one smoke test).

**Architecture:** Standard CMake project. Source in `src/`, public headers in `include/autoschema/`, tests in `tests/`, test fixtures in `test_data/`. Dependencies pulled at configure time via FetchContent. No exceptions — `main()` returns 0 on success, non-zero on error.

**Tech Stack:** C++20, CMake 3.20+, nlohmann/json v3.11.3, GoogleTest v1.14.0, CLI11 v2.4.1

---

### Task 1: Create project skeleton with CMake build system

**Files:**
- Create: `.gitignore`
- Create: `CMakeLists.txt`
- Create: `src/main.cpp`
- Create: `include/autoschema/.gitkeep`
- Create: `test_data/.gitkeep`

**Step 1: Create directory structure**

```bash
mkdir -p src include/autoschema tests test_data
touch include/autoschema/.gitkeep test_data/.gitkeep
```

**Step 2: Write `.gitignore`**

```gitignore
build/
.cache/
compile_commands.json
*.swp
*~
```

**Step 3: Write `CMakeLists.txt`**

This is the root build file. It sets up C++20, compiler warnings, fetches all three dependencies, and defines the main executable. Tests are NOT wired up yet — Task 2 adds them.

```cmake
cmake_minimum_required(VERSION 3.20)
project(autoschema VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler warnings
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Dependencies via FetchContent
include(FetchContent)

FetchContent_Declare(
    json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)

FetchContent_Declare(
    cli11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
    GIT_TAG v2.4.1
)

FetchContent_MakeAvailable(json googletest cli11)

# Main executable
add_executable(autoschema src/main.cpp)
target_include_directories(autoschema PRIVATE include)
target_link_libraries(autoschema PRIVATE nlohmann_json::nlohmann_json CLI11::CLI11)
```

**Step 4: Write `src/main.cpp`**

Minimal main that prints the version string and exits 0. No CLI parsing yet (that's Milestone 8).

```cpp
#include <cstdio>

int main() {
    std::printf("autoschema version 0.1.0\n");
    return 0;
}
```

**Step 5: Build the project**

Run:
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Expected: Build succeeds. Dependencies are fetched and compiled. The `build/autoschema` binary is produced.

**Step 6: Run the binary and verify output**

Run:
```bash
./build/autoschema
```

Expected output:
```
autoschema version 0.1.0
```

Expected exit code: 0

Verify exit code:
```bash
./build/autoschema && echo "EXIT OK"
```

Expected: prints "autoschema version 0.1.0" followed by "EXIT OK".

**Step 7: Commit**

```bash
git add .gitignore CMakeLists.txt src/main.cpp include/autoschema/.gitkeep test_data/.gitkeep
git commit -m "feat: project skeleton with CMake build system and dependencies"
```

---

### Task 2: Add test infrastructure with unit and smoke tests

**Files:**
- Create: `tests/CMakeLists.txt`
- Create: `tests/foundation_test.cpp`
- Modify: `CMakeLists.txt` (append test wiring at the end)

**Step 1: Write the unit test**

This test exists solely to confirm GoogleTest is working. It will not compile until Steps 2-3 wire up the build.

Create `tests/foundation_test.cpp`:

```cpp
#include <gtest/gtest.h>

TEST(FoundationTest, TestFrameworkWorks) {
    EXPECT_EQ(1 + 1, 2);
}
```

**Step 2: Write `tests/CMakeLists.txt`**

Defines the test executable, links GoogleTest, discovers tests via CTest, and adds a smoke test that runs the main binary.

```cmake
add_executable(autoschema_tests
    foundation_test.cpp
)

target_link_libraries(autoschema_tests PRIVATE
    GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(autoschema_tests)

# Smoke test: run the binary and verify it prints the version string
add_test(NAME smoke_test COMMAND $<TARGET_FILE:autoschema>)
set_tests_properties(smoke_test PROPERTIES
    PASS_REGULAR_EXPRESSION "autoschema version"
)
```

**Step 3: Wire up tests in root `CMakeLists.txt`**

Append these two lines to the end of `CMakeLists.txt`:

```cmake
# Tests
enable_testing()
add_subdirectory(tests)
```

**Step 4: Build and run all tests**

Run:
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

Expected: All tests pass:
- `FoundationTest.TestFrameworkWorks` — PASS
- `smoke_test` — PASS (binary prints "autoschema version")

Expected output (approximately):
```
Test project /path/to/build
    Start 1: FoundationTest.TestFrameworkWorks
1/2 Test #1: FoundationTest.TestFrameworkWorks ...   Passed    0.00 sec
    Start 2: smoke_test
2/2 Test #2: smoke_test .........................   Passed    0.00 sec

100% tests passed, 0 tests failed out of 2
```

**Step 5: Commit**

```bash
git add tests/CMakeLists.txt tests/foundation_test.cpp CMakeLists.txt
git commit -m "feat: add test infrastructure with unit and smoke tests"
```

---

## Completion Checklist

- [ ] `CMakeLists.txt` exists at project root with C++20, warnings, FetchContent for all 3 deps
- [ ] `src/main.cpp` exists and prints version string
- [ ] `include/autoschema/` directory exists
- [ ] `tests/CMakeLists.txt` exists with test executable and smoke test
- [ ] `tests/foundation_test.cpp` exists with trivial GTest assertion
- [ ] `test_data/` directory exists
- [ ] `.gitignore` excludes `build/`
- [ ] `cmake -B build && cmake --build build` succeeds with no errors
- [ ] `./build/autoschema` prints "autoschema version 0.1.0" and exits 0
- [ ] `ctest --test-dir build --output-on-failure` reports all tests passing (2 tests)
- [ ] All changes committed to git
