#include "../ai/playerbot/policy/combat/PackSafeKillPolicy.h"

#include <cstdlib>
#include <iostream>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

int main()
{
    auto const nonePulled = [](std::uint64_t) { return false; };
    auto const sees = [](RunnerPackReach const&, float, float, float) { return true; };
    // The bot at the origin, the mob 40 yd east, a pack 45 yd east (reach 19): the mob stands inside the pack's reach.
    std::vector<RunnerPackReach> beyond = {{900, 45.0f, 0.0f, 0.0f, 19.0f}};
    CHECK(KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, beyond, nonePulled, sees));

    // The same mob with no unpulled pack near: no change.
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, std::vector<RunnerPackReach>{}, nonePulled, sees));
    std::vector<RunnerPackReach> farPack = {{900, 45.0f, 80.0f, 0.0f, 19.0f}};
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, farPack, nonePulled, sees));

    // A pack this fight pulled, or the mob's own handle, is not another pack.
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, beyond, [](std::uint64_t g) { return g == 900; }, sees));
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 900, beyond, nonePulled, sees));

    // The walk, not only the mob: a mob out to the side whose straight way passes a pack.
    std::vector<RunnerPackReach> onTheWay = {{900, 20.0f, 4.0f, 0.0f, 12.0f}};
    CHECK(KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, onTheWay, nonePulled, sees));
    // The way passes at 30 yd: well outside reach plus margin.
    std::vector<RunnerPackReach> aside = {{900, 20.0f, 30.0f, 0.0f, 12.0f}};
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, aside, nonePulled, sees));
    // The margin counts: 12 + 3 = 15 yd off the line wakes, 16 does not.
    std::vector<RunnerPackReach> edge = {{900, 20.0f, 15.0f, 0.0f, 12.0f}};
    CHECK(KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, edge, nonePulled, sees));
    std::vector<RunnerPackReach> past = {{900, 20.0f, 16.0f, 0.0f, 12.0f}};
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, past, nonePulled, sees));

    // A pack behind the bot: the walk goes away from it.
    std::vector<RunnerPackReach> behind = {{900, -10.0f, 0.0f, 0.0f, 19.0f}};
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, behind, nonePulled, sees));

    // A bot already inside a reach is not stranded: a mob on the pack's far side that does not go deeper is fine,
    // one that goes deeper is refused.
    std::vector<RunnerPackReach> inside = {{900, 10.0f, 0.0f, 0.0f, 19.0f}};
    CHECK(!KillWalkWakesPack(0, 0, 0, -30, 0, 0, 77, inside, nonePulled, sees));
    CHECK(KillWalkWakesPack(0, 0, 0, 30, 0, 0, 77, inside, nonePulled, sees));

    // A mob within a few yards needs no walk, whatever stands by it.
    std::vector<RunnerPackReach> close = {{900, 8.0f, 0.0f, 0.0f, 19.0f}};
    CHECK(!KillWalkWakesPack(0, 0, 0, 5, 0, 0, 77, close, nonePulled, sees));
    CHECK(KillWalkWakesPack(0, 0, 0, 9, 0, 0, 77, close, nonePulled, sees));  // 9 yd out: a walk, and it ends on the pack
    CHECK(kPackSafeNoWalkYd == 6.0f);

    // A pack behind a wall (no sight of the walk's closest point) does not aggro: the mob is fought.
    auto const wall = [](RunnerPackReach const&, float, float, float) { return false; };
    CHECK(KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, beyond, nonePulled, sees));
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, beyond, nonePulled, wall));
    // The sight is read along the walk, not only at its closest point: the closest point behind a wall, a doorway
    // farther along exposes the pack (partial occlusion).
    auto const doorway = [](RunnerPackReach const&, float x, float, float) { return x > 30.0f; };
    CHECK(KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, onTheWay, nonePulled, doorway));
    auto const wallToTheEnd = [](RunnerPackReach const&, float x, float, float) { return x < 0.0f; };
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, onTheWay, nonePulled, wallToTheEnd));
    // Only points inside the reach are read.
    float minX = 1000.0f, maxX = -1000.0f;
    CHECK(KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, onTheWay, nonePulled,
        [&](RunnerPackReach const&, float x, float, float) { minX = x < minX ? x : minX; maxX = x > maxX ? x : maxX; return false; }) == false);
    CHECK(minX >= 20.0f - 16.0f && maxX <= 20.0f + 16.0f); // reach 12 + margin 3, the pack at x = 20
    CHECK(KillWalkNeedsPackRead(0, 0, 0, 7, 0, 0) && !KillWalkNeedsPackRead(0, 0, 0, 6, 0, 0));

    // An unnamed unit (guid 0) never counts as a pack.
    std::vector<RunnerPackReach> unnamed = {{0, 45.0f, 0.0f, 0.0f, 19.0f}};
    CHECK(!KillWalkWakesPack(0, 0, 0, 40, 0, 0, 77, unnamed, nonePulled, sees));

    std::cout << "PASS\n";
    return 0;
}
