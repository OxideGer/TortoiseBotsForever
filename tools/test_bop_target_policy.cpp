// Standalone test for the Blessing of Protection target choice (#1082). Build and run with:
//   g++ -std=c++17 -Wall -Wextra tools/test_bop_target_policy.cpp -o <out> && <out>
#include "../ai/playerbot/policy/class/BopTargetPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::BopCandidate;
using ai::PickBopTarget;

static BopCandidate Make(float hp, float dist = 5.0f, bool tank = false, bool forb = false)
{
    BopCandidate c;
    c.healthPct = hp;
    c.distance = dist;
    c.isTank = tank;
    c.forbearance = forb;
    return c;
}

int main()
{
    std::cout << "Starting TortoiseBots Blessing of Protection target tests...\n";

    // The reported case: the tank at 10% is skipped; the dps at 20% is blessed.
    {
        std::vector<BopCandidate> v = { Make(10.0f, 5.0f, true), Make(20.0f) };
        CHECK(PickBopTarget(v) == 1);
    }
    // The lowest eligible ally wins, whatever the order.
    {
        std::vector<BopCandidate> v = { Make(25.0f), Make(12.0f), Make(18.0f) };
        CHECK(PickBopTarget(v) == 1);
    }
    // A Forbearance target is skipped even at the lowest health; the next eligible one is taken.
    {
        std::vector<BopCandidate> v = { Make(5.0f, 5.0f, false, true), Make(22.0f) };
        CHECK(PickBopTarget(v) == 1);
    }
    // No eligible ally: a tank only, or only Forbearance targets, or only allies above 30%: no cast.
    {
        std::vector<BopCandidate> tankOnly = { Make(4.0f, 5.0f, true) };
        CHECK(PickBopTarget(tankOnly) == -1);
        std::vector<BopCandidate> forbOnly = { Make(9.0f, 5.0f, false, true) };
        CHECK(PickBopTarget(forbOnly) == -1);
        std::vector<BopCandidate> healthy = { Make(31.0f), Make(90.0f) };
        CHECK(PickBopTarget(healthy) == -1);
        std::vector<BopCandidate> none;
        CHECK(PickBopTarget(none) == -1);
    }
    // The 30% threshold is inclusive; the 30-yard reach is inclusive.
    {
        std::vector<BopCandidate> edge = { Make(30.0f) };
        CHECK(PickBopTarget(edge) == 0);
        std::vector<BopCandidate> reach = { Make(20.0f, 30.0f) };
        CHECK(PickBopTarget(reach) == 0);
        std::vector<BopCandidate> far = { Make(20.0f, 30.5f) };
        CHECK(PickBopTarget(far) == -1);
    }
    // A raid main tank or main assist in a dps spec is a tank too (the value marks it): never picked at 25%.
    {
        std::vector<BopCandidate> markedMainTank = { Make(25.0f, 5.0f, true), Make(28.0f) };
        CHECK(PickBopTarget(markedMainTank) == 1);
        std::vector<BopCandidate> onlyMarked = { Make(25.0f, 5.0f, true) };
        CHECK(PickBopTarget(onlyMarked) == -1);
    }
    // The caster itself is a candidate when it is not the tank; as the tank it is never chosen.
    {
        std::vector<BopCandidate> self = { Make(15.0f) };
        CHECK(PickBopTarget(self) == 0);
        std::vector<BopCandidate> selfTank = { Make(15.0f, 0.0f, true) };
        CHECK(PickBopTarget(selfTank) == -1);
    }

    std::cout << "All Blessing of Protection target tests passed.\n";
    return 0;
}
