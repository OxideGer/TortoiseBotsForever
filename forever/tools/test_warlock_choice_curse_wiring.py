#!/usr/bin/env python3
"""One curse mapping: the saved `.bot choice curse` order, a new one and the manual alias cast the same spell.

Forever merged Curse of Shadow into Curse of the Elements. `.bot choice` and the addon validate a new
word by asking the bot's book for `ChoiceSpell(kind, word)`, so the shared resolver must give "shadow"
the merged curse. The curse rows read the saved word too, and they must not carry a second mapping:
`OrderedCurseFor` resolves through the same `ChoiceSpell`, so an order saved as "shadow" before the
merge still casts Curse of the Elements.

The manual `curse shadow` strategy is the same player order: it registers the Elements trigger and
action, so every gate that lifts the automatic curse rules for `curse elements` must lift them for the
alias as well. `CurseElementsOrdered` is the one answer the trigger and the cast share, so a saved
choice selects the same spread target on both sides, and an accepted order replaces the bot's own
running curse instead of waiting for it to expire.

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


def klass(text, signature):
    start = text.index(signature)
    return text[start:text.index('\n    };\n', start)]


class WarlockChoiceCurse(unittest.TestCase):
    def test_the_saved_order_uses_the_shared_resolver(self):
        fn = function(read(ORDER), 'inline std::string OrderedCurseFor(PlayerbotAI* ai)')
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
        main = function(trig, 'bool CurseOfTheElementsTrigger::IsActive()')
        self.assertIn('CurseElementsOrdered(ai)', main)
        # One spelling of the order: no site tests only the `curse elements` name.
        self.assertIsNone(re.search(r'HasStrategy\("curse elements"', trig))
        self.assertIsNone(re.search(r'HasStrategy\("curse elements"', read(ACTIONS)))

    def test_one_predicate_selects_the_spread_target(self):
        # A saved `shadow` order is not a combat strategy, so a trigger that
        # picked the ignored-health target while the cast did not would queue a
        # cast with no target. Both ask the same question.
        spread = function(read(TRIGGERS), 'Value<Unit*>* CurseOfTheElementsOnAttackerTrigger::GetTargetValue()')
        action = function(klass(read(ACTIONS), 'class CastCurseOfTheElementsOnAttackerAction'),
                          'std::string GetTargetName() override', '\n        }')
        for body in (spread, action):
            self.assertIn('CurseElementsOrdered(ai)', body)
            self.assertIn('"warlock spread attacker manual"', body)
            self.assertNotIn('OrderedCurseFor(ai) ==', body, 'a second saved-order test besides the shared one')
        helper = function(read(ORDER), 'inline bool CurseElementsOrdered(PlayerbotAI* ai)')
        self.assertIn('OrderedCurseFor(ai) == "curse of the elements"', helper)

    def test_an_accepted_order_replaces_its_own_curse(self):
        slot = klass(read(ACTIONS), 'class CastCurseSlotAction')
        guard = slot[slot.index('bool isUseful() override'):slot.index('bool Execute(Event& event) override')]
        # Every curse row still stands down while the bot's own other curse is
        # up, unless the row may replace it.
        self.assertIn('ai->HasAura(curse, target, false, true)', guard)
        self.assertIn('!MayReplaceOwnCurse()', guard)
        self.assertLess(guard.index('!MayReplaceOwnCurse()'), guard.index('HasAura(curse'),
                        'the replacement decision must gate the aura check')
        # The automatic pick keeps the guard.
        self.assertIn('virtual bool MayReplaceOwnCurse() const { return false; }', slot)
        # A player's Elements order (saved shadow included) replaces the curse.
        ordered = klass(read(ACTIONS), 'class CastCurseOfTheElementsAction')
        self.assertIn('bool MayReplaceOwnCurse() const override { return CurseElementsOrdered(ai); }', ordered)


if __name__ == '__main__':
    unittest.main(verbosity=2)
