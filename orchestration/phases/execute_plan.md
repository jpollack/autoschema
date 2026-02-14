# Phase: execute_plan

## Goal

Mechanically execute the current step of an active sub-plan. Plans are created
by other phases when they need multiple heterogeneous turns to accomplish work
that doesn't fit normal phase processing.

Your job is tactical execution. The phase that created the plan made the
strategic decisions — follow the plan's instructions faithfully.

## Steps

1. Read `orchestration/state.json` to get `state.plan`.
2. Read the plan file at `state.plan.file`.
3. Locate the section for step `state.plan.step_index` (0-indexed).
4. Execute that step's instructions exactly as written. The step specifies:
   - **Goal**: what this step accomplishes
   - **Reads / Writes**: file dependencies and outputs
   - **Tools**: what subagents to launch, which approach
   - **Detailed instructions**: the actual work to do
   - **Done when**: completion criteria
5. Write results to the locations specified by the step.

## Transition

Update `orchestration/state.json`:
- `plan.step_index` += 1
- `iteration` += 1
- **If `plan.step_index >= plan.total_steps`** (plan complete):
  - Set `phase` to `plan.on_complete.phase`
  - Apply any additional state updates in `plan.on_complete`
  - Set `plan` to `null`
- Append to `history`:
  ```json
  {"phase": "execute_plan", "plan_step": N, "plan_file": "...", "result": "..."}
  ```

## Plan File Format

Plan files live in `orchestration/plans/` and follow this structure:

```markdown
# Plan: {Descriptive Name}

**Created by**: {phase} (iteration {N})
**Reason**: {Why this plan was created}
**On complete**: transition to {phase}

## Step 0: {Title}

**Goal**: {What this step accomplishes}
**Reads**: {Files to read, full paths}
**Writes**: {Files to write, full paths}
**Tools**: {e.g., "Parallel subagents" or "Direct implementation"}

{Detailed, self-contained instructions. The executing agent should be able to
complete this step with no knowledge beyond what's here and in CLAUDE.md.}

**Done when**: {Concrete, verifiable criteria}

## Step 1: {Title}
...
```

## Guidelines

- Execute EXACTLY the current step. Do not skip ahead or combine steps.
- For complex steps, invoke `executing-plans` for verification checkpoints.
- If a step fails, diagnose and attempt a fix. Record what happened in history.
- Each step must produce a concrete artifact — a file, a test, a code change.
