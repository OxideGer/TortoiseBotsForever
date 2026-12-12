#include "forever/src/host/TbWorldBossPure.h"
#include "forever/src/host/TbHostAbandonedPure.h"
#include <cassert>

using namespace TortoiseBots::worldboss;

int main()
{
    std::vector<Candidate> roster{
        { 0, 10, Role::Damage }, { 1, 50, Role::Tank }, { 2, 90, Role::Heal },
        { 3, 15, Role::Tank }, { 4, 20, Role::Damage }, { 5, 80, Role::Heal }
    };
    assert(Draft(roster, 7, 10).empty());
    auto raid = Draft(roster, 3, 3);
    assert(raid.size() == 3 && raid[0].index == 3 && raid[1].index == 5 && raid[2].index == 0);
    auto full = Draft(roster, 3, 6);
    assert(full.size() == 6 && full[2].index == 2);
    assert(Draft({ roster[0], roster[1] }, 2, 2).empty());
    assert(Draft({ roster[0], roster[2] }, 2, 2).empty());

    tbhost::abandoned::GroupFacts member;
    member.inWorld = member.inGroup = member.headless = member.poolOrAutonomous = true;
    assert(tbhost::abandoned::IsOrphanedInBotGroup(member));
    member.worldBossResponder = true;
    assert(!tbhost::abandoned::IsOrphanedInBotGroup(member));
    member.worldBossResponder = false;
    assert(tbhost::abandoned::IsOrphanedInBotGroup(member));

    Progress s{ 1 };
    assert(Advance(s, 2, 900, 3, 4, 2, true, true, false) == Step::Gather);
    assert(Advance(s, 3, 900, 3, 4, 3, false, true, false) == Step::Gather);
    assert(Advance(s, 4, 900, 3, 4, 3, true, false, false) == Step::Gather);
    assert(Advance(s, 5, 900, 3, 4, 3, true, true, false) == Step::Pull);
    assert(Advance(s, 7, 900, 3, 4, 3, true, true, true) == Step::Pull);
    assert(Advance(s, 8, 900, 3, 2, 0, false, false, true) == Step::Fight);
    assert(Advance(s, 37, 900, 3, 2, 0, false, false, false) == Step::Fight);
    assert(Advance(s, 38, 900, 3, 2, 0, false, false, false) == Step::Release);
    assert(Advance(s, 39, 900, 3, 0, 0, false, false, true) == Step::Release);
    assert(Advance(s, 901, 900, 3, 4, 4, true, true, true) == Step::Release);
    Progress waiting{ 1 };
    assert(Advance(waiting, 2, 900, 3, 2, 2, true, true, false) == Step::Release);
    assert(Advance(waiting, 601, 900, 3, 4, 2, true, true, false) == Step::Release);
}
