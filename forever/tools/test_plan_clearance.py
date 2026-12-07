#!/usr/bin/env python3
"""Unit test for plan_clearance.clearance_errors on a tiny synthetic plan whose answers are known (no map data needed)."""
import os
import sys
import unittest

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
    return PC.clearance_errors(steps, units, 0, spawn_data=(spawns, PATHS), **kw)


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


if __name__ == '__main__':
    unittest.main()
