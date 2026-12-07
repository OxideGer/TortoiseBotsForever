#!/usr/bin/env bash
# Runs every wiring test (forever/tools/test_*wiring*.py and tools/test_*wiring*.py) as a script and fails if any fails.
# CI calls this so a wiring test that no longer matches the code cannot go unnoticed.
set -u
cd "$(dirname "$0")/.."
shopt -s nullglob
fail=0
count=0
for t in forever/tools/test_*wiring*.py tools/test_*wiring*.py; do
    count=$((count + 1))
    if ! out=$(python3 "$t" 2>&1); then
        echo "FAILED: $t"
        echo "$out" | tail -25
        fail=$((fail + 1))
    fi
done
echo "wiring tests: $count run, $fail failed"
[ "$count" -gt 0 ] && [ "$fail" -eq 0 ]
