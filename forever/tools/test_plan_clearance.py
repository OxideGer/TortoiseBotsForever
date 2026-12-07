#!/usr/bin/env python3
"""Unit test for plan_clearance.clearance_errors on a tiny synthetic plan whose answers are known (no map data needed)."""
import os
import sys
import unittest
import warnings

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import plan_clearance as PC  # noqa: E402

SPAWNS = [dict(guid=1, entry=101, x=0.0, y=0.0, z=0.0, move=0, path=0), dict(guid=2, entry=102, x=100.0, y=0.0, z=0.0, move=0, path=0),
          dict(guid=3, entry=103, x=50.0, y=-30.0, z=0.0, move=1, path=7)]
PATHS = {7: [(50.0, -30.0, 0.0), (50.0, 30.0, 0.0)]}


def row(kind, x, y, flags=0, z=0.0):
    return dict(kind=kind, x=x, y=y, z=z, flags=flags)


def unit(seq, idx, entry, x, y, z=0.0):
    return dict(leg=0, seq=seq, idx=idx, entry=entry, x=x, y=y, z=z)


def run(steps, units, spawns=SPAWNS, **kw):
    kw.setdefault('unpulled_lanes', True)
    kw.setdefault('walk_yd', 15.0)
    paths = {k: v for k, v in PATHS.items() if any(sp['path'] == k for sp in spawns)}
    return PC.clearance_errors(steps, units, 0, spawn_data=(spawns, paths), **kw)


def plan(pull_first):
    if not pull_first:
        steps = {(0, 0): row('move', 0.0, 60.0), (0, 1): row('move', 5.0, -5.0), (0, 2): row('move', 40.0, 20.0),
                 (0, 3): row('rest', 40.0, 20.0, 1048576), (0, 4): row('pull', 100.0, 0.0, 8192)}
        return steps, [unit(4, 0, 102, 100.0, 0.0)]
    # pack 1 and the patroller are pulled by an earlier row of the plan
    steps = {(0, 0): row('move', 0.0, 60.0), (0, 1): row('pull', 0.0, 0.0), (0, 2): row('pull', 50.0, -30.0),
             (0, 3): row('move', 5.0, -5.0), (0, 4): row('move', 40.0, 20.0), (0, 5): row('rest', 40.0, 20.0, 1048576),
             (0, 6): row('pull', 100.0, 0.0, 8192)}
    return steps, [unit(1, 0, 101, 0.0, 0.0), unit(2, 0, 103, 50.0, -30.0), unit(6, 0, 102, 100.0, 0.0)]


class PlanClearance(unittest.TestCase):
    def test_walk_and_stand_findings(self):
        errs = run(*plan(False))
        self.assertTrue(any('seq 1 walk' in e and 'living 101 1 ' in e for e in errs), errs)
        self.assertTrue(any('seq 2 stand' in e and 'lane 7' in e for e in errs), errs)
        self.assertFalse(any('102 2' in e for e in errs), 'the stand pull\'s own pack was held to the stand rule')

    def test_nothing_after_pulls(self):
        self.assertEqual(run(*plan(True)), [])

    def test_waivers(self):
        steps, units = plan(False)
        errs = run(steps, units, waive={(0, 2, 'lane', 7): (9.0, 't'), (0, 1, 'pack', 1): (4.0, 't')})
        self.assertFalse(any('lane 7' in e and 'seq 2 stand' in e for e in errs) or any('seq 1 walk' in e and '101' in e for e in errs), errs)
        errs = run(steps, units, waive={(0, 2, 'lane', 7): (11.0, 't')})
        self.assertTrue(any('seq 2 stand' in e and 'lane 7' in e for e in errs), 'a waiver over the distance hid the finding')

    def test_other_storey_is_ignored(self):
        steps, units = plan(False)
        up = {k: dict(v, z=50.0) for k, v in steps.items()}
        errs = run(up, units)
        self.assertFalse(any('living 101 1 ' in e for e in errs), errs)

    def test_walk_into_plain_pull(self):
        # the party walks from (60, 0) straight to a plain pull of pack 2 at (100, 0); pack 1 is far, the lane 7 at x=50 is crossed
        steps = {(0, 0): row('move', 60.0, 0.0), (0, 1): row('pull', 100.0, 0.0)}
        units = [unit(1, 0, 102, 100.0, 0.0)]
        errs = run(steps, units)
        self.assertFalse(any('102 2' in e for e in errs), 'a plain pull\'s own pack was held to the walk rule')
        # the same pull reached from across the living lane: the walk INTO the pull is sampled and finds the lane
        steps = {(0, 0): row('move', 40.0, 0.0), (0, 1): row('pull', 100.0, 0.0)}
        errs = run(steps, units)
        self.assertTrue(any('seq 1 walk into pull' in e and 'lane 7' in e for e in errs), errs)
        # a pack on the way (not the pull's own) is found too
        steps = {(0, 0): row('move', 0.0, 60.0), (0, 1): row('pull', 0.0, 20.0)}
        spawns = SPAWNS + [dict(guid=4, entry=104, x=0.0, y=40.0, z=0.0, move=0, path=0)]
        errs = run(steps, [unit(1, 0, 104, 0.0, 20.0)], spawns=spawns)
        self.assertTrue(any('walk into pull' in e and 'living 104' in e for e in errs), errs)


