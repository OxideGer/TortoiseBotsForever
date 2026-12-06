#!/usr/bin/env python3
"""The two Blackfathom Deeps swim rows the move-point migration moves, pinned.

  python3 forever/tools/test_bfd_move_points.py        (no server, no core)

The rows live in the Blackfathom plan the run was checked against (385 steps, the
ever-agent export applied for the live check): their unit rows and points are pinned
here. The migration under test must:

  * move exactly the two move rows, keyed on the plan, leg and seq and on the row's
    current point, so no other row and no other plan changes;
  * stay on the swim line: the seq 28 point between the seq 26 and seq 27 swim points
    (the prev-to-old line has no point clear of 4809), the seq 75 point between the
    seq 74 and seq 75 swim points, both at the route's own height;
  * keep every unit of the pulls named in the live read at least its aggro reach plus
    the 8 yd margin away, and be the closest point on that line that does;
  * move nothing but x, y and z (the row keeps its swim flag 524288).
"""
import math
import re
import unittest
from pathlib import Path

FOREVER = Path(__file__).resolve().parents[1]
MIGRATION = FOREVER / "sql/world/2026_12_06_00_tortoisebots_plan_blackfathom_deeps_move_points.sql"

UPDATE_RE = re.compile(
    r"UPDATE `ai_dungeon_step` SET `x` = ([-\d.]+), `y` = ([-\d.]+), `z` = ([-\d.]+)\s+"
    r"WHERE `plan` = '([a-z_]+)' AND `leg` = (\d+) AND `seq` = (\d+) AND `kind` = '([a-z_]+)'\s+"
    r"AND ABS\(`x` \+ ([-\d.]+)\) < 0\.001 AND ABS\(`y` \+ ([-\d.]+)\) < 0\.001 "
    r"AND ABS\(`z` \+ ([-\d.]+)\) < 0\.001\s+AND \(`flags` & 524288\) <> 0;",
    re.S,
)

# The plan rows as the live check had them: the previous move, the moved move and the swim line before it.
ROWS = {
    (2, 28): dict(prev=(-707.763, -97.113, -36.100), old=(-714.400, -112.533, -35.698),
                 line=((-688.000, -51.200, -37.298), (-707.763, -97.113, -36.100)),
                 new=(-704.014, -88.403, -36.327), flags=524288),
    (2, 75): dict(prev=(-741.333, -115.733, -35.164), old=(-788.267, -103.200, -35.698),
                  line=((-741.333, -115.733, -35.164), (-788.267, -103.200, -35.698)),
                  new=(-770.767, -107.873, -35.499), flags=524288),
}

# Every unit of the pulls the live read found holding the point, with the clearance its holder needs
# (its aggro reach at the party's level 28 plus the 8 yd margin: a level 25 mob 17 + 8, a 26 one 18 + 8,
# a 27 one 19 + 8).
PACKS = {
    (2, 28): [((2, 31), 4827, (-726.514, -118.253, -36.898), 25.0),
              ((2, 33), 4809, (-721.244, -105.552, -30.079), 25.0),
              ((2, 35), 4811, (-736.063, -107.223, -30.059), 26.0),
              ((2, 35), 4810, (-742.068, -105.479, -30.007), 26.0)],
    (2, 75): [((3, 35), 4813, (-799.320, -108.703, -25.787), 27.0),
              ((3, 51), 4814, (-789.697, -124.658, -25.787), 27.0)],
}


def dist(a, b):
    return math.dist(a, b)


def along(prev, old, p):
    """Where p stands on the prev->old line: 0 at prev, 1 at old."""
    delta = tuple(old[i] - prev[i] for i in range(3))
    return sum((p[i] - prev[i]) * delta[i] for i in range(3)) / sum(d * d for d in delta)


def off_line(prev, old, p):
    """p's distance from the prev->old line."""
    delta = tuple(old[i] - prev[i] for i in range(3))
    rel = tuple(p[i] - prev[i] for i in range(3))
    cross = (rel[1] * delta[2] - rel[2] * delta[1],
             rel[2] * delta[0] - rel[0] * delta[2],
             rel[0] * delta[1] - rel[1] * delta[0])
    return math.sqrt(sum(c * c for c in cross)) / math.sqrt(sum(d * d for d in delta))


def on_segment(a, b, p, tolerance=0.01):
    return off_line(a, b, p) <= tolerance and -tolerance <= along(a, b, p) <= 1 + tolerance


class MovePoints(unittest.TestCase):
    def setUp(self):
        self.text = MIGRATION.read_text()
        self.updates = UPDATE_RE.findall(self.text)

    def test_moves_only_the_two_rows(self):
        self.assertEqual(len(self.updates), 2, "the migration must hold exactly the two UPDATEs")
        keys = set()
        for x, y, z, plan, leg, seq, kind, gx, gy, gz in self.updates:
            key = (int(leg), int(seq))
            row = ROWS[key]
            keys.add(key)
            self.assertEqual(plan, "blackfathom_deeps")
            self.assertEqual(kind, "move")
            self.assertEqual((float(x), float(y), float(z)), row["new"], "the moved point is pinned")
            self.assertEqual((-float(gx), -float(gy), -float(gz)), row["old"], "the UPDATE matches the old point")
            self.assertTrue(row["flags"] & 524288, "the row keeps the swim flag")
        self.assertEqual(keys, set(ROWS))
        self.assertEqual(self.text.count("(`flags` & 524288) <> 0"), 2,
                         "both UPDATEs require the row's swim bit")
        # Only x, y and z are set: the swim flag, kind and entries stay as the row has them.
        for match in UPDATE_RE.finditer(self.text):
            sets = match.group(0).split("WHERE", 1)[0]
            self.assertNotRegex(sets, r"`(flags|kind|entries|radius)`")

    def test_points_stay_on_the_swim_line(self):
        for key, row in ROWS.items():
            p, prev, old, line = row["new"], row["prev"], row["old"], row["line"]
            self.assertLessEqual(off_line(prev, old, p), 0.01, "%s: the point is on the prev-to-old line" % (key,))
            self.assertTrue(on_segment(*line, p), "%s: the point is on the swum route" % (key,))
            s = along(prev, old, p)
            self.assertLess(s, 1.0, "%s: the point stands before the old one" % (key,))
            if key == (2, 28):
                self.assertLess(s, 0.0, "seq 28 has no clear point between the two rows")
            else:
                self.assertGreater(s, 0.0, "seq 75 moves back along its own segment")

    def test_every_later_pack_keeps_its_clearance(self):
        for key, packs in PACKS.items():
            p = ROWS[key]["new"]
            for _, entry, unit, need in packs:
                self.assertGreaterEqual(dist(p, unit), need, "%s: %d is clear" % (key, entry))

    def test_as_close_to_the_old_point_as_clearance_allows(self):
        for key, packs in PACKS.items():
            row = ROWS[key]
            prev, old, p = row["prev"], row["old"], row["new"]
            length = dist(prev, old)
            step = tuple((old[i] - prev[i]) / length for i in range(3))
            closer = tuple(p[i] + step[i] for i in range(3))  # one yard toward the old point
            self.assertTrue(any(dist(closer, unit) < need for _, _, unit, need in packs),
                            "%s: a point one yard closer breaks a clearance" % (key,))


if __name__ == "__main__":
    unittest.main()
