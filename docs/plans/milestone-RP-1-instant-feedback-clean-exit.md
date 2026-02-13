# RP-1: Instant Feedback & Clean Exit Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Print progress feedback the moment the program starts (before file read), report total elapsed time after output, and free all large data structures eagerly so program exit is near-instant.

**Architecture:** Three changes to the existing pipeline: (1) Add a "read" phase around file reading in main.cpp so the user sees output immediately, (2) Add a `total_elapsed()` method to `Progress` and print a `[total]` line after output, (3) Insert `clear()`+`shrink_to_fit()` calls in main.cpp after each pipeline phase to free data that's no longer needed — `content` after parse, `result.records` after collect (saving size/format first), `node_variants` and `collector` after refine.

**Tech Stack:** C++20, nlohmann/json v3.11.3, GoogleTest v1.14.0, CLI11 v2.4.1

---

### Task 1: Write failing test for `Progress::total_elapsed()`

**Files:**
- Modify: `tests/progress_test.cpp`

**Step 1: Write the failing test**

Add this test at the end of `tests/progress_test.cpp`:

```cpp
TEST(ProgressTest, TotalElapsedReturnsPositiveDuration) {
    autoschema::Progress progress;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    double elapsed = progress.total_elapsed();
    EXPECT_GE(elapsed, 0.015) << "total_elapsed should return positive wall-clock time";
    EXPECT_LE(elapsed, 5.0) << "total_elapsed should not be unreasonably large";
}
```

**Step 2: Run test to verify it fails**

Run: `cmake --build build && ctest --test-dir build -R ProgressTest.TotalElapsedReturnsPositiveDuration --output-on-failure`
Expected: FAIL — `Progress` has no `total_elapsed()` method, compilation error.

---

### Task 2: Implement `Progress::total_elapsed()` and `print_total()`

**Files:**
- Modify: `src/progress.h`

**Step 1: Implement the methods**

Replace the `Progress` class in `src/progress.h` with:

```cpp
class Progress {
public:
    Progress() : constructed_(std::chrono::steady_clock::now()) {}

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

    // Returns wall-clock seconds since this Progress object was constructed.
    double total_elapsed() const {
        auto elapsed = std::chrono::steady_clock::now() - constructed_;
        return std::chrono::duration<double>(elapsed).count();
    }

    // Print a [total] line to stderr with total wall-clock time.
    void print_total() {
        if (quiet_) return;
        std::fprintf(stderr, "[%-10s] %.2fs\n", "total", total_elapsed());
    }

private:
    bool quiet_ = false;
    std::string current_phase_;
    std::chrono::steady_clock::time_point phase_start_;
    std::chrono::steady_clock::time_point constructed_;
};
```

**Step 2: Run test to verify it passes**

Run: `cmake --build build && ctest --test-dir build -R ProgressTest.TotalElapsedReturnsPositiveDuration --output-on-failure`
Expected: PASS

**Step 3: Run all existing tests**

Run: `ctest --test-dir build -LE slow --output-on-failure`
Expected: All 427 tests pass (plus the 1 new one = 428).

**Step 4: Commit**

```bash
git add tests/progress_test.cpp src/progress.h
git commit -m "feat(progress): add total_elapsed() and print_total() methods"
```

---

### Task 3: Write failing test for `print_total()` output

**Files:**
- Modify: `tests/progress_test.cpp`

**Step 1: Write the failing test**

Add this test at the end of `tests/progress_test.cpp`:

```cpp
TEST(ProgressTest, PrintTotalProducesOutput) {
    autoschema::Progress progress;
    progress.set_quiet(false);

    std::string output = capture_stderr([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        progress.print_total();
    });

    EXPECT_NE(output.find("[total"), std::string::npos) << "Should contain [total] phase";
    EXPECT_NE(output.find("s\n"), std::string::npos) << "Should end with seconds and newline";
}

TEST(ProgressTest, PrintTotalQuietSuppressed) {
    autoschema::Progress progress;
    progress.set_quiet(true);

    std::string output = capture_stderr([&]() {
        progress.print_total();
    });

    EXPECT_TRUE(output.empty()) << "Quiet mode should suppress print_total output";
}
```

**Step 2: Run tests to verify they pass** (implementation already done in Task 2)

Run: `cmake --build build && ctest --test-dir build -R "ProgressTest.PrintTotal" --output-on-failure`
Expected: PASS (both tests)

