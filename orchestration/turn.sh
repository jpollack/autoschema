#!/usr/bin/env bash
#
# Executes one turn of the feature roadmap orchestration state machine.
# Reads state, prints progress, invokes Claude Code, then exits.
#
# Usage:
#   ./orchestration/turn.sh          # one turn
#   ./orchestration/run.sh           # loop until done
#
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

cd "$PROJECT_DIR"

# Read current phase and show progress
read -r phase progress <<< "$(python3 -c "
import json
s = json.load(open('orchestration/state.json'))
phase = s['phase']
ms = s.get('current_milestone', '?')
total = s.get('total_milestones', 8)
it = s.get('iteration', 0)
p = f'milestone {ms}/{total}, iteration {it}'

if phase == 'execute_plan' and s.get('plan'):
    plan = s['plan']
    si = plan.get('step_index', 0)
    ts = plan.get('total_steps', '?')
    created = plan.get('created_by', '?')
    p += f' [plan from {created}] step {si}/{ts}'
elif phase == 'implement':
    pf = s.get('implement', {}).get('plan_file', '?')
    p += f' ({pf})'
elif phase == 'fix':
    failures = s.get('review', {}).get('failures', [])
    fc = len(failures)
    p += f' ({fc} failure(s) to fix)'
elif phase == 'review':
    p += ' (validating)'

loops = s.get('loops', {})
if loops:
    loop_info = ', '.join(f'{k}:{v}' for k,v in loops.items())
    p += f' [loops: {loop_info}]'

done = s.get('milestones_complete', [])
if done:
    p += f' [done: {len(done)}/{total}]'

print(phase, p)
")"

if [ "$phase" = "all_complete" ]; then
    echo ""
    echo "========================================="
    echo "  All 8 milestones complete."
    echo "========================================="
    exit 1
fi

echo ""
echo "==========================================="
echo "  Phase: $phase — $progress"
echo "==========================================="
echo ""

# Invoke Claude Code with the orchestration prompt.
# Pin to non-host cores so builds/tests don't starve the desktop.
# claude -p --allowedTools Edit,Write,Bash,Read,Glob,Grep,Task,Skill "$(cat orchestration/prompt.md)"
taskset -c 0,1,2,6,7,8 claude -p --dangerously-skip-permissions "$(cat orchestration/prompt.md)"

echo ""
echo "--- Turn complete ---"

git log -n 1 --oneline
