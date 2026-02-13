# autoschema: Development Status

## Phase

COMPLETE

## Master Plan

docs/plans/2026-02-12-dx-performance-plan.md

## Current Milestone

DX-4: Memory Lifecycle & Cleanup

## Progress

All 4 DX milestones complete. 427 tests pass, 0 failures.

## Completed Milestones

DX-4: Memory Lifecycle & Cleanup — Added `TypeRegistry::clear_objects()` to free ObjectObservation memory after Pass 4 statistics, called in main.cpp before serialization. Removed dead `type_name()` method (40 lines) and `used_names` variable from JsonSchemaSerializer. Labeled `HundredThousandRecords` test as "slow" via CMake `TEST_INCLUDE_FILES` — `ctest -LE slow` runs 426 tests in ~12.5s vs ~40s with slow test. 1 new test (ClearObjectsEmptiesAllObjectVectors), 427 tests total, all passing. Code review: 0 critical, 0 important. Minor note: `shrink_to_fit()` is non-binding per C++ standard but works on all mainstream implementations. Tasks 1-2 combined into single commit (beneficial — avoids broken intermediate state). Zero deviations from plan. Branch: `milestone-DX-1-progress-indicator` (continued).

DX-3: Hand-Roll Remaining Format Matchers — Replaced last 4 `std::regex` uses (ipv6, time, uri, duration) with hand-rolled O(n) character-by-character parsers. Removed `#include <regex>` entirely — zero regex usage in src/. 24 new edge-case tests, 426 tests total, all passing. Code review: 0 critical, 0 important. Minor notes: duplicated fractional-seconds/timezone parsing between is_datetime and is_time (acceptable, keeps each matcher self-contained), no semantic range validation (by design, matches original regex), duration try_component lambda captures by reference (pragmatic, correct). Zero deviations from plan. Branch: `milestone-DX-1-progress-indicator` (continued).

DX-2: Statistics Memory Optimization — Replaced double string storage in statistics.cpp with single `std::map<std::string, size_t> string_counts` counting map. Changed `CardinalityClassifier::classify()` from `const std::set<std::string>&` to `size_t unique_count`. Format detection now receives only unique string keys (not all values). Value distribution computed directly from counting map (no re-counting loop). Sample values use `reserve()`. Removed `<set>` and `<string>` includes from cardinality_classifier.h. 2 new tests (CountBasedClassify + FormatDetection_RepeatedUUIDs), 402 tests total, all passing. Code review: 0 critical, 0 important. No deviations from plan. Branch: `milestone-DX-1-progress-indicator` (continued).

DX-1: Progress Indicator — Header-only Progress class in src/progress.h writes phase-by-phase progress to stderr via fprintf. 6 phases instrumented (parse, collect, cluster, refine, stats, serialize). Parse phase shows record count, refine phase shows type count. --quiet/-q CLI flag suppresses all progress output. 8 new tests (1 ConfigTest + 4 ProgressTest + 3 E2E), 400 tests total, all passing. Code review: 0 critical, 0 important. Minor notes: capture_stderr test helper uses dup2 (plan deviation — more portable), phase_start_ default-initialized to epoch (harmless since start_phase always called before end_phase), start_phase without end_phase on error is intentional (no misleading "done" on failure). Branch: `milestone-DX-1-progress-indicator`.

QP-5: Single-Pass Statistics & Context Splitting — Merged 6 separate passes over type.objects in compute_field_stats() into a single loop with local accumulators and post-loop processing. Implemented context-based type splitting in Refiner: ObjectObservation gains source_context field set during collection, split_by_context() groups objects by parent context and splits when numeric mean ratio >5x, string Jaccard <0.3, or mixed-sign means. Minimum 3 objects per group required. 4 new tests (StatisticsSinglePassTest::AllFieldTypes_IdenticalOutput, 3 ContextSplittingTest cases). 392 tests total, all passing. Code review: 0 critical, 0 important after fixes. Fixed: added mixed-sign mean divergence detection. Minor notes: source_context uses std::string instead of ContextPath (deliberate simplification), context assignment during splitting uses prefix matching (may assign all contexts to all split types when source_context is "root"), has_numbers flag slightly redundant with group_means.size() check. Branch: `milestone-1-array-element-type-refs` (continued).

