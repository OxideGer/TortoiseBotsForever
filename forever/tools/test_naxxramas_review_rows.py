"""Execute the base and corrective migrations, including a second application."""
import pathlib
import re
import sqlite3
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
BASE = ROOT / 'forever/sql/world/2026_11_30_00_tortoisebots_boss_tactics_naxxramas.sql'
FIX = ROOT / 'forever/sql/world/2026_12_04_00_tortoisebots_naxxramas_review.sql'

class CorrectedNaxxRows(unittest.TestCase):
    def setUp(self):
        self.db = sqlite3.connect(':memory:')
        text = BASE.read_text()
        for table in ('ai_boss_tactic', 'ai_boss_stand'):
            columns = re.search(r'INSERT INTO `'+table+r'`\s*\((.*?)\)\s*VALUES', text, re.S)[1]
            self.db.execute('CREATE TABLE '+table+' ('+columns+')')
        self.db.executescript(text)
        self.db.executescript(FIX.read_text())

    def tearDown(self):
        self.db.close()

    def test_priority_list_is_keyed_to_kelthuzad(self):
        rows = self.db.execute("SELECT target_entry FROM ai_boss_tactic WHERE map=533 AND boss_entry=15990 AND kind='kill_first' ORDER BY priority").fetchall()
        order = [r[0] for r in rows]
        self.assertEqual(order, [16427, 16429, 16428, 16441])
        self.assertEqual(self.db.execute("SELECT count(*) FROM ai_boss_tactic WHERE kind='kill_first' AND boss_entry IN (16427,16429,16428,16441)").fetchone()[0], 0)

    def test_curse_is_not_an_interrupt_rule(self):
        self.assertEqual(self.db.execute("SELECT count(*) FROM ai_boss_tactic WHERE boss_entry=15989 AND kind='interrupt' AND spell_id=28542").fetchone()[0], 0)
        self.assertEqual(self.db.execute('SELECT count(*) FROM ai_boss_tactic').fetchone()[0], 24)
        self.assertEqual(self.db.execute('SELECT count(*) FROM ai_boss_stand').fetchone()[0], 27)

    def test_reapplication_is_idempotent(self):
        before = list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry'))
        self.db.executescript(FIX.read_text())
        self.assertEqual(before, list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry')))
        self.db.executescript(BASE.read_text())
        self.db.executescript(FIX.read_text())
        self.assertEqual(before, list(self.db.execute('SELECT * FROM ai_boss_tactic ORDER BY boss_entry,kind,target_entry')))

if __name__ == '__main__':
    unittest.main()
