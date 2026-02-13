# DX-1: Progress Indicator Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Print phase-by-phase progress to stderr so users see what's happening during analysis. Add `--quiet`/`-q` to suppress it. Show record counts and elapsed wall-clock time per phase.

**Architecture:** Header-only `Progress` class in `src/progress.h` writes to stderr via `fprintf`. `main.cpp` calls `start_phase()`/`end_phase()` around each pipeline phase. `AnalysisConfig` gains a `quiet` flag wired to `--quiet`/`-q` via CLI11.

**Tech Stack:** C++20, `<chrono>` for timing, `fprintf(stderr, ...)` for output. No new dependencies.

---

### Task 1: Add `quiet` field to AnalysisConfig

**Files:**
- Modify: `src/config.h`
- Modify: `tests/config_test.cpp`

**Step 1: Write the failing test**

In `tests/config_test.cpp`, add a test asserting the default value of `config.quiet`:

```cpp
TEST(ConfigTest, QuietDefaultFalse) {
    autoschema::AnalysisConfig config;
    EXPECT_FALSE(config.quiet);
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R ConfigTest.QuietDefaultFalse --output-on-failure`
Expected: FAIL — `AnalysisConfig` has no member named `quiet`.

**Step 3: Write minimal implementation**

In `src/config.h`, add `bool quiet = false;` to the `AnalysisConfig` struct, after the `compact` field (line 19):

```cpp
struct AnalysisConfig {
    double jaccard_threshold = 0.8;
    size_t cardinality_threshold = 50;
    size_t sample_count = 10;
    bool compact = false;
    bool quiet = false;
    size_t max_depth = 64;
    double equivalence_threshold = 0.9;
    double categorical_ratio = 0.05;
    DiscriminatorConfig discriminator;
    size_t max_string_values = 10000;
    std::string output_format = "autoschema";
};
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R ConfigTest --output-on-failure`
Expected: PASS — both ConfigTest.DefaultValues and ConfigTest.QuietDefaultFalse pass.

**Step 5: Commit**

```bash
git add src/config.h tests/config_test.cpp
git commit -m "feat(config): add quiet field to AnalysisConfig"
```

---

### Task 2: Create the Progress class (header-only)

**Files:**
- Create: `src/progress.h`
- Create: `tests/progress_test.cpp`
- Modify: `tests/CMakeLists.txt`

**Step 1: Write the failing test**

Create `tests/progress_test.cpp`:

```cpp
// tests/progress_test.cpp
#include <gtest/gtest.h>
#include "progress.h"
#include <cstdio>
#include <string>
#include <thread>
#include <chrono>

// Helper: redirect stderr to a file, run a lambda, return captured output.
static std::string capture_stderr(std::function<void()> fn) {
    // Flush existing stderr
    std::fflush(stderr);

    // Create temp file
    char tmpname[] = "/tmp/progress_test_XXXXXX";
    int fd = mkstemp(tmpname);
    EXPECT_NE(fd, -1);

    // Redirect stderr to temp file
    FILE* old_stderr = stderr;
    stderr = fdopen(fd, "w");
    EXPECT_NE(stderr, nullptr);

    fn();

    std::fflush(stderr);
    std::fclose(stderr);
    stderr = old_stderr;

    // Read temp file
    std::string result;
    FILE* f = std::fopen(tmpname, "r");
    if (f) {
        char buf[4096];
        while (std::fgets(buf, sizeof(buf), f)) {
            result += buf;
        }
        std::fclose(f);
    }
    std::remove(tmpname);
    return result;
}

TEST(ProgressTest, QuietSuppressesOutput) {
    autoschema::Progress progress;
    progress.set_quiet(true);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        progress.end_phase("100 records");
    });

    EXPECT_TRUE(output.empty()) << "Quiet mode should produce no stderr output, got: " << output;
}

TEST(ProgressTest, NonQuietProducesOutput) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("parse");
        progress.end_phase("100 records");
    });

    EXPECT_FALSE(output.empty()) << "Non-quiet mode should produce stderr output";
    EXPECT_NE(output.find("parse"), std::string::npos) << "Output should contain phase name";
    EXPECT_NE(output.find("100 records"), std::string::npos) << "Output should contain detail string";
    EXPECT_NE(output.find("s)"), std::string::npos) << "Output should contain elapsed time";
}

TEST(ProgressTest, EndPhaseWithoutDetail) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("collect");
        progress.end_phase();
    });

    EXPECT_NE(output.find("collect"), std::string::npos) << "Output should contain phase name";
    EXPECT_NE(output.find("done"), std::string::npos) << "No-detail output should say 'done'";
}

TEST(ProgressTest, ElapsedTimeIsReasonable) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        progress.start_phase("test");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        progress.end_phase();
    });

    // Should contain a time like "0.05s" — at minimum non-zero
    EXPECT_NE(output.find("s)"), std::string::npos);
    // The entire output should be a single line ending in newline
    size_t newline_count = 0;
    for (char c : output) {
        if (c == '\n') newline_count++;
    }
    EXPECT_EQ(newline_count, 1u) << "Each end_phase should produce exactly one line";
}
```

