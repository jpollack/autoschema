# autoschema

Command-line tool that analyzes unknown JSON/NDJSON data and produces a comprehensive, machine-readable description of its structure, types, value characteristics, and object variants.

## CPU Core Allocation

This is a 6-core/12-thread i7-10750H. Cores are allocated as follows:

| Cores | Purpose |
|-------|---------|
| 0,1,2,6,7,8 | Agent work: builds, tests, autoschema runs, and all other CPU-intensive processes |
| 5,11 | Benchmarking only (isolated for stable measurements) |
| 3,4,9,10 | Reserved for host — do not pin work here |

**All CPU-intensive commands must be pinned with `taskset -c 0,1,2,6,7,8`:**

```bash
taskset -c 0,1,2,6,7,8 cmake --build build
taskset -c 0,1,2,6,7,8 ctest --test-dir build --output-on-failure
taskset -c 0,1,2,6,7,8 ./build/autoschema input.json
```

## Build Commands

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug
taskset -c 0,1,2,6,7,8 cmake --build build
taskset -c 0,1,2,6,7,8 ctest --test-dir build --output-on-failure
```

Binary: `./build/autoschema`
Tests: `./build/tests/autoschema_tests`

## Architecture

Four-pass analysis pipeline: Collect → Cluster → Refine → Profile. C++20, no exceptions. simdjson for fast input parsing with nlohmann/json lenient fallback. String interning (uint32_t IDs) for all field names. Bit-vector Jaccard for clustering. Parallel per-type statistics via std::async. NumericFormatDetector for epoch/percentage/port semantic range detection. Reservoir sampling (size 1000) for approximate percentiles (p50/p95/p99). Multi-file input combines multiple files into a single analysis. JSON-in-string recursion parses embedded JSON into $json child nodes.

## Code Conventions

- **No exceptions.** Functions return `int` (0 = success) or `bool` (true = success). Output via reference parameters. Use nlohmann/json no-throw APIs: `json::parse(input, nullptr, false)`, `json::accept(input)`.
- **C++20 without dogma.** Use modern features when they earn their place. Plain pointers, bools, and integers are fine.
- **Test files mirror source files:** `src/parser/format_detector.cpp` → `tests/parser/format_detector_test.cpp`
- **Test data fixtures** live in `test_data/`.

## Dependencies (via CMake FetchContent)

- nlohmann/json v3.11.3
- simdjson v3.12.2
- GoogleTest v1.14.0
- CLI11 v2.4.1

## Project Structure

```
src/           — Source files
include/       — Public headers (include/autoschema/)
tests/         — GoogleTest test files
test_data/     — Test fixtures
docs/plans/    — Milestone plans and master project plan
docs/status.md — Current development status and phase
```

## Benchmarking

Benchmarks use the isolated cores 5,11 (see CPU Core Allocation above). Do not run builds or tests on these cores.

```bash
taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
benchmarks/run_benchmarks.sh              # uses taskset automatically
```

The benchmark script pins to cores 5,11 by default (override with `BENCH_CORES`). Always use a Release build for meaningful comparisons.

## Plan Execution

When executing implementation plans (superpowers:executing-plans), execute ALL tasks in a single session without pausing between tasks. Do not batch or stop for feedback mid-plan. Report once at the end when everything is done.

## CLI Flags

- `-o, --output FILE` — Write schema output to file instead of stdout
- `--timing` — Print per-phase timing to stderr
- `--compact` — Minified JSON output
- `-q, --quiet` — Suppress progress output on stderr
- `--output-format {autoschema,json-schema}` — Output format selection
- `--max-string-length N` — Truncate string values during collection
- `--max-string-values N` — Limit stored unique string values per field
- `--min-distinctness N` — Discriminator minimum distinctness threshold
- `--max-cardinality N` — Discriminator maximum cardinality threshold
- `--sample N` — Analyze only the first N records
- `--sample-rate R` — Probabilistic sampling rate (0.0-1.0, deterministic seed)
- `--recurse-json-strings` — Parse JSON embedded in string values into $json child nodes
- `--type-filter PREFIX` — Only output types whose context path starts with PREFIX
- `--fields f1,f2,...` — Only include named fields in output
- `--min-records N` — Omit types with count below N
- `--quality-annotations` — Include data quality annotations (field roles, empty string rate, outliers, sparsity)

## Key Documents

- `docs/plans/2026-02-11-autoschema-design.md` — Design specification
- `docs/plans/2026-02-11-master-project-plan.md` — Original project plan (9 milestones)
- `docs/plans/2026-02-14-performance-optimization-plan.md` — Performance optimization plan (6 milestones)
- `docs/status.md` — Development history (29 milestones complete)
