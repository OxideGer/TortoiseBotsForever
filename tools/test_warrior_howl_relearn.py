"""Piercing Howl: a live talent reset must not leave the cached action unable to cast it.

The action is a cached singleton and resolves its spell id at construction.
An existing Fury bot on the older managed build evaluated it before it had
the talent, so the cached id is 0. `.bot talents <bot> reset` teaches the
spell without rebuilding the action: the knowledge gate then passes while
the base cast check still refuses on the stale 0. The production
isPossible() refreshes the resolved id (keeping the row's 8-yd reach, not
the spell's own combat-reach range) before the base check.

This extracts the production isPossible() body from WarriorActions.h and
runs it against explicit doubles, like the tank threat slice test.

Run: python3 -m unittest tools/test_warrior_howl_relearn.py
"""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


def body(text, marker):
    start = text.index('{', text.index(marker))
    end, depth = start + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


HOWL_CPP = r'''
#include <cassert>
#include <iostream>
using uint32 = unsigned;

enum class HowlGate { Cast, FallBack, Skip };

struct AI {
    bool learned = false;
    uint32 SpellId(const char*) { return learned ? 12323u : 0u; }
    bool HasSpell(const char*) { return learned; }
};

// The cached action: the spell id from construction, and a base check that
// refuses a 0 id exactly as CastSpellAction's range branch does.
struct CastMeleeDebuffSpellAction {
    AI* ai = nullptr;
    uint32 spellId = 0;
    float range = 8.0f;

    // Production resolves the id by name and refreshes the range from the
    // spell's own RangeEntry; the check here is that isPossible() puts its
    // configured 8-yd reach back afterwards.
    void SetSpellName(const char*, const char*, bool)
    {
        spellId = ai->SpellId("piercing howl");
        range = 1.5f;
    }
    virtual bool isPossible() { return spellId != 0; }
};

struct HowlAction : CastMeleeDebuffSpellAction {
    HowlGate gate = HowlGate::Cast;
    bool isPossible() override HOWL_POSSIBLE
    HowlGate Gate() { return gate; }
};

int main()
{
    AI ai;
    HowlAction action;
    action.ai = &ai;

    // An older Fury bot: the action was evaluated before the talent, so the
    // cached id is 0 and the row never fires.
    assert(!action.isPossible());
    assert(action.spellId == 0);

    // `.bot talents reset` teaches the talent on the live bot; the cached
    // action must pick the id up without a relog.
    ai.learned = true;
    assert(action.isPossible());
    assert(action.spellId == 12323);
    assert(action.range == 8.0f);

    // The snare gate still decides where the refreshed row may fire.
    action.gate = HowlGate::FallBack;
    assert(!action.isPossible());
    action.gate = HowlGate::Skip;
    assert(!action.isPossible());
    action.gate = HowlGate::Cast;
    assert(action.isPossible());

    // A bot that never learns the talent refuses the row and resolves nothing.
    ai.learned = false;
    action.spellId = 0;
    assert(!action.isPossible());
    assert(action.spellId == 0);
    assert(action.range == 8.0f);

    std::cout << "howl relearn PASS\n";
    return 0;
}
'''


class HowlRelearnTest(unittest.TestCase):
    @unittest.skipUnless(subprocess.run(['bash', '-c', 'command -v g++'], capture_output=True).returncode == 0,
                         'g++ unavailable')
    def test_reset_learns_the_spell_for_the_cached_action(self):
        root = Path(os.environ.get('TANK_SOURCE_ROOT', Path(__file__).resolve().parents[1]))
        actions = (root / 'ai/playerbot/strategy/warrior/WarriorActions.h').read_text()
        howl = actions.split('class CastPiercingHowlAction', 1)[1]
        cpp = HOWL_CPP.replace('HOWL_POSSIBLE', body(howl, 'bool isPossible() override'))
        with tempfile.TemporaryDirectory() as temp:
            source, exe = Path(temp) / 'test.cpp', Path(temp) / 'test'
            source.write_text(cpp)
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(exe)],
                           check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    unittest.main()