Add `progress_test.cpp` to `tests/CMakeLists.txt` in the `add_executable` list, after `config_test.cpp`:

```
    config_test.cpp
    progress_test.cpp
    foundation_test.cpp
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R ProgressTest --output-on-failure`
Expected: FAIL — `progress.h` does not exist.

**Step 3: Write minimal implementation**

Create `src/progress.h`:

```cpp
// src/progress.h
#pragma once

#include <cstdio>
#include <string>
#include <chrono>

namespace autoschema {

class Progress {
public:
    void set_quiet(bool q) { quiet_ = q; }

    void start_phase(const std::string& name) {
        current_phase_ = name;
        phase_start_ = std::chrono::steady_clock::now();
    }

    void end_phase(const std::string& detail = "") {
        if (quiet_) return;
        auto elapsed = std::chrono::steady_clock::now() - phase_start_;
        double secs = std::chrono::duration<double>(elapsed).count();
        if (detail.empty()) {
            std::fprintf(stderr, "[%-10s] done (%.2fs)\n", current_phase_.c_str(), secs);
        } else {
            std::fprintf(stderr, "[%-10s] %s (%.2fs)\n", current_phase_.c_str(), detail.c_str(), secs);
        }
    }

private:
    bool quiet_ = false;
    std::string current_phase_;
    std::chrono::steady_clock::time_point phase_start_;
};

} // namespace autoschema
```

**Step 4: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R ProgressTest --output-on-failure`
Expected: PASS — all 4 ProgressTest cases pass.

**Step 5: Commit**

```bash
git add src/progress.h tests/progress_test.cpp tests/CMakeLists.txt
git commit -m "feat: add Progress class with stderr phase reporting"
```

---

### Task 3: Wire Progress into main.cpp with --quiet flag

**Files:**
- Modify: `src/main.cpp`

**Step 1: Add the --quiet/-q flag and Progress usage to main.cpp**

Add `#include "progress.h"` to the includes (after `#include "config.h"`).

Add the CLI flag after the `--compact` flag line (after line 33):

```cpp
    app.add_flag("-q,--quiet", config.quiet, "Suppress progress output on stderr");
```

Create a `Progress` instance and wire it into the pipeline. After `CLI11_PARSE(app, argc, argv);` (line 76) and before the "Read input" comment, add:

```cpp
    autoschema::Progress progress;
    progress.set_quiet(config.quiet);
```

Wrap each pipeline phase with `start_phase`/`end_phase` calls. The modified pipeline section (from "Read input" to "Serialize and output") becomes:

