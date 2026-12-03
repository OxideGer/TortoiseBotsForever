#!/usr/bin/env python3
"""Static data regression tests only: no compiler, DB, server, or navigation claim."""
import copy
import math
from pathlib import Path
import tempfile
import unittest
import high_plan_events as H
import plan_rows_forever as P
import regenerate_high_plans as R
import test_plan_rows_forever as T


class Events(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files = T.shipped()
        cls.tables = {n: T.read_plan(cls.files[n][0]) for n in H.PLANS}

    def steps(self, name):
        return self.tables[name]['ai_dungeon_step'][1]

    def test_new_migrations_only(self):
        for name in H.PLANS:
            self.assertIn('2026_12_03_', self.files[name][0])

    def test_all_five_rows_spawns_references_widths(self):
        for name in H.PLANS:
            with self.subTest(plan=name):
                _, _, errors = T.check(*self.files[name])
                self.assertEqual(errors, [])

    def test_regeneration_bytes(self):
        with tempfile.TemporaryDirectory() as tmp:
            R.generate(tmp)
            for f in Path(tmp).glob('*.sql'):
                self.assertEqual(f.read_bytes(), (R.ROOT/'forever/sql/world'/f.name).read_bytes())

    def test_correction_is_idempotent(self):
        for table in self.tables.values():
            other=copy.deepcopy(table)
            H.apply(other['ai_dungeon_plan'][1][0],other,other['ai_dungeon_step'][1],
                    other['ai_dungeon_step_unit'][1],P.read_spawns,P.read_objects)
            self.assertEqual(table,other)

    def test_summons_preserved_without_fake_spawn_units(self):
        for name, entry in [('scholomance',1853),('stratholme_live',10808),('stratholme_undead',10439)]:
            self.assertIn(entry,P.EVENT_BOSSES)
            bosses=[s for s in self.steps(name) if s['kind']=='boss' and s['entry']==entry]
            self.assertEqual(len(bosses),1)
            self.assertTrue(bosses[0]['flags'] & H.NO_SKIP)
            self.assertFalse(any(u['entry']==entry for u in self.tables[name]['ai_dungeon_step_unit'][1]))

    def test_gandling_requires_six_bosses_before_finale(self):
        steps=self.steps('scholomance');self.assertEqual(steps[-1]['entry'],1853)
        for e in (10504,11261,10507,10901,10505,10502):
            self.assertTrue(next(s for s in steps if s['kind']=='boss' and s['entry']==e)['flags'] & H.NO_SKIP)

    def test_timmy_follows_exact_guardsman(self):
        table=self.tables['stratholme_live'];steps=self.steps('stratholme_live')
        u=next(u for u in table['ai_dungeon_step_unit'][1] if u['entry']==10418 and
               math.dist((u['x'],u['y'],u['z']),(3664.290,-3157.060,128.357))<.01)
        index=next(i for i,s in enumerate(steps) if (s['leg'],s['seq'])==(u['leg'],u['seq']))
        self.assertEqual(steps[index+1]['entry'],10808)
        self.assertEqual(sum(s['kind']=='boss' and s['entry']==10813 for s in steps),1)

    def test_ziggurats_boss_then_door_then_acolytes(self):
        for leg,e,door in [(1,10437,175379),(2,10438,175381),(3,10436,175380)]:
            steps=[s for s in self.steps('stratholme_undead') if s['leg']==leg]
            b=next(i for i,s in enumerate(steps) if s['kind']=='boss' and s['entry']==e)
            self.assertEqual(steps[b+1]['kind'],'wait_object');self.assertEqual(steps[b+1]['entry'],door)
            self.assertEqual(steps[b+2]['entries'],'10399')
            self.assertFalse(any(s['entries']=='10399' for s in steps[:b]))

    def test_delayed_wave_cannot_complete_on_early_empty_scan(self):
        steps=self.steps('stratholme_undead')
        i=next(i for i,s in enumerate(steps) if s['kind']=='boss' and s['entry']==10439)
        release,clear=steps[i+1:i+3]
        self.assertEqual((release['kind'],release['entry'],release['flags'],release['param']),('hold',175796,16,1))
        self.assertEqual(clear['entries'],'11030,10394');self.assertEqual(clear['flags'],0)
        self.assertGreater(release['timeout_s'],60)
        first=next(s for s in steps if s['leg']==4)
        self.assertEqual((first['kind'],first['entry'],first['flags'],first['param']),('hold',6,8,3))

    def test_ironbark_transformed_entry_and_option(self):
        steps=self.steps('dire_maul_east');g=next(i for i,s in enumerate(steps) if s['kind']=='gossip')
        self.assertEqual((steps[g]['entry'],steps[g]['param'],steps[g]['door']),(14241,1,176907))
        self.assertEqual((steps[g+1]['kind'],steps[g+1]['entry'],steps[g+1]['param']),('wait_object',176907,1))
        self.assertLess(g,next(i for i,s in enumerate(steps) if s['kind']=='boss' and s['entry']==11492))

    def test_west_all_pylons_both_species_and_in_range(self):
        objects=P.read_objects(429);spawns=P.read_spawns(429)[0]
        holds=[s for s in self.steps('dire_maul_west') if s['kind']=='hold']
        self.assertEqual({s['entry'] for s in holds},{177259,177257,177258,179505,179504})
        units=self.tables['dire_maul_west']['ai_dungeon_step_unit'][1]
        for h in holds:
            pos=objects[h['entry']][0]
            self.assertLess(math.dist((h['x'],h['y'],h['z']),pos),h['radius'])
            self.assertEqual(h['entries'],'11480,11483')
            for mob in spawns:
                if mob['entry'] in (11480,11483) and math.dist((mob['x'],mob['y'],mob['z']),pos)<20:
                    rows=[u for u in units if u['entry']==mob['entry'] and (u['x'],u['y'],u['z'])==(mob['x'],mob['y'],mob['z'])]
                    self.assertEqual(len(rows),1)
                    self.assertLess((rows[0]['leg'],rows[0]['seq']),(h['leg'],h['seq']))

    def test_north_unaffected(self):
        self.assertNotIn('dire_maul_north',H.PLANS)
        self.assertIn('2026_11_23_14_',self.files['dire_maul_north'][0])


if __name__ == '__main__':
    unittest.main()
