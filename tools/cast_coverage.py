#!/usr/bin/env python3
"""Count what the bots cast, per class and spec, from the "Cast" rows of bot_events.csv.

The rows exist when AiPlayerbot.CastEvents = 1 (docs/server/settings/logging.md#aiplayerbotcastevents). Each row is one
bot, spell, rank, target kind and combat state for one window, with the number of casts in it.

Usage:
    python3 tools/cast_coverage.py bot_events.csv [more.csv ...]
    python3 tools/cast_coverage.py bot_events.csv --class mage --min-level 60
    python3 tools/cast_coverage.py bot_events.csv --known-spells learnable.csv

--known-spells reads a CSV with a `class` column (a class name or id) and a `spell_name` column (or `spell_id`), one row
per spell a class can learn, for example the snapshot of the static spell audit. Each class then also lists the spells
on that list that were never cast in the input. Without it only the cast spells are listed.

Reads the files as written by the engine (time, bot, event, position, race, class, level, info1..info5).
Exit codes: 0 done, 2 a file could not be read or holds no Cast row.
"""
import argparse
import csv
import io
import sys
from collections import defaultdict

CLASS_NAMES = {
    1: "warrior",
    2: "paladin",
    3: "hunter",
    4: "rogue",
    5: "priest",
    7: "shaman",
    8: "mage",
    9: "warlock",
    11: "druid",
}
CLASS_IDS = {name: cid for cid, name in CLASS_NAMES.items()}

COL_BOT = 1
COL_EVENT = 2
COL_CLASS = 5
COL_LEVEL = 6
COL_SPELL = 7
COL_SPELL_ID = 8
COL_WHAT = 9
COL_WHO = 10
COL_COUNT = 11


def kv(text):
    """'rank=3 target=enemy combat=1' -> {'rank': '3', 'target': 'enemy', 'combat': '1'}."""
    out = {}
    for part in text.split():
        key, sep, value = part.partition("=")
        if sep:
            out[key] = value
    return out


class SpellStats:
    def __init__(self):
        self.casts = 0
        self.rows = 0
        self.bots = set()
        self.ranks = set()
        self.combat_casts = 0
        self.targets = defaultdict(int)


def parse_rows(lines):
    """Yield (bot, class_id, level, spec, role, spell_id, spell_name, rank, target, in_combat, count) per Cast row."""
    for row in csv.reader(lines):
        if len(row) <= COL_COUNT or row[COL_EVENT] != "Cast":
            continue
        try:
            class_id = int(row[COL_CLASS])
            level = int(float(row[COL_LEVEL]))
            spell_id = int(row[COL_SPELL_ID])
            what = kv(row[COL_WHAT])
            who = kv(row[COL_WHO])
            count = int(kv(row[COL_COUNT]).get("count", "0"))
            rank = int(what.get("rank", "0"))
        except ValueError:
            continue
        if count <= 0:
            continue
        yield (row[COL_BOT], class_id, level, who.get("spec", "?"), who.get("role", "?"), spell_id, row[COL_SPELL], rank,
               what.get("target", "?"), what.get("combat") == "1", count)


def collect(paths, class_filter=None, min_level=0):
    stats = defaultdict(lambda: defaultdict(SpellStats))  # (class_id, spec) -> (spell_id, name) -> SpellStats
    total_rows = 0
    for path in paths:
        with open(path, newline="", encoding="utf-8", errors="replace") as handle:
            for (bot, class_id, level, spec, _role, spell_id, name, rank, target, in_combat, count) in parse_rows(handle):
                if class_filter and class_id != class_filter:
                    continue
                if level < min_level:
                    continue
                total_rows += 1
                entry = stats[(class_id, spec)][(spell_id, name)]
                entry.casts += count
                entry.rows += 1
                entry.bots.add(bot)
                entry.ranks.add(rank)
                entry.targets[target] += count
                if in_combat:
                    entry.combat_casts += count
    return stats, total_rows


def load_known(path):
    """class_id -> {(spell_id, name)} from the --known-spells CSV; an id or a name may be missing (0 or "")."""
    known = defaultdict(set)
    with open(path, newline="", encoding="utf-8") as handle:
        for row in csv.DictReader(handle):
            cls = (row.get("class") or "").strip().lower()
            class_id = CLASS_IDS.get(cls) or (int(cls) if cls.isdigit() else 0)
            name = (row.get("spell_name") or "").strip().lower()
            raw_id = (row.get("spell_id") or "").strip()
            spell_id = int(raw_id) if raw_id.isdigit() else 0
            if class_id and (name or spell_id):
                known[class_id].add((spell_id, name))
    return known


def render(stats, known=None):
    out = io.StringIO()
    by_class = defaultdict(dict)
    for (class_id, spec), spells in stats.items():
        by_class[class_id][spec] = spells
    for class_id in sorted(by_class):
        class_name = CLASS_NAMES.get(class_id, f"class{class_id}")
        cast_names = set()
        cast_ids = set()
        for spec in sorted(by_class[class_id]):
            spells = by_class[class_id][spec]
            bots = set()
            for entry in spells.values():
                bots |= entry.bots
            out.write(f"\n== {class_name} / {spec}: {len(spells)} spells, {len(bots)} bots ==\n")
            out.write(f"{'spell':<32}{'id':>8}{'casts':>9}{'rows':>6}{'bots':>6}  {'ranks':<10}{'combat':>7}  targets\n")
            for (spell_id, name), entry in sorted(spells.items(), key=lambda item: (-item[1].casts, item[0][1])):
                cast_names.add(name.lower())
                cast_ids.add(spell_id)
                ranks = ",".join(str(r) for r in sorted(entry.ranks))
                share = 100 * entry.combat_casts // entry.casts if entry.casts else 0
                targets = " ".join(f"{k}:{v}" for k, v in sorted(entry.targets.items()))
                out.write(f"{name[:31]:<32}{spell_id:>8}{entry.casts:>9}{entry.rows:>6}{len(entry.bots):>6}  {ranks:<10}{share:>6}%  {targets}\n")
        if known is not None and class_id in known:
            # An entry counts as cast when its id was cast, or (for an entry without an id) its name was.
            never = sorted(
                (name or str(spell_id)) for spell_id, name in known[class_id]
                if not (spell_id in cast_ids or (not spell_id and name in cast_names)))
            out.write(f"\n-- {class_name}: {len(never)} listed spells never cast --\n")
            for label in never:
                out.write(f"  {label}\n")
    return out.getvalue()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("files", nargs="+", help="bot_events.csv file(s)")
    parser.add_argument("--class", dest="cls", help="only this class (name or id)")
    parser.add_argument("--min-level", type=int, default=0, help="only bots at or above this level")
    parser.add_argument("--known-spells", help="CSV of learnable spells per class; also lists the ones never cast")
    args = parser.parse_args(argv)

    class_filter = None
    if args.cls:
        text = args.cls.strip().lower()
        class_filter = CLASS_IDS.get(text) or (int(text) if text.isdigit() else None)
        if not class_filter:
            print(f"unknown class: {args.cls}", file=sys.stderr)
            return 2
    try:
        stats, total_rows = collect(args.files, class_filter, args.min_level)
        known = load_known(args.known_spells) if args.known_spells else None
    except OSError as error:
        print(f"cannot read: {error}", file=sys.stderr)
        return 2
    if not total_rows:
        print("no Cast rows found (is AiPlayerbot.CastEvents = 1 and bot_events.csv allowed?)", file=sys.stderr)
        return 2
    sys.stdout.write(render(stats, known))
    return 0


if __name__ == "__main__":
    sys.exit(main())