**Step 3: Commit**

```bash
git add tests/progress_test.cpp
git commit -m "test(progress): add tests for print_total() and quiet suppression"
```

---

### Task 4: Write failing E2E test for `[read]` and `[total]` progress phases

**Files:**
- Modify: `tests/e2e/e2e_test.cpp`

**Step 1: Write the failing test**

Add this test at the end of `tests/e2e/e2e_test.cpp`:

```cpp
TEST(E2ETest, ReadAndTotalPhaseProgress) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_NE(stderr_output.find("[read"), std::string::npos)
        << "Should see read phase in stderr, got: " << stderr_output;
    EXPECT_NE(stderr_output.find("[total"), std::string::npos)
        << "Should see total phase in stderr, got: " << stderr_output;
    // stdout should still be valid JSON
    auto parsed = nlohmann::json::parse(stdout_output, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded());
}

TEST(E2ETest, QuietSuppressesReadAndTotal) {
    std::string stdout_output, stderr_output;
    int rc = run_autoschema_with_stderr(
        "-q " + std::string(TEST_DATA_DIR) + "/design_doc_example.ndjson",
        stdout_output, stderr_output);
    ASSERT_EQ(rc, 0);
    EXPECT_TRUE(stderr_output.empty())
        << "With -q, stderr should be empty (including read and total), got: " << stderr_output;
}
```

**Step 2: Run tests to verify they fail**

Run: `cmake --build build && ctest --test-dir build -R "E2ETest.ReadAndTotalPhaseProgress" --output-on-failure`
Expected: FAIL — no `[read` or `[total` in stderr because main.cpp doesn't emit them yet.

---

### Task 5: Add read phase progress and total line to `main.cpp`

**Files:**
- Modify: `src/main.cpp`

**Step 1: Implement the changes**

In `src/main.cpp`, wrap the file-reading section with progress calls and add `print_total()` at the end. The modified main.cpp sections:

1. Move `Progress` construction above the read block (already there at line 83, good).

2. Replace lines 86-97 (the read block) with:

```cpp
    // Read input
    progress.start_phase("read");
    std::string content, error;
    int rc;
    if (file_path.empty()) {
        rc = autoschema::read_stdin(content, error);
        progress.end_phase();
    } else {
        rc = autoschema::read_file(file_path, content, error);
        // Report file size in MB
        double size_mb = static_cast<double>(content.size()) / (1024.0 * 1024.0);
        char size_buf[64];
        std::snprintf(size_buf, sizeof(size_buf), "%.1f MB", size_mb);
        progress.end_phase(size_buf);
    }
    if (rc != 0) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return 1;
    }
```

3. After the `std::printf` output line (line 173), add:

```cpp
    progress.print_total();
```

**Step 2: Run E2E tests to verify they pass**

Run: `cmake --build build && ctest --test-dir build -R "E2ETest.ReadAndTotalPhaseProgress|E2ETest.QuietSuppressesReadAndTotal" --output-on-failure`
Expected: PASS

**Step 3: Run all existing tests**

Run: `ctest --test-dir build -LE slow --output-on-failure`
Expected: All tests pass (existing + new).

**Step 4: Commit**

```bash
git add src/main.cpp tests/e2e/e2e_test.cpp
git commit -m "feat: add read phase progress and total elapsed time reporting"
```

---

### Task 6: Add eager `content` clearing after parse

**Files:**
- Modify: `src/main.cpp`

**Step 1: Clear content after parse returns**

After the parse phase (after `progress.end_phase(...)` for parse, and after printing warnings), add:

```cpp
    // Free raw content string — no longer needed after parsing
    content.clear();
    content.shrink_to_fit();
```

Insert this right before the `// Pass 1: Collect` comment.

**Step 2: Run all tests**

Run: `cmake --build build && ctest --test-dir build -LE slow --output-on-failure`
Expected: All tests pass — `content` is never read after `parse_json()` returns.

**Step 3: Commit**

```bash
git add src/main.cpp
git commit -m "perf: free raw content string immediately after parsing"
```

---

### Task 7: Add eager `result.records` clearing after collect, save size/format

**Files:**
- Modify: `src/main.cpp`

**Step 1: Save records size and format before clearing**

After the collect phase (after `progress.end_phase()` for collect), add:

