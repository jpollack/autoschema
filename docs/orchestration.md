# autoschema: Development Orchestration

How to build this project across many Claude Code sessions.

> **Note:** The original orchestration (phases 1-29) used `docs/status.md` as
> the state machine driver. The feature roadmap (FR-1 through FR-8) uses the
> improved orchestration infrastructure in `orchestration/`. See below for both.

---

## Feature Roadmap Orchestration (Current)

```bash
./orchestration/turn.sh           # one turn
./orchestration/run.sh            # loop until done
```

Each invocation reads `orchestration/state.json`, dispatches to the active phase
file in `orchestration/phases/`, executes one step, commits, and exits.

The state machine:

```
PLAN ──> IMPLEMENT ──> REVIEW ──> PLAN (next milestone)
                         │
                         ↓ (failures found)
                        FIX ──> REVIEW (loop, max 4)
                    │              │
                    └──────────────┘  (if review finds failures)
                    │
                    └─── (stays in IMPLEMENT if tasks remain)
```

You can also run interactively (`cat orchestrate.prompt | claude`) if you want to watch and intervene.

---

## The Cycle

Each milestone follows a three-phase cycle: **Plan, Implement, Review.**

```
┌─────────────────────────────────────────────────────┐
│                   PER MILESTONE                     │
│                                                     │
│   ┌─────────┐    ┌───────────┐    ┌──────────┐     │
│   │  PLAN   │───>│ IMPLEMENT │───>│  REVIEW  │     │
│   └─────────┘    └───────────┘    └──────────┘     │
│                                         │           │
│                                         v           │
│                              ┌──────────────────┐   │
│                              │ Update status.md │   │
│                              │ Update CLAUDE.md │   │
│                              │ Update MPP if    │   │
│                              │   needed         │   │
│                              └──────────────────┘   │
└─────────────────────────────────────────────────────┘
```

### Phase 1: Plan (dedicated session)

1. Read `CLAUDE.md` (happens automatically).
2. Read `docs/status.md` for current state, known bugs, learnings.
3. Read the master project plan's section for the upcoming milestone.
4. Read any relevant source code that already exists (interfaces from the previous milestone).
5. Produce a detailed milestone plan in `docs/plans/` with TDD-level steps — specific files, specific test cases, specific code, specific commands.
6. Commit the plan.

Planning and implementation happen in **separate sessions**. This is deliberate: the planning session focuses entirely on reading, understanding, and designing. It has full context window to work with. The implementation session starts fresh with just the plan and `CLAUDE.md`.

### Phase 2: Implement (one or more sessions)

1. Read `CLAUDE.md` (automatic).
2. Open the detailed milestone plan.
3. Work through tasks sequentially. Each task is small (a test, a function, a commit).
4. If a task is blocked or the plan turns out to be wrong, stop and note the problem in `docs/status.md`. Either fix it inline if trivial, or end the session and re-plan.
5. Commit at every natural boundary (test passes, component complete, etc.).
6. If the milestone is too large for one session, stop at a clean commit boundary and note progress in `docs/status.md`.

### Phase 3: Review (end of implementation session)

1. Run all tests. Record the result.
2. Update `docs/status.md`:
   - Mark milestone as complete (or note partial progress).
   - Record any bugs discovered.
   - Record any decisions that differed from the plan and why.
   - Record learnings that affect future milestones.
3. Update `CLAUDE.md` if new build commands, conventions, or architecture info should be persistent.
4. If learnings affect the master project plan (e.g., "the interface between Pass 2 and Pass 3 needs to change"), update the master plan.
5. Commit all status/doc updates.

---

## Why This Approach

**Why not plan everything up front?**

Plans for later milestones will be wrong. Milestone 1 teaches us things about the build system. Milestone 2 teaches us things about nlohmann/json's quirks. Milestone 4's clustering algorithm may reveal that the data structures from Milestone 3 need adjustment. Just-in-time planning means each plan is informed by reality.

**Why not skip planning and just implement?**

Claude Code sessions have finite context. A planning session reads the design doc, the research, and existing code, then distills that into a focused plan. The implementation session can then work from the plan without needing all that context. This division of labor is more efficient and produces better results than trying to hold everything in one session.

**Why separate sessions for planning and implementation?**

Context window management. A planning session needs to read broadly (design doc, research, existing code, status). An implementation session needs to read deeply (the plan, the specific files being modified). Mixing these burns context on information that isn't needed for the current activity.

**Why update status and CLAUDE.md after every milestone?**

These files are the continuity mechanism between sessions. `CLAUDE.md` is read automatically — it's how future sessions know about build commands, conventions, and architecture without re-discovering them. `docs/status.md` is how future sessions know what's done, what's broken, and what was learned.

---

## File Roles

| File | Purpose | When Updated |
|------|---------|--------------|
| `CLAUDE.md` | Build commands, code style, architecture, project conventions. Read automatically by Claude Code. | After each milestone (add new build targets, conventions discovered, etc.) |
| `docs/status.md` | Progress tracker: current milestone, done/not-done, bugs, decisions, learnings. | End of every session. |
| `docs/plans/2026-02-11-master-project-plan.md` | High-level milestone definitions, interfaces, deliverables. | When learnings require scope/interface changes. |
| `docs/plans/<milestone-plan>.md` | Detailed TDD plan for a single milestone. | Created before implementation starts. Not updated during implementation (too noisy). Discrepancies noted in status.md. |

---

## Starting a New Session

Every session should begin the same way regardless of whether it's for planning or implementation:

1. Claude Code loads `CLAUDE.md` automatically.
2. Read `docs/status.md` to understand current state.
3. Determine what phase we're in (planning the next milestone, implementing, or reviewing).
4. Proceed accordingly.

If you're unsure what to do next, `docs/status.md` will tell you. It should always have a clear "Next step" entry.

---

## Handling Problems

**Plan is wrong during implementation:**
If a task in the plan doesn't work as written (wrong API, wrong assumption, missing dependency), fix it inline if the fix is small and obvious. If it's a significant deviation, note it in `docs/status.md` and either continue with the corrected approach or stop and re-plan.

**Bug discovered in a previous milestone:**
Add it to `docs/status.md` under "Known Bugs." If it blocks the current milestone, fix it first and note the fix. If it doesn't block, leave it for later.

**Milestone is too large:**
If implementation is taking more than one session, that's fine. Stop at a clean commit, update `docs/status.md` with exactly what's done and what remains, and pick up next session.

**Architecture needs to change:**
Update the master project plan. Note the change and rationale in `docs/status.md`. If the change affects future milestones, note which ones need re-scoping.

---

## Summary

The key insight is that **documents are the memory between sessions**. Claude Code doesn't remember previous sessions, but it reads `CLAUDE.md` and can be pointed at `docs/status.md`. These two files, kept accurate, give every session enough context to pick up where the last one left off.

Plans are made just-in-time because early plans are always wrong in the details. The master project plan provides direction; detailed plans provide precision. The review step captures what was learned so it feeds forward into the next cycle.
