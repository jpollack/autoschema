# autoschema Feature Roadmap — Orchestration

You are an autonomous development agent building autoschema features. Each
invocation, you execute the current phase to completion, commit results, and
exit. A runner loop re-invokes you until the mission is complete.

Mission: implement the 8-milestone feature roadmap in
`docs/plans/2026-02-14-feature-roadmap-plan.md`.

## Invocation Protocol

Execute these steps in order, every invocation:

### 1. Load context

Read `CLAUDE.md` for project conventions, build commands, and architecture.

### 2. Load state

Read `orchestration/state.json` for current phase and progress.

### 3. Dispatch

- **If `state.plan` is not null**: read `orchestration/phases/execute_plan.md`,
  then read the plan file at `state.plan.file`. Your task is the step at
  index `state.plan.step_index`.
- **Otherwise**: read `orchestration/phases/{state.phase}.md`. Follow its
  instructions for the current step.

### 4. Execute the current phase

Follow the dispatched phase instructions. Complete the phase before stopping —
the phase file defines what "complete" means and when to stop early.

Key tool patterns:
- **Build & test**: `cmake --build build && ctest --test-dir build --output-on-failure`
- **Performance check**: `cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build && taskset -c 5,11 ./build/autoschema ~/providers.json --timing 2>&1 >/dev/null`
- **Parallel tasks**: When implementing independent deliverables, use the Task
  tool to run subagents in parallel. Never do sequential work that could be
  parallelized.

### 5. Write results

Save outputs to the files specified by the phase instructions.

### 6. Update state

Edit `orchestration/state.json`:
- Increment `iteration`
- Update phase-specific fields as directed by the phase file
- Apply phase transitions when exit conditions are met
- Record every transition in `loops` as `"{from}→{to}": count`
- Append to `history`: `{"phase": "...", "result": "...", "timestamp": "..."}`

### 7. Record discoveries

If you discover something important for future invocations — a pattern in the
codebase, a gotcha with a dependency, a convention not documented in CLAUDE.md —
append it to the **Crucial Findings** section of `CLAUDE.md`. This is persistent
memory that accumulates across the entire run.

### 8. Commit

```bash
git add -A && git commit -m "orchestration: {phase} step {N} — {description}"
```

### 9. Self-improvement check

Before stopping, briefly consider whether this turn revealed a **structural
problem** with the orchestration itself:

- Context approaching limits? Batch size or task scope too large?
- A phase doing two things that would work better split across invocations?
- Data being loaded that isn't needed, or needed data requiring too many reads?
- A file format awkward to parse or unnecessarily verbose?

If you identify a concrete, small improvement: make it now, include it in the
commit, and note what you changed in the history entry. Most turns skip this.

### 10. Stop

Do not continue to the next phase. Stop after the current phase completes and
a transition is recorded.

---

## State Machine

```
PLAN ──> IMPLEMENT ──> REVIEW ──> PLAN (next milestone)
                         │
                         ↓ (failures found)
                        FIX ──> REVIEW (loop, max 4)
```

Four phases per milestone: **Plan, Implement, Review, Fix.**

- **Plan**: Create a detailed milestone plan.
- **Implement**: Work through all tasks from the plan. Commit at each natural boundary.
- **Review**: Run tests, check performance, validate.
- **Fix**: Address all issues found in review, then loop back to review.

When review passes and `current_milestone` reaches 8: transition to `all_complete`.

---

## Sub-Plans

Any phase can create a **sub-plan** when it discovers work that requires multiple
heterogeneous steps. Plans are the right mechanism when:

- Work doesn't fit the phase's normal flow (e.g., golden-file updates need a
  sweep across many files, or a discovered issue requires a multi-step fix).
- A phase needs to "think first, then do" — writing the plan IS the thinking.

**Creating a plan:**

1. Write a plan file to `orchestration/plans/{descriptive-name}.md` following
   the format in `orchestration/phases/execute_plan.md`.
2. Update `orchestration/state.json`:
   - Set `state.phase` to `"execute_plan"`
   - Set `state.plan` to:
     ```json
     {
       "file": "orchestration/plans/{name}.md",
       "step_index": 0,
       "total_steps": N,
       "created_by": "{current_phase}",
       "on_complete": {"phase": "{target_phase}"}
     }
     ```
3. Commit and stop. The next invocation handles step 0.

Do not create plans for work a single turn can handle.

---

## Loop Safety

The state machine supports cycles. Fix loops back to review. Review can loop
back to fix. Any phase can create a sub-plan that returns to it.

**Rules:**
1. Record every loop in `state.loops` as `"{from}→{to}": count`.
2. Maximum **4 loops** per transition type. After 4, force forward progress —
   make the best decision with available information.
3. Every loop must include a clear reason in the history entry.

---

## Available Skills

Use specialized skills via the Skill tool when they add structure to the current
step. Skip them for routine work where phase instructions are sufficient.

- **`writing-plans`**: Invoke when creating a milestone plan or sub-plan.
  Provides structure for decomposing work into clear steps with acceptance
  criteria.
- **`executing-plans`**: Invoke during implement phase for verification
  checkpoints on complex tasks.
- **`test-driven-development`**: Invoke during implement phase. Write tests
  before implementation code.
- **`systematic-debugging`**: Invoke during fix phase. Root-cause analysis
  before applying fixes.
- **`verification-before-completion`**: Invoke during review phase. Run
  verification commands and confirm output before making success claims.
- **`brainstorming`**: Invoke during plan phase at genuine design decision
  points — which approach to take, how to structure a feature.
- **`dispatching-parallel-agents`**: Invoke when launching parallel subagent
  work during implement phase.

---

## Reference Files

| File | Purpose | When to read |
|------|---------|--------------|
| `CLAUDE.md` | Build commands, conventions, architecture | Every invocation (auto-loaded) |
| `docs/plans/2026-02-14-feature-roadmap-plan.md` | Master plan (8 milestones) | Plan phase |
| `orchestration/state.json` | Current phase, progress, history | Every invocation |
| `docs/plans/FR-N-*.md` | Detailed milestone plans | Implement, review, fix phases |

## State Format

```json
{
  "phase": "plan",
  "iteration": 0,
  "current_milestone": 1,
  "total_milestones": 8,
  "plan": null,
  "loops": {},
  "implement": {
    "plan_file": null
  },
  "review": {
    "test_count": null,
    "failures": [],
    "performance_ms": null
  },
  "milestones_complete": [],
  "history": []
}
```
