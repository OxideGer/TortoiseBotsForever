#!/usr/bin/env python3
"""Plan clearance check (TBF #1004, round 2; calibrated on the plans proven clean live): for any dungeon plan, in plan order, every
walk, rest and stand against every pack and every patrol lane that is still alive at that row.

    errors = clearance_errors(steps, units, 329)      # steps {(leg, seq): row}, units [row]: the whole plan, every leg, in order

Call it for any plan: `steps` {(leg, seq): row dict with kind, x, y, z, flags}, `units` [dict with leg, seq, idx, entry, x, y, z], the
map id; an empty list passes. `scope=lambda q: q[0] == 0` limits the rows checked (liveness still follows the whole plan); `hops`
{(leg, seq): [(x, y, z)]} gives the navmesh walks (else the straight line); `waive`, `neutral` below; `spawn_data` (spawns, paths)
replaces the map's committed lists (tests). Distances are exact point-to-segment / segment-to-segment (2D) on one storey (z within `dz`).

Liveness (plan order, legs ascending, seq ascending):
  * a spawn dies at the first pull row whose unit rows stand on it (same entry, within 0.6 yd). A mover (a patroller or wanderer)
    is matched where the capture saw it: a unit row of its entry within `roam_yd` (15) of its spawn or patrol lane pulls it.
    A spawn within `mate_yd` (25) of a spawn the row pulls is a pack-mate and is pulled with it (the rows list only what the
    capture matched). A patrol lane is alive until the row that pulls its last patroller;
  * UNOWNED units are ALWAYS alive: a spawn no row owns (not in any pull, not a mate) is alive for the whole plan. An unowned
    lane (a patroller no row pulls, or a lane with no spawn row) is a WARNING, not an error (many proven-clean plans walk a
    patrol corridor), but never hidden: `clearance` returns (errors, warnings) and `print_warnings` shows lane id, distance and
    row (dire_maul_north's corridor Brute was such a patrol and wiped a run); `unpulled_lanes=True` makes them errors;
    every lane a row pulls is an error;
  * a walk does not count a spawn or lane that a row within `ahead` (20) rows later (plan order, across legs) pulls: that walk
    is the approach to it. Pool alternates (guid >= 25000000) share a twin's position and are left out. `neutral` entries are in no
    pull and ignored. A wanderer's `wander` (yd, an optional 9th column of the spawns lists; the committed lists do not carry it
    yet, so 0) is taken off the distance.

For every position row inside `scope`:
  * `move` (a walk) and plain `pull` (the walk INTO the pull, 'walk into pull'): the hop from the party's last spot (the previous
    move, boss row or plain pull; a stand pull does not move the party) to the row must stay `walk_yd` (10) or more from every
    living pack unit and `walk_lane_yd` from every living lane, except the pull's own units and lanes. `pull_walk_yd` and
    `pull_walk_lane_yd` set other distances for the walk into a plain pull. The first point of a `hops` walk is the party's last
    spot and its last the row, whatever the hop's end points say;
  * a stand: the `move` right before a stand pull (flag 8192) with only `rest` rows between (a boss row or any other row between
    means no stand); the point must stay `stand_yd` (25) or more from every living pack unit and `stand_lane_yd` from every living
    lane except the pull's own units and their lanes (the stand rules own those: 22-30 yd from the pack, 6-26 yd from the lane);
  * a `rest` not right before a stand pull: the point must stay `rest_yd` (default `walk_yd`) from every living pack and lane.
`waive` maps (leg, seq, 'pack' or 'lane', spawn guid or path id) to (floor_yd, reason): the finding is accepted while the distance
stays at `floor_yd` or more (a waiver is a recorded exception with a floor, never a blank cheque).

Calibration (the plans proven clean live, dev rows, findings before -> after this round's rules): see the PR text. The defaults keep
the real catches: stratholme_live round 1 (road packs 3.7-7.1 yd and lanes 6.4-8.5 yd off the approach, rows 24-26) and the
dire_maul_north patrol lane 801972290 (test_plan_clearance.py holds both).
"""
import collections
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import plan_rows_forever as P  # noqa: E402

STAND_PULL_FLAG = 8192
POOL_GUID = 25000000
OWN_TOL_YD = 0.6


