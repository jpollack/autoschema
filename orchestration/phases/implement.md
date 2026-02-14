# Phase: implement

## Goal

Execute all tasks from the current milestone plan. Work through tasks
sequentially, committing at each natural boundary. Stop early only if context
is approaching its limits or the next task is large enough to benefit from a
fresh context — not after every individual task.

## Skills

- Invoke `executing-plans` for complex tasks that benefit from verification
  checkpoints.
- Invoke `test-driven-development` for each task: write the test first, then
  the implementation, then verify.
- Invoke `dispatching-parallel-agents` when multiple independent deliverables
  can be worked on simultaneously via Task tool subagents.

## Steps

1. Read the milestone plan at `state.implement.plan_file`.
2. Determine which task is next. Check what code and tests already exist to
   identify where the previous invocation left off.
3. For each task, follow TDD:
   - Write the test(s) for the task
   - Write the implementation to pass the tests
   - Run: `cmake --build build && ctest --test-dir build --output-on-failure`
   - Verify the new tests pass AND all existing tests still pass
4. Commit at each natural boundary (test passes, component complete).

## When to stop early

- **Context pressure**: If context is approaching limits, stop at a clean
  commit boundary. Keep phase as `implement` and note which tasks remain.
- **Domain shift**: If the next task involves a substantially different area
  of the codebase (different files, different subsystem) and would benefit
  from loading fresh context, stop and let the next invocation pick it up.
- **Too large for one invocation**: If the remaining work is too large to
  finish, stop at a clean commit boundary. Keep phase as `implement` and
  note progress in the history entry.
- **Plan is wrong**: If a task doesn't work as written (wrong API, wrong
  assumption), fix inline if the fix is small and obvious. Note the deviation
  in the history entry.
- **Significant deviation needed**: If the plan is fundamentally wrong for a
  task, create a sub-plan (see `orchestration/prompt.md` § Sub-Plans) that
  fixes the issue and returns to implement.

## Transition

When ALL tasks in the milestone plan are complete:
- Set `phase` to `"review"`
- Increment `iteration`
- Append to `history`

When tasks remain:
- Keep `phase` as `"implement"`
- Increment `iteration`
- Append to `history` with summary of completed tasks

## Done When

All tasks from the milestone plan have passing tests and committed code.
