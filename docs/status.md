# autoschema: Development Status

## Phase

REVIEW

## Current Milestone

4: Pass 2: Variant Detection

## Progress

All 9 tasks complete. 143 tests (55 new), all passing. Implementation includes:
- TypeCluster/Discriminator data structures
- Jaccard similarity and clustering with deduplication optimization
- Discriminator detection (95% presence, string values, 2-50 cardinality, partition distinctness)
- Value-based cluster refinement
- VariantDetector driver with detect_variants() and recursive detect_all()
- Integration tests with design doc example, nested orders, mixed-type events, and 1000-object performance tests
- Edge case tests for identical objects, empty objects, many small clusters, custom thresholds
- Two rounds of code review fixes applied

## Completed Milestones

3: Pass 1: Recursive Data Collection — ContextPath, ScalarAccumulator, CollectionNode, and Collector for recursive JSON data walking. 42 new tests (88 total), all passing. Review fixes: made `all_integers()` self-guarding (returns false when no numbers observed), removed redundant `numeric_count()` accessor. Branch: `milestone-3-recursive-data-collection`.

2: JSON Parsing & Input Detection — File reading, format detection (NDJSON/JSON array/single object), strict-then-lenient parsing (comment stripping, trailing comma removal), BOM handling. 46 tests (43 unit + 3 smoke), all passing. Branch: `milestone-2-json-parsing`.

1: Project Foundation — Build system, directory structure, dependencies, skeleton binary, 2 passing tests. Zero deviations from plan. Branch: `milestone-1-project-foundation`.

## Known Bugs

(none)

## Decisions

- C++20, no exceptions, return codes for errors.
- nlohmann/json for parsing and serialization (no-throw APIs only).
- Google Test for testing.
- CLI11 for argument parsing.
- CMake with FetchContent for dependency management.
- Development on feature branches named `milestone-N-short-name`.

## Learnings

- Version string is hardcoded in both CMakeLists.txt and main.cpp. Consider consolidating via `configure_file()` in a future milestone.
- Smoke test regex `"autoschema version"` is loose — could tighten to include version number pattern.
- FetchContent pins exact tags (v3.11.3, v1.14.0, v2.4.1) for reproducibility — maintain this practice.
- `strip_comments` and `remove_trailing_commas` are exposed in the public header for testability. Consider moving to a `detail` namespace if the API surface becomes a concern.
- Format detector operates on raw content, so commented NDJSON initially misdetects as single_object. The lenient fallback handles this correctly (strips comments, re-detects, retries). This is by design.
- `read_stdin` is implemented but has no unit tests — testing stdin in GoogleTest is awkward. Consider adding a subprocess test in a future milestone.
- ObjectObservation stores full JSON values (duplicating memory from input records). This is by design for Pass 2 clustering. Consider optimizing to store indices into the original records vector if memory becomes a concern.
- No recursion depth limit in Collector::walk() — pathological deeply-nested JSON could cause stack overflow. Consider adding a depth guard in a robustness milestone.
