#!/usr/bin/env python3
"""One curse mapping: the saved `.bot choice curse` order and a new one cast the same spell.

Forever merged Curse of Shadow into Curse of the Elements. `.bot choice` and the addon validate a new
word by asking the bot's book for `ChoiceSpell(kind, word)`, so the shared resolver must give "shadow"
the merged curse. The curse rows read the saved word too, and they must not carry a second mapping:
`OrderedCurseFor` resolves through the same `ChoiceSpell`, so an order saved as "shadow" before the
merge still casts Curse of the Elements.

    python3 forever/tools/test_warlock_choice_curse_wiring.py
"""
import os
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
TRIGGERS = 'ai/playerbot/strategy/warlock/WarlockTriggers.cpp'


def read(rel):
    with open(os.path.join(ROOT, rel), encoding='utf-8') as f:
        return f.read()


def function(text, signature):
    start = text.index(signature)
    return text[start:text.index("\n}\n", start)]


class WarlockChoiceCurse(unittest.TestCase):
    def test_the_saved_order_uses_the_shared_resolver(self):
        fn = function(read(TRIGGERS), 'std::string OrderedCurseFor(PlayerbotAI* ai)')
        self.assertIn('ChoiceSpell(CHOICE_CURSE, stored)', fn)
        # A hand-rolled second mapping is what let a saved "shadow" and a new
        # "shadow" order disagree.
        self.assertNotIn('"curse of " +', fn)
        # A respec that does not know the ordered curse falls back to auto.
        self.assertIn('HasSpell(want)', fn)
        self.assertIn('if (want.empty())', fn)


if __name__ == '__main__':
    unittest.main(verbosity=2)