QP-4: Hand-Rolled Format Matchers — 5 hand-rolled matchers (is_uuid, is_email, is_ipv4, is_datetime, is_date) replace std::regex for UUID, email, IPv4, date-time, and date formats. are_digits() helper shared by is_datetime and is_date. std::regex retained for ipv6, time, duration, uri. 37 new edge-case tests (388 total). Zero behavior changes vs regex. Code review: 0 critical, 0 important (2 pre-existing behavioral notes: email accepts domain labels starting/ending with hyphens and consecutive dots, matching original regex). Minor: renamed is_*_hand_rolled to is_* for naming consistency, are_digits could use string_view, datetime/IPv4 don't validate value ranges (matches regex behavior). Deviations from plan: combined test+implementation commits; naming simplified from plan's *_hand_rolled convention. Branch: `milestone-1-array-element-type-refs` (continued).

QP-3: Order-Independent Type Merging — Replaced greedy forward-pass pairwise merge in Refiner::refine() with union-find (path splitting, all-pairs cross-context comparison). 2 new tests (TransitiveEquivalence_UnionFind, OrderIndependence_ShuffledInput). 351 tests passing, 0 failures. No E2E golden file changes needed. Code review: 0 critical. Fixed: replaced std::function recursive find with iterative path-splitting find (removed heap allocation overhead), updated stale learnings entry referencing greedy algorithm. Minor notes: no union-by-rank (irrelevant at current scale), O(N²) comparison same as before (improvement is correctness not performance), std::map for root_to_group provides deterministic ordering. Branch: `milestone-1-array-element-type-refs` (continued).

