// Behaviour test of the gathering node trip rule (issue #302, forever/src/host/travel/TbGatherTripPlan.h): which free bot
// walks to a herb or ore node, and which nodes the need's probe may count. Pure: no core header.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_gather_trip_plan.cpp -o /tmp/test_gather_trip_plan && /tmp/test_gather_trip_plan
#include "forever/src/host/travel/TbGatherTripPlan.h"

#include <cstdint>
#include <cstdio>
#include <initializer_list>

namespace T = tbhost::travel;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
T::GatherTripFacts Ready(uint32_t purpose = T::kGatherMiningPurpose)
{
    T::GatherTripFacts f;
    f.purpose = purpose;
    f.professionsOn = true;
    f.freeBot = true;
    f.level = 20;
    f.hasSkill = true;
    f.skill = 60;
    f.skillCap = 100;
    f.nodeInReach = true;
    return f;
}

void TestAFreeGathererWithHeadroomAndANodeGoes()
{
    CHECK(T::GatherTripNeeded(Ready(T::kGatherMiningPurpose)));
    CHECK(T::GatherTripNeeded(Ready(T::kGatherHerbalismPurpose)));
}

void TestOffByDefault()
{
    // TortoiseBots.World.Professions = 0 (the default): the host never gathers, so no bot ever walks to a node.
    T::GatherTripFacts f = Ready();
    f.professionsOn = false;
    CHECK(!T::GatherTripWorthProbing(f));
    CHECK(!T::GatherTripNeeded(f));
}

void TestOnlyFreeBotsWithoutARealMaster()
{
    T::GatherTripFacts f = Ready();
    f.freeBot = false;
    CHECK(!T::GatherTripNeeded(f));
    f = Ready();
    f.realPlayerMaster = true;
    CHECK(!T::GatherTripNeeded(f));
}

void TestLevelTenAndUp()
{
    T::GatherTripFacts f = Ready();
    f.level = 9;
    CHECK(!T::GatherTripNeeded(f));
    f.level = 10;
    CHECK(T::GatherTripNeeded(f));
    CHECK(T::kGatherTripMinLevel == 10);
}

void TestSkillKnownAndBelowItsCap()
{
    T::GatherTripFacts f = Ready();
    f.hasSkill = false;
    CHECK(!T::GatherTripNeeded(f));
    f = Ready();
    f.skill = f.skillCap;      // no skill-up left at this level
    CHECK(!T::GatherTripNeeded(f));
    f.skill = f.skillCap - 1;
    CHECK(T::GatherTripNeeded(f));
}

void TestNoNodeInReachStaysHome()
{
    T::GatherTripFacts f = Ready();
    f.nodeInReach = false;
    CHECK(T::GatherTripWorthProbing(f));   // the probe is asked...
    CHECK(!T::GatherTripNeeded(f));        // ...and its "none" keeps the bot home
}

void TestTheProbeRunsOnlyAfterTheCheapChecks()
{
    // Every refusal that does not need the search is decided by WorthProbing, whatever the probe would answer.
    T::GatherTripFacts f = Ready();
    f.level = 5;
    f.nodeInReach = true;
    CHECK(!T::GatherTripWorthProbing(f));
    f = Ready();
    f.professionsOn = false;
    CHECK(!T::GatherTripWorthProbing(f));
}

void TestOnlyTheTwoNodePurposes()
{
    // Skinning (1 << 14) and fishing (1 << 17) are never a node trip here; nor is any other purpose.
    for (uint32_t purpose : { 1u << 14, 1u << 17, 1u << 7, 0u, 1u << 15 | 1u << 16 })
    {
        T::GatherTripFacts f = Ready(purpose);
        CHECK(!T::GatherTripNeeded(f));
        CHECK(T::GatherSkillForPurpose(purpose) == 0);
    }
    CHECK(T::GatherSkillForPurpose(T::kGatherMiningPurpose) == T::kSkillMining);
    CHECK(T::GatherSkillForPurpose(T::kGatherHerbalismPurpose) == T::kSkillHerbalism);
}

void TestNodePurposeFromTheLockSkill()
{
    CHECK(T::GatherPurposeForLockSkill(186) == T::kGatherMiningPurpose);
    CHECK(T::GatherPurposeForLockSkill(182) == T::kGatherHerbalismPurpose);
    CHECK(T::GatherPurposeForLockSkill(0) == 0);
    CHECK(T::GatherPurposeForLockSkill(393) == 0);   // skinning
    CHECK(T::GatherPurposeForLockSkill(633) == 0);   // lockpicking
    CHECK(T::GatherPurposeForLockSkill(356) == 0);   // fishing
}