```cpp
    // Save metadata needed by serializer, then free parsed records
    const size_t total_records = result.records.size();
    const auto input_format = result.format;
    result.records.clear();
    result.records.shrink_to_fit();
```

Then update the serializer calls (line 165 and 168) to use `total_records` and `input_format` instead of `result.records.size()` and `result.format`:

Change:
```cpp
        output = js.serialize(reg, result.records.size(), result.format);
```
To:
```cpp
        output = js.serialize(reg, total_records, input_format);
```

And:
```cpp
        output = serializer.serialize(reg, result.records.size(), result.format);
```
To:
```cpp
        output = serializer.serialize(reg, total_records, input_format);
```

**Step 2: Run all tests**

Run: `cmake --build build && ctest --test-dir build -LE slow --output-on-failure`
Expected: All tests pass — records are only needed by `collector.collect()`, which has already run.

**Step 3: Commit**

```bash
git add src/main.cpp
git commit -m "perf: free parsed records immediately after collection phase"
```

---

### Task 8: Add eager `node_variants` and `collector` clearing after refine

**Files:**
- Modify: `src/main.cpp`

**Step 1: Clear node_variants and collector after refine**

After the refine phase (after `progress.end_phase(...)` for refine), add:

```cpp
    // Free Pass 2 output and collector — no longer needed after refinement
    node_variants.clear();
    node_variants.shrink_to_fit();
    {
        // Move collector into a temporary that destructs immediately
        autoschema::Collector tmp = std::move(collector);
    }
```

Note: `node_variants` contains `TypeCluster` objects with full `ObjectObservation` copies (the data is copied into `RegisteredType` objects during refine). After refine, neither `node_variants` nor `collector` is accessed again — the registry holds all needed data.

**Step 2: Run all tests**

Run: `cmake --build build && ctest --test-dir build -LE slow --output-on-failure`
Expected: All tests pass.

**Step 3: Commit**

```bash
git add src/main.cpp
git commit -m "perf: free collector and variant data immediately after refinement"
```

---

### Task 9: Run full test suite and verify identical output

**Files:** (none — verification only)

**Step 1: Run full test suite including slow tests**

Run: `cmake --build build && ctest --test-dir build --output-on-failure`
Expected: All tests pass (427 existing + new tests).

**Step 2: Verify output is byte-for-byte identical**

Run the tool on a test fixture and compare output before and after:

```bash
./build/autoschema test_data/design_doc_example.ndjson 2>/dev/null > /tmp/rp1_output.json
# Compare against the golden expected file
diff <(cat test_data/expected/design_doc_example.expected.json | python3 -m json.tool --sort-keys) <(cat /tmp/rp1_output.json | python3 -m json.tool --sort-keys)
```
Expected: No differences.

**Step 3: Verify progress output includes read and total**

```bash
./build/autoschema test_data/design_doc_example.ndjson > /dev/null
```
Expected stderr output includes lines like:
```
[read      ] 0.0 MB (0.00s)
[parse     ] 4 records (0.00s)
[collect   ] done (0.00s)
[cluster   ] done (0.00s)
[refine    ] 2 types (0.00s)
[stats     ] done (0.00s)
[serialize ] done (0.00s)
[total     ] 0.00s
```

**Step 4: Verify quiet mode suppresses everything**

```bash
./build/autoschema -q test_data/design_doc_example.ndjson > /dev/null 2> /tmp/rp1_stderr.txt
wc -c /tmp/rp1_stderr.txt
```
Expected: 0 bytes.

---

### Task 10: Final commit with all tasks complete

**Files:**
- (all changes already committed in previous tasks)

This task is a checkpoint — verify the git log shows clean, incremental commits.

Run: `git log --oneline -10`

---

## Completion Checklist

- [ ] `Progress::total_elapsed()` returns positive wall-clock seconds
- [ ] `Progress::print_total()` prints `[total]` line to stderr (suppressed by quiet)
- [ ] `[read]` phase progress line appears before parsing
- [ ] File size reported in MB for file inputs
- [ ] `content` cleared after parse
- [ ] `result.records` cleared after collect (size/format saved first)
- [ ] `node_variants` cleared after refine
- [ ] `collector` destroyed after refine
- [ ] All 427+ tests pass
- [ ] Output is byte-for-byte identical for all test inputs
- [ ] `--quiet` suppresses all progress including read and total
- [ ] Progress output order: read, parse, collect, cluster, refine, stats, serialize, total