def _seg_point(p, a, b):
    """(2D distance, z on the segment at the closest point) from point p to segment a-b: exact, not sampled."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    ln = dx * dx + dy * dy
    t = 0.0 if ln == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / ln))
    return math.hypot(p[0] - a[0] - t * dx, p[1] - a[1] - t * dy), a[2] + (b[2] - a[2]) * t


def _cross(o, a, b):
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])


def _seg_seg(a, b, c, d, dz):
    """Smallest 2D distance between segments a-b and c-d at a point pair whose z differ by at most `dz` (1e9 when none)."""
    best = 1e9
    for p, q0, q1, flip in ((a, c, d, False), (b, c, d, False), (c, a, b, True), (d, a, b, True)):
        dist, z = _seg_point(p, q0, q1)
        if dist < best and abs(p[2] - z) <= dz:
            best = dist
    d1, d2, d3, d4 = _cross(c, d, a), _cross(c, d, b), _cross(a, b, c), _cross(a, b, d)
    if d1 * d2 < 0 and d3 * d4 < 0:   # the segments cross: distance 0 at the crossing, if on one storey
        t = d3 / (d3 - d4)
        u = d1 / (d1 - d2)
        za, zc = a[2] + (b[2] - a[2]) * u, c[2] + (d[2] - c[2]) * t
        if abs(za - zc) <= dz:
            best = 0.0
    return best


def _segments(poly, closed=False):
    pts = list(poly) + ([poly[0]] if closed and len(poly) > 1 else [])
    return [(pts[i], pts[i + 1]) for i in range(len(pts) - 1)] or ([(pts[0], pts[0])] if pts else [])


def owners_of(units, spawns, mate_yd=0.0, dz=8.0, paths=None, roam_yd=0.0):
    """({guid: (leg, seq)} of the first pull row that pulls each spawn, {(leg, seq): [guid]}).

    A spawn is pulled by a row when one of that row's unit rows stands on it (same entry, within 0.6 yd). A mover (movetype != 0) is
    matched where it was seen: with `roam_yd` > 0 a unit row of its entry within `roam_yd` of its spawn (a wanderer) or of its patrol
    lane (a patroller) pulls it, the nearest not yet pulled mover first. With `mate_yd` > 0 a spawn within `mate_yd` (same storey) of
    a spawn the row pulls is a pack-mate and is pulled with it (the plan rows list only the units the capture matched; the rest of
    the pack joins the same fight). A spawn no row owns has no owner: it is alive for the whole plan."""
    paths = paths or {}
    by_entry = collections.defaultdict(list)
    for s in spawns:
        by_entry[s['entry']].append(s)
    lane_cache = {pid: _segments(nodes, closed=True) for pid, nodes in paths.items() if nodes}
    owner, per_row = {}, collections.defaultdict(list)
    for u in sorted(units, key=lambda u: (int(u['leg']), int(u['seq']), int(u['idx']))):
        ux, uy = float(u['x']), float(u['y'])
        best = None
        for s in by_entry.get(int(u['entry']), ()):
            d = math.hypot(s['x'] - ux, s['y'] - uy)
            if d <= OWN_TOL_YD and (best is None or d < best[0]):
                best = (d, s['guid'])
        if best is None and roam_yd > 0:
            for s in by_entry.get(int(u['entry']), ()):
                if not s['move']:
                    continue
                if s['path'] in lane_cache:
                    d = min(_seg_point((ux, uy), a, b)[0] for a, b in lane_cache[s['path']])
                else:
                    d = math.hypot(s['x'] - ux, s['y'] - uy)
                if d <= roam_yd:
                    rank = (s['guid'] in owner, d)
                    if best is None or rank < best[0]:
                        best = (rank, s['guid'])
        if best is None:
            continue
        key = (int(u['leg']), int(u['seq']))
        if best[1] not in per_row[key]:
            per_row[key].append(best[1])
        owner.setdefault(best[1], key)
    if mate_yd > 0:
        by_guid = {s['guid']: s for s in spawns}
        for key, guids in list(per_row.items()):
            for g in list(guids):
                a = by_guid[g]
                for s in spawns:
                    if s['guid'] in guids or abs(s['z'] - a['z']) > dz or math.hypot(s['x'] - a['x'], s['y'] - a['y']) > mate_yd:
                        continue
                    guids.append(s['guid'])
                    owner[s['guid']] = min(owner.get(s['guid'], key), key)
    return owner, per_row


def clearance(steps, units, map_id, walk_yd=10.0, stand_yd=25.0, hops=None, waive=None, neutral=(), scope=None,
                     dz=8.0, spawn_data=None, walk_lane_yd=None, stand_lane_yd=None, mate_yd=25.0, roam_yd=15.0, ahead=20, unpulled_lanes=False, rest_yd=None,
                     pull_walk_yd=None, pull_walk_lane_yd=None, step_yd=None):
    """(errors, warnings): the findings (lists of strings) of the walk, rest and stand rules, see the module text. A lane no row pulls
    is a WARNING, not an error, unless `unpulled_lanes=True` (then it is an error): print them with `print_warnings`. `walk_lane_yd` and `stand_lane_yd`
    (default: `walk_yd`, `stand_yd`) set the lane distances apart from the packs' when a plan's lanes cannot all be given the pack
    distance. `step_yd` is accepted and ignored (round 1 sampled the walks; distances are exact now)."""
    walk_lane_yd = walk_yd if walk_lane_yd is None else walk_lane_yd
    stand_lane_yd = stand_yd if stand_lane_yd is None else stand_lane_yd
    rest_yd = walk_yd if rest_yd is None else rest_yd
    pull_walk_yd = walk_yd if pull_walk_yd is None else pull_walk_yd
    pull_walk_lane_yd = walk_lane_yd if pull_walk_lane_yd is None else pull_walk_lane_yd
    spawns, paths = spawn_data or P.read_spawns(map_id)
    neutral = set(neutral)
    spawns = [s for s in spawns if s['guid'] < POOL_GUID and s['entry'] not in neutral]
    waive = waive or {}
    hops = hops or {}
    owner, per_row = owners_of(units, spawns, mate_yd, dz, paths, roam_yd)
    by_guid = {s['guid']: s for s in spawns}
    packs = [s for s in spawns if not s['path'] or s['path'] not in paths]
    lane_segs = {pid: _segments(nodes, closed=True) for pid, nodes in paths.items() if nodes}
    # a lane dies with its last patroller; a patroller no row owns keeps it for the whole plan, and so does a lane no spawn row uses
    lane_end = {}
    for s in spawns:
        pid = s['path']
        if not pid or pid not in paths:
            continue
        o = owner.get(s['guid'])
        if pid not in lane_end:
            lane_end[pid] = o
        elif lane_end[pid] is not None:
            lane_end[pid] = None if o is None else max(lane_end[pid], o)
    index = {k: i for i, k in enumerate(sorted(steps))}   # plan order, every leg: `ahead` counts rows in it
    errors, warnings = [], []

    def alive(o, q):
        # a spawn pulled by row `o` is alive for every row before it (its own row holds it as the pull's own unit); no owner: always alive
        return o is None or o > q

    def approach(o, q, what):
        # a walk's own approach: the spawn is pulled by a row within `ahead` rows (plan order, across legs) after the walk, so the walk leads to it
        return what != 'stand' and o is not None and o in index and 0 < index[o] - index[q] <= ahead

    def check(q, poly, limit, lane_limit, skip_guids, skip_lanes, what):
        segs = _segments(poly)
        far = max(limit, lane_limit) + max((s.get('wander', 0.0) for s in packs), default=0.0)
        lo = [min(p[i] for p in poly) - far for i in (0, 1)]
        hi = [max(p[i] for p in poly) + far for i in (0, 1)]
        for s in packs:
            if s['guid'] in skip_guids or not alive(owner.get(s['guid']), q) or approach(owner.get(s['guid']), q, what):
                continue
            if not (lo[0] <= s['x'] <= hi[0] and lo[1] <= s['y'] <= hi[1]):
                continue
            best = 1e9
            for a, b in segs:
                d, z = _seg_point((s['x'], s['y']), a, b)
                if d < best and abs(z - s['z']) <= dz:
                    best = d
            best = max(0.0, best - s.get('wander', 0.0))   # a wanderer roams `wander` yd off its spawn
            floor = waive.get((q[0], q[1], 'pack', s['guid']), (None,))[0]
            if best < limit and (floor is None or best < floor):
                errors.append(f"leg {q[0]} seq {q[1]} {what}: {best:.1f} yd from the living {s['entry']} {s['guid']} (want {limit:.0f} or more)")
        for pid, lsegs in lane_segs.items():
            if pid in skip_lanes or not alive(lane_end.get(pid), q) or approach(lane_end.get(pid), q, what):
                continue
            unpulled = lane_end.get(pid) is None and not unpulled_lanes
            llo = [min(min(a[i], b[i]) for a, b in lsegs) for i in (0, 1)]
            lhi = [max(max(a[i], b[i]) for a, b in lsegs) for i in (0, 1)]
            if llo[0] > hi[0] or lhi[0] < lo[0] or llo[1] > hi[1] or lhi[1] < lo[1]:
                continue
            best = 1e9
            for a, b in segs:
                for c, d in lsegs:
                    v = _seg_seg(a, b, c, d, dz)
                    if v < best:
                        best = v
            floor = waive.get((q[0], q[1], 'lane', pid), (None,))[0]
            if best < lane_limit and (floor is None or best < floor):
                (warnings if unpulled else errors).append(
                    f"leg {q[0]} seq {q[1]} {what}: {best:.1f} yd from the {'UNPULLED ' if unpulled else 'living '}lane {pid} (want {lane_limit:.0f} or more)")

    def walk_poly(q, pos, here):
        hop = [tuple(map(float, p)) for p in hops.get(q) or ()]
        if not hop:
            return [pos, here]
        # the navmesh walk starts where the party stands and ends on the row, whatever the hop's own end points say
        return ([pos] if math.dist(pos, hop[0]) > 0.5 else []) + hop + ([here] if math.dist(hop[-1], here) > 0.5 else [])

    def own_of(key):
        own = tuple(per_row.get(key, ()))
        return own, tuple(by_guid[g]['path'] for g in own if g in by_guid and by_guid[g]['path'])

    pos = None
    for q in sorted(steps):
        r = steps[q]
        here = (float(r['x']), float(r['y']), float(r['z']))
        kind = r['kind']
        inscope = scope is None or scope(q)
        if kind == 'move':
            # the pull this move leads into: only rest rows may sit between (a boss row or any other row means no stand)
            n_pull, k2 = None, 1
            while (q[0], q[1] + k2) in steps and steps[(q[0], q[1] + k2)]['kind'] == 'rest':
                k2 += 1
            nr = steps.get((q[0], q[1] + k2))
            if nr is not None and nr['kind'] == 'pull':
                n_pull = (q[0], q[1] + k2)
            own, own_lanes = own_of(n_pull) if n_pull else ((), ())
            is_stand = bool(n_pull and int(nr['flags']) & STAND_PULL_FLAG)
            if inscope:
                if pos is not None and math.dist(pos, here) > 0.5:
                    check(q, walk_poly(q, pos, here), walk_yd, walk_lane_yd, own, own_lanes, 'walk')
                if is_stand:
                    check(q, [here], stand_yd, stand_lane_yd, own, own_lanes, 'stand')
            pos = here
        elif kind == 'rest':
            nxt, k2 = steps.get((q[0], q[1] + 1)), 1
            while nxt is not None and nxt['kind'] == 'rest':
                k2 += 1
                nxt = steps.get((q[0], q[1] + k2))
            before_stand = nxt is not None and nxt['kind'] == 'pull' and int(nxt['flags']) & STAND_PULL_FLAG
            if inscope and not before_stand:   # a rest before a stand pull is the stand, checked on its move row
                check(q, [here], rest_yd, rest_yd, (), (), 'rest')
        elif kind == 'boss':
            pos = here
        elif kind == 'pull' and not int(r['flags']) & STAND_PULL_FLAG:
            # the walk INTO a plain pull (the party walks onto its own pack): held to every living unit and lane but the pull's own
            if inscope and pos is not None and math.dist(pos, here) > 0.5:
                own, own_lanes = own_of(q)
                check(q, walk_poly(q, pos, here), pull_walk_yd, pull_walk_lane_yd, own, own_lanes, 'walk into pull')
            pos = here
    return errors, warnings


def clearance_errors(*args, **kw):
    """The errors of `clearance` (the warnings are dropped: call `clearance` and `print_warnings` to see them)."""
    return clearance(*args, **kw)[0]


def print_warnings(warnings, out=None):
    """Print every warning (an unpulled patrol lane near a walk, rest or stand: lane id, distance, row) so the plan's author sees it."""
    for w in warnings:
        print('WARNING plan_clearance:', w, file=out or sys.stderr)


if __name__ == '__main__':   # python3 plan_clearance.py <plan> [plan ...]: the committed rows of each plan, errors and warnings
    import test_plan_rows_forever as T
    for name in sys.argv[1:]:
        path, mp = T.shipped()[name]
        t = T.read_plan(path)
        errs, warns = clearance({(int(r['leg']), int(r['seq'])): r for r in t['ai_dungeon_step'][1]}, t.get('ai_dungeon_step_unit', (0, []))[1], mp)
        print(f'{name}: {len(errs)} errors, {len(warns)} warnings')
        for e in errs:
            print('  ERROR', e)
        print_warnings(warns)
