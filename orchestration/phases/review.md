# Phase: review

## Goal

Validate the completed milestone: all tests pass, performance budget holds,
output is correct, code quality is acceptable.

## Skills

Invoke `verification-before-completion` before making any success claims. Run
verification commands and confirm their output — evidence before assertions.

## Steps

1. Build and run the full test suite:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build && ctest --test-dir build --output-on-failure
   ```
   Record the test count and any failures.

2. If tests fail: record failures in `state.review.failures` and transition
   to `fix`. Do not attempt to fix anything in this phase — review only observes.

3. If tests pass, run the performance check:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build && taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null
   ```
   Record timing in `state.review.performance_ms`. If total exceeds 2000ms,
   record as a failure and transition to `fix`.

4. If everything passes:
   - Update `CLAUDE.md` with any new CLI flags, conventions, or architecture
     changes from this milestone.
   - Merge the feature branch into master and delete the feature branch:
     ```bash
     git checkout master && git merge FR-{N}-{short-name} --no-edit && git branch -d FR-{N}-{short-name}
     ```
   - Mark milestone complete.

## Transition

**If failures found:**
- Set `phase` to `"fix"`
- Populate `state.review.failures` with descriptions of what failed
- Increment `iteration`
- Append to `history`

**If all checks pass:**
- Merge feature branch into master and delete the feature branch (see step 4)
- Add `current_milestone` to `milestones_complete`
- Increment `current_milestone`
- If `current_milestone > total_milestones`: set `phase` to `"all_complete"`
- Otherwise: set `phase` to `"plan"`
- Clear `state.review` fields
- Clear `state.implement.plan_file`
- Increment `iteration`
- Append to `history` with test count, performance numbers, and milestone summary

## Done When

Either: all checks pass and milestone is marked complete, or failures are
recorded and phase transitions to fix.
