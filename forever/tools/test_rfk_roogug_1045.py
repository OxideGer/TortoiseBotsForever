#!/usr/bin/env python3
"""TBF #1045: razorfen_kraul leg 0 (roogug) run steps 29-41, plan_clearance on the changed rows.

The dev run rfk-dev-1-2003 paused twice at steps 29 and 38 of this stretch. plan_clearance's joiner rule finds why the rows
fight in chains: the packs stand 12-18 yd from each other, so a pull of one brings the next. Migration
2026_12_08_01_tortoisebots_plan_razorfen_kraul_roogug_joiners.sql makes each cluster ONE pull row that owns every unit that
would join (the rows' shape is pinned below), and forever/data/plans/pins-razorfen_kraul.tsv records the patroller findings the rows
cannot own. The test applies the migration over the plan file, runs the clearance on leg 0 seq 24-37 (the changed rows and the
walks into them), and proves the rule bites: the plan file's own rows fail the same check.

usage: python3 forever/tools/test_rfk_roogug_1045.py"""
import math
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import plan_clearance as PC  # noqa: E402
import test_plan_rows_forever as T  # noqa: E402

ROOT = os.path.dirname(HERE)
MIGRATION = os.path.join(ROOT, 'sql', 'world', '2026_12_08_01_tortoisebots_plan_razorfen_kraul_roogug_joiners.sql')
PINS = os.path.join(ROOT, 'data', 'plans', 'pins-razorfen_kraul.tsv')
FIRST = 28          # the migration replaces leg 0 from this seq on
SCOPE = PC.scope_rows((0, 24, 37))
OLD_SCOPE = PC.scope_rows((0, 24, 41))


def plan_file():
    return T.read_plan(T.shipped()['razorfen_kraul'][0])


def merged():
    """The plan file with leg 0's rows from seq 28 on replaced by the migration's (what the server holds once it ran)."""
    base, mig = plan_file(), T.read_plan(MIGRATION)
    steps = {(int(r['leg']), int(r['seq'])): r for r in base['ai_dungeon_step'][1] if not (int(r['leg']) == 0 and int(r['seq']) >= FIRST)}
    steps.update({(int(r['leg']), int(r['seq'])): r for r in mig['ai_dungeon_step'][1]})
    units = [u for u in base['ai_dungeon_step_unit'][1] if not (int(u['leg']) == 0 and int(u['seq']) >= FIRST)]
    units += list(mig['ai_dungeon_step_unit'][1])
    return steps, units