void TestTheProbeCountsOnlyWhatThePickTakes()
{
    // Issue #460: the probe may not approve a node the pick then refuses for the bot's own memory.
    CHECK(T::GatherProbePointAccepted(true, false, false));
    CHECK(!T::GatherProbePointAccepted(false, false, false));
    CHECK(!T::GatherProbePointAccepted(true, true, false));
    CHECK(!T::GatherProbePointAccepted(true, false, true));
}

void TestLocalWindow()
{
    CHECK(T::kGatherRequestWindowYd == 2500.0f);
}

void TestTheProbeNeverWaits()
{
    using T::ProbeStep;
    // No answer yet, room in the budget: start a background search.
    CHECK(T::NextProbeStep(false, 0, false, false, 0) == ProbeStep::Launch);
    // A search runs: keep the old answer, never block on it.
    CHECK(T::NextProbeStep(false, 0, true, false, 0) == ProbeStep::UseAnswer);
    CHECK(T::NextProbeStep(true, 999, true, false, 5) == ProbeStep::UseAnswer);
    // Done: collect it.
    CHECK(T::NextProbeStep(false, 0, true, true, 0) == ProbeStep::Collect);
    // A fresh answer stands for 30 s, then the next search starts.
    CHECK(T::NextProbeStep(true, 29, false, false, 0) == ProbeStep::UseAnswer);
    CHECK(T::NextProbeStep(true, 30, false, false, 0) == ProbeStep::Launch);
    // A clock step back does not freeze the answer forever.
    CHECK(T::NextProbeStep(true, -5, false, false, 0) == ProbeStep::Launch);
}

void TestTheProbeBudget()
{
    using T::ProbeStep;
    CHECK(T::kGatherProbeBudget == 2);
    CHECK(T::NextProbeStep(false, 0, false, false, 1) == ProbeStep::Launch);
    CHECK(T::NextProbeStep(false, 0, false, false, 2) == ProbeStep::Defer);
    CHECK(T::NextProbeStep(true, 60, false, false, 7) == ProbeStep::Defer);
    // A fresh answer needs no search, budget or not.
    CHECK(T::NextProbeStep(true, 1, false, false, 99) == ProbeStep::UseAnswer);
}

void TestASecondSpawnOfTheSameNodeCounts()
{
    // Two spawns of one Copper Vein: the nearer one is remembered empty, the second is fine. With one point per node (the
    // old search) the probe saw only the first and said no; with the extra spawns it says yes.
    T::ProbePoint nearEmpty;
    nearEmpty.active = true;
    nearEmpty.emptySpotRemembered = true;
    T::ProbePoint second;
    second.active = true;
    T::ProbePoint const onlyFirst[] = { nearEmpty };
    T::ProbePoint const both[] = { nearEmpty, second };
    CHECK(!T::AnyProbePointAccepted(onlyFirst));
    CHECK(T::AnyProbePointAccepted(both));
    // The same when the nearer one is the errand the bot died on.
    T::ProbePoint parked;
    parked.active = true;
    parked.errandParked = true;
    T::ProbePoint const parkedThenGood[] = { parked, second };
    CHECK(T::AnyProbePointAccepted(parkedThenGood));
}

void TestExtraSpawnsAreBounded()
{
    CHECK(T::kGatherSpawnsPerEntry == 4);
    CHECK(T::ExtraSpawnCount(0) == 0);
    CHECK(T::ExtraSpawnCount(1) == 1);
    CHECK(T::ExtraSpawnCount(3) == 3);
    CHECK(T::ExtraSpawnCount(500) == 3);
}
} // namespace

int main()
{
    TestAFreeGathererWithHeadroomAndANodeGoes();
    TestOffByDefault();
    TestOnlyFreeBotsWithoutARealMaster();
    TestLevelTenAndUp();
    TestSkillKnownAndBelowItsCap();
    TestNoNodeInReachStaysHome();
    TestTheProbeRunsOnlyAfterTheCheapChecks();
    TestOnlyTheTwoNodePurposes();
    TestNodePurposeFromTheLockSkill();
    TestTheProbeCountsOnlyWhatThePickTakes();
    TestLocalWindow();
    TestTheProbeNeverWaits();
    TestTheProbeBudget();
    TestASecondSpawnOfTheSameNodeCounts();
    TestExtraSpawnsAreBounded();
    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
