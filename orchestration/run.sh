#!/usr/bin/env bash
#
# Runs the feature roadmap orchestration state machine until completion.
# Each iteration invokes turn.sh, which executes one step.
#
# Usage:
#   ./orchestration/run.sh
#
set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

iteration=0

while true; do
    iteration=$((iteration + 1))
    echo ""
    echo "============ Iteration $iteration ============"

    if ! "$SCRIPT_DIR/turn.sh"; then
        echo ""
        echo "========================================="
        echo "  State machine complete (or error)."
        echo "  Total iterations: $((iteration - 1))"
        echo "========================================="
        break
    fi
done