class RoogugJoiners(unittest.TestCase):
    def test_the_changed_rows_are_clearance_clean_with_their_pins(self):
        steps, units = merged()
        pins = PC.load_pins(PINS)
        # A: the plan as the migration writes it (the patrol-role rows own their patrollers)
        errors, _ = PC.clearance(steps, units, 47, scope=SCOPE, waive=pins, unpulled_lanes=True)
        self.assertEqual(errors, [])
        # B: the two owned patrollers survive their pulls (a pull never waits for a patrol-role spawn): every finding that follows
        # is pinned too, with its floor
        bare = [u for u in units if not (int(u['leg']) == 0 and int(u['seq']) >= FIRST and u['role'] == 'patrol')]
        self.assertEqual(len(units) - len(bare), 2)
        errors, _ = PC.clearance(steps, bare, 47, scope=SCOPE, waive=pins, unpulled_lanes=True)
        self.assertEqual(errors, [])
        # no pin outlives its finding in both readings (a deleted finding leaves its pin to be deleted too)
        a = set(PC.unused_pins(pins, steps, units, 47, scope=SCOPE, unpulled_lanes=True))
        b = set(PC.unused_pins(pins, steps, bare, 47, scope=SCOPE, unpulled_lanes=True))
        self.assertEqual(sorted(a & b), [])

    def test_the_plan_files_own_rows_fail_the_same_check(self):
        """BEFORE: the rows this migration replaces carry the joiner findings (mutation proof of the check above)."""
        base = plan_file()
        steps = {(int(r['leg']), int(r['seq'])): r for r in base['ai_dungeon_step'][1]}
        errors, _ = PC.clearance(steps, base['ai_dungeon_step_unit'][1], 47, scope=OLD_SCOPE)
        joins = [e for e in errors if 'joins the fight' in e and 'lane' not in e]
        self.assertGreaterEqual(len(joins), 7, errors)

    def test_each_cluster_is_one_pull_that_owns_its_units(self):
        steps, units = merged()
        own = {}
        for u in units:
            own.setdefault((int(u['leg']), int(u['seq'])), []).append(u)
        pulls = [(k, r) for k, r in sorted(steps.items()) if k[0] == 0 and k[1] >= FIRST and r['kind'] == 'pull']
        self.assertEqual([k[1] for k, _ in pulls], [29, 30, 32, 33, 34, 35, 36])
        expect = {29: [4442, 4442, 4516, 4516, 4516, 4519], 30: [4518, 4518, 4532, 4532], 32: [4440], 33: [4623, 4623],
                  34: [4442, 4523, 4523], 35: [4442, 4442, 4515], 36: [4442]}
        # the 4525 20087384 stays leg 3 pull group 8's unit row (a spawn has one), inside group 23's radius
        r32 = steps[(0, 32)]
        self.assertLessEqual(math.hypot(2189.81 - float(r32['x']), 1608.4 - float(r32['y'])), float(r32['radius']))
        for (leg, seq), row in pulls:
            got = sorted(int(u['entry']) for u in own[(leg, seq)])
            self.assertEqual(got, expect[seq], (seq, got))
            # the row's centre and radius hold every one of its units (the run finds a pull's units inside the radius); the two
            # exceptions own a unit that stands past it on purpose: the patrol-role rows (a walker, owned for the clearance) and group
            # 10's 4516 20087336, a joiner that comes with the fight (a wider radius took Roogug's escort 20087334 into the pull)
            for u in own[(leg, seq)]:
                d = math.hypot(float(u['x']) - float(row['x']), float(u['y']) - float(row['y']))
                if u['role'] == 'patrol' or (seq, round(float(u['x']), 2)) == (29, 2121.33):
                    continue
                self.assertLessEqual(d, float(row['radius']), (seq, u['entry'], d))
            self.assertLessEqual(len(str(row['comment'])), 255)
        # the approach rows (28 and 31) and the unchanged rows keep their places
        self.assertEqual((steps[(0, 28)]['kind'], float(steps[(0, 28)]['x']), float(steps[(0, 28)]['y'])), ('move', 2110.0, 1600.0))
        self.assertEqual((steps[(0, 31)]['kind'], float(steps[(0, 31)]['x']), float(steps[(0, 31)]['y'])), ('move', 2110.0, 1600.0))
        self.assertEqual(max(s for (leg, s) in steps if leg == 0), 37)
        # the Roogug boss row (it was seq 42) survives the migration, renumbered, with the boss and both kill-first escorts
        boss = steps[(0, 37)]
        self.assertEqual((boss['kind'], int(boss['entry']), str(boss['entries'])), ('boss', 6168, '4516,4442'))
        self.assertEqual(sorted((u['entry'] and int(u['entry']), u['role']) for u in units if (int(u['leg']), int(u['seq'])) == (0, 37)),
                         [(4442, 'first'), (4516, 'first'), (6168, 'boss')])

    def test_a_patroller_the_pull_owns_never_holds_it(self):
        """The two patrollers the merged rows own (4442 lane 800873450, 4515 lane 800873790) are patrol-role rows: the pull owns them for
        the clearance but never waits for one (a pack-role spawn holds the step until it dies, wherever its lane has taken it)."""
        _, units = merged()
        patrol = sorted((int(u['seq']), int(u['entry'])) for u in units if int(u['leg']) == 0 and u['role'] == 'patrol' and int(u['seq']) >= FIRST)
        self.assertEqual(patrol, [(29, 4442), (35, 4515)])

    def test_no_spawn_of_a_listed_entry_stands_in_a_pull_that_is_not_its_own(self):
        """A pull takes every creature of its entries inside its radius: after the merge no spawn of those entries that is another
        row's (Roogug's two escorts, seq 37) may fall inside; the one allowed is the 4525 20087384 a joiner of group 23 (its unit row is
        leg 3 pull group 8's, a spawn has one)."""
        import plan_rows_forever as P
        steps, units = merged()
        spawns, _ = P.read_spawns(47)
        own = {}
        for u in units:
            own.setdefault((int(u['leg']), int(u['seq'])), []).append(u)
        strays = []
        for (leg, seq), row in sorted(steps.items()):
            if leg != 0 or seq < FIRST or row['kind'] != 'pull':
                continue
            entries = {int(e) for e in str(row['entries']).split(',') if e}
            for sp in spawns:
                inside = sp['entry'] in entries and math.hypot(sp['x'] - float(row['x']), sp['y'] - float(row['y'])) <= float(row['radius']) \
                    and abs(sp['z'] - float(row['z'])) < 12
                mine = any(u['entry'] == sp['entry'] and math.hypot(sp['x'] - float(u['x']), sp['y'] - float(u['y'])) < 0.6 for u in own[(leg, seq)])
                if inside and not mine:
                    strays.append((seq, sp['guid'], sp['entry']))
        self.assertEqual(strays, [(32, 20087384, 4525)])

    def test_every_unit_row_stands_on_a_spawn(self):
        import plan_rows_forever as P
        steps, units = merged()
        spawns, _ = P.read_spawns(47)
        for u in units:
            if int(u['leg']) != 0 or int(u['seq']) < FIRST:
                continue
            on = [s for s in spawns if s['entry'] == int(u['entry']) and math.hypot(s['x'] - float(u['x']), s['y'] - float(u['y'])) < 0.6]
            self.assertTrue(on, f"unit {u['entry']} at {u['x']} {u['y']} (seq {u['seq']}) stands on no spawn")


if __name__ == '__main__':
    unittest.main()
