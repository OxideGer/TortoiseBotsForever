#!/usr/bin/env python3
"""Plan clearance check (TBF #1004, round 4): for any dungeon plan, in plan order, every walk, rest, stand and pull against every pack
and every patrol lane that is still alive at that row. Real danger is an ERROR; softer cases are WARNINGS, never silence.

    errors, warnings = clearance(steps, units, 329)   # steps {(leg, seq): row}, units [row]: the whole plan, every leg, in order
    print_warnings(warnings)                          # clearance_errors(...) returns the errors only

Call it for any plan: `steps` {(leg, seq): row dict with kind, x, y, z, flags}, `units` [dict with leg, seq, idx, entry, x, y, z], the
map id; an empty error list passes. `scope=lambda q: q[0] == 0` limits the rows checked (liveness still follows the whole plan);
`hops` {(leg, seq): [(x, y, z)]} gives the navmesh walks (else the straight line); `spawn_data` (spawns, paths) replaces the map's
committed lists (tests). Distances are exact (point-to-segment, segment-to-segment), 2D, on one storey (z within `dz`, 8).

Liveness (plan order, legs ascending, seq ascending):
  * a spawn dies at the first pull row whose unit rows stand on it (same entry, within 0.6 yd). A mover (a patroller or wanderer)
    is matched where the capture saw it: a unit row of its entry within `roam_yd` (15) of its spawn or patrol lane pulls it. A patrol
    lane is alive until the row that pulls its last patroller. A unit that is not listed is NOT folded into a pack: it stays alive
    until its own row (the joiner rule below finds it);
  * UNOWNED units are ALWAYS alive: a spawn no row owns is alive for the whole plan. A lane no row pulls (a patroller no row owns,
    or a lane with no spawn row) is only ever a WARNING (`UNPULLED lane`, never hidden: dire_maul_north's corridor Brute was such a
    patrol and wiped a run); `unpulled_lanes=True` makes them errors. Pool alternates (guid >= 25000000) are left out; `neutral`
    entries are in no pull and ignored; a wanderer's `wander` (yd, optional 9th column of the spawns lists; the committed lists do not
    carry it yet: 0) is taken off the distance.

Rules, per row inside `scope`:
  * walk (`move`) and walk into a plain pull: the hop from the party's last spot (the previous move, boss row or plain pull; a stand
    pull does not move the party) to the row. Closer than `walk_error_yd` (10) to a living pack unit or lane is an ERROR, closer than
    `walk_yd` (15) a WARNING (`walk_lane_*`, `pull_walk_*` set other distances). Only the walk that directly approaches its own pull
    (the moves since the previous pull or rest row, or the last move with only rest rows before the pull) may pass that pull's own
    units and lanes; every other walk may not. The first point of a `hops` walk is the party's last spot and the last the row;
  * stand: the `move` right before a stand pull (flag 8192) with only `rest` rows between (a boss row or any other row between means
    no stand): the point must stay `stand_yd` (25, an error) from every living unit and lane except the pull's own;
  * rest not right before a stand pull: like a walk, `rest_error_yd` / `rest_yd`;
  * joiner (every pull row): a living unit the row does not own within `join_error_yd` (16.5, 3D) of the pull's own units is an
    ERROR on that row (it joins the fight), within `join_warn_yd` (25) a WARNING.
`waive` maps (leg, seq, 'pack' or 'lane', spawn guid or path id) to (floor_yd, reason): the finding is accepted while the distance
stays at `floor_yd` or more (a waiver is a recorded exception with a floor, never a blank cheque).

Tests: test_plan_clearance.py holds synthetic rules and two real catches on the committed rows (stratholme_live round 1: road packs
3.7-7.1 yd and lanes 6.4-8.5 yd off the approach; the dire_maul_north patrol loop 801972290).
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


def owners_of(units, spawns, paths=None, roam_yd=0.0):
    """({guid: (leg, seq)} of the first pull row that pulls each spawn, {(leg, seq): [guid]}).

    A spawn is pulled by a row when one of that row's unit rows stands on it (same entry, within 0.6 yd). A mover (movetype != 0) is
    matched where it was seen: with `roam_yd` > 0 a unit row of its entry within `roam_yd` of its spawn (a wanderer) or of its patrol
    lane (a patroller) pulls it, the nearest not yet pulled mover first. A spawn no row owns has no owner: it is alive for the whole plan."""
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
    return owner, per_row


def clearance(steps, units, map_id, walk_yd=15.0, walk_error_yd=10.0, stand_yd=25.0, hops=None, waive=None, neutral=(), scope=None,
              dz=8.0, spawn_data=None, walk_lane_yd=None, walk_lane_error_yd=None, stand_lane_yd=None, roam_yd=15.0,
              unpulled_lanes=False, rest_yd=None, rest_error_yd=None, pull_walk_yd=None, pull_walk_error_yd=None,
              join_error_yd=16.5, join_warn_yd=25.0):
    """(errors, warnings): lists of strings, see the module text. A walk or rest closer than `walk_error_yd` (10) to a living unit
    or lane is an error, closer than `walk_yd` (15) a warning (`walk_lane_*`, `rest_*`, `pull_walk_*` set other distances); a stand
    closer than `stand_yd` (25) is an error. A joiner (a living unit the pull row does not own) within `join_error_yd` (16.5, 3D) of a
    pull's own units is an error on that row, within `join_warn_yd` (25) a warning. A lane no row pulls is only ever a WARNING unless
    `unpulled_lanes=True`: print them with `print_warnings`."""
    walk_lane_yd = walk_yd if walk_lane_yd is None else walk_lane_yd
    walk_lane_error_yd = walk_error_yd if walk_lane_error_yd is None else walk_lane_error_yd
    stand_lane_yd = stand_yd if stand_lane_yd is None else stand_lane_yd
    rest_yd = walk_yd if rest_yd is None else rest_yd
    rest_error_yd = walk_error_yd if rest_error_yd is None else rest_error_yd
    pull_walk_yd = walk_yd if pull_walk_yd is None else pull_walk_yd
    pull_walk_error_yd = walk_error_yd if pull_walk_error_yd is None else pull_walk_error_yd
    spawns, paths = spawn_data or P.read_spawns(map_id)
    neutral = set(neutral)
    spawns = [s for s in spawns if s['guid'] < POOL_GUID and s['entry'] not in neutral]
    waive = waive or {}
    hops = hops or {}
    owner, per_row = owners_of(units, spawns, paths, roam_yd)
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
    unit_pts = collections.defaultdict(list)
    for u in units:
        unit_pts[(int(u['leg']), int(u['seq']))].append((float(u['x']), float(u['y']), float(u['z'])))
    errors, warnings = [], []

    def alive(o, q):
        # a spawn pulled by row `o` is alive for every row before it (its own row holds it as the pull's own unit); no owner: always alive
        return o is None or o > q

    def report(q, what, kind, best, err_limit, warn_limit, ident, floor, force_warning=False):
        if best < err_limit and (floor is None or best < floor):
            target, want = (warnings if force_warning else errors), err_limit
        elif best < warn_limit and (floor is None or best < floor):
            target, want = warnings, warn_limit
        else:
            return
        target.append(f"leg {q[0]} seq {q[1]} {what}: {best:.1f} yd from the {'UNPULLED ' if force_warning else 'living '}{kind}{ident} "
                      f"(want {want:.0f} or more)")

    def check(q, poly, limits, skip_guids, skip_lanes, what):
        """limits: (pack error, pack warn, lane error, lane warn)."""
        pe, pw, le, lw = limits
        segs = _segments(poly)
        far = max(pw, lw) + max((s.get('wander', 0.0) for s in packs), default=0.0)
        lo = [min(p[i] for p in poly) - far for i in (0, 1)]
        hi = [max(p[i] for p in poly) + far for i in (0, 1)]
        for s in packs:
            if s['guid'] in skip_guids or not alive(owner.get(s['guid']), q):
                continue
            if not (lo[0] <= s['x'] <= hi[0] and lo[1] <= s['y'] <= hi[1]):
                continue
            best = 1e9
            for a, b in segs:
                d, z = _seg_point((s['x'], s['y']), a, b)
                if d < best and abs(z - s['z']) <= dz:
                    best = d
            best = max(0.0, best - s.get('wander', 0.0))   # a wanderer roams `wander` yd off its spawn
            report(q, what, '', best, pe, pw, f"{s['entry']} {s['guid']}", waive.get((q[0], q[1], 'pack', s['guid']), (None,))[0])
        for pid, lsegs in lane_segs.items():
            if pid in skip_lanes or not alive(lane_end.get(pid), q):
                continue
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
            unpulled = lane_end.get(pid) is None and not unpulled_lanes
            report(q, what, 'lane ', best, le, lw, str(pid), waive.get((q[0], q[1], 'lane', pid), (None,))[0], force_warning=unpulled)

    def walk_poly(q, pos, here):
        hop = [tuple(map(float, p)) for p in hops.get(q) or ()]
        if not hop:
            return [pos, here]
        # the navmesh walk starts where the party stands and ends on the row, whatever the hop's end points say
        return ([pos] if math.dist(pos, hop[0]) > 0.5 else []) + hop + ([here] if math.dist(hop[-1], here) > 0.5 else [])

    def own_of(key):
        own = tuple(per_row.get(key, ()))
        return own, tuple(by_guid[g]['path'] for g in own if g in by_guid and by_guid[g]['path'])

    order = sorted(steps)

    def approach_pull(i):
        """The pull row that `order[i]` (a move) directly approaches: only moves (the party has not rested or pulled since) lead
        to it, or, for the last move, rest rows may sit between. None when the move leads nowhere."""
        q = order[i]
        j = i + 1
        while j < len(order) and order[j][0] == q[0] and steps[order[j]]['kind'] == 'move':
            j += 1
        if j == i + 1:
            while j < len(order) and order[j][0] == q[0] and steps[order[j]]['kind'] == 'rest':
                j += 1
        if j < len(order) and order[j][0] == q[0] and steps[order[j]]['kind'] == 'pull':
            return order[j]
        return None

    pos = None
    for i, q in enumerate(order):
        r = steps[q]
        here = (float(r['x']), float(r['y']), float(r['z']))
        kind = r['kind']
        inscope = scope is None or scope(q)
        if kind == 'move':
            n_pull = approach_pull(i)
            own, own_lanes = own_of(n_pull) if n_pull else ((), ())
            # a stand: the move right before a stand pull (only rest rows between; a boss or any other row between means no stand)
            j = i + 1
            while j < len(order) and order[j][0] == q[0] and steps[order[j]]['kind'] == 'rest':
                j += 1
            is_stand = bool(j < len(order) and order[j][0] == q[0] and steps[order[j]]['kind'] == 'pull'
                            and int(steps[order[j]]['flags']) & STAND_PULL_FLAG)
            if inscope:
                if pos is not None and math.dist(pos, here) > 0.5:
                    check(q, walk_poly(q, pos, here), (walk_error_yd, walk_yd, walk_lane_error_yd, walk_lane_yd), own, own_lanes, 'walk')
                if is_stand:
                    own, own_lanes = own_of(order[j])
                    check(q, [here], (stand_yd, stand_yd, stand_lane_yd, stand_lane_yd), own, own_lanes, 'stand')
            pos = here
        elif kind == 'rest':
            j = i + 1
            while j < len(order) and order[j][0] == q[0] and steps[order[j]]['kind'] == 'rest':
                j += 1
            before_stand = (j < len(order) and order[j][0] == q[0] and steps[order[j]]['kind'] == 'pull'
                            and int(steps[order[j]]['flags']) & STAND_PULL_FLAG)
            if inscope and not before_stand:   # a rest before a stand pull is the stand, checked on its move row
                check(q, [here], (rest_error_yd, rest_yd, rest_error_yd, rest_yd), (), (), 'rest')
        elif kind == 'boss':
            pos = here
        elif kind == 'pull':
            own, own_lanes = own_of(q)
            if inscope:
                if not int(r['flags']) & STAND_PULL_FLAG and pos is not None and math.dist(pos, here) > 0.5:
                    # the walk INTO a plain pull (the party walks onto its own pack)
                    check(q, walk_poly(q, pos, here), (pull_walk_error_yd, pull_walk_yd, walk_lane_error_yd, walk_lane_yd), own, own_lanes,
                          'walk into pull')
                # the joiner rule: a living unit this row does not own, close to the pull's own units, joins the fight
                base = unit_pts.get(q, [])
                for s in packs:
                    if s['guid'] in own or not alive(owner.get(s['guid']), q) or s['entry'] in neutral:
                        continue
                    d = min((math.dist((s['x'], s['y'], s['z']), p) for p in base), default=1e9)
                    d = max(0.0, d - s.get('wander', 0.0))
                    fl = waive.get((q[0], q[1], 'pack', s['guid']), (None,))[0]
                    if d < join_error_yd and (fl is None or d < fl):
                        errors.append(f"leg {q[0]} seq {q[1]} pull: the living {s['entry']} {s['guid']} is {d:.1f} yd from the pull's own units "
                                      f"and joins the fight (want {join_error_yd:g} or more)")
                    elif d < join_warn_yd and (fl is None or d < fl):
                        warnings.append(f"leg {q[0]} seq {q[1]} pull: the living {s['entry']} {s['guid']} is {d:.1f} yd from the pull's own units "
                                        f"and may join the fight (want {join_warn_yd:g} or more)")
            if not int(r['flags']) & STAND_PULL_FLAG:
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
