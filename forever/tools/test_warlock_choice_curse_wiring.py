#!/usr/bin/env python3
"""One curse mapping: the saved `.bot choice curse` order, a new one and the manual alias cast the same spell.

Forever merged Curse of Shadow into Curse of the Elements. `.bot choice` and the addon validate a new
word by asking the bot's book for `ChoiceSpell(kind, word)`, so the shared resolver must give "shadow"
the merged curse. The curse rows read the saved word too, and they must not carry a second mapping:
`OrderedCurseFor` resolves through the same `ChoiceSpell`, so an order saved as "shadow" before the
merge still casts Curse of the Elements.

The manual `curse shadow` strategy is the same player order: it registers the Elements trigger and
action, so every gate that lifts the automatic curse rules for `curse elements` must lift them for the
alias as well, or the explicit order is suppressed (a target the automatic filter drops, or a
different saved `.bot choice` curse turning the Elements row off).

    python3 forever/tools/test_warlock_choice_curse_wiring.py
"""
import os
import re
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
TRIGGERS = 'ai/playerbot/strategy/warlock/WarlockTriggers.cpp'
ACTIONS = 'ai/playerbot/strategy/warlock/WarlockActions.h'
ORDER = 'ai/playerbot/strategy/warlock/WarlockCurseOrder.h'


def read(rel):
    with open(os.path.join(ROOT, rel), encoding='utf-8') as f:
        return f.read()


def function(text, signature, end="\n}\n"):
    start = text.index(signature)
    return text[start:text.index(end, start)]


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

    def test_the_manual_alias_is_the_same_player_order(self):
        helper = read(ORDER)
        for name in ('"curse elements"', '"curse shadow"'):
            self.assertIn('HasStrategy(%s, BotState::BOT_STATE_COMBAT)' % name, helper,
                          'the manual-order check drops %s' % name)

    def test_both_manual_rows_answer_to_the_alias(self):
        trig = read(TRIGGERS)
        for signature in ('bool CurseOfTheElementsTrigger::IsActive()',
                          'bool CurseOfTheElementsOnAttackerTrigger::IsActive()'):
            body = function(trig, signature)
            # A different saved curse order must not turn the manual alias off.
            self.assertIn('ChoiceCurseRowActive(ai, "curse of the elements", CurseElementsManual(ai))', body)
        # An explicit order keeps a target the automatic filter drops.
        spread = function(trig, 'Value<Unit*>* CurseOfTheElementsOnAttackerTrigger::GetTargetValue()')
        self.assertIn('CurseElementsManual(ai)', spread)
        self.assertIn('"warlock spread attacker manual"', spread)
        main = function(trig, 'bool CurseOfTheElementsTrigger::IsActive()')
        self.assertIn('CurseElementsManual(ai)', main)
        # One spelling of the order: no site tests only the `curse elements` name.
        self.assertIsNone(re.search(r'HasStrategy\("curse elements"', trig))
        self.assertIsNone(re.search(r'HasStrategy\("curse elements"', read(ACTIONS)))

    def test_the_spread_action_picks_the_same_target_as_the_trigger(self):
        actions = read(ACTIONS)
        start = actions.index('class CastCurseOfTheElementsOnAttackerAction')
        cls = actions[start:actions.index('\n    };\n', start)]
        body = function(cls, 'std::string GetTargetName() override', '\n        }')
        self.assertIn('CurseElementsManual(ai)', body)
        self.assertIn('"warlock spread attacker manual"', body)


if __name__ == '__main__':
    unittest.main(verbosity=2)