```cpp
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
    progress.start_phase("parse");
    autoschema::ParseResult result;
    rc = autoschema::parse_json(content, result, error);
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }
    progress.end_phase(std::to_string(result.records.size()) + " records");

    for (const auto& w : result.warnings) {
        std::fprintf(stderr, "Warning: %s\n", w.c_str());
    }

    // Pass 1: Collect
    progress.start_phase("collect");
    autoschema::Collector collector;
    collector.set_max_depth(config.max_depth);
    rc = collector.collect(result.records);
    if (rc != 0) {
        std::fprintf(stderr, "Error: data collection failed\n");
        return 1;
    }
    progress.end_phase();

    // Pass 2: Variant detection
    progress.start_phase("cluster");
    autoschema::VariantDetector vd(config.jaccard_threshold, config.max_depth, config.discriminator);
    auto node_variants = vd.detect_all(collector.root());
    progress.end_phase();

    // Pass 3: Refinement
    progress.start_phase("refine");
    autoschema::Refiner refiner;
    refiner.set_max_depth(config.max_depth);
    refiner.set_equivalence_threshold(config.equivalence_threshold);
    rc = refiner.refine(node_variants, collector.root());
    if (rc != 0) {
        std::fprintf(stderr, "Error: type refinement failed\n");
        return 1;
    }
    autoschema::TypeRegistry& reg = refiner.registry_mut();
    progress.end_phase(std::to_string(reg.types().size()) + " types");

    // Pass 4: Statistics
    progress.start_phase("stats");
    autoschema::StatisticsComputer sc;
    sc.set_sample_count(config.sample_count);
    sc.set_cardinality_threshold(config.cardinality_threshold);
    sc.set_categorical_ratio(config.categorical_ratio);
    rc = sc.compute(reg);
    if (rc != 0) {
        std::fprintf(stderr, "Error: statistics computation failed\n");
        return 1;
    }
    progress.end_phase();

    // Serialize and output
    progress.start_phase("serialize");
    nlohmann::json output;
    if (config.output_format == "json-schema") {
        autoschema::JsonSchemaSerializer js(js_config);
        output = js.serialize(reg, result.records.size(), result.format);
    } else {
        autoschema::Serializer serializer;
        output = serializer.serialize(reg, result.records.size(), result.format);
    }
    progress.end_phase();

    int indent = config.compact ? -1 : 2;
    std::printf("%s\n", output.dump(indent).c_str());

    return 0;
```

Note: `reg` is declared inside the refine block and used later by stats and serialize. Move `TypeRegistry& reg = refiner.registry_mut();` to right after `refiner.refine()` succeeds, before `end_phase`, so we can report the type count.

**Step 2: Build and run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All 392+ tests pass. Existing E2E tests use `2>/dev/null` so progress output doesn't interfere with stdout capture.

**Step 3: Commit**

```bash
git add src/main.cpp
git commit -m "feat: wire Progress into pipeline with --quiet/-q flag"
```

---

### Task 4: Add --quiet smoke tests

**Files:**
- Modify: `tests/CMakeLists.txt`

**Step 1: Write the smoke tests**

Add to the end of `tests/CMakeLists.txt`:

```cmake
# Smoke test: --quiet suppresses stderr progress output
add_test(NAME smoke_quiet
    COMMAND sh -c "${AUTOSCHEMA_BIN_PATH} -q ${CMAKE_SOURCE_DIR}/test_data/design_doc_example.ndjson > /dev/null 2>stderr_output.txt && test ! -s stderr_output.txt"
)
```

However, ctest smoke tests using `sh -c` with `$<TARGET_FILE:autoschema>` in generator expressions is tricky. A simpler approach is to use the E2E test infrastructure in C++ which already captures subprocess output.

Instead, add the tests to `tests/e2e/e2e_test.cpp`.

**Step 1: Write the failing E2E tests**

Add to `tests/e2e/e2e_test.cpp`, a helper that captures stderr, and two tests:

Add a new helper function after the existing `run_autoschema` function:

```cpp
// Run autoschema on a file and capture both stdout and stderr.
// Returns exit code. Output in out_stdout and out_stderr.
int run_autoschema_with_stderr(const std::string& args, std::string& out_stdout, std::string& out_stderr) {
    // Create temp file for stderr
    char tmpname[] = "/tmp/autoschema_stderr_XXXXXX";
    int fd = mkstemp(tmpname);
    if (fd == -1) return -1;
    close(fd);

    std::string cmd = std::string(AUTOSCHEMA_BIN) + " " + args + " 2>" + tmpname;
    std::array<char, 4096> buffer;
    std::string result;

    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        std::remove(tmpname);
        return -1;
    }

    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }

    int status = pclose(pipe);
    out_stdout = result;

    // Read stderr from temp file
    std::ifstream stderr_file(tmpname);
    std::stringstream ss;
    ss << stderr_file.rdbuf();
    out_stderr = ss.str();
    std::remove(tmpname);

    return WEXITSTATUS(status);
}
```

