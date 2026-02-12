# autoschema: Development Status

## Phase

REVIEW

## Current Milestone

2: JSON Parsing & Input Detection

## Progress

Tasks 1-9 complete. All 46 tests pass (43 unit + 3 smoke). Two code review fixes applied: (1) clear out_content on read_file error path, (2) prevent infinite loop on unterminated multi-line comments in strip_comments. No deviations from the plan.

## Completed Milestones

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
