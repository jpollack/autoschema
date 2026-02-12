# autoschema: Development Status

## Phase

REVIEW

## Current Milestone

3: Pass 1: Recursive Data Collection

## Progress

All 13 tasks complete. 88 tests (46 previous + 42 new), all passing.

Deviations from plan:
- Added `field_children_mut()` accessor to CollectionNode to fix const-correctness issue when marking absent fields in Collector::walk.
- Fixed Collector to skip `get_element_child()` for empty arrays (plan didn't guard against empty array creating phantom child).
- Added `<cassert>` and debug asserts to `element_child()` / `element_child_mut()` per code review.
- Removed unused `<vector>` include from context_path.h per code review.

## Completed Milestones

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
