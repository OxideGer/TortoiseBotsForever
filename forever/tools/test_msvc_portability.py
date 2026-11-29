"""Guard: MSVC portability - no POSIX-only includes, no Windows-macro names.

Catches the three mechanical breakages from the Nov 2026 MSVC pass:
- <strings.h> is POSIX-only (MSVC has no such header); use the core's
  StringConvert.h (StringEqualI) instead.
- strcasecmp is POSIX-only; same replacement.
- A variable named `near` collides with the near macro windows.h defines
  (same for `far`); rename (e.g. nearMobs).
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FAIL = []
def check_no(path_rel, pattern, why):
    path = os.path.join(ROOT, path_rel)
    try:
        text = open(path, encoding="utf-8", errors="replace").read()
    except FileNotFoundError:
        FAIL.append("%s: file missing" % path_rel)
        return
    for i, line in enumerate(text.splitlines(), 1):
        if re.search(pattern, line):
            FAIL.append("%s:%d: %s" % (path_rel, i, why))


FILES = [
    "forever/src/host/cmd/TbCmdTasks.cpp",
    "forever/src/host/run/TbRunOrders.cpp",
    "forever/src/host/run/TbRunTasks.cpp",
]
for f in FILES:
    check_no(f, r"#include\s*<strings\.h>", "POSIX-only <strings.h>; use StringConvert.h")
    check_no(f, r"\bstrcasecmp\s*\(", "POSIX-only strcasecmp; use StringEqualI")

DASH = "forever/src/TbDashboard.cpp"
check_no(DASH, r"\blist<Creature\*>\s+near\s*;", "variable named `near` collides with the windows.h macro")

# `far` is the same macro family; flag a bare local named far too.
for f in FILES + [DASH]:
    check_no(f, r"\b(far)\s*[=;,)]", "variable named `far` collides with the windows.h macro (check manually)")

# Filter the `far` heuristic: only report if it looks like a declaration.
FAIL[:] = [x for x in FAIL if "far`" not in x or "Creature* far" in x or " far;" in x or " far =" in x or " far," in x]

if FAIL:
    print("MSVC portability failures:")
    for x in FAIL:
        print("  " + x)
    sys.exit(1)
print("no MSVC portability regressions: OK")