class Rules(unittest.TestCase):
    P0 = [dict(guid=1, entry=101, x=0.0, y=0.0, z=0.0, move=0, path=0)]

    def test_unowned_units_are_always_alive(self):
        # no row pulls spawn 1: every walk past it is a finding, early and late
        steps = {(0, 0): row('move', -50.0, 5.0), (0, 1): row('move', 50.0, 5.0), (0, 40): row('move', -50.0, 6.0)}
        errs = run(steps, [], spawns=self.P0)
        self.assertEqual([e.split(' walk')[0] for e in errs], ['leg 0 seq 1', 'leg 0 seq 40'], errs)

    def test_unpulled_lanes_only_when_asked(self):
        steps = {(0, 0): row('move', 40.0, 0.0), (0, 1): row('move', 60.0, 0.0)}
        self.assertTrue(run(steps, [], unpulled_lanes=True))
        self.assertEqual(run(steps, [], unpulled_lanes=False), [])   # no error, but see the warning test below
        # a lane whose patroller a row pulls is always checked
        steps = {(0, 0): row('move', 40.0, 0.0), (0, 1): row('move', 60.0, 0.0), (0, 2): row('rest', 60.0, 90.0, 1048576), (0, 3): row('move', 200.0, 90.0), (0, 30): row('pull', 50.0, -30.0)}
        errs = run(steps, [unit(30, 0, 103, 50.0, -30.0)], unpulled_lanes=False)
        self.assertTrue(any('seq 1 walk' in e and 'lane 7' in e for e in errs), errs)

    def test_unpulled_lane_near_a_rest_is_a_warning(self):
        # the dire_maul_north case: a patrol no row pulls, a rest 2.7 yd from its lane: no error, one warning
        spawns = [dict(guid=3, entry=103, x=50.0, y=-30.0, z=0.0, move=1, path=7)]
        steps = {(0, 0): row('move', 52.7, 0.0), (0, 1): row('rest', 52.7, 0.0, 1048576)}
        errs, warns = PC.clearance(steps, [], 0, spawn_data=(spawns, PATHS))
        self.assertEqual(errs, [])
        self.assertTrue(any('seq 1 rest' in w and 'lane 7' in w and '2.7 yd' in w and 'UNPULLED' in w for w in warns), warns)
        self.assertEqual(PC.clearance_errors(steps, [], 0, spawn_data=(spawns, PATHS)), [])
        errs, warns = PC.clearance(steps, [], 0, spawn_data=(spawns, PATHS), unpulled_lanes=True)
        self.assertTrue(errs and not warns)
        import io
        out = io.StringIO()
        PC.print_warnings(['x lane 7'], out)
        self.assertIn('WARNING plan_clearance: x lane 7', out.getvalue())

    def test_death_row_boundary(self):
        # spawn 1 is pulled by row 5: a walk at row 3 counts it (row 4 leads into the pull: its own unit), walks at 6 and 7 do not
        steps = {(0, 0): row('move', 0.0, 40.0), (0, 3): row('move', 0.0, 5.0), (0, 4): row('rest', 0.0, 40.0, 1048576), (0, 5): row('move', 60.0, 0.0),
                 (0, 6): row('pull', 100.0, 0.0), (0, 7): row('move', 5.0, 0.0), (0, 8): row('move', 0.0, 5.0)}
        spawns = self.P0 + [dict(guid=2, entry=102, x=100.0, y=0.0, z=0.0, move=0, path=0)]
        errs = run(steps, [unit(6, 0, 101, 0.0, 0.0)], spawns=spawns)
        self.assertTrue(any('seq 3 walk' in e and 'living 101 1 ' in e for e in errs), errs)
        self.assertFalse(any(('seq 7 ' in e or 'seq 8 ' in e) and '101 1 ' in e for e in errs), errs)

    def test_lane_on_another_storey_and_lane_approach(self):
        lane_spawn = [dict(guid=3, entry=103, x=50.0, y=-30.0, z=0.0, move=1, path=7)]
        steps = {(0, 0): row('move', 40.0, 0.0, z=40.0), (0, 1): row('move', 60.0, 0.0, z=40.0)}
        self.assertEqual(run(steps, [], spawns=lane_spawn), [])      # 40 yd above the lane
        steps = {(0, 0): row('move', 40.0, 0.0), (0, 1): row('move', 60.0, 0.0), (0, 2): row('rest', 80.0, 90.0, 1048576), (0, 3): row('move', 200.0, 90.0), (0, 4): row('pull', 50.0, -30.0)}
        units = [unit(4, 0, 103, 50.0, -30.0)]
        self.assertTrue(any('seq 1 walk' in e and 'lane 7' in e for e in run(steps, units, spawns=lane_spawn)))   # the lane's patroller is pulled later
        steps = {(0, 0): row('move', 40.0, 0.0), (0, 1): row('move', 60.0, 0.0), (0, 2): row('pull', 50.0, -30.0)}
        self.assertEqual(run(steps, [unit(2, 0, 103, 50.0, -30.0)], spawns=lane_spawn), [])   # the approach may cross its own pull's lane

    def test_exact_distance_not_samples(self):
        # a 2000 yd walk along y=9.6 past a pack at the origin: found; at 10.4 yd: not
        for y, found in ((9.6, True), (10.4, False)):
            steps = {(0, 0): row('move', -1000.0, y), (0, 1): row('move', 1000.0, y)}
            errs = run(steps, [], spawns=self.P0, walk_yd=10.0)
            self.assertEqual(bool(errs), found, (y, errs))
            if found:
                self.assertIn('9.6 yd', errs[0])

    def test_first_hop_point_is_the_party(self):
        steps = {(0, 0): row('move', 0.0, 60.0), (0, 1): row('move', 40.0, 60.0)}
        # the hop's own first point is far from the party's spot (0, 60); the walk still starts there and passes the pack at 0, 0 + 5
        hops = {(0, 1): [(40.0, 60.0, 0.0), (40.0, 60.0, 0.0)]}
        spawns = [dict(guid=1, entry=101, x=20.0, y=60.0, z=0.0, move=0, path=0)]
        errs = run(steps, [], spawns=spawns, hops=hops)
        self.assertTrue(any('seq 1 walk' in e and '0.0 yd' in e for e in errs), errs)

    def test_wander_distance_is_taken_off(self):
        steps = {(0, 0): row('move', 0.0, 40.0), (0, 1): row('move', 30.0, 40.0)}
        near = [dict(guid=1, entry=101, x=15.0, y=52.0, z=0.0, move=1, path=0, wander=0.0)]
        self.assertEqual(run(steps, [], spawns=near, walk_yd=10.0), [])
        near[0]['wander'] = 5.0
        self.assertTrue(run(steps, [], spawns=near, walk_yd=10.0))

    def test_rest_row_is_checked_unless_it_is_a_stand(self):
        spawns = self.P0 + [dict(guid=3, entry=103, x=50.0, y=-30.0, z=0.0, move=1, path=7)]
        steps = {(0, 0): row('move', 52.7, 0.0), (0, 1): row('rest', 52.7, 0.0, 1048576)}
        errs = run(steps, [], spawns=spawns)
        self.assertTrue(any('seq 1 rest' in e and 'lane 7' in e and '2.7 yd' in e for e in errs), errs)
        # the same rest right before a stand pull is the stand (checked once, on its move row)
        steps[(0, 2)] = row('pull', 200.0, 0.0, 8192)
        errs = run(steps, [unit(2, 0, 104, 200.0, 0.0)], spawns=spawns)
        self.assertFalse(any('rest' in e for e in errs), errs)
        self.assertTrue(any('seq 0 stand' in e for e in errs), errs)

    def test_boss_row_between_is_no_stand(self):
        steps = {(0, 0): row('move', 40.0, 10.0), (0, 1): row('boss', 40.0, 10.0), (0, 2): row('pull', 100.0, 0.0, 8192)}
        errs = run(steps, [unit(2, 0, 102, 100.0, 0.0)])
        self.assertFalse(any('stand' in e for e in errs), errs)

    def test_roaming_patroller_is_matched_where_it_was_seen(self):
        spawns = [dict(guid=3, entry=103, x=50.0, y=-30.0, z=0.0, move=1, path=7)]
        owner, _ = PC.owners_of([unit(2, 0, 103, 52.0, 20.0)], spawns, PATHS, 15.0)
        self.assertEqual(owner, {3: (0, 2)})
        owner, _ = PC.owners_of([unit(2, 0, 103, 90.0, 20.0)], spawns, PATHS, 15.0)
        self.assertEqual(owner, {})


