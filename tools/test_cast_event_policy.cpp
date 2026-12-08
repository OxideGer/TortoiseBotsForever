// Standalone regression test for the "Cast" row counting (AiPlayerbot.CastEvents): casts of one bot fold into a
// count per spell, rank, target kind and combat state, a window closes on a cast or a tick once it is old enough,
// and the count of keys and rows stays bounded.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_cast_event_policy.cpp -o /tmp/test_cast_event_policy
//   /tmp/test_cast_event_policy

#include "../ai/playerbot/CastEventPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::fprintf(stderr, "Assertion failed at line %d: %s\n", __LINE__, #x); \
        std::exit(1); \
    } \
} while (0)

using namespace ai::castevent;

namespace
{
CastKey Key(uint32_t spell, uint8_t rank = 1, TargetKind target = TargetKind::Enemy, bool combat = true)
{
    CastKey key;
    key.spellId = spell;
    key.rank = rank;
    key.target = target;
    key.inCombat = combat;
    return key;
}

uint32_t CountOf(std::vector<CastRow> const& rows, CastKey const& key)
{
    for (CastRow const& row : rows)
        if (!(row.key < key) && !(key < row.key))
            return row.count;
    return 0;
}
}

int main()
{
    // A burst of casts inside one window is one row per key, not one row per cast.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        for (int i = 0; i < 40; ++i)
            tally.Note(Key(116), 1000 + i / 4, 60, closed);
        for (int i = 0; i < 5; ++i)
            tally.Note(Key(133), 1000 + i, 60, closed);
        CHECK(closed.empty());
        CHECK(tally.Keys() == 2);
        tally.Tick(1059, 60, closed);
        CHECK(closed.empty());  // 59 s into the window: still open
        tally.Tick(1060, 60, closed);
        CHECK(closed.size() == 2);
        CHECK(CountOf(closed, Key(116)) == 40);
        CHECK(CountOf(closed, Key(133)) == 5);
        CHECK(tally.Empty());
    }

    // The same spell with another rank, target kind or combat state is its own row.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        tally.Note(Key(116, 1), 500, 60, closed);
        tally.Note(Key(116, 2), 500, 60, closed);
        tally.Note(Key(116, 2, TargetKind::Self), 500, 60, closed);
        tally.Note(Key(116, 2, TargetKind::Self, false), 500, 60, closed);
        tally.Note(Key(116, 2, TargetKind::Ground, false), 500, 60, closed);
        CHECK(tally.Keys() == 5);
    }

    // A cast after the window ran out closes it and opens the next one with that cast.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        tally.Note(Key(1), 100, 60, closed);
        tally.Note(Key(1), 130, 60, closed);
        tally.Note(Key(2), 159, 60, closed);
        CHECK(closed.empty());
        tally.Note(Key(1), 160, 60, closed);
        CHECK(closed.size() == 2);
        CHECK(CountOf(closed, Key(1)) == 2);
        CHECK(CountOf(closed, Key(2)) == 1);
        CHECK(tally.Keys() == 1);
        // The new window starts at 160, not at 100.
        closed.clear();
        tally.Tick(219, 60, closed);
        CHECK(closed.empty());
        tally.Tick(220, 60, closed);
        CHECK(CountOf(closed, Key(1)) == 1);
    }

    // A bot that stops casting still reports its last window from the tick; an empty tally does nothing.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        tally.Tick(5000, 60, closed);
        CHECK(closed.empty());
        tally.Note(Key(7), 5000, 60, closed);
        tally.Tick(5030, 60, closed);
        CHECK(closed.empty());
        tally.Tick(9999, 60, closed);
        CHECK(closed.size() == 1);
        tally.Tick(99999, 60, closed);
        CHECK(closed.size() == 1);
    }

    // A clock that stepped back does not hold the window open.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        tally.Note(Key(7), 10000, 60, closed);
        tally.Tick(9000, 60, closed);
        CHECK(closed.size() == 1);
    }

    // Row rate: a bot casting every second for ten minutes writes one row per window, whatever the cast count.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        for (uint64_t t = 0; t < 600; ++t)
            tally.Note(Key(116), 2000 + t, 60, closed);
        tally.Tick(2600, 60, closed);
        CHECK(closed.size() == 10);
        uint32_t total = 0;
        for (CastRow const& row : closed)
            total += row.count;
        CHECK(total == 600);
    }

    // The key cap bounds memory; casts past it are counted as dropped, existing keys keep counting.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        for (uint32_t spell = 1; spell <= kMaxKeysPerWindow + 10; ++spell)
            tally.Note(Key(spell), 300, 60, closed);
        CHECK(tally.Keys() == kMaxKeysPerWindow);
        CHECK(tally.Dropped() == 10);
        tally.Note(Key(1), 300, 60, closed);
        tally.Tick(400, 60, closed);
        CHECK(closed.size() == kMaxKeysPerWindow);
        CHECK(CountOf(closed, Key(1)) == 2);
    }

    // Clear forgets the open window without a row.
    {
        CastTally tally;
        std::vector<CastRow> closed;
        tally.Note(Key(1), 10, 60, closed);
        tally.Clear();
        tally.Tick(1000, 60, closed);
        CHECK(closed.empty());
        CHECK(tally.Empty());
    }

    // The window setting: 60 when unset, 10 at the least, an hour at the most.
    CHECK(ClampWindowSeconds(0) == 60);
    CHECK(ClampWindowSeconds(-5) == 60);
    CHECK(ClampWindowSeconds(1) == 10);
    CHECK(ClampWindowSeconds(10) == 10);
    CHECK(ClampWindowSeconds(60) == 60);
    CHECK(ClampWindowSeconds(3600) == 3600);
    CHECK(ClampWindowSeconds(100000) == 3600);

    // Names written into the row.
    CHECK(std::strcmp(TargetKindName(TargetKind::Self), "self") == 0);
    CHECK(std::strcmp(TargetKindName(TargetKind::Ally), "ally") == 0);
    CHECK(std::strcmp(TargetKindName(TargetKind::Enemy), "enemy") == 0);
    CHECK(std::strcmp(TargetKindName(TargetKind::Ground), "ground") == 0);

    // The cached talent spec value is (class * 3 - 2) + tree: mage frost = 24, shaman elemental = 19, druid feral = 32.
    CHECK(std::strcmp(SpecWordForSpecValue(8, 24), "frost") == 0);
    CHECK(std::strcmp(SpecWordForSpecValue(7, 19), "elemental") == 0);
    CHECK(std::strcmp(SpecWordForSpecValue(11, 32), "feral") == 0);
    CHECK(std::strcmp(SpecWordForSpecValue(1, 1), "arms") == 0);
    CHECK(std::strcmp(SpecWordForSpecValue(5, 15), "shadow") == 0);
    CHECK(std::strcmp(SpecWordForSpecValue(8, 0), "?") == 0);   // no spec read yet
    CHECK(std::strcmp(SpecWordForSpecValue(6, 16), "?") == 0);  // no such class
    CHECK(std::strcmp(SpecWordForSpecValue(8, 99), "?") == 0);

    std::printf("test_cast_event_policy: all checks passed\n");
    return 0;
}