QP-2: Value-Refined Cluster Confidence — Added confidence_is_set flag to TypeCluster, set it in refine_by_values() after splitting, added skip guard in variant_detector.cpp confidence loop. New test ValueRefinedSubClustersHaveHighConfidence uses 3-group scenario (2 similar groups + 1 dissimilar) to trigger value refinement path without discriminator detection. 349 tests pass. Code review: 0 critical, 0 important. Minor notes: confidence_is_set not propagated through Refiner merge to RegisteredType (not needed now since numeric result is correct), plan checklist items not checked off (cosmetic). Deviation from plan: test redesigned to use 3-group scenario instead of 2-group (plan's original test data triggered discriminator detection, not value refinement). Branch: `milestone-1-array-element-type-refs` (continued).

QP-1: Array Element Type References — Added array_element_type_refs to RegisteredType, Refiner detection of array-of-objects patterns, StatisticsComputer resolution of element_type "object" to type index (including polymorphic case), JSON Schema $ref/$anyOf emission for array items, 4 E2E golden file updates, integration test, frequency distribution fix for polymorphic arrays. Review: 0 critical issues. Fixed: fallback to {"type":"object"} on failed type_names lookup in JSON Schema serializer, added documentation comments for equal-split frequency approximation. Minor notes: unused variable `used_names` and unused `type_name` method in json_schema_serializer (pre-existing). 348 tests, all passing. Branch: `milestone-1-array-element-type-refs`.

9: Edge Cases, Robustness & Polish — Recursion depth limit (default 64, configurable) in Collector, VariantDetector, and Refiner. Always-empty arrays produce element_type "unknown". Always-null fields produce type "null". Empty objects handled as valid type with zero fields. Clustering confidence indicator (1.0 for discriminator, Jaccard distance-based for field-set clustering) propagated through TypeCluster → RegisteredType → serialized output (omitted when 1.0). 7 new E2E tests (empty objects, always-empty arrays, always-null field, single-record stats, deep recursive, messy JSONC, 100K performance). 300 tests total, all passing (up from 259). Final review: 0 critical issues. Fixed: Refiner depth limit changed from hardcoded 64 to configurable member for consistency. Noted: value-refined sub-clusters may get lower confidence than ideal (design tradeoff), no CLI flag for --max-depth (default 64 is sufficient). Branch: `milestone-3-recursive-data-collection` (continued).

8: CLI, Configuration & End-to-End Testing — AnalysisConfig struct, configurable CardinalityClassifier threshold, StatisticsComputer cardinality/sample_count threading, CLI11 rewrite of main.cpp (--version, --help, --jaccard-threshold, --cardinality-threshold, --sample-count, --compact, stdin/file), 10 CLI smoke tests, E2E golden-file test infrastructure with 15 E2E tests (11 golden-file + 4 CLI), 10K-record large input stress test. 259 tests total, all passing. Code review: no critical issues. Minor notes: E2E test helper suppresses stderr (reduces debuggability on failure), large input test cleans up temp file before assertions, VersionFlag test doesn't check exit code, stdin path lacks E2E coverage. Branch: `milestone-3-recursive-data-collection` (continued).

7: Output Serialization — Serializer class with serialize(), serialize_field(), serialize_type_ref(). 22 new tests (17 unit + 5 integration), 257 total, all passing. Full 4-pass pipeline wired in main.cpp producing JSON output to stdout. Smoke tests updated for JSON output. Review fixes: added missing count, min_length, max_length fields to serialization (design doc mandates these but plan omitted them); integer min/max now serialize as int64_t when is_integer is true (matching design doc example format); added return-code assertions to integration test run_pipeline helper. Minor review notes: mixed-types test doesn't verify second entry's frequency, some string stats unit tests don't assert min_length/max_length explicitly (covered by integration tests), nlohmann/json alphabetical key ordering differs from design doc example (cosmetic). Branch: `milestone-3-recursive-data-collection` (continued).

6: Pass 4: Statistics & Format Detection — FieldDescriptor data structure, StringFormatDetector (10 formats with regex, priority ordering, early elimination), CardinalityClassifier (empty/constant/categorical/unique/freeform), StatisticsComputer (Pass 4 driver: presence rate, type frequencies, string/number/boolean/array stats, format detection, cardinality, JSON-in-string detection, integer refinement). 59 new tests (234 total), all passing. Integration tests exercise full 4-pass pipeline with design doc example data. Code review fixes: added `registry_mut()` to Refiner (eliminated const_cast), stored cardinality in FieldDescriptor, guarded is_integer with `std::isfinite()`. Minor items noted: IPv6 regex only matches full-form addresses, `<regex>` perf on large datasets, multiple passes over objects in compute_field_stats. Branch: `milestone-3-recursive-data-collection` (continued).

5: Pass 3: Contextual Refinement — TypeEquivalence (Jaccard > 0.9 + discriminator field-name match), TypeRegistry (flat array with sequential indices, field_type_refs), Refiner (pairwise cross-context merging, structural relationship detection via collection tree walk). 31 new tests (174 total), all passing. Code review: no critical issues; documented known limitations (greedy pairwise order-dependence, context-based splitting deferred). Renamed misleading test. Branch: `milestone-3-recursive-data-collection` (continued).

4: Pass 2: Variant Detection — TypeCluster/Discriminator data structures, Jaccard similarity and agglomerative clustering with hash-group deduplication, discriminator detection (95% presence, string values, 2-50 cardinality, partition distinctness), value-based cluster refinement, VariantDetector driver with detect_variants() and recursive detect_all(). 55 new tests (143 total), all passing. Code review: clean — no critical or important issues, removed unused include. Branch: `milestone-3-recursive-data-collection` (continued).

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
- Recursion depth limit (default 64) added in Milestone 9 to Collector::walk(), VariantDetector::detect_recursive(), and Refiner::detect_structural_refs(). Uses `depth >= max_depth` guard (not `depth > max_depth`) so max_depth=N allows depths 0 through N-1. All three components use configurable members.
- Agglomerative clustering uses union-based linkage: merged cluster field-set unions grow monotonically. With the 0.8 default threshold, chain-merging is unlikely, but be aware of this behavior when tuning thresholds.
- `partition_by_field` copies full ObjectObservation vectors. For very large datasets with many candidate discriminator fields, consider an index-based approach for performance.
- Refiner uses union-find with path splitting for order-independent transitive equivalence class merging. The all-pairs comparison is O(N²) where N is total clusters — fine for realistic schema sizes (tens to low hundreds of types).
- Context-based type splitting (design doc Section 4) implemented in QP-5. Splits types when objects from different parent contexts show divergent value distributions (numeric mean ratio >5x or string Jaccard <0.3). Minimum 3 objects per group required to avoid false splits.
- Array-of-objects field references now captured in `array_element_type_refs` (Milestone 1 quality plan). Direct object-valued fields remain in `field_type_refs`.
- IPv6 regex only matches full 8-group addresses; abbreviated forms (::1, fe80::1) are not detected. Acceptable for now; a dedicated parser function would be needed for full support.
- All 10 format matchers now use hand-rolled O(n) character-by-character parsers (QP-4 for uuid, email, ipv4, date-time, date; DX-3 for ipv6, time, duration, uri). `#include <regex>` fully removed from `string_format_detector.cpp`. The `is_time()` and `is_datetime()` share identical fractional-seconds/timezone parsing logic (27 lines duplicated) — acceptable trade-off for keeping each matcher self-contained.
- `compute_field_stats` now uses a single pass over `type.objects` (merged from 6 separate passes in QP-5). All accumulators run in one loop for better cache locality.
- nlohmann/json default `json` type sorts object keys alphabetically. Use `nlohmann::ordered_json` if insertion-order output is needed for human readability (cosmetic, no functional impact).
- E2E golden-file tests are fragile to pipeline output changes — all 11 tests break simultaneously on any stat computation change. Consider adding a golden-file regeneration script.
- E2E test boilerplate is repetitive — parameterized tests (TEST_P) would reduce duplication. Acceptable for now with 11 tests.
- Value-refined sub-clusters now get confidence=1.0 via the `confidence_is_set` flag (fixed in QP-2). The flag is not propagated to RegisteredType since the numeric value is preserved correctly through the Refiner merge.
- No CLI flag for --max-depth; the default of 64 is sufficient for all realistic use cases. Add if user demand arises.
- Polymorphic array element type frequencies use an equal-split approximation (total object count / number of registered types). Actual per-type counts would require re-examining each array element against its discriminator, which is deferred.
- JSON Schema serializer dead code (`used_names` variable and `type_name` method) cleaned up in DX-4.
- Hand-rolled email matcher accepts domain labels starting/ending with hyphens and consecutive dots in local/domain parts. This matches the original regex behavior. A stricter RFC 5321/5322-compliant validator would reject these, but for schema inference purposes this permissiveness is acceptable.
- Hand-rolled datetime and IPv4 matchers validate structure but not value ranges (e.g., month 99 or hour 99 are accepted). This matches the original regex behavior and is appropriate for format detection (not value validation).
- Context splitting assigns contexts to split types via prefix matching (source_context is a prefix of the type's context path). When source_context is shared across groups (e.g., all groups come from "root"), all split types may get all original contexts. This is cosmetic — the split itself is correct, only the context annotations may be broader than ideal.
- CTest `PASS_REGULAR_EXPRESSION` matches against combined stdout+stderr. Existing smoke tests are unaffected by progress output on stderr because the regex patterns match content that appears in the output regardless. The E2E test helper `run_autoschema()` already uses `2>/dev/null` to suppress stderr.
- `dup2(fd, STDERR_FILENO)` is more portable than reassigning the `stderr` FILE pointer for capturing stderr in tests. The `stderr` global may not be a simple assignable lvalue on all platforms.
- String statistics in `compute_field_stats` now use a single `std::map<std::string, size_t>` counting map instead of separate `std::vector<std::string>` + `std::set<std::string>`. The map serves as accumulator, unique counter, value distribution source, and sample source. Format detection receives only unique keys (if all unique values match a format, duplicates trivially do too).
- `CardinalityClassifier::classify()` now accepts `size_t unique_count` instead of `const std::set<std::string>&`. The function never inspected actual string values — only used `.size()`.
- `TypeRegistry::clear_objects()` frees all ObjectObservation vectors after Pass 4 statistics. Serializers (both autoschema and json-schema) never access `.objects` — verified by grep. The `clear()` + `shrink_to_fit()` idiom releases memory (not just logically empties); `shrink_to_fit()` is non-binding per standard but works on libstdc++/libc++/MSVC STL.
- CMake `TEST_INCLUDE_FILES` directory property is the correct mechanism for labeling tests discovered by `gtest_discover_tests` (which runs at CTest time, not CMake configure time). The included script runs after test discovery, so test names are available for `set_tests_properties`.
- `ctest -LE slow` excludes labeled tests. Useful for fast iteration (~12.5s vs ~40s).