class Round4(unittest.TestCase):
    PACK = dict(guid=1, entry=101, x=100.0, y=0.0, z=0.0, move=0, path=0)

    def clr(self, steps, units, spawns, **kw):
        return PC.clearance(steps, units, 0, spawn_data=(spawns, {}), **kw)

    def joiner(self, y, z=0.0):
        return dict(guid=2, entry=102, x=100.0, y=y, z=z, move=0, path=0)

    def test_joiner_on_the_walk_in_is_an_error(self):
        # pack at (100, 0), an unlisted joiner at (100, 14), the party walks (100, 40) -> plain pull (100, 0) straight through it
        steps = {(0, 0): row('move', 100.0, 40.0), (0, 1): row('pull', 100.0, 0.0)}
        errs, warns = self.clr(steps, [unit(1, 0, 101, 100.0, 0.0)], [self.PACK, self.joiner(14.0)])
        self.assertTrue(any('seq 1 walk into pull' in e and 'living 102 2' in e and '0.0 yd' in e for e in errs), errs)
        self.assertTrue(any('seq 1 pull' in e and 'joins the fight' in e and '14.0 yd' in e for e in errs), errs)

    def test_joiner_tiers_and_storeys(self):
        steps = {(0, 0): row('move', 60.0, 0.0), (0, 1): row('pull', 100.0, 0.0)}
        units = [unit(1, 0, 101, 100.0, 0.0)]
        for y, kind in ((16.0, 'error'), (17.0, 'warning'), (24.0, 'warning'), (26.0, None)):
            errs, warns = self.clr(steps, units, [self.PACK, self.joiner(y)])
            j = lambda L: [x for x in L if 'seq 1 pull' in x and 'fight' in x]
            self.assertEqual((bool(j(errs)), bool(j(warns))), (kind == 'error', kind == 'warning'), (y, errs, warns))
        errs, warns = self.clr(steps, units, [self.PACK, self.joiner(14.0, z=30.0)])   # 3D: another storey does not join
        self.assertFalse([x for x in errs + warns if 'fight' in x], errs + warns)

    def test_joiner_is_dead_only_after_its_own_row(self):
        steps = {(0, 0): row('move', 60.0, 0.0), (0, 1): row('pull', 100.0, 0.0), (0, 2): row('pull', 100.0, 12.0), (0, 3): row('pull', 100.0, 0.0)}
        spawns = [self.PACK, self.joiner(12.0), dict(self.PACK, guid=3, entry=103)]
        units = [unit(1, 0, 101, 100.0, 0.0), unit(2, 0, 102, 100.0, 12.0), unit(3, 0, 103, 100.0, 0.0)]
        errs, _ = self.clr(steps, units, spawns)
        # row 1 pulls the pack with the joiner (pulled by row 2) alive: an error on row 1; row 2 has 103 (row 3) alive: an error there
        self.assertTrue(any('seq 1 pull' in e and 'living 102 2' in e for e in errs), errs)
        self.assertFalse(any('seq 3 pull' in e and 'living 102 2' in e for e in errs), errs)   # dead after its own row 2

    def test_walk_through_a_pack_pulled_twelve_rows_later_is_an_error(self):
        steps = {(0, 0): row('move', 0.0, 40.0), (0, 1): row('move', 0.0, 5.0), (0, 2): row('rest', 0.0, 5.0, 1048576)}
        steps.update({(0, 3 + k): row('move', 300.0 + k, 300.0) for k in range(10)})
        steps[(0, 13)] = row('pull', 0.0, 0.0)
        spawns = [dict(guid=1, entry=101, x=0.0, y=0.0, z=0.0, move=0, path=0)]
        errs, _ = self.clr(steps, [unit(13, 0, 101, 0.0, 0.0)], spawns)
        self.assertTrue(any('seq 1 walk' in e and 'living 101 1' in e for e in errs), errs)

    def test_the_approach_may_pass_its_own_pull(self):
        # the moves since the last pull/rest row lead into the pull: they may pass its own units
        steps = {(0, 0): row('move', 0.0, 40.0), (0, 1): row('move', 0.0, 5.0), (0, 2): row('move', 0.0, 40.0), (0, 3): row('pull', 0.0, 0.0)}
        spawns = [dict(guid=1, entry=101, x=0.0, y=0.0, z=0.0, move=0, path=0)]
        errs, warns = self.clr(steps, [unit(3, 0, 101, 0.0, 0.0)], spawns)
        self.assertEqual(errs, [], errs)

    def test_walk_tiers(self):
        spawns = [dict(guid=1, entry=101, x=0.0, y=0.0, z=0.0, move=0, path=0)]
        for y, want in ((5.0, 'e'), (12.0, 'w'), (16.0, '')):
            steps = {(0, 0): row('move', -50.0, y), (0, 1): row('move', 50.0, y)}
            errs, warns = self.clr(steps, [], spawns)
            self.assertEqual(('e' if errs else '') or ('w' if warns else ''), want, (y, errs, warns))

    def test_stand_stays_an_error_at_25(self):
        spawns = [dict(guid=1, entry=101, x=0.0, y=0.0, z=0.0, move=0, path=0), dict(guid=2, entry=102, x=500.0, y=0.0, z=0.0, move=0, path=0)]
        steps = {(0, 0): row('move', 0.0, 20.0), (0, 1): row('pull', 500.0, 0.0, 8192)}
        errs, _ = self.clr(steps, [unit(1, 0, 102, 500.0, 0.0)], spawns)
        self.assertTrue(any('stand' in e and '20.0 yd' in e for e in errs), errs)


