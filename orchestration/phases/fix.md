# Phase: fix

## Goal

Address issues discovered during review. Each invocation fixes one issue (or a
tightly related group), then loops back to review for re-validation.

## Skills

Invoke `systematic-debugging` before applying any fix. Diagnose the root cause
first — don't guess. The skill enforces root-cause analysis before proposing
changes.

## Steps

1. Read `state.review.failures` for the list of issues to fix.
2. Pick the most critical failure (test failures before performance regressions).
3. Diagnose the root cause:
   - Read the failing test output
   - Read the relevant source code
   - Understand WHY it fails, not just WHAT fails
4. Apply the fix. Follow TDD — if the fix changes behavior, update or add tests.
5. Run the specific failing test(s) to verify the fix:
   ```bash
   cmake --build build && ctest --test-dir build --output-on-failure -R "test_name"
   ```
6. Commit the fix.

## Loop Safety

This phase loops back to review, which may loop back here. The loop counter
`"fix→review"` in `state.loops` tracks iterations. After **4 fix→review loops**
for the same milestone, force forward progress:
- Accept the current state
- Document remaining issues in `CLAUDE.md` under Known Limitations
- Transition to `plan` for the next milestone

## Transition

- Set `phase` to `"review"`
- Increment `state.loops["fix→review"]` (create if absent)
- Increment `iteration`
- Append to `history` with description of what was fixed and why

If loop limit (4) is reached:
- Set `phase` to `"plan"`
- Add `current_milestone` to `milestones_complete` (with caveat)
- Increment `current_milestone`
- Document unresolved issues
- Increment `iteration`
- Append to `history`

## Done When

The specific issue is fixed and committed. Review will re-validate everything.
