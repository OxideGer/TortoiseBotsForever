#!/bin/sh
# Rebuild the generated files a merge touched, then verify them.
#
# tools/git-merge-regen.sh keeps our version of every generated file that changed on both sides and
# records it in .git/tbf-regen-pending. Run this script once after the merge: it runs each generator,
# checks the result with the generator's own --check (and the run-knob table test), and clears the
# pending list only when everything passes. The working tree changes are left unstaged for you to
# review and commit (amend the merge commit if git already made one).
#
# Usage: tools/regen-after-merge.sh   (from anywhere inside the worktree)

set -eu

root=$(git rev-parse --show-toplevel)
cd "$root"
pending=$(git rev-parse --absolute-git-dir)/tbf-regen-pending

if [ ! -s "$pending" ]; then
    echo "tbf-regen: nothing pending"
    exit 0
fi

on_exit() {
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "tbf-regen: FAILED (exit $rc); $pending is kept, fix the error above and run this script again" >&2
    fi
}
trap on_exit EXIT

echo "tbf-regen: regenerating for:"
sed 's/^/  /' "$pending"

run() {
    echo "+ $*"
    "$@"
}

# Generate first: test_run_knobs.py --fix runs the conf check when it moved nothing, so a stale
# aiplayerbot.conf.dist would otherwise stop this script before the config generator ran.
# aiplayerbot.conf.dist and docs/server/config-keys.md come from PlayerbotAIConfig.cpp (and read the knob table).
run python3 forever/tools/gen_aiplayerbot_conf.py
# runtime/DecisionCaptureFields.gen.h comes from the run-leader policy structs.
run python3 tools/gen_decision_capture.py
# run-knobs-139.tsv: --fix moves the file:line citations of the run rows; the full test then validates them.
run python3 forever/tools/test_run_knobs.py --fix

run python3 forever/tools/test_run_knobs.py
run python3 forever/tools/gen_aiplayerbot_conf.py --check
run python3 tools/gen_decision_capture.py --check

rm -f "$pending"

echo "tbf-regen: generated files rebuilt and checked:"
git status --short -- \
    forever/data/run-knobs-139.tsv \
    docs/server/config-keys.md \
    forever/conf/aiplayerbot.conf.dist \
    runtime/DecisionCaptureFields.gen.h
echo "tbf-regen: review them and commit (git add <files>; git commit --amend --no-edit if git already made the merge commit)"