def _plan_rows(name):
    """(steps, units, map) of one committed plan migration, by file name (pinned: later rounds change the shipped rows)."""
    import test_plan_rows_forever as T
    warnings.simplefilter('ignore', ResourceWarning)
    path = os.path.join(T.ROOT, 'sql', 'world', name)
    table = T.read_plan(path)
    steps = {(int(s['leg']), int(s['seq'])): s for s in table['ai_dungeon_step'][1]}
    return steps, table.get('ai_dungeon_step_unit', (None, []))[1], int(table['ai_dungeon_plan'][1][0]['map'])


class RealCatches(unittest.TestCase):
    """The real findings the defaults must keep (committed plan rows and spawn data)."""

    def test_stratholme_live_round_1_approach(self):
        steps, units, mp = _plan_rows('2026_12_03_91_tortoisebots_plan_stratholme_live.sql')
        errs, warns = PC.clearance(steps, units, mp, scope=lambda q: q == (0, 24) or q == (0, 25) or q == (0, 26))
        pack = sorted(float(e.split(': ')[1].split(' ')[0]) for e in errs if 'lane' not in e)
        lane = sorted(float(e.split(': ')[1].split(' ')[0]) for e in errs + warns if 'lane' in e)   # unpulled lanes are warnings
        self.assertTrue(any(3.0 <= d <= 4.0 for d in pack) and any(6.5 <= d <= 7.7 for d in pack), pack)   # road packs 3.7-7.7 yd
        self.assertTrue(any(6.0 <= d <= 7.0 for d in lane) and any(8.0 <= d <= 8.6 for d in lane), lane)   # lanes 6.4-8.5 yd

    def test_dire_maul_north_loop_lane(self):
        steps, units, mp = _plan_rows('2026_11_23_14_tortoisebots_plan_dire_maul_north.sql')
        errs, warns = PC.clearance(steps, units, mp)
        near = [e for e in errs + warns if 'lane 801972290' in e and float(e.split(': ')[1].split(' ')[0]) < 3.0]
        self.assertTrue(near, 'the patrol loop 801972290 (a rest 2.7 yd from it was a real HIGH) is no longer found')


if __name__ == '__main__':
    unittest.main()
