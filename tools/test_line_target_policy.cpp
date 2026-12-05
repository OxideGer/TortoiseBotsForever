// Standalone regression test for the queue formation's line order: which party
// member each bot in `.bot formation queue` walks behind. The line target walks
// the master's roster in slot order, skips the dead and the master, and returns
// the member before the bot (the master for the first follower); a bot outside
// the live roster follows the master, and no master or no party means no target
// at all.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_line_target_policy.cpp -o /tmp/test_line_target_policy
//   /tmp/test_line_target_policy

#include "../ai/playerbot/policy/group/LineTargetPolicy.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace ai;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++g_failed; } } while (0)

// A live, present party member.
static LineSlot Member() { return LineSlot{ true, true, false }; }
// The master's own slot.
static LineSlot Master() { return LineSlot{ true, true, true }; }
// A member whose guid does not resolve (logged out mid-roster).
static LineSlot Gone() { return LineSlot{ false, false, false }; }
// A corpse in the roster.
static LineSlot Dead() { return LineSlot{ true, false, false }; }

static bool Is(LineTargetPick const& pick, LineTargetKind kind, int slot = -1)
{
    return pick.kind == kind && pick.slot == slot;
}

int main()
{
    // No master, no party: nothing to follow (follow target gets null and the
    // engine's other follow rows take over).
    {
        CHECK(Is(PickLineTarget(false, {}, -1), LineTargetKind::None));
        CHECK(Is(PickLineTarget(true, {}, -1), LineTargetKind::None));
        std::vector<LineSlot> roster = { Master() };
        CHECK(Is(PickLineTarget(true, roster, -1), LineTargetKind::Master));
    }

    // Three followers behind the master: the first follows the master, the
    // second the first, the third the second. The master's own slot is skipped
    // as a candidate.
    {
        std::vector<LineSlot> roster = { Master(), Member(), Member(), Member() };
        CHECK(Is(PickLineTarget(true, roster, 1), LineTargetKind::Master));
        CHECK(Is(PickLineTarget(true, roster, 2), LineTargetKind::Member, 1));
        CHECK(Is(PickLineTarget(true, roster, 3), LineTargetKind::Member, 2));
    }

    // Dead and logged-out members are skipped, so the column closes up: with
    // slots 1 and 3 out, the bot at 4 follows the member at 2 and the bot at 2
    // follows the master.
    {
        std::vector<LineSlot> roster = { Master(), Dead(), Member(), Gone(), Member() };
        CHECK(Is(PickLineTarget(true, roster, 2), LineTargetKind::Master));
        CHECK(Is(PickLineTarget(true, roster, 4), LineTargetKind::Member, 2));
    }

    // The master is skipped wherever its slot sits: with the master in the
    // middle, the member after it follows the member before it, and the first
    // member follows the master.
    {
        std::vector<LineSlot> roster = { Member(), Master(), Member() };
        CHECK(Is(PickLineTarget(true, roster, 0), LineTargetKind::Master));
        CHECK(Is(PickLineTarget(true, roster, 2), LineTargetKind::Member, 0));
    }

    // A bot that is not in the roster (not a group member) and a dead bot both
    // fall off the walk and follow the master.
    {
        std::vector<LineSlot> roster = { Master(), Member(), Member() };
        CHECK(Is(PickLineTarget(true, roster, -1), LineTargetKind::Master));
        roster[2] = Dead();
        CHECK(Is(PickLineTarget(true, roster, 2), LineTargetKind::Master));
    }

    // A bot that is the master follows itself (the master is never a candidate,
    // so the walk ends at the master's fallback).
    {
        std::vector<LineSlot> roster = { Master() };
        CHECK(Is(PickLineTarget(true, roster, 0), LineTargetKind::Master));
    }

    // The queue slot is directly behind the member ahead, on that member's
    // facing, at the follow range: a column whatever way the member faces.
    {
        const float range = 1.5f;
        QueueSlot north = QueueSlotBehind(10.0f, 20.0f, 0.0f, range);            // faces +x
        CHECK(std::fabs(north.x - (10.0f - range)) < 1e-4f);
        CHECK(std::fabs(north.y - 20.0f) < 1e-4f);

        QueueSlot west = QueueSlotBehind(0.0f, 0.0f, 1.5707964f, range);        // faces +y
        CHECK(std::fabs(west.x - 0.0f) < 1e-4f);
        CHECK(std::fabs(west.y - (0.0f - range)) < 1e-4f);

        QueueSlot south = QueueSlotBehind(-4.0f, 7.0f, 3.1415927f, range);      // faces -x
        CHECK(std::fabs(south.x - (-4.0f + range)) < 1e-4f);
        CHECK(std::fabs(south.y - 7.0f) < 1e-4f);

        // The gap is always the follow range, no fan angle widens it.
        QueueSlot east = QueueSlotBehind(5.0f, 5.0f, -1.5707964f, range);       // faces -y
        float const gap = std::sqrt((east.x - 5.0f) * (east.x - 5.0f) + (east.y - 5.0f) * (east.y - 5.0f));
        CHECK(std::fabs(gap - range) < 1e-4f);
    }

    if (g_failed)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("test_line_target_policy: all checks passed\n");
    return 0;
}
