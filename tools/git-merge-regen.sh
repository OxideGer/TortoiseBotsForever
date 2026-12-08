#!/bin/sh
# Git merge driver for the generated files listed in .gitattributes (merge=tbf-regen).
#
# Git calls it as: tools/git-merge-regen.sh %O %A %B %P
#   %O = merge base, %A = our version (the result goes here), %B = their version, %P = path in the repo
#
# Generated files are rebuilt from their sources, so hand-merging them is wrong: the driver keeps our
# version, records the path in .git/tbf-regen-pending, and tells the user to run
# tools/regen-after-merge.sh before committing. The pending list is per worktree (it lives in that
# worktree's git directory), and the regen script clears it only after every generator and its --check
# pass.
#
# Exit 0 means "resolved" to git. If the pending path cannot be written the driver exits 1 instead, so
# git reports a normal conflict rather than silently keeping our version.

ours=$2
path=$4

if [ -z "$path" ]; then
    echo "tbf-regen: merge driver called without a path" >&2
    exit 1
fi

git_dir=$(git rev-parse --absolute-git-dir) || {
    echo "tbf-regen: $path: cannot find the git directory" >&2
    exit 1
}
pending=$git_dir/tbf-regen-pending

if ! grep -qxF "$path" "$pending" 2>/dev/null; then
    printf '%s\n' "$path" >> "$pending" || {
        echo "tbf-regen: $path: cannot write $pending" >&2
        exit 1
    }
fi

echo "tbf-regen: $path: kept our version; run tools/regen-after-merge.sh before committing" >&2

# %A already holds our version; leaving it untouched is the resolution.
exit 0