Add `#include <unistd.h>` to the includes for `close()`.

Then add the test cases:

```cpp
TEST(E2ETest, QuietFlagSuppressesStderr) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        "-q " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_TRUE(stderr_output.empty())
        << "With -q, stderr should be empty, got: " << stderr_output;
    // stdout should still have valid JSON
    auto parsed = nlohmann::json::parse(stdout_output, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded()) << "stdout should still be valid JSON";
}

TEST(E2ETest, LongQuietFlagSuppressesStderr) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        "--quiet " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_TRUE(stderr_output.empty())
        << "With --quiet, stderr should be empty, got: " << stderr_output;
}

TEST(E2ETest, DefaultModeProducesProgress) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    // Should have progress lines for each phase
    EXPECT_NE(stderr_output.find("[parse"), std::string::npos)
        << "Should see parse phase in stderr";
    EXPECT_NE(stderr_output.find("[collect"), std::string::npos)
        << "Should see collect phase in stderr";
    EXPECT_NE(stderr_output.find("[cluster"), std::string::npos)
        << "Should see cluster phase in stderr";
    EXPECT_NE(stderr_output.find("[refine"), std::string::npos)
        << "Should see refine phase in stderr";
    EXPECT_NE(stderr_output.find("[stats"), std::string::npos)
        << "Should see stats phase in stderr";
    EXPECT_NE(stderr_output.find("[serialize"), std::string::npos)
        << "Should see serialize phase in stderr";
    EXPECT_NE(stderr_output.find("4 records"), std::string::npos)
        << "Parse phase should report record count";
    // stdout should still be valid JSON
    auto parsed = nlohmann::json::parse(stdout_output, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
}
```

**Step 2: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build -R "E2ETest.QuietFlag|E2ETest.LongQuietFlag|E2ETest.DefaultModeProducesProgress" --output-on-failure`
Expected: If Task 3 is already done, these should PASS. If running in TDD order before Task 3, they fail because `--quiet` doesn't exist yet and progress isn't printed.

Since Task 3 implements the feature, these tests serve as integration verification. Run them after Task 3.

**Step 3: Run all tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (392 existing + 4 new Progress unit tests + 3 new E2E tests = 399 tests).

**Step 4: Commit**

```bash
git add tests/e2e/e2e_test.cpp
git commit -m "test: add E2E tests for progress output and --quiet flag"
```

---

### Task 5: Verify all existing tests still pass, run full test suite

**Files:** None (verification only)

**Step 1: Clean build and full test run**

Run: `cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass. No regressions. The exact count should be 399 (392 existing + 4 Progress unit + 3 E2E).

**Step 2: Manual verification of progress output**

Run: `./build/autoschema test_data/design_doc_example.ndjson > /dev/null`
Expected stderr:
```
[parse     ] 4 records (X.XXs)
[collect   ] done (X.XXs)
[cluster   ] done (X.XXs)
[refine    ] 2 types (X.XXs)
[stats     ] done (X.XXs)
[serialize ] done (X.XXs)
```

Run: `./build/autoschema -q test_data/design_doc_example.ndjson > /dev/null`
Expected stderr: (empty)

**Step 3: No commit needed — this is verification only.**

---

## Completion Checklist

- [ ] `src/progress.h` exists with `Progress` class: `set_quiet()`, `start_phase()`, `end_phase()`
- [ ] `src/config.h` has `bool quiet = false` in `AnalysisConfig`
- [ ] `src/main.cpp` has `--quiet`/`-q` CLI flag
- [ ] `src/main.cpp` calls `start_phase()`/`end_phase()` for all 6 phases: parse, collect, cluster, refine, stats, serialize
- [ ] Parse phase detail shows record count (e.g., "4 records")
- [ ] Refine phase detail shows type count (e.g., "2 types")
- [ ] Progress output goes to stderr (does not interfere with stdout JSON)
- [ ] `--quiet` suppresses all progress output
- [ ] 4 unit tests for Progress class pass
- [ ] 3 E2E tests for progress/quiet behavior pass
- [ ] All 392 pre-existing tests still pass
- [ ] No new dependencies added
