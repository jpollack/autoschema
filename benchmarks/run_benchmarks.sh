#!/usr/bin/env bash
# Run autoschema benchmarks and report per-phase timing.
# Usage: benchmarks/run_benchmarks.sh [--compare baseline.json]
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BINARY="$PROJECT_DIR/build/autoschema"

if [ ! -x "$BINARY" ]; then
    echo "Error: $BINARY not found. Build first: cmake --build build" >&2
    exit 1
fi

COMPARE_FILE=""
if [ "${1:-}" = "--compare" ] && [ -n "${2:-}" ]; then
    COMPARE_FILE="$2"
fi

# CPU isolation: pin to unused cores for stable measurements.
# Override with BENCH_CORES env var (e.g. BENCH_CORES="4,5").
BENCH_CORES="${BENCH_CORES:-5,11}"
TASKSET="taskset -c $BENCH_CORES"
if ! command -v taskset &>/dev/null; then
    echo "Warning: taskset not found — results may be noisy without CPU isolation" >&2
    TASKSET=""
fi

# Benchmark files — skip if not present
BENCH_FILES=(
    "$HOME/providers.json"
    "$HOME/alpaca_data.json"
    "$HOME/all_scripts_raw.json"
)

echo "# autoschema Benchmark Results"
echo ""
echo "| File | Size | Records | Read | Parse | Collect | Cluster | Refine | Stats | Serialize | **Total** |"
echo "|------|------|---------|------|-------|---------|---------|--------|-------|-----------|---------:|"

RESULTS_JSON="{"

for file in "${BENCH_FILES[@]}"; do
    if [ ! -f "$file" ]; then
        echo "# Skipping $file (not found)" >&2
        continue
    fi

    name="$(basename "$file")"
    size_mb="$(du -m "$file" | cut -f1)"

    # Run with --timing, pinned to isolated cores for stable measurements
    timing_output=$($TASKSET "$BINARY" "$file" --timing 2>&1 >/dev/null || true)

    # Extract JSON timing line (last line starting with {)
    json_line=$(echo "$timing_output" | grep '^{' | tail -1)

    if [ -z "$json_line" ]; then
        echo "| $name | ${size_mb}MB | ? | — | — | — | — | — | — | — | **?** |"
        continue
    fi

    # Extract times using python (available on most systems)
    read -r records read_t parse_t collect_t cluster_t refine_t stats_t serialize_t total_t <<< $(
        python3 -c "
import json, sys
d = json.loads('''$json_line''')
p = d['phases']
def g(name):
    return p.get(name, {}).get('wall', 0)
# Count records from stderr lines
lines = '''$timing_output'''.split('\n')
recs = '?'
for l in lines:
    if 'records' in l and 'parse' in l:
        parts = l.split()
        for p2 in parts:
            if p2.isdigit():
                recs = p2
                break
print(f'{recs} {g(\"read\"):.2f} {g(\"parse\"):.2f} {g(\"collect\"):.2f} {g(\"cluster\"):.2f} {g(\"refine\"):.2f} {g(\"stats\"):.2f} {g(\"serialize\"):.2f} {d[\"total\"][\"wall\"]:.2f}')
" 2>/dev/null || echo "? 0 0 0 0 0 0 0 0"
    )

    echo "| $name | ${size_mb}MB | $records | ${read_t}s | ${parse_t}s | ${collect_t}s | ${cluster_t}s | ${refine_t}s | ${stats_t}s | ${serialize_t}s | **${total_t}s** |"

    RESULTS_JSON="$RESULTS_JSON\"$name\":$json_line,"
done

RESULTS_JSON="${RESULTS_JSON%,}}"

# Save results
RESULTS_FILE="$PROJECT_DIR/benchmarks/latest.json"
echo "$RESULTS_JSON" > "$RESULTS_FILE"
echo ""
echo "Results saved to $RESULTS_FILE"

if [ -n "$COMPARE_FILE" ] && [ -f "$COMPARE_FILE" ]; then
    echo ""
    echo "## Comparison with baseline"
    python3 -c "
import json
baseline = json.load(open('$COMPARE_FILE'))
current = json.loads('$RESULTS_JSON')
for name in current:
    if name in baseline:
        bt = baseline[name]['total']['wall']
        ct = current[name]['total']['wall']
        delta = ct - bt
        pct = (delta / bt) * 100 if bt > 0 else 0
        sign = '+' if delta > 0 else ''
        print(f'  {name}: {bt:.2f}s -> {ct:.2f}s ({sign}{pct:.1f}%)')
" 2>/dev/null || echo "  (comparison requires python3)"
fi
