# autoschema: Development Status

## Phase

REVIEW

## Current Milestone

5: Pass 3: Contextual Refinement

## Progress

All 9 tasks complete. 31 new tests (174 total), all passing. Components: TypeEquivalence (Jaccard > 0.9 + discriminator match), TypeRegistry (flat array with sequential indices, field_type_refs), Refiner (pairwise cross-context merging, structural relationship detection via collection tree walk). Code review: addressed uninitialized RegisteredType members and replaced throwing at() with assert + operator[]. Minor notes: O(n^2) pairwise is fine for expected cluster counts, TypeCluster copies could be optimized later.

## Completed Milestones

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
- No recursion depth limit in Collector::walk() or VariantDetector::detect_recursive() — pathological deeply-nested JSON could cause stack overflow. Consider adding a depth guard in a robustness milestone.
- Agglomerative clustering uses union-based linkage: merged cluster field-set unions grow monotonically. With the 0.8 default threshold, chain-merging is unlikely, but be aware of this behavior when tuning thresholds.
- `partition_by_field` copies full ObjectObservation vectors. For very large datasets with many candidate discriminator fields, consider an index-based approach for performance.
