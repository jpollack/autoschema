# Phase: plan

## Goal

Create a detailed, TDD-level milestone plan for the current milestone. Planning
and implementation happen in separate invocations — this phase focuses entirely
on reading, understanding, and designing.

## Skills

Invoke `writing-plans` before writing the plan file. It provides structure for
decomposing work into steps with acceptance criteria.

At design decision points (multiple valid approaches, architectural trade-offs),
invoke `brainstorming` to explore options before committing to one.

## Steps

1. Read `docs/plans/2026-02-14-feature-roadmap-plan.md` — find the section for
   milestone `state.current_milestone`.
2. Read relevant source files — existing interfaces, serializers, format
   detectors, test files, anything the milestone will touch or depend on.
3. Read any test files that will be affected, especially golden-file E2E tests
   if the milestone changes output format.
4. Write a detailed milestone plan to `docs/plans/FR-{N}-{short-name}.md`:
   - TDD-level task breakdown (specific files, specific test cases, specific code)
   - Exact changes to each file with line numbers where possible
   - Expected output format for new fields
   - Golden-file update strategy (which files, what changes)
   - Performance budget (if applicable)
   - Each task should be small enough for one commit
5. Create a feature branch from master: `git checkout master && git checkout -b FR-{N}-{short-name}`

## Transition

Update `orchestration/state.json`:
- Set `phase` to `"implement"`
- Set `implement.plan_file` to the path of the new plan
- Increment `iteration`
- Append to `history`

Commit the plan, state update, and branch creation.

## Done When

A plan file exists in `docs/plans/` with concrete, actionable tasks that another
agent could execute without additional context beyond the plan and `CLAUDE.md`.
