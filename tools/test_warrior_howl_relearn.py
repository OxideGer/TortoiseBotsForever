"""Piercing Howl: a live talent reset arms a cached action on the same tick, and the untalented row still falls back.

The action is a cached singleton and resolves its spell id at construction.
An existing Fury bot on the older managed build evaluated it before it had
the talent, so the cached id is 0, and the "spell id" value caches its
lookup for 10 s too. `.bot talents reset` teaches the spell without
rebuilding the action or dropping that cache: the knowledge check must read
the spellbook, and the id must be resolved before the base usefulness check,
whose shared area guard (ignore orders, assigned/pending CC, breakable CC)
reads the action's id. The engine asks isUseful() before isPossible(), so a
refresh done only in isPossible() lets the first cast after the reset skip
the guard.

A warrior without the talent must still snare a dungeon runner: the
engine queues a node's alternatives only after an impossible action, so the
unknown-talent refusal must be isPossible (the policy's FallBack), never a
useless isUseful, which would drop the node and its Hamstring fallback
together. In a raid the policy's Skip keeps the row useless, so the
30-yd Hamstring walk never runs.

This extracts the production bodies from WarriorActions.h and runs them
against doubles, like the tank threat slice test.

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
#include <vector>
using uint32 = unsigned;

enum class HowlGate { Cast, FallBack, Skip };

// The "spell id" value: CalculatedValue caches its lookup for 10 s.
struct SpellIdValue {
    bool* learned = nullptr;
    uint32 cached = 0;
    bool resolved = false;

    uint32 Get()
    {
        if (!resolved)
        {
            resolved = true;
            cached = *learned ? 12323u : 0u;
        }
        return cached;
    }
    void Reset() { resolved = false; cached = 0; }
};

struct Value {
    SpellIdValue* impl = nullptr;
    void Reset() { impl->Reset(); }
};

struct Context {
    SpellIdValue spellId;
    Value value;
    Context() { value.impl = &spellId; }
    template <class T> Value* GetValue(const char*, const char*) { return &value; }
};

struct Bot {
    bool* learned = nullptr;
    bool HasSpell(uint32) { return *learned; }
};

struct AI {
    bool learned = false;
    Bot bot;
    Context ctx;
    AI() { bot.learned = &learned; ctx.spellId.learned = &learned; }
    Context* GetAiObjectContext() { return &ctx; }
    uint32 SpellId(const char*) { return ctx.spellId.Get(); }
};

struct ChatHelper { static std::vector<uint32> SpellIds(const char*) { return { 12323u }; } };

// The cached action: the spell id from construction, and a base usefulness
// check whose shared area guard reads that id (BreaksCcInArea in
// GenericSpellActions.cpp), vetoing an enemy area beside an ignored or
// protected mob.
struct CastMeleeDebuffSpellAction {
    AI* ai = nullptr;
    Bot* bot = nullptr;
    uint32 spellId = 0;
    float range = 8.0f;
    bool ignoredInArea = false;
    uint32 guardId = 0;

    void SetSpellName(const char*, const char*, bool)
    {
        spellId = ai->SpellId("piercing howl");
        range = 1.5f;
    }
    uint32 GetSpellID() const { return spellId; }
    virtual bool isPossible() { return spellId != 0; }
    virtual bool isUseful()
    {
        guardId = spellId;
        return !(spellId && ignoredInArea);
    }
};

struct HowlAction : CastMeleeDebuffSpellAction {
    HowlGate gate = HowlGate::Cast;
    std::vector<uint32> howlIds;
    bool isUseful() override HOWL_USEFUL
    bool isPossible() override HOWL_POSSIBLE
    HowlGate Gate() { return gate; }
    bool RefreshHowl() HOWL_REFRESH
    bool KnowsHowl() HOWL_KNOWS
};

// The engine asks isUseful() first. A useless action is dropped without its
// alternatives; an impossible one queues the node's alternative (Hamstring
// in both dps specs); a possible and useful one casts.
enum class Dispatch { Cast, FallBack, Dropped };

Dispatch Route(HowlAction& action)
{
    if (!action.isUseful())
        return Dispatch::Dropped;
    if (!action.isPossible())
        return Dispatch::FallBack;
    return Dispatch::Cast;
}

int main()
{
    // An untalented warrior in a dungeon: the policy's FallBack must reach
    // isPossible and leave the node impossible, so its Hamstring alternative
    // runs. A useless isUseful here dropped the node and the fallback.
    {
        AI ai;
        HowlAction action;
        action.ai = &ai;
        action.bot = &ai.bot;
        action.gate = HowlGate::FallBack;           // dungeon, no talent

        assert(Route(action) == Dispatch::FallBack);
        assert(action.spellId == 0);
    }

    // The same warrior in a raid: the policy's Skip keeps the row useless, so
    // the engine runs no 30-yd Hamstring walk.
    {
        AI ai;
        HowlAction action;
        action.ai = &ai;
        action.bot = &ai.bot;
        action.gate = HowlGate::Skip;               // raid, no talent

        assert(!action.isUseful());
        assert(Route(action) == Dispatch::Dropped);
    }

    // The engine asks isUseful() before isPossible(): the first evaluation
    // after the reset must already carry the resolved id into the base area
    // guard, or the cast it then allows snares an ignored enemy.
    {
        AI ai;
        HowlAction action;
        action.ai = &ai;
        action.bot = &ai.bot;
        action.gate = HowlGate::FallBack;

        // The bot looked the spell up just before the reset, so the value
        // caches a 0 for its 10 s window.
        assert(ai.SpellId("piercing howl") == 0);
        ai.learned = true;
        assert(ai.SpellId("piercing howl") == 0);   // still inside the window
        action.gate = HowlGate::Cast;

        action.ignoredInArea = true;                // an ignored mob inside the blast
        assert(!action.isUseful());                 // the shared guard vetoes
        assert(action.guardId == 12323);            // it read the real spell, not the cached 0
    }

    // A cached zero must not delay the row after the reset taught the spell:
    // the very first usefulness and possibility checks pass, without waiting
    // for the 10 s lookup window.
    {
        AI ai;
        HowlAction action;
        action.ai = &ai;
        action.bot = &ai.bot;

        assert(ai.SpellId("piercing howl") == 0);   // lookup cached before the reset
        ai.learned = true;
        assert(action.isUseful());
        assert(action.isPossible());
        assert(action.spellId == 12323);
        assert(action.range == 8.0f);
        assert(Route(action) == Dispatch::Cast);
    }

    // A later reset that spends the points elsewhere stands the row down on
    // that tick although the action still holds the spell id. Dungeon: the
    // Hamstring fallback still runs. Raid: nothing runs.
    {
        AI ai;
        HowlAction action;
        action.ai = &ai;
        action.bot = &ai.bot;
        ai.learned = true;
        assert(action.isPossible());
        action.gate = HowlGate::FallBack;

        ai.learned = false;
        assert(Route(action) == Dispatch::FallBack);
        action.gate = HowlGate::Skip;
        assert(Route(action) == Dispatch::Dropped);
    }

    // A bot that never learns the talent refuses the cast and resolves
    // nothing, offering its fallback in a dungeon.
    {
        AI ai;
        HowlAction action;
        action.ai = &ai;
        action.bot = &ai.bot;
        action.gate = HowlGate::FallBack;

        assert(!action.isPossible());
        assert(action.spellId == 0);
        assert(action.range == 8.0f);
        assert(Route(action) == Dispatch::FallBack);
    }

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
        cpp = HOWL_CPP
        for marker, name in (
                ('bool isUseful() override', 'HOWL_USEFUL'),
                ('bool isPossible() override', 'HOWL_POSSIBLE'),
                ('bool RefreshHowl()', 'HOWL_REFRESH'),
                ('bool KnowsHowl()', 'HOWL_KNOWS')):
            cpp = cpp.replace(name, body(howl, marker))
        with tempfile.TemporaryDirectory() as temp:
            source, exe = Path(temp) / 'test.cpp', Path(temp) / 'test'
            source.write_text(cpp)
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(exe)],
                           check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    unittest.main()
